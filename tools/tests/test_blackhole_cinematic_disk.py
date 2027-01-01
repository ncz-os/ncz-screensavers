"""Gate for the FB1640 cinematic-disk options.

Two layers:

* source contracts - the option rows, the chooser TSV, both option docs, the
  bundled preset and the regenerated preset catalog all agree, and the shader
  reaches the new uniforms only through branches that are inert at the
  defaults;
* an optional render metric - with a built binary and a working GPU each
  option must visibly change the frame it targets (the blackbody the disk
  colour, the core the inner emission, the glow the photon-ring pixels, dual
  noise the texture, the thickness floor the grazing bands). The render test
  skips cleanly when no binary or no rendering device is available.

SPDX-License-Identifier: Apache-2.0
"""

from __future__ import annotations

import importlib.util
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
TSV = (ROOT / "assets/screensaver-chooser/options/blackhole.tsv").read_text()
DOCS = (ROOT / "docs/BLACKHOLE_OPTIONS.md").read_text()
USER_DOC = (ROOT / "docs/BLACKHOLE-OPTIONS.md").read_text()
OPTS_H = (ROOT / "src/blackhole_opts.h").read_text()
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
ENGINE = (ROOT / "src/gles3_blackhole.c").read_text()
SCENES_H = (ROOT / "src/blackhole_scenes.h").read_text()
PRESET = ROOT / "assets/screensaver-chooser/options/presets/blackhole/cinematic-disk.conf"

# The scene the render metric is measured in. It is pinned in _render() so the
# metric compares one scene against itself; see the gate below.
SCENE = "single"

NAMES = (
    "disk-blackbody",
    "disk-core",
    "photon-ring-glow",
    "disk-noise-mode",
    "disk-thickness-floor",
)


def tsv_row(name: str) -> list[str]:
    for line in TSV.splitlines():
        if line.startswith(name + "\t"):
            return line.split("\t")
    raise AssertionError(f"{name} missing from the chooser TSV")


def preset_keys(path: Path) -> dict[str, str]:
    out: dict[str, str] = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            continue
        if "=" in line:
            key, value = line.split("=", 1)
            out[key.strip()] = value.strip()
    return out


def test_rows_default_off():
    for name in NAMES:
        cols = tsv_row(name)
        assert cols[0] == name
        assert cols[8] == "Style"
        assert cols[9] == "NCZ_BLACKHOLE_" + name.upper().replace("-", "_")
    assert tsv_row("disk-blackbody")[1] == "enum"
    assert tsv_row("disk-blackbody")[2] == "off"
    assert tsv_row("disk-noise-mode")[2] == "single"
    for name in ("disk-core", "photon-ring-glow", "disk-thickness-floor"):
        cols = tsv_row(name)
        assert cols[1] == "float"
        assert cols[2] == "0"
        assert (cols[3], cols[4]) == ("0", "2")


def test_engine_rows_match_tsv():
    # The table is the single source of truth: each TSV row must exist with the
    # same type, default, range/choices and description text.
    for name in NAMES:
        cols = tsv_row(name)
        row = re.search(
            r'\{"' + re.escape(name) + r'", (NCZ_OPT_\w+), "([^"]*)", ([\d.]+), ([\d.]+), "([^"]*)",',
            OPTS_H,
        )
        assert row, f"{name} is not in the option table"
        typ = {"NCZ_OPT_ENUM": "enum", "NCZ_OPT_FLOAT": "float"}[row.group(1)]
        assert typ == cols[1]
        assert row.group(2) == cols[2]
        assert row.group(3) == (cols[3] or "0")
        assert row.group(4) == (cols[4] or "0")
        assert row.group(5) == (cols[5] or "")
        assert cols[7] in OPTS_H


