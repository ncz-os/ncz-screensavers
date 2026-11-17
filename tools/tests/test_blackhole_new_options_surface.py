# SPDX-License-Identifier: Apache-2.0
"""The plugin and chooser must surface the new Black Hole options and presets.

The engine (0.8.18) added five handoff geometry controls, two accretion-flow
options, four Doppler/jet options and four new scene presets. The chooser
surface is entirely data-driven, so this test pins the contract end to end:

  1. assets/screensaver-chooser/options/blackhole.tsv (shipped as
     /usr/share/ncz-screensavers/options/blackhole.tsv) carries each new key
     with the exact type, default, range and choices the engine table
     (src/blackhole_opts.h) uses.
  2. `ncz-screensaver options blackhole_gles3 --json` (the very document the
     Settings plugin's options_for() parses, plugin/screensaver/ncz_backend.vala)
     returns every new key, and the chooser's presets.tsv carries every new
     preset id for blackhole_gles3.
  3. Every new preset .conf validates against the TSV, and the committed
     presets.tsv equals what generate-catalog.py regenerates (the same check
     debian/rules runs at build time).
"""

import importlib.machinery
import importlib.util
import json
import pathlib
import re

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/blackhole_opts.h").read_text()
TSV = (ROOT / "assets" / "screensaver-chooser/options/blackhole.tsv").read_text()
PRESETS_TSV = (ROOT / "assets" / "screensaver-chooser/presets.tsv").read_text()
PRESET_DIR = ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"

