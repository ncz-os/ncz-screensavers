"""Contracts behind the Screensaver settings page.

Each test names the symptom a user sees when the contract is broken.
"""

import ast
import os
import pathlib
import re
import stat
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
PAGE = ROOT / "plugin/screensaver/screensaver.vala"
SCHEMA = ROOT / "config/dev.ncz.screensaver.gschema.xml"
ROTATE = ROOT / "tools/bh-templates/ncz-bh-flightplan-rotate"

FAKE_GSETTINGS = """#!{python}
import pathlib, sys
store = pathlib.Path({store!r})
if sys.argv[1] == "get":
    print(store.read_text())
elif sys.argv[1] == "set":
    store.write_text(sys.argv[4])
"""


def rotate_once(tmp_path, options):
    """Run the flight plan rotation against a stand-in for gsettings."""
    store = tmp_path / "hack-options"
    store.write_text(repr(options))
    tool = tmp_path / "bin" / "gsettings"
    tool.parent.mkdir()
    tool.write_text(FAKE_GSETTINGS.format(python=sys.executable, store=str(store)))
    tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
    env = dict(
        os.environ,
        PATH=f"{tool.parent}{os.pathsep}{os.environ['PATH']}",
        HOME=str(tmp_path),
        XDG_CACHE_HOME=str(tmp_path / "cache"),
        NCZ_BH_PLANS=str(ROOT / "tools/bh-templates/flight-plans.json"),
    )
    subprocess.run(
        [sys.executable, str(ROTATE), "--next", "--duration", "300"],
        check=True,
        env=env,
        capture_output=True,
        timeout=30,
    )
    result = ast.literal_eval(store.read_text())
    assert result["blackhole_gles3"].get("flightplan"), "the rotation wrote no plan"
    return result


def test_rotation_keeps_the_options_of_other_screensavers(tmp_path):
    """Symptom: settings of every other screensaver vanish within five minutes."""
    before = {"plasma_gles3": {"speed": "2"}, "blackhole_gles3": {"flyby": "random"}}
    assert rotate_once(tmp_path, before).get("plasma_gles3") == {"speed": "2"}


def test_rotation_keeps_the_chosen_look_scene_and_render_path(tmp_path):
    """Symptom: the chosen Black Hole look changes by itself within five minutes."""
    chosen = {"palette": "frost", "scene": "quasar", "render": "voxel"}
    after = rotate_once(tmp_path, {"blackhole_gles3": dict(chosen)})["blackhole_gles3"]
    assert {k: after.get(k) for k in chosen} == chosen


def test_every_look_has_its_own_swatch_colors():
    """Symptom: many Look swatches are the same plain gray disc."""
    opts = (ROOT / "src/blackhole_opts.h").read_text()
    m = re.search(r"#define\s+BH_PALETTES\s+((?:[^\n]*\\\n)*[^\n]*)", opts)
    assert m, "BH_PALETTES was not found"
    palettes = "".join(re.findall(r'"([^"]*)"', m.group(1))).split(",")
    assert len(palettes) > 5
    page = PAGE.read_text()
    body = page[page.index("string[] colours_for") :]
    body = body[: body.index("default:")]
    known = set(re.findall(r'case "([^"]+)"', body))
    assert sorted(set(palettes) - known - {"auto", "random"}) == []


def test_reset_all_returns_to_the_shipped_look():
    """Symptom: Reset all leaves a different look from the shipped default."""
    key = SCHEMA.read_text().split('<key name="blackhole-color-mode"', 1)[1]
    default = re.search(r"<default>'([^']+)'</default>", key).group(1)
    footer = PAGE.read_text().split("void add_footer", 1)[1]
    handler = footer[footer.index("reset.clicked") : footer.index("var preview")]
    literal = re.search(r'color_mode\s*=\s*"([^"]+)"', handler)
    assert literal is None or literal.group(1) == default
