"""Audio-bus option/schema/catalog sync tests (brief 2026-10-05, step 4).

Pins:
  - the two new GSettings keys exist with the documented defaults/choices;
  - the launcher's DEFAULTS mirror them (option parsing vs schema in sync);
  - the harness generic option table exposes the same env names;
  - the catalog's `audio` column is accepted by chooser_data.validate_catalog;
  - the catalog audio=1 set matches the meson.build lists the build uses;
  - the plugin's REQUIRED_KEYS and backend accessors exist.

Run: python3 -m pytest tools/tests/test_audio_options.py
"""
import ast
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import chooser_data as cd

GS_SCHEMA = ROOT / "config" / "dev.ncz.screensaver.gschema.xml"
LAUNCHER = ROOT / "launcher" / "ncz-screensaver"
HARNESS_CFG = ROOT / "src" / "ncz_harness_cfg.c"
MESON = ROOT / "meson.build"
HACKS = ROOT / "assets" / "screensaver-chooser" / "hacks.tsv"
BACKEND = ROOT / "plugin" / "screensaver" / "ncz_backend.vala"


def schema_keys():
    root = ET.parse(GS_SCHEMA).getroot()
    out = {}
    for key in root.iter("key"):
        out[key.get("name")] = {
            "type": key.get("type"),
            "default": (key.findtext("default") or "").strip(),
        }
    return out


def launcher_defaults():
    tree = ast.parse(LAUNCHER.read_text())
    for node in tree.body:
        if isinstance(node, ast.Assign):
            for t in node.targets:
                if isinstance(t, ast.Name) and t.id == "DEFAULTS":
                    return ast.literal_eval(node.value)
    raise AssertionError("DEFAULTS not found in launcher")


def ship_set():
    m = re.search(r"ncz_ship_bins\s*=\s*\[(.*?)\]", MESON.read_text(), re.DOTALL)
    assert m, "ncz_ship_bins missing"
    return re.findall(r"['\"]([A-Za-z0-9_-]+_gles3)['\"]", m.group(1))


def test_schema_has_audio_keys():
    keys = schema_keys()
    assert "audio-reactive" in keys
    assert keys["audio-reactive"]["type"] == "s"
    assert keys["audio-reactive"]["default"] == "'off'"
    assert "audio-intensity" in keys
    assert keys["audio-intensity"]["type"] == "d"
    assert keys["audio-intensity"]["default"] == "0.5"
    # Privacy text for mic mode lives in the schema description.
    text = GS_SCHEMA.read_text()
    assert "mic" in text and "microphone" in text.lower()


def test_launcher_defaults_mirror_schema():
    defaults = launcher_defaults()
    assert defaults["audio-reactive"] == "off"
    assert defaults["audio-intensity"] == 0.5


def test_harness_generic_options_expose_audio_env():
    src = HARNESS_CFG.read_text()
    assert "NCZ_AUDIO_REACTIVE" in src
    assert "NCZ_AUDIO_INTENSITY" in src
    assert '"off,system,mic"' in src


def test_catalog_validator_accepts_new_column():
    ships = ship_set()
    assert cd.validate_catalog(HACKS, ships) == []
    audio = cd.catalog_audio_ids(HACKS)
    for expected in (
        "blackhole_gles3",
        "fractasia_gles3",
        "xshadertoy_neonhorizon_gles3",
        "hyprsaver_oscilloscope_gles3",
        "hyprsaver_digitalrain_gles3",
        "hyprsaver_aurora_gles3",
        "hyprsaver_plasma_gles3",
        "hyprsaver_kaleidoscope_gles3",
    ):
        assert expected in audio, expected
    assert len(audio) == 8


def test_catalog_validator_rejects_bad_column(tmp_path):
    ships = {"blackhole_gles3"}
    bad = tmp_path / "hacks.tsv"
    bad.write_text("blackhole_gles3\tBlack Hole\tBlack Hole Simulation\tBlack Hole Simulation\tmaybe\n")
    assert cd.validate_catalog(bad, ships)
    bad.write_text("blackhole_gles3\tBlack Hole\tBlack Hole Simulation\tBlack Hole Simulation\t1\n")
    assert cd.validate_catalog(bad, ships) == []
    # A missing fifth column is rejected too.
    bad.write_text("blackhole_gles3\tBlack Hole\tBlack Hole Simulation\tBlack Hole Simulation\n")
    assert cd.validate_catalog(bad, ships)


def test_catalog_audio_matches_meson_lists():
    src = MESON.read_text()

    def mlist(name):
        m = re.search(name + r"\s*=\s*\[(.*?)\]", src, re.DOTALL)
        assert m, name
        return set(re.findall(r"['\"]([A-Za-z0-9_-]+)['\"]", m.group(1)))

    renamed = {"matrix": "digitalrain", "stonks": "ticker", "tesla": "arccoil"}
    expected = {"blackhole_gles3", "fractasia_gles3"}
    expected |= {f"hyprsaver_{renamed.get(s, s)}_gles3"
                 for s in mlist("hyprsaver_audio_hacks")}
    expected |= {f"xshadertoy_{s}_gles3" for s in mlist("xshadertoy_audio_hacks")}
    assert set(cd.catalog_audio_ids(HACKS)) == expected


def test_plugin_surfaces_audio_keys():
    src = BACKEND.read_text()
    assert '"audio-reactive"' in src
    assert '"audio-intensity"' in src
    assert "REQUIRED_KEYS" in src