def load_generate_catalog():
    """Import tools/generate-catalog.py (hyphenated, so no plain import)."""
    path = (ROOT / "tools" / "generate-catalog.py").resolve()
    loader = importlib.machinery.SourceFileLoader("generate_catalog_bhnew", str(path))
    spec = importlib.util.spec_from_loader("generate_catalog_bhnew", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod

NEW_KEYS = {
    "disk-inclination": ("float", "-1", "-1", "90", ""),
    "disk-position-angle": ("float", "-1", "-1", "360", ""),
    "disk-tilt": ("float", "-1", "-1", "90", ""),
    "spin-axis-inclination": ("float", "-1", "-1", "180", ""),
    "spin-axis-position-angle": ("float", "-1", "-1", "360", ""),
    "flow": ("enum", "disk", "", "", "disk,torus,riaf,spherical"),
    "flow-extent": ("float", "0.5", "0", "1", ""),
    "doppler": ("enum", "on", "", "", "on,off,cinematic"),
    "doppler-shift": ("float", "1", "0", "2", ""),
    "jet-axis": ("enum", "spin", "", "", "spin,disk"),
    "jet-opening": ("float", "8", "0", "45", ""),
    "jet-asymmetry": ("float", "0.5", "0", "1", ""),
}
NEW_PRESETS = (
    "schwarzschild",
    "thin-disk-relativistic",
    "thick-torus",
    "riaf",
    "m87-jet",
    "no-doppler",
)


def tsv_row(key):
    return next(
        line.split("\t") for line in TSV.splitlines() if line.startswith(key + "\t")
    )


def engine_names():
    """Option names of the engine's table, in order."""
    return re.findall(r'\{\s*"([a-z0-9-]+)"\s*,\s*NCZ_OPT_', HEADER)


def tsv_rows():
    for line in TSV.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        c = line.split("\t")
        if len(c) == 10 and c[1] in ("bool", "int", "float", "enum", "string"):
            yield {
                "name": c[0],
                "type": c[1],
                "default": c[2],
                "min": c[3],
                "max": c[4],
                "choices": [x for x in c[5].split(",") if x],
            }


def load_launcher():
    loader = importlib.machinery.SourceFileLoader(
        "ncz_launcher_bhnew", str(ROOT / "launcher/ncz-screensaver")
    )
    spec = importlib.util.spec_from_loader("ncz_launcher_bhnew", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


# -- 1. the shipped schema TSV and the engine table agree ---------------------


@pytest.mark.parametrize("key", sorted(NEW_KEYS))
def test_new_key_is_in_the_shipped_tsv(key):
    typ, default, lo, hi, choices = NEW_KEYS[key]
    row = tsv_row(key)
    assert row[1:6] == [typ, default, lo, hi, choices], (
        f"{key}: TSV row {row[1:6]} != engine values"
    )
    # The same shape must be in the engine table the binary is compiled from
    # (choices and aliases may be spelled as a shared #define, e.g. BH_FLOWS).
    line = next(
        l
        for l in HEADER.splitlines()
        if re.match(r"\s*\{\s*\"" + re.escape(key) + r'"\s*,\s*NCZ_OPT_', l)
    )
    # The row after the option kind: "kind", default, min, max, choices, aliases,
    # env, label, description, group. A quoted choices list ("on,off,cinematic")
    # contains commas, so split only up to the choices field with a small parser.
    rest = line.split("NCZ_OPT_", 1)[1]
    m = re.match(
        r'(\w+)\s*,\s*"([^"]*)"\s*,\s*(-?\d+(?:\.\d*)?(?:[eE][-+]?\d+)?)\s*,\s*(-?\d+(?:\.\d*)?(?:[eE][-+]?\d+)?)\s*,\s*("[^"]*"|[A-Za-z_][A-Za-z0-9_]*|NULL)',
        rest,
    )
    assert m, f"{key}: cannot parse engine row {line!r}"
    kind = "NCZ_OPT_" + m.group(1)
    dft = m.group(2)
    elo, ehi = m.group(3), m.group(4)
    echoices = m.group(5).strip('"')
    assert kind == "NCZ_OPT_" + typ.upper(), f"{key}: engine kind {kind}"
    assert dft == default, f"{key}: engine default {dft!r}"
    assert (elo, ehi) == (lo or "0", hi or "0"), f"{key}: engine range {elo}..{ehi}"
    if choices:
        ch = echoices.strip('"')
        if ch.startswith("BH_"):
            ch = re.search(r"#define %s \"([^\"]+)\"" % ch, HEADER).group(1)
        assert ch == choices, f"{key}: engine choices {ch!r}"


def test_every_new_key_is_known_to_the_engine_table():
    names = set(engine_names())
    for key in NEW_KEYS:
        assert key in names, f"{key} missing from BH_OPTS"
    # The TSV carries no option the engine table does not declare (the launcher
    # would still export it and the plugin would show a dead control).
    tsv_names = {r["name"] for r in tsv_rows()}
    assert tsv_names <= names, (
        "TSV options the engine does not have: " + ", ".join(sorted(tsv_names - names))
    )


# -- 2. the launcher document the plugin parses -------------------------------


@pytest.fixture(scope="module")
def monkeypatch_module():
    patch = pytest.MonkeyPatch()
    yield patch
    patch.undo()


@pytest.fixture(scope="module")
def launcher(monkeypatch_module):
    mod = load_launcher()
    options = ROOT / "assets" / "screensaver-chooser" / "options"
    monkeypatch_module.setenv("NCZ_SCREENSAVER_OPTIONS", str(options))
    monkeypatch_module.setenv(
        "NCZ_SCREENSAVER_PRESETS",
        str(ROOT / "assets" / "screensaver-chooser" / "presets.tsv"),
    )
    mod.load_settings = lambda: (dict(mod.DEFAULTS), False)
    return mod


def test_options_document_surfaces_the_new_keys(launcher):
    doc = launcher.options_document("blackhole_gles3", dict(launcher.DEFAULTS))
    names = {o["name"]: o for o in doc["options"]}
    for key in NEW_KEYS:
        assert key in names, f"`ncz-screensaver options blackhole` lacks {key}"
        assert names[key]["type"] == NEW_KEYS[key][0]
        assert names[key]["default"] == NEW_KEYS[key][1]
        assert names[key]["value"] == NEW_KEYS[key][1]
        if NEW_KEYS[key][4]:
            assert names[key]["choices"] == NEW_KEYS[key][4].split(",")


def test_options_document_surfaces_the_new_presets(launcher):
    doc = launcher.options_document("blackhole_gles3", dict(launcher.DEFAULTS))
    ids = [p["id"] for p in doc["presets"]]
    for pid in NEW_PRESETS:
        assert pid in ids, f"`ncz-screensaver options blackhole` presets lack {pid}"
    # The new presets must be selectable in the Scene dropdown the plugin builds
    # from preset_opt.choices (the titles). A preset the launcher does not give
    # a title to cannot appear there, so every new preset needs one.
    for p in doc["presets"]:
        if p["id"] in NEW_PRESETS:
            assert p["title"], f"new preset {p['id']} has no title; the Scene dropdown would drop it"


def test_list_options_prints_the_new_keys(launcher, capsys):
    rc = launcher.cmd_list_options(
        type("A", (), {"hack": "blackhole_gles3", "json": True})()
    )
    assert rc == 0
    out = json.loads(capsys.readouterr().out)
    names = {r["name"] for r in out}
    assert set(NEW_KEYS) <= names


def test_presets_tsv_lists_every_new_preset():
    rows = {}
    for line in PRESETS_TSV.splitlines():
        if line.startswith("#") or not line.strip():
            continue
        cols = line.split("\t")
        if len(cols) >= 7 and cols[3] == "blackhole_gles3" and cols[4].startswith("--preset="):
            rows[cols[4][len("--preset="):]] = cols
    for pid in NEW_PRESETS:
        assert pid in rows, f"presets.tsv lacks blackhole_gles3--{pid}"
        row = rows[pid]
        assert row[0] == f"blackhole_gles3--{pid}"
        assert row[4] == f"--preset={pid}"
        assert row[1].strip() and row[5] in ("faithful", "artistic")


def test_every_new_preset_conf_validates_against_the_schema():
    """Every new .conf must validate: each [blackhole] key exists in the TSV and
    each value is inside the option's range or a valid choice."""
    cat = load_generate_catalog()
    schema = {
        c[0]: c
        for line in TSV.splitlines()
        if line.strip() and not line.startswith("#")
        for c in [line.split("\t")]
        if len(c) == 10
    }
    for pid in NEW_PRESETS:
        conf = PRESET_DIR / f"{pid}.conf"
        assert conf.is_file(), f"missing {conf.name}"
        sections = cat.parse_conf(conf)
        assert "preset" in sections and "blackhole" in sections, pid
        opts = sections["blackhole"]
        for key, value in opts.items():
            assert key in schema, f"{pid}: {key} is not in the schema"
            assert cat.check_value(schema[key], value) is None, (
                f"{pid}: {key}={value} is not valid for the schema"
            )
        meta = sections["preset"]
        assert meta.get("name") and meta.get("accuracy") in ("faithful", "artistic")


def test_presets_tsv_is_up_to_date_with_build_presets():
    """The committed presets.tsv must equal what generate-catalog.py regenerates
    from the .conf files (the same check debian/rules runs at build time)."""
    cat = load_generate_catalog()
    ships = cat.ship_list((ROOT / "meson.build").read_text())
    rows = cat.build_presets(ROOT, ships)
    header = (
        "# Generated by tools/generate-catalog.py from options/presets/<hack>/*.conf\n"
        "# id\ttitle\tgroup\thack\targs\taccuracy\tdescription\tmin_gpu_class\tmeasured\n"
    )
    assert (ROOT / "assets" / "screensaver-chooser" / "presets.tsv").read_text() == (
        header + "\n".join(rows) + "\n"
    )