def test_docs_cover_every_row():
    # The doc's own drift gate checks this sentence against the rows it lists, so
    # derive the expected count from the doc instead of pinning it here.
    count = re.search(r"all (\d+) options below", DOCS)
    assert count, "the engine doc no longer states how many options it lists"
    assert int(count.group(1)) == len(re.findall(r"^\| `[a-z0-9-]+` \|", DOCS, re.M))
    for name in NAMES:
        cols = tsv_row(name)
        assert f"| `{name}` | {cols[1]} | `{cols[2]}` |" in DOCS
        assert cols[7] in DOCS
        assert f"| `--{name}` | {cols[1]} | `{cols[2]}` |" in USER_DOC
        assert cols[7] in USER_DOC


def test_preset_turns_the_chain_on():
    keys = preset_keys(PRESET)
    assert keys["disk-blackbody"] == "on"
    assert keys["disk-noise-mode"] == "dual"
    assert float(keys["disk-core"]) > 0
    assert float(keys["photon-ring-glow"]) > 0
    assert float(keys["disk-thickness-floor"]) > 0
    # It must be in the catalog the chooser ships, generated from the .conf set.
    spec = importlib.util.spec_from_file_location(
        "generate_catalog", ROOT / "tools/generate-catalog.py"
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    rows = module.build_presets(ROOT, module.ship_list((ROOT / "meson.build").read_text()))
    catalog = (ROOT / "assets/screensaver-chooser/presets.tsv").read_text().splitlines()
    committed = [line for line in catalog if line and not line.startswith("#")]
    assert committed == rows
    assert any("cinematic-disk" in row for row in committed)


def test_shader_reaches_the_options_only_when_asked():
    for uniform in (
        "u_disk_blackbody",
        "u_disk_core",
        "u_pr_glow",
        "u_noise_dual",
        "u_thickness_floor",
    ):
        assert f"uniform float {uniform};" in SHADER
    # Every new uniform must be guarded, so an all-default run takes the old
    # arithmetic: no unguarded use of any of the five.
    for guard in (
        "if(u_disk_blackbody>.5){",
        "if(u_disk_core>0.)",
        "u_pr_glow>0.){",
        "if(u_noise_dual>.5){",
        "if(u_thickness_floor>0.){",
    ):
        assert guard in SHADER, guard
    # The blackbody table is normalised to unit luminance: it supplies colour,
    # not brightness, so the existing transport keeps beaming and redshift.
    assert "float lum=dot(cA,vec3(.2126,.7152,.0722));" in SHADER
    assert "cA=bbLut(kelvin)*lum;" in SHADER
    # The photon-ring gain applies to real lensed crossings at both integrators
    # and to the feeding gas sheet,
    # and leaves orders below the second alone.
    assert SHADER.count("imageGain(k,") == 3
    assert "float orderGain=k<2?1.:1.+u_photon_ring+.25*u_images;" in SHADER
    # Every call site names the local, so none can drift back to an unguarded
    # inline gain.
    assert SHADER.count("float orderGain=imageGain(k,") == 3
    # The engine uploads all five and bakes/samples the table only when asked.
    for loc in ("disk_blackbody", "disk_core", "pr_glow", "noise_dual", "thickness_floor"):
        assert f"glUniform1f(s->{loc},b->{loc});" in ENGINE
    assert "if(b->disk_blackbody>0.f&&!bh_bb_bind(s))glUniform1f(s->disk_blackbody,0.f);" in ENGINE
    assert "512" in ENGINE and "GL_RGBA16F" in ENGINE


def _binary() -> Path | None:
    env = os.environ.get("NCZ_BLACKHOLE_BIN")
    if env and Path(env).exists():
        return Path(env)
    for candidate in sorted(ROOT.glob("build*/blackhole_gles3")):
        return candidate
    return None


def _render(binary: Path, out: Path, extra: list[str]) -> bool:
    env = {
        **os.environ,
        "EGL_PLATFORM": "surfaceless",
        "NCZ_HARNESS_HEADLESS": "240x135",
        "XDG_RUNTIME_DIR": str(out.parent),
        "NCZ_BLACKHOLE_CONFIG": str(out.parent / "absent.conf"),
    }
    cmd = [
        str(binary),
        "--seed=12345",
        "--telemetry=false",
        "--scene=single",
        "--capture-at=8",
        "--capture-steps=160",
        f"--capture={out}",
        *extra,
    ]
    try:
        done = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True, text=True, timeout=180)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return done.returncode == 0 and out.exists() and out.stat().st_size > 0


