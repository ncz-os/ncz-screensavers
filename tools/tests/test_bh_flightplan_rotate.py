"""The flight plan tool changes the camera of Black Hole and nothing else."""

import concurrent.futures
import json
import os
import pathlib
import shutil
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools/bh-templates/ncz-bh-flightplan-rotate"
PLANS = json.loads((ROOT / "tools/bh-templates/flight-plans.json").read_text())["plans"]
SHIPPED = {"blackhole_gles3": {"scene": "random", "cycle-palettes": "cygnus,ember"}}

FAKE = """#!{python}
import json, os, pathlib, sys
store = pathlib.Path({store!r})
data = json.loads(store.read_text())
if data.get("broken"):
    sys.exit("no schema")
key = sys.argv[3]
if sys.argv[1] == "get":
    if os.environ.get("GSETTINGS_BACKEND") == "memory":
        data = {{"hack-options": {shipped!r}}}
    value = data[key]
    if value == {{}}:
        print("@a{{sa{{ss}}}} {{}}")
    elif isinstance(value, dict):  # as GLib prints it: an empty first entry has its type
        shown = [repr(k) + ": " + repr(v) for k, v in value.items()]
        first = next(iter(value.values()))
        shown[0] = shown[0].replace(": {{}}", ": @a{{ss}} {{}}") if first == {{}} else shown[0]
        print("{{" + ", ".join(shown) + "}}")
    else:
        print(repr(value))
else:
    import ast
    data[key] = ast.literal_eval(sys.argv[4])
    store.write_text(json.dumps(data))
"""


class Host:
    def __init__(self, tmp, options, color="cygnus"):
        self.tmp = tmp
        self.store = tmp / "store.json"
        self.save(options, color)
        tool = tmp / "gsettings"
        tool.write_text(
            FAKE.format(python=sys.executable, store=str(self.store), shipped=repr(SHIPPED))
            .replace(repr(repr(SHIPPED)), repr(SHIPPED))
        )
        tool.chmod(0o755)

    def save(self, options, color="cygnus", **more):
        self.store.write_text(
            json.dumps({"hack-options": options, "blackhole-color-mode": color, **more})
        )

    def run(self, *args):
        env = dict(
            os.environ,
            PATH=f"{self.tmp}{os.pathsep}{os.environ['PATH']}",
            HOME=str(self.tmp),
            XDG_CACHE_HOME=str(self.tmp / "cache"),
            NCZ_BH_PLANS=str(ROOT / "tools/bh-templates/flight-plans.json"),
        )
        return subprocess.run(
            [sys.executable, str(TOOL), *args], env=env, capture_output=True, text=True, timeout=30
        )

    def options(self):
        return json.loads(self.store.read_text())["hack-options"]


def old_timer_wrote(plan, palette):
    """The options as releases before 0.8.40 wrote them."""
    rp = plan.get("flight_periapsis_rs", max(3.4, min(40.0, 3.4 * plan["periapsis_body_radii"])))
    ecc = plan.get(
        "flight_e", 0.8 if plan["id"] == "parker-perihelion" else 1.2 + 0.4 * plan["speed"]
    )
    return {
        "randomize": "look",
        "duration": "300",
        "flyby": plan["flyby"],
        "flightplan": plan["id"],
        "flightcam": "on",
        "distance-min": str(rp),
        "periapsis": str(rp),
        "orbit-e": str(ecc),
        "distance-max": str(max(rp + 1, plan["distance_max"])),
        "inclination": str(plan["inclination"]),
        "speed": str(plan["speed"]),
        "palette": palette,
    }


def test_rotation_never_replaces_a_choice(tmp_path):
    chosen = {
        "palette": "frost",
        "scene": "quasar",
        "distance-min": "9",
        "speed": "0.5",
        "duration": "900",
        "title": "it's a \\ test",
    }
    host = Host(tmp_path, {"plasma_gles3": {"speed": "2"}, "blackhole_gles3": dict(chosen)})
    seen = set()
    for _ in range(4):
        assert host.run("--next", "--duration", "300").returncode == 0
        now = host.options()
        assert now["plasma_gles3"] == {"speed": "2"}
        assert {k: now["blackhole_gles3"][k] for k in chosen} == chosen
        seen.add(now["blackhole_gles3"]["flightplan"])
    assert len(seen) == 4  # its own values do move on


def test_a_camera_set_after_a_rotation_stays(tmp_path):
    host = Host(tmp_path, {})
    host.run("--next")
    options = host.options()
    options["blackhole_gles3"]["flightplan"] = "off"
    host.save(options)
    host.run("--next")
    assert host.options()["blackhole_gles3"]["flightplan"] == "off"


def test_a_saver_without_options_and_a_type_inside_a_text(tmp_path):
    others = {"plasma_gles3": {}, "text_gles3": {"text": "it's @a{ss} \\\\ \"here\""}}
    host = Host(tmp_path, dict(others))
    r = host.run("--next")
    assert r.returncode == 0, r.stderr
    now = host.options()
    assert now.pop("blackhole_gles3")["flightcam"] == "on"
    assert now == others


def test_failed_read_writes_nothing(tmp_path):
    host = Host(tmp_path, {})
    host.save({"plasma_gles3": {"speed": "2"}}, broken=1)
    for args in (["--next"], ["--clean"], ["--id", PLANS[0]["id"]]):
        assert host.run(*args).returncode == 1
    assert host.options() == {"plasma_gles3": {"speed": "2"}}


