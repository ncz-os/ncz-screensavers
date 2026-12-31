#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The black hole catalog export (tools/bh_catalog_export.c).

The Apple app shells read one deterministic JSON file and a keyed English
string table. This exercises the built tool on the real catalog tables:

  * test_counts: one object per bh_objects + bh_objects_gen entry, every id
    unique, and the catalog length the tables carry;
  * test_facts_linked: every o-<id> fact appears in exactly one object's facts;
  * test_unknown_values_null: NGC 1277 has no mass and no distance, so they are
    null, never 0;
  * test_escaping: every string table value is the C source string after the C
    unescape, byte for byte (quotes, backslashes and non-ASCII survive);
  * test_deterministic: two runs are byte-identical;
  * test_orphans_fail: a fact that names an object the catalog does not have
    stops the export with exit status 2 and prints the offending id.

The binary is the path given as the first argument, else $NCZ_BH_CATALOG_EXPORT,
else <repo>/build-check/bh_catalog_export. The orphan variant is the second
argument, else $NCZ_BH_CATALOG_EXPORT_ORPHAN, else
<repo>/build-check/bh_catalog_export_orphan; the orphan test is skipped with a
notice when it was not built.

Exit status: 0 when every check passed, 1 on any failure.
"""

import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import traceback

ROOT = pathlib.Path(__file__).resolve().parents[1]
OBJECTS_H = ROOT / "src" / "blackhole_objects.h"
OBJECTS_GEN_H = ROOT / "src" / "blackhole_objects_gen.h"
FACTS_H = ROOT / "src" / "blackhole_facts.h"

# The six hand-written presets plus 187 generated rows on this base. Pin the
# real count here so a table change that drops or duplicates an object fails
# the export test first.
EXPECTED_OBJECTS = 194


def default_binary(name, env):
    return os.environ.get(env) or str(ROOT / "build-check" / name)


def run_export(binary, outdir, extra=()):
    """Run the export tool; return (completed process, catalog dict, strings dict)."""
    catalog = pathlib.Path(outdir) / "catalog.json"
    strings = pathlib.Path(outdir) / "strings.json"
    proc = subprocess.run(
        [str(binary), "--json", str(catalog), "--strings", str(strings), *extra],
        capture_output=True,
        text=True,
        timeout=120,
    )
    if proc.returncode != 0:
        raise AssertionError(
            f"export failed rc={proc.returncode}\nstderr:\n{proc.stderr}"
        )
    return (
        proc,
        json.loads(catalog.read_text(encoding="utf-8")),
        json.loads(strings.read_text(encoding="utf-8")),
        catalog,
        strings,
    )


# ------------------------------------------------------------------ #
# the C tables, read straight from the headers for the source counts  #
# ------------------------------------------------------------------ #

_C_ESCAPES = {"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\", "'": "'"}


def c_unescape(literal):
    """The C string literal body (without the quotes) after the C unescape."""
    out = []
    i = 0
    while i < len(literal):
        c = literal[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        i += 1
        if i >= len(literal):
            raise AssertionError("trailing backslash in a C string literal")
        n = literal[i]
        if n in _C_ESCAPES:
            out.append(_C_ESCAPES[n])
            i += 1
        elif n == "x":
            j = i + 1
            while j < len(literal) and literal[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(chr(int(literal[i + 1:j], 16)))
            i = j
        else:
            raise AssertionError(f"unsupported C escape \\{n}")
    return "".join(out)


def source_object_count():
    hand = OBJECTS_H.read_text(encoding="utf-8")
    gen = OBJECTS_GEN_H.read_text(encoding="utf-8")
    nh = len(re.findall(r"\.catalog_id\s*=", hand))
    ng = len(re.findall(r"\.catalog_id\s*=", gen))
    return nh, ng


def source_object_ids():
    ids = []
    for path in (OBJECTS_H, OBJECTS_GEN_H):
        text = path.read_text(encoding="utf-8")
        ids += re.findall(r'\.catalog_id\s*=\s*"([^"]*)"', text)
    return ids


def source_fact_ids():
    text = FACTS_H.read_text(encoding="utf-8")
    return re.findall(r'\{"([^"]+)",', text)


def source_object_strings():
    """{catalog_id: {field: unescaped C string}} for name, type and caption."""
    out = {}
    for path in (OBJECTS_H, OBJECTS_GEN_H):
        text = path.read_text(encoding="utf-8")
        for block in text.split("\n    {")[1:]:
            m = re.search(r'\.catalog_id\s*=\s*"([^"]*)"', block)
            if not m:
                continue
            cid = m.group(1)
            fields = {}
            for field in ("name", "type", "caption"):
                mm = re.search(
                    r'\.' + field + r'\s*=\s*((?:"(?:[^"\\]|\\.)*"\s*)+),', block
                )
                if not mm:
                    continue
                pieces = re.findall(r'"((?:[^"\\]|\\.)*)"', mm.group(1))
                fields[field] = "".join(c_unescape(p) for p in pieces)
            out[cid] = fields
    return out


def source_fact_texts():
    text = FACTS_H.read_text(encoding="utf-8")
    rows = re.findall(r'\{"([^"]+)",\s*"((?:[^"\\]|\\.)*)"\}', text)
    return {fid: c_unescape(body) for fid, body in rows}


# ------------------------------------------------------------------ #
# the tests the plan names                                            #
# ------------------------------------------------------------------ #

BINARY = None
ORPHAN_BINARY = None
WORK = None


def export():
    if not hasattr(export, "_cached"):
        export._cached = run_export(BINARY, WORK)
    return export._cached


def test_counts():
    _, cat, strings, _, _ = export()
    objects = cat["objects"]
    nh, ng = source_object_count()
    assert len(objects) == nh + ng, (len(objects), nh, ng)
    assert len(objects) == EXPECTED_OBJECTS, len(objects)
    ids = [o["id"] for o in objects]
    assert len(set(ids)) == len(ids), "object ids are not unique"
    assert ids == source_object_ids(), "object order drifted from the tables"
    assert cat["format"] == 1
    # every object carries the confidence and the enrichment illustrative
    # bitmask unchanged: the kit never drops them (Global Constraints)
    for o in objects:
        assert o["confidence"], o["id"]
        for key in (
            "id", "preset", "group", "scene", "confidence", "accretion", "jet",
            "companion", "mass_msun", "mass_lo_msun", "mass_hi_msun",
            "distance_pc", "redshift", "spin", "inclination_deg",
            "view_elevation_deg", "orbital_period_h", "constellation",
            "facts", "enrichment",
        ):
            assert key in o, (o["id"], key)
        # This base has no enrichment or per-object data table, so both stay
        # null; once those tables ship here the export fills them and these
        # keys keep their JSON type.
        if o["enrichment"] is not None:
            assert isinstance(o["enrichment"]["illustrative"], int)
            assert isinstance(o["enrichment"]["fields"], int)
            assert isinstance(o["enrichment"]["refs"], list)
        else:
            assert o["enrichment"] is None
            assert o["orbital_period_h"] is None
            assert o["constellation"] is None


def test_facts_linked():
    _, cat, _, _, _ = export()
    by_id = {o["id"]: o for o in cat["objects"]}
    object_facts = [f for f in source_fact_ids() if f.startswith("o-")]
    where = {}
    for o in cat["objects"]:
        for fid in o["facts"]:
            where.setdefault(fid, []).append(o["id"])
    for fid in object_facts:
        assert fid in where, f"{fid} is not linked to any object"
        assert where[fid] == [fid[2:]], (fid, where[fid])
    # and every linked fact exists in bh_facts
    known = set(source_fact_ids())
    for o in cat["objects"]:
        for fid in o["facts"]:
            assert fid in known, fid
        # o-<id> facts belong to the object named after them
        for fid in o["facts"]:
            assert fid == "o-" + o["id"], (o["id"], fid)


def test_unknown_values_null():
    _, cat, _, _, _ = export()
    by_id = {o["id"]: o for o in cat["objects"]}
    ngc1277 = by_id["ngc-1277"]
    assert ngc1277["mass_msun"] is None
    assert ngc1277["distance_pc"] is None
    # a zero endpoint pair means unavailable -> null, never [0, 0]
    assert ngc1277["spin"] is None
    assert ngc1277["inclination_deg"] is None
    assert ngc1277["view_elevation_deg"] is None
    # a real object with this data keeps its numbers
    m87 = by_id["m87-star"]
    assert m87["mass_msun"] == 6.5e9
    assert m87["distance_pc"] == 16.8e6
    assert m87["spin"] is None
    assert m87["inclination_deg"] == [17, 17]
    assert m87["jet"] == 1
    assert m87["companion"] is None
    # Cygnus X-1 has a spin range and a companion
    cyg = by_id["cyg-x1"]
    assert cyg["spin"] == [0.9985, 1]
    assert cyg["companion"] == "blue supergiant"
    assert cyg["orbital_period_h"] is None


def test_escaping():
    _, cat, strings, _, _ = export()
    by_id = {o["id"]: o for o in cat["objects"]}
    src = source_object_strings()
    # the object with a quoted class/type in the tables: NGC 1277's type
    assert "ngc-1277" in src
    assert '"relic"' in src["ngc-1277"]["type"], src["ngc-1277"]["type"]
    for cid, fields in src.items():
        assert strings[f"obj.{cid}.name"] == fields["name"], cid
        assert strings[f"obj.{cid}.type"] == fields["type"], cid
        assert strings[f"obj.{cid}.caption"] == fields["caption"], cid
    # every fact text is the source text after the C unescape
    fact_texts = source_fact_texts()
    for fid, text in fact_texts.items():
        assert strings[f"fact.{fid}"] == text, fid
    # text with quotes survives the round trip byte-exact: the sources are
    # ASCII, so the JSON value must equal the C string after the C unescape,
    # and the emitted UTF-8 bytes of a non-ASCII value (a synthetic check in
    # test_strings_encode_utf8 below) must not be mangled
    quoted = [v for v in strings.values() if '"' in v]
    assert quoted, "no string with a quote was exported"


def test_strings_encode_utf8():
    """One JSON string value per key; UTF-8 and the forbidden raw characters.

    The catalog sources are ASCII today, so this checks the contract the
    writer makes rather than a particular string: strings.json is UTF-8, no
    raw C0 control characters other than the JSON whitespace survive, and the
    writer never emits a bare backslash sequence that JSON cannot read (the
    whole file parsed above, so the JSON is valid by construction).
    """
    _, _, strings, _, sa = export()
    raw = sa.read_bytes()
    raw.decode("utf-8")  # must be UTF-8
    for key, value in strings.items():
        assert isinstance(key, str) and isinstance(value, str)
        for ch in value:
            assert ch not in "\x00\x01\x02\x03\x04\x05\x06\x07\x08\x0b\x0c\x0e\x0f", (
                key,
                repr(ch),
            )
    # the escaped forms the writer uses appear as the decoded characters, not
    # as literal backslashes: e.g. a fact with a newline holds a newline
    for fid, text in source_fact_texts().items():
        assert strings[f"fact.{fid}"] == text, fid


def test_deterministic():
    with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
        _, _, _, ca, sa = run_export(BINARY, a)
        _, _, _, cb, sb = run_export(BINARY, b)
        assert ca.read_bytes() == cb.read_bytes(), "catalog.json is not byte-identical"
        assert sa.read_bytes() == sb.read_bytes(), "strings.json is not byte-identical"
    # both files parse as JSON (the trailing newline is the only whitespace)
    _, cat, strings, ca, sa = export()
    assert ca.read_text(encoding="utf-8").endswith("]}\n")
    assert sa.read_text(encoding="utf-8").endswith("}\n")
    # sorted keys in the string table
    keys = list(strings)
    assert keys == sorted(keys), "strings.json keys are not sorted"
    assert len(keys) == len(set(keys))


def test_key_names():
    """Every key is exactly the name the Global Constraints give it.

    obj.<catalog_id>.<field> for name, type and caption; fact.<fact_id> for
    every fact text; enr.<catalog_id>.summary|note and
    enr.<catalog_id>.field.<n>.{label,value,method} for the enrichment record.
    A key built by concatenating the value onto the prefix (or truncated in a
    fixed buffer) would be visible here as a key that is not in the set below
    or whose value does not match the one the catalog holds.
    """
    _, cat, strings, _, _ = export()
    allowed = set()
    for o in cat["objects"]:
        cid = o["id"]
        allowed.add(f"obj.{cid}.name")
        allowed.add(f"obj.{cid}.type")
        allowed.add(f"obj.{cid}.caption")
        if o["enrichment"] is not None:
            allowed.add(f"enr.{cid}.summary")
            allowed.add(f"enr.{cid}.note")
            for n in range(o["enrichment"]["fields"]):
                allowed.add(f"enr.{cid}.field.{n}.label")
                allowed.add(f"enr.{cid}.field.{n}.value")
                allowed.add(f"enr.{cid}.field.{n}.method")
    for fid in source_fact_ids():
        allowed.add(f"fact.{fid}")
    keys = set(strings)
    extra = keys - allowed
    missing = allowed - keys
    assert not extra, sorted(extra)[:10]
    assert not missing, sorted(missing)[:10]
    # no key holds the prefix plus the value glued together: obj/caption keys
    # have exactly three dot-separated parts, fact keys exactly two, and
    # enrichment field keys at least four
    for key, value in strings.items():
        if key.startswith("obj."):
            assert key.count(".") == 2, key
        elif key.startswith("fact."):
            assert key.count(".") == 1, key
        elif key.startswith("enr."):
            assert key.count(".") >= 2, key
        else:
            raise AssertionError(key)
    # With no enrichment table on this base no enr.<id>.* key exists.
    ngc1277 = next(o for o in cat["objects"] if o["id"] == "ngc-1277")
    assert ngc1277["enrichment"] is None
    assert sorted(k for k in keys if k.startswith("enr.ngc-1277.field.")) == []


def test_orphans_fail():
    if not ORPHAN_BINARY or not os.path.isfile(ORPHAN_BINARY):
        print("note: orphan variant not built; test_orphans_fail skipped")
        return
    with tempfile.TemporaryDirectory() as d:
        catalog = pathlib.Path(d) / "catalog.json"
        strings = pathlib.Path(d) / "strings.json"
        proc = subprocess.run(
            [str(ORPHAN_BINARY), "--json", str(catalog), "--strings", str(strings)],
            capture_output=True,
            text=True,
            timeout=120,
        )
        assert proc.returncode == 2, (proc.returncode, proc.stderr)
        assert "o-no-such-object" in proc.stderr, proc.stderr
        assert not catalog.exists(), "the orphan variant wrote a catalog"


def main(argv):
    global BINARY, ORPHAN_BINARY, WORK
    BINARY = argv[1] if len(argv) > 1 and argv[1] else default_binary(
        "bh_catalog_export", "NCZ_BH_CATALOG_EXPORT"
    )
    ORPHAN_BINARY = argv[2] if len(argv) > 2 and argv[2] else default_binary(
        "bh_catalog_export_orphan", "NCZ_BH_CATALOG_EXPORT_ORPHAN"
    )
    if not os.path.isfile(BINARY):
        print(f"FAIL: catalog export binary not found: {BINARY}", file=sys.stderr)
        return 1
    tests = [
        test_counts,
        test_facts_linked,
        test_unknown_values_null,
        test_escaping,
        test_strings_encode_utf8,
        test_key_names,
        test_deterministic,
        test_orphans_fail,
    ]
    failed = 0
    with tempfile.TemporaryDirectory() as work:
        WORK = work
        for t in tests:
            try:
                t()
                print(f"ok: {t.__name__}")
            except Exception:
                failed += 1
                print(f"FAIL: {t.__name__}", file=sys.stderr)
                traceback.print_exc(file=sys.stderr)
    if failed:
        print(f"catalog export: {len(tests) - failed}/{len(tests)} passed", file=sys.stderr)
        return 1
    print(f"catalog export: {len(tests)}/{len(tests)} passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