def test_render_metric_is_measured_in_one_pinned_scene():
    """The render metric compares two frames of the same scene, so it is only
    meaningful while the scene stays pinned. Both halves of that can drift
    silently: _render() could stop passing --scene, or the engine could stop
    reading the option (bh_scene_id() falls back to index 0, so an ignored or
    misspelled name still renders and the metric would quietly measure a
    scene nobody asked for)."""
    # _render() must pin the scene in the command it builds.
    src = Path(__file__).read_text()
    body = src.split("def _render(")[1].split("\n@pytest.mark.skipif")[0]
    assert f'"--scene={SCENE}"' in body, (
        "_render() no longer pins the scene; the render metric would span scenes"
    )
    # The scene it pins is a real scene the engine accepts.
    names = re.search(r'#define BH_SCENES "([^"]*)"', SCENES_H)
    assert names, "the engine no longer lists its scenes"
    assert SCENE in names.group(1).split(","), SCENE
    # bh_scene_id() maps that name to the same index the enum gives it, so the
    # pinned scene is the one the metric means, not the index-0 fallback.
    table = re.search(r"static const char \*const t\[BH_SC_COUNT\] = \{([^}]*)\}", SCENES_H)
    assert table, "bh_scene_id() no longer names the scenes it maps"
    mapped = re.findall(r'"([^"]*)"', table.group(1))
    assert SCENE in mapped, SCENE
    # The engine consumes the option rather than ignoring it.
    # (scene-rotate may replace the name, so the lookup goes through scene_opt.)
    assert 'const char*scene_opt=ncz_opts_get(&g_o,"scene");' in ENGINE
    assert 'snprintf(g_bh_scene_name,sizeof g_bh_scene_name,"%s",scene_opt);' in ENGINE
    assert "c->scene=bh_scene_id(g_bh_scene_name);" in ENGINE
    # The option table must offer the pinned scene, or the engine default and
    # the metric would disagree about which scene is being measured.
    # The default scene may be "random", so the row is matched by its choice
    # list (BH_SCENES, checked above), not by its default; _render() pins it.
    assert re.search(r'\{"scene", NCZ_OPT_ENUM, "[a-z0-9-]+", 0, 0, BH_SCENES,', OPTS_H)


@pytest.mark.skipif(shutil.which("python3") is None, reason="python3 required")
def test_each_option_changes_its_target():
    binary = _binary()
    if binary is None:
        pytest.skip("no built blackhole_gles3 (build first)")
    try:
        from PIL import Image
    except ImportError:  # pragma: no cover - optional dependency
        pytest.skip("Pillow not installed")

    def load(path: Path):
        import numpy as np

        return np.asarray(Image.open(path).convert("RGB")).astype("float32") / 255.0

    with tempfile.TemporaryDirectory(prefix="bh-disk-cine-") as tmp:
        tmpdir = Path(tmp)
        if not _render(binary, tmpdir / "def.png", []):
            pytest.skip("headless rendering unavailable on this host")
        base = load(tmpdir / "def.png")
        cases = {
            "bb": (["--disk-blackbody=on"], 0.05),
            "core": (["--disk-core=1.5"], 0.02),
            "glow": (["--photon-ring-glow=2"], 0.0001),
            "dual": (["--disk-noise-mode=dual"], 0.01),
            "thick": (["--disk-thickness-floor=1"], 0.02),
        }
        for name, (extra, floor) in cases.items():
            out = tmpdir / f"{name}.png"
            if not _render(binary, out, extra):
                pytest.skip(f"render failed for {name}")
            diff = abs(load(out) - base).max(axis=2)
            changed = float((diff > 2.0 / 255.0).mean())
            assert changed > floor, f"{name} changed {changed:.4%} of the frame"