@pytest.mark.parametrize("plan", PLANS, ids=lambda p: p["id"])
def test_clean_removes_what_the_old_timer_wrote(tmp_path, plan):
    other = {"plasma_gles3": {"speed": "2"}}
    host = Host(tmp_path, {**other, "blackhole_gles3": old_timer_wrote(plan, "synthwave")}, "frost")
    assert host.run("--clean").returncode == 0
    assert host.options() == {**other, **SHIPPED}


def test_clean_keeps_choices_made_after_the_timer(tmp_path):
    left = {**old_timer_wrote(PLANS[0], "frost"), "scene": "quasar", "speed": "0.33"}
    host = Host(tmp_path, {"blackhole_gles3": left}, "frost")
    host.run("--clean")
    want = {**SHIPPED["blackhole_gles3"], "palette": "frost", "scene": "quasar", "speed": "0.33"}
    assert host.options() == {"blackhole_gles3": want}


def test_clean_leaves_other_settings_alone_and_runs_once(tmp_path):
    mine = {"blackhole_gles3": {"flightplan": PLANS[0]["id"], "speed": "0.4", "duration": "300"}}
    host = Host(tmp_path, mine)
    host.run("--clean")
    assert host.options() == mine
    left = {"blackhole_gles3": old_timer_wrote(PLANS[1], "eht")}
    host.save(left)
    host.run("--clean")
    assert host.options() == left


def test_a_rotation_before_the_cleanup_does_not_keep_the_old_values(tmp_path):
    host = Host(tmp_path, {"blackhole_gles3": old_timer_wrote(PLANS[2], "synthwave")})
    assert host.run("--next").returncode == 0
    assert host.run("--clean").returncode == 0
    now = host.options()["blackhole_gles3"]
    assert not {"randomize", "duration", "palette"} & set(now) and now["scene"] == "random"
    first = now["flightplan"]
    host.run("--next")
    assert host.options()["blackhole_gles3"]["flightplan"] != first


@pytest.mark.parametrize("palette, kept", [("eht", True), ("synthwave", False), ("ember", True)])
def test_clean_removes_only_a_palette_the_timer_dealt(tmp_path, palette, kept):
    host = Host(tmp_path, {"blackhole_gles3": old_timer_wrote(PLANS[2], palette)}, "lilac")
    (tmp_path / "cache").mkdir()
    state = {"deck": [1], "pal": [2, 5], "last": PLANS[2]["id"]}  # eht is still in the deck
    (tmp_path / "cache/ncz-bh-plan").write_text(json.dumps(state))
    host.run("--clean")
    assert ("palette" in host.options()["blackhole_gles3"]) == kept


def test_clean_works_after_the_plan_itself_was_changed(tmp_path):
    left = {**old_timer_wrote(PLANS[2], "synthwave"), "flightplan": "off"}
    host = Host(tmp_path, {"blackhole_gles3": left})
    (tmp_path / "cache").mkdir()
    state = {"deck": [1], "pal": [], "last": PLANS[2]["id"]}
    (tmp_path / "cache/ncz-bh-plan").write_text(json.dumps(state))
    host.run("--clean")
    want = {**SHIPPED["blackhole_gles3"], "flightplan": "off"}
    assert host.options() == {"blackhole_gles3": want}


def test_parallel_runs_leave_options_and_record_in_step(tmp_path):
    host = Host(tmp_path, {})
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        assert {r.returncode for r in pool.map(lambda _: host.run("--next"), range(6))} == {0}
    state = json.loads((tmp_path / "cache/ncz-bh-plan").read_text())
    now = host.options()["blackhole_gles3"]
    assert {k: now[k] for k in state["wrote"]} == state["wrote"] and now["flightplan"] == state["last"]


def test_without_a_state_file_nothing_is_written(tmp_path):
    host = Host(tmp_path, {})
    (tmp_path / "cache").write_text("")  # not a directory
    for args in (["--next"], ["--clean"]):
        host.save({"blackhole_gles3": old_timer_wrote(PLANS[0], "eht")})
        assert host.run(*args).returncode == 1
        assert host.options() == {"blackhole_gles3": old_timer_wrote(PLANS[0], "eht")}


def test_no_unit_runs_the_rotation():
    for path in (ROOT / "launcher").glob("*.timer"):
        assert "flightplan" not in path.name
    for path in (ROOT / "launcher").glob("*.service"):
        for line in path.read_text().splitlines():
            if line.startswith("Exec") and "flightplan" in line:
                assert line.endswith("--clean")


@pytest.mark.skipif(
    not (shutil.which("gsettings") and shutil.which("glib-compile-schemas")),
    reason="needs gsettings and glib-compile-schemas",
)
def test_written_text_is_a_valid_value(tmp_path, monkeypatch):
    """The real gsettings accepts the text (memory backend)."""
    shutil.copy(ROOT / "config/dev.ncz.screensaver.gschema.xml", tmp_path)
    subprocess.run(["glib-compile-schemas", str(tmp_path)], check=True, timeout=30)
    monkeypatch.setenv("GSETTINGS_SCHEMA_DIR", str(tmp_path))
    monkeypatch.setenv("GSETTINGS_BACKEND", "memory")
    space = {"__name__": "tool", "__file__": str(TOOL)}
    exec(compile(TOOL.read_text(), str(TOOL), "exec"), space)
    space["write_options"]({"a": {"k": "it's \\ \"x\"\n"}, "b": {}})
    assert space["read_options"]()["blackhole_gles3"]["scene"] == "random"
