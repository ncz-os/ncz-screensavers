"""Catalog/chooser tools gate (FB151, brief 2026-11-03).

Pins, without a GPU or display:

  - the ship set parses out of meson.build and the committed catalog is
    byte-deterministic across runs of generate-catalog.py and byte-identical
    to its fresh output (so the catalog never drifts from the ship set);
  - every catalog entry resolves an options schema (options/<stem>.tsv or
    .json) or carries an explicit, machine-checked no-options marker;
  - tools/schema-tsv-to-json.py round-trips every 10-column schema TSV in
    the JSON shape of docs/OPTIONS-SCHEMA.md (ids and order preserved,
    ranges/choices/defaults faithful) and fails on its documented error
    paths;
  - dead entries are reported: a catalog id with no provably built meson
    target, or an options file no built hack references, fails this gate.
    Removal is NOT this test's call — the failure message carries the
    missing grep/meson proof to investigate, then a separate commit.

Run: python3 -m pytest tools/tests/test_tools_catalog_20261103.py
"""

import importlib.util
import json
import pathlib
import re
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
OPTS = ROOT / "assets" / "screensaver-chooser" / "options"
CHOOSER = ROOT / "assets" / "screensaver-chooser"
PY = sys.executable or "python3"


def _module(name):
    """Import a tools/*.py module (hyphenated names included) by path."""
    path = TOOLS / f"{name}.py"
    spec = importlib.util.spec_from_file_location(name.replace("-", "_"), path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


sys.path.insert(0, str(TOOLS))
chooser_data = _module("chooser_data")
gen_catalog = _module("generate-catalog")
stj = _module("schema-tsv-to-json")

MESON_SRC = (ROOT / "meson.build").read_text()
SHIPS = gen_catalog.ship_list(MESON_SRC)

# Operator-ratified inventory at the FB151 base (release/0.8.19-20261029).
# A deliberate ship-set change updates these numbers with the operator's
# sign-off, not by loosening the gate.
EXPECTED_SHIP_COUNT = 79
EXPECTED_GROUPS = {
    "Black Hole Simulation": 1,
    "hyprsaver": 30,
    "xshadertoy": 31,
    "Classics": 11,
    "Fractasia": 1,
    "Magmasimplex": 1,
    "Hive Data Screen": 1,
    # Added 2026-12-31 with the operator's sign-off.
    "Ephemeris": 1,
    "Megacity": 1,
    "Neon Space War": 1,
}


def catalog_rows():
    rows = (CHOOSER / "hacks.tsv").read_text().splitlines()
    return [line.split("\t") for line in rows if line and not line.startswith("#")]


def binary_rows():
    """[(binary, id-column)] of the committed catalog."""
    out = [(cols[0], cols[0]) for cols in catalog_rows()]
    assert len(out) == EXPECTED_SHIP_COUNT, "hacks.tsv id count drifted"
    return out


# ---------------------------------------------------------------------------
# Ship set and catalog
# ---------------------------------------------------------------------------


def test_ship_list_is_the_ratified_inventory():
    assert len(SHIPS) == EXPECTED_SHIP_COUNT
    assert len(set(SHIPS)) == len(SHIPS)
    assert [t for t in SHIPS if not t.endswith("_gles3")] == ["hive_shm"]


def test_catalog_groups_match_the_ship_set():
    assert set(SHIPS) == {cols[0] for cols in catalog_rows()}
    counts = {}
    for cols in catalog_rows():
        counts[cols[3]] = counts.get(cols[3], 0) + 1
    assert counts == EXPECTED_GROUPS


# ---------------------------------------------------------------------------
# generate-catalog.py: determinism and committed-output freshness
# ---------------------------------------------------------------------------


def _regenerate(workdir):
    workdir.mkdir(parents=True, exist_ok=True)
    out = workdir / "hacks.tsv"
    proc = subprocess.run(
        [PY, "tools/generate-catalog.py", "meson.build", str(out)],
        cwd=ROOT, capture_output=True, text=True, timeout=120, check=False,
    )
    assert proc.returncode == 0, proc.stderr
    assert out.exists()
    return out


def test_generate_catalog_is_byte_deterministic(tmp_path):
    first = _regenerate(tmp_path / "a")
    second = _regenerate(tmp_path / "b")
    assert first.read_bytes() == second.read_bytes(), (
        "tools/generate-catalog.py is not deterministic"
    )
    assert first.read_text().startswith("# Generated from meson.build")


def test_generated_catalog_matches_committed_hacks_tsv(tmp_path):
    out = _regenerate(tmp_path)
    committed = (CHOOSER / "hacks.tsv").read_bytes()
    assert out.read_bytes() == committed, (
        "hacks.tsv is stale: re-run tools/generate-catalog.py"
    )


# ---------------------------------------------------------------------------
# Built-target proof (shared by the dead-entry rules below)
# ---------------------------------------------------------------------------


def _meson_list(name):
    m = re.search(name + r"\s*=\s*\[(.*?)\]", MESON_SRC, re.DOTALL)
    return set(re.findall(r"['\"]([A-Za-z0-9_-]+)['\"]", m.group(1))) if m else set()


def _meson_map(name):
    m = re.search(name + r"\s*=\s*\{(.*?)\}", MESON_SRC, re.DOTALL)
    if not m:
        return {}
    return {
        k: v
        for k, v in re.findall(r"['\"]([A-Za-z0-9_-]+)['\"]\s*:\s*['\"]([A-Za-z0-9_-]+)['\"]", m.group(1))
    }


# First-argument names of direct executable() calls: the name sits on the
# opening or the next line (with or without a `name_exe = executable(`
# assignment in front).
DIRECT_EXEC = set()
_lines = MESON_SRC.splitlines()
for _i, _line in enumerate(_lines):
    if re.search(r"(?:^|[=\s])executable\($", _line.rstrip()):
        for _peek in _lines[_i + 1 : _i + 3]:
            m = re.search(r"'([A-Za-z0-9_-]+)'", _peek)
            if m:
                DIRECT_EXEC.add(m.group(1))
                break

HYPRSAVER_SHADERS = _meson_list("hyprsaver_shaders")
XST_SHADERS = _meson_list("xshadertoy_shaders")
WAVE2_SHADERS = _meson_list("wave2_materia_shaders")
CLASSICS_PORTED = _meson_list("classics_shader_ported")
CLASSICS_IDS = _meson_map("classics_ids")  # {upstream name: shipped id}
HAVER_IDS = _meson_map("hyprsaver_ids")  # {shader stem: catalog id}

# per docs/OPTIONS-SCHEMA.md the launcher runs `<hack> --dump-schema` when no
# static file exists. These are the hacks whose only options are the common
# ones (docs/savers.md): ported shaders declare options in the shader source.
COMMON_ONLY = frozenset(
    {"projectiveplane", "klein", "hypertorus", "hive_shm"}
) | {s.removesuffix("_gles3") for s in SHIPS if s.startswith("hyprsaver_")}


def _hypr_shader(stem):
    """Shader stem of a shipped hyprsaver binary (binary id -> file stem)."""
    _prefix, name = stem.split("_", 1)
    return {v: k for k, v in HAVER_IDS.items()}.get(name, name)


def _xst_shader(stem):
    """Shader stem of an xshadertoy binary and the vendored path if present."""
    name = stem[len("xshadertoy_"):]
    for base in ("xshadertoy/glsl", "wave2-materia/glsl"):
        path = ROOT / "vendor" / base / f"{name}.glsl"
        if path.exists():
            return path
    return None


def provably_built(stem):
    """True iff meson.build provably builds an executable for `stem` (shipped
    or install-extras development target alike)."""
    binary = stem + "_gles3"
    if stem in DIRECT_EXEC or binary in DIRECT_EXEC:
        return True
    if stem in CLASSICS_PORTED or stem in set(CLASSICS_IDS.values()):
        cname = {v: k for k, v in CLASSICS_IDS.items()}.get(stem, stem)
        return (ROOT / "src" / "classics_shader" / f"cs_{cname}.c").exists()
    if stem.startswith("hyprsaver_"):
        if "'hyprsaver_' + hid + '_gles3'" not in MESON_SRC:
            return False
        return _hypr_shader(stem) in HYPRSAVER_SHADERS and (
            ROOT / "vendor" / "hyprsaver" / "shaders" / f"{_hypr_shader(stem)}.frag"
        ).exists()
    if stem.startswith("xshadertoy_"):
        if "'xshadertoy_' + s + '_gles3'" not in MESON_SRC:
            return False
        return _xst_shader(stem) is not None and (
            f"xshadertoy_{stem[len('xshadertoy_'):]}_gles3" in set(SHIPS)
            or stem[len("xshadertoy_"):] in XST_SHADERS
            or stem[len("xshadertoy_"):] in WAVE2_SHADERS
        )
    return False


# ---------------------------------------------------------------------------
# Options coverage: schema or an explicit no-options marker
# ---------------------------------------------------------------------------

DATA_FILES = {"_render.tsv", "simple.tsv", "blackhole-simple.tsv"}


def static_schema(stem):
    for candidate in (OPTS / f"{stem}.json", OPTS / f"{stem}.tsv"):
        if candidate.exists() and candidate.name not in DATA_FILES:
            return candidate
    return None


def declares_options(glsl):
    """True when the shader opts in to xshadertoy_opts (//@saver / //@option)."""
    return any(re.search(r"@saver|@option", line) for line in glsl.read_text().splitlines())


def uncovered_reason(cols):
    """None when `cols` (one catalog row) is covered by a schema or a marker,
    else the diagnostic naming what is missing. Pure; no I/O beyond reads of
    the tree, so the gate below and its message test share one code path."""
    stem = cols[0].removesuffix("_gles3")
    if static_schema(stem):
        return None
    if stem.startswith("xshadertoy_"):
        # Source-derived marker: no per-shader options <=> no @saver/@option
        # lines. A claiming marker without a shader source fails too.
        glsl = _xst_shader(stem)
        if glsl is None:
            return f"{cols[0]}: no shader source to derive the marker from"
        if declares_options(glsl):
            # static_schema() already checked both extensions, so at this
            # point neither options/<stem>.tsv nor options/<stem>.json
            # exists; name both so the message matches what is checked.
            return (
                f"{cols[0]}: shader declares @option but neither "
                f"options/{stem}.tsv nor options/{stem}.json is present"
            )
        return None
    if stem in COMMON_ONLY:
        return None
    return cols[0]


def test_every_catalog_entry_has_schema_or_marker():
    uncovered = [r for r in map(uncovered_reason, catalog_rows()) if r]
    assert not uncovered, (
        "catalog entries with neither an options schema nor the documented "
        "common-only marker (docs/savers.md): " + "; ".join(uncovered)
    )


def test_marker_families_never_carry_static_schemas():
    drifted = []
    for stems, label in ((COMMON_ONLY, "common-only"),):
        for stem in sorted(stems):
            if static_schema(stem):
                drifted.append(f"{label}: {stem}: {static_schema(stem).name}")
    assert not drifted, "; ".join(drifted)


def test_schema_or_marker_message_names_both_extensions(monkeypatch):
    """The no-schema diagnostic must name both extensions it rules out.

    static_schema() accepts options/<stem>.json OR options/<stem>.tsv, so the
    "declares @option but no schema" message is only accurate when it says
    that *neither* file is present -- not that the .tsv alone is missing.
    Drive uncovered_reason() (the real gate logic) with a shader that declares
    options and no schema of either kind.
    """
    monkeypatch.setattr(sys.modules[__name__], "static_schema", lambda stem: None)
    monkeypatch.setattr(
        sys.modules[__name__],
        "_xst_shader",
        lambda stem: pathlib.Path("attractor.glsl"),
    )
    monkeypatch.setattr(sys.modules[__name__], "declares_options", lambda p: True)
    reason = uncovered_reason(["xshadertoy_demo_gles3"])
    assert reason is not None
    assert "options/xshadertoy_demo.tsv" in reason
    assert "options/xshadertoy_demo.json" in reason
    assert "nor" in reason, "message must state that neither file is present"


def test_static_schemas_parse():
    for cols in catalog_rows():
        stem = cols[0].removesuffix("_gles3")
        for path in (OPTS / f"{stem}.tsv",):
            if path.exists():
                schema = gen_catalog.load_schema(path)
                assert schema, f"{path.name}: no options load from it"
                for name, row in schema.items():
                    assert len(row) == 10, f"{path.name}: {name}: {len(row)} columns"
                    assert row[1] in gen_catalog.OPT_TYPES, f"{path.name}: {name}"


# ---------------------------------------------------------------------------
# schema-tsv-to-json.py: the round trip
# ---------------------------------------------------------------------------

SCHEMA_TSVS = sorted(p for p in OPTS.glob("*.tsv") if p.name not in DATA_FILES)

TOOL = "schema-tsv-to-json.py"


def _run_converter(tsv):
    return subprocess.run(
        [PY, str(TOOLS / TOOL), tsv.stem, str(tsv)],
        cwd=ROOT, capture_output=True, text=True, timeout=60, check=False,
    )


@pytest.mark.parametrize("tsv", SCHEMA_TSVS, ids=lambda p: p.name)
def test_schema_tsv_to_json_matches_convert(tsv):
    proc = _run_converter(tsv)
    assert proc.returncode == 0, proc.stderr
    doc = stj.convert(tsv.stem, tsv.read_text(encoding="utf-8").splitlines())
    expected = json.dumps(doc, indent=2, ensure_ascii=False) + "\n"
    assert proc.stdout == expected, f"{tsv.name}: CLI output drifted from convert()"


@pytest.mark.parametrize("tsv", SCHEMA_TSVS, ids=lambda p: p.name)
def test_schema_json_contract(tsv):
    doc = stj.convert(tsv.stem, tsv.read_text(encoding="utf-8").splitlines())
    rows = gen_catalog.load_schema(tsv)
    assert set(doc) == {"id", "options"}
    assert doc["id"] == tsv.stem
    options = doc["options"]
    assert [o["id"] for o in options] == list(rows), f"{tsv.name}: option order lost"
    for option in options:
        (_n, typ, default, lo, hi, choices, label, desc, group, env) = rows[
            option["id"]
        ]
        assert option["type"] == typ, option["id"]
        assert option["label"] == label, option["id"]
        assert option["description"] == desc, option["id"]
        assert option["env"] == env and option["group"] == group
        if typ in ("int", "float"):
            assert option["range"] == [stj.num(lo, typ), stj.num(hi, typ)], option["id"]
            assert option["default"] == stj.num(default, typ), option["id"]
            assert isinstance(option["default"], (int, float))
        elif typ in ("enum", "list"):
            assert option["range"] == [c for c in choices.split(",") if c], option["id"]
            assert isinstance(option["default"], str)
        elif typ == "bool":
            assert option["range"] is None and isinstance(option["default"], bool)
            assert option["default"] is (default == "true"), option["id"]
        else:  # string
            assert option["range"] is None and option["default"] == default


def test_schema_converter_is_deterministic(tmp_path):
    for tsv in SCHEMA_TSVS:
        first, second = _run_converter(tsv), _run_converter(tsv)
        assert first.returncode == second.returncode == 0, first.stderr
        assert first.stdout == second.stdout, f"{tsv.name}: nondeterministic output"


def test_schema_converter_error_paths():
    # No hack id: usage on stderr, non-zero exit.
    proc = subprocess.run(
        [PY, str(TOOLS / TOOL)], capture_output=True, text=True, check=False
    )
    assert proc.returncode != 0
    assert "usage" in (proc.stderr + proc.stdout).lower()
    # A schema-shaped file with the wrong column count: the documented count error.
    bad = OPTS / "simple.tsv"  # 2-column chooser data, not a schema
    proc = _run_converter(bad)
    assert proc.returncode != 0 and "expected 10" in proc.stderr


# ---------------------------------------------------------------------------
# Dead entries: report, never silently absorb
# ---------------------------------------------------------------------------


def test_no_dead_catalog_entries():
    dead = []
    for cols in catalog_rows():
        stem = cols[0].removesuffix("_gles3")
        if not provably_built(stem):
            dead.append(cols[0])
    assert not dead, (
        "catalog entries without a provably built meson target "
        "(the naming proof lives in tools/tests resolver): " + "; ".join(dead)
    )


def test_options_files_all_reference_built_hacks():
    orphans = []
    for path in sorted(set(OPTS.glob("*.tsv")) | set(OPTS.glob("*.json"))):
        if path.name in DATA_FILES:
            continue
        stem = path.stem
        if static_schema(stem) is None:
            continue
        if provably_built(stem):
            continue
        orphans.append(path.name)
    assert not orphans, (
        "options files whose hack has no built target "
        "(dead-code candidates; remove only with proof): " + "; ".join(orphans)
    )


def test_presets_dirs_all_reference_built_hacks():
    pdir = OPTS / "presets"
    orphans = []
    if pdir.is_dir():
        for hdir in sorted(p for p in pdir.iterdir() if p.is_dir()):
            stem = hdir.name
            if not provably_built(stem):
                orphans.append(hdir.name + "/")
    assert not orphans, (
        "preset dirs whose hack has no built target: " + "; ".join(orphans)
    )


# ---------------------------------------------------------------------------
# Chooser-data cross checks the new rules rely on
# ---------------------------------------------------------------------------


def test_simple_tsv_only_lists_hacks_with_static_schemas():
    problems = chooser_data.validate_simple_sets(OPTS, gen_catalog.load_schema)
    assert not problems, "; ".join(problems)


def test_schema_tsv_to_json_docs_examples_are_in_the_suite():
    """Guard that the fixture surface stays non-empty (a wiped options/ dir
    would silently pass everything above except the ship/catalog gates)."""
    assert len(SCHEMA_TSVS) >= 20, "options/*.tsv unexpectedly shrank"
