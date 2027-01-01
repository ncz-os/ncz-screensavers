#!/usr/bin/env python3
"""Validate the generated data and ensure research-to-data regeneration is stable.

Run directly with a writable build directory (meson target blackhole-catalog-data):
    python3 tools/tests/test_blackhole_catalog.py <build-dir>
Importing this module (e.g. during pytest collection) runs no checks and writes
no files; all fixtures are created under the given build directory.
"""
import csv
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parents[2]


def main(build):
    sys.path.insert(0, str(root / "tools"))
    import bh_catalog_from_research as gen
    from bh_catalog_from_research import CatalogError, parse_confidence

    def expect_catalog_error(fn, *args):
        try:
            fn(*args)
        except CatalogError:
            return
        raise AssertionError(f"{fn.__name__}{args!r} should have raised CatalogError")

    objects = root / "data/blackhole-objects.tsv"
    sources = root / "data/blackhole-sources.tsv"
    with objects.open(encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    with sources.open(encoding="utf-8", newline="") as f:
        source_rows = {r["key"]: r for r in csv.DictReader(f, delimiter="\t")}
    assert len(rows) == len({r["id"] for r in rows}) == 224
    assert all(r["sources"] and all(k in source_rows for k in r["sources"].split(";")) for r in rows)
    assert all(r["doi"] or r["arxiv"] or r["key"] in {"citation-only-gs-2000", "citation-only-1e-1740"} for r in source_rows.values())
    allowed = {"measured", "estimated", "model-dependent", "disputed", "candidate"}
    assert all(r["confidence"] in allowed and r["caption"] for r in rows)
    assert all(not (r["mass_lo_msun"] and r["mass_best_msun"] and r["mass_hi_msun"]) or float(r["mass_lo_msun"]) <= float(r["mass_best_msun"]) <= float(r["mass_hi_msun"]) for r in rows)
    # Mass bounds must never be inverted; every pair that carries both must
    # satisfy lo < hi (guards against an exclusion bound being parsed as a floor).
    assert all(not (r["mass_lo_msun"] and r["mass_hi_msun"]) or float(r["mass_lo_msun"]) < float(r["mass_hi_msun"]) for r in rows)
    assert all(len(r["caption"]) <= 90 or "caption-wrap:" in r["caveats"] for r in rows)
    by_id = {r["id"]: r for r in rows}
    # docs/BLACKHOLE-OBJECTS.md is a hand-written table for the six named-object
    # presets, not a generated dump of all 94 rows (the generated preset table
    # lives in BLACKHOLE-PRESETS.md). The audit checks that each of those rows
    # quotes the catalog numbers, so an edit on either side fails here.
    import bh_object_audit
    drift = bh_object_audit.audit()["drift"]
    assert not drift, drift
    ton = by_id["ton-618"]
    assert abs(float(ton["mass_best_msun"])-6.6e10)/6.6e10 < .01 and "virial" in ton["mass_method"].lower() and ton["confidence"] == "estimated" and "estimated" in ton["caption"].lower()
    phoenix = by_id["phoenix-a"]
    assert not phoenix["mass_best_msun"] and phoenix["confidence"] == "disputed" and "not been measured" in phoenix["caption"]
    for ident in ("sgr-a-star", "m87-star", "cyg-x1", "gw150914"):
        assert by_id[ident]["caption"] and by_id[ident]["sources"]
    for ident, value, tolerance in (("sgr-a-star", 4.297e6, 1.0), ("m87-star", 6.5e9, 1.0), ("cyg-x1", 21.2, .01), ("gw150914", 63.1, .01)):
        assert abs(float(by_id[ident]["mass_best_msun"]) - value) < tolerance, ident
    # Review-fix regressions: values that were wrong in the first port.
    # NGC 4258: the distance field lists Reid 2019 (7.576 Mpc) first, then
    # Humphreys 2013; the central value is 7.576 Mpc, not the second
    # measurement's error bar.
    assert by_id["ngc-4258"]["distance_pc"] == "7576000", by_id["ngc-4258"]["distance_pc"]
    # V404 Cyg: the entry's own BH mass (9.0 Msun) is primary; the 6.08 Msun
    # value is the binary mass function and must not become the BH mass.
    assert by_id["v404-cyg"]["mass_best_msun"] == "9", by_id["v404-cyg"]["mass_best_msun"]
    assert abs(float(by_id["v404-cyg"]["mass_lo_msun"]) - 8.4) < 1e-6
    assert abs(float(by_id["v404-cyg"]["mass_hi_msun"]) - 9.2) < 1e-6
    # Omega Cen: "rules out masses > 50,000" is an upper exclusion, not a lower
    # bound; the firm floor is 8,200 Msun.
    assert by_id["omega-cen-imbh"]["mass_lo_msun"] == "8200", by_id["omega-cen-imbh"]["mass_lo_msun"]
    assert not by_id["omega-cen-imbh"]["mass_best_msun"]
    assert not by_id["omega-cen-imbh"]["mass_hi_msun"]
    # OGLE-2011-BLG-0462: the "(Sagittarius, not re-verified)" note is stripped
    # from the host string before splitting, so the constellation is not
    # truncated mid-parenthesis.
    assert by_id["ogle-2011-blg-0462"]["constellation"] == "toward the Galactic bulge", by_id["ogle-2011-blg-0462"]["constellation"]
    # The gw-exotic entries with no GW content are "exotic", not "gw"; the
    # twelve actual merger rows keep "gw".
    exotic = [r["id"] for r in rows if r["group"] == "exotic"]
    assert set(exotic) == {"hlx-1", "omega-cen-imbh", "m82-x1", "ngc205-imbh",
                          "g1-imbh", "at2022cmc", "tde-first-context",
                          "sdss-j1201-30", "pg1302-102", "sdss-j1502-1115",
                          "ngc-4395", "47-tuc-imbh", "irs-13e", "3xmm-j2150",
                          "swift-j1644", "asassn-14li", "at2019dsg", "at2018hyz",
                          "ps1-10jh"}
    assert len(exotic) == 19, exotic
    assert len([r for r in rows if r["group"] == "gw"]) == 12
    # cxou-j132527 is an X-ray binary: environment follows the class rule.
    assert by_id["cxou-j132527"]["environment"] == "binary"
    # Round-2 review fix: mass_method must never be empty. The stellar entries
    # take it from their "Method:" sub-bullet (or the explicit table for inline
    # statements); the GW detections are all matched-filter measurements; every
    # other entry states its method (or that none was measured).
    assert all(r["mass_method"].strip() for r in rows), \
        [r["id"] for r in rows if not r["mass_method"].strip()]
    assert "ellipsoidal" in by_id["v404-cyg"]["mass_method"].lower(), by_id["v404-cyg"]["mass_method"]
    assert "microlensing" in by_id["ogle-2011-blg-0462"]["mass_method"].lower(), by_id["ogle-2011-blg-0462"]["mass_method"]
    assert "gaia" in by_id["gaia-bh1"]["mass_method"].lower(), by_id["gaia-bh1"]["mass_method"]
    for gw_row in (r for r in rows if r["group"] == "gw"):
        assert "matched-filter" in gw_row["mass_method"].lower(), gw_row["id"]
    # Round-2 review fix: arXiv-only source rows must carry a citation so the
    # docs table renders one continuous reference, not an empty first cell.
    for key in ("src-arxiv-0812.1000", "src-arxiv-0906.0575", "src-arxiv-1408.4803",
                "src-arxiv-1811.11195", "src-arxiv-2112.13694", "src-arxiv-2205.12974",
                "src-arxiv-2305.15458", "src-arxiv-astro-ph/0201086",
                "src-arxiv-astro-ph/0211113", "src-arxiv-astro-ph/0302513"):
        assert source_rows[key]["citation"].strip(), key
        assert source_rows[key]["arxiv"], key

    # parse_confidence must reject negated vocabulary ("not measured" != "measured")
    # and still resolve multi-label fields by severity priority.
    for negated in ("not measured", "not-measured", "not candidates",
                    "not directly measured", "not yet measured", "not a candidate",
                    "never measured", "not estimated", "not disputed",
                    "not model-dependent"):
        expect_catalog_error(parse_confidence, negated, "parse-conf-negated", {})
    assert parse_confidence("distance measured; mass estimated; spin not measured", "parse-conf-multi", {}) == "estimated"
    assert parse_confidence("candidates", "parse-conf-plural", {}) == "candidate"
    assert parse_confidence("measured", "parse-conf-plain", {}) == "measured"
    # A negation in one clause must not cancel a label in another clause.
    assert parse_confidence("spin not constrained; distance measured", "parse-conf-clause", {}) == "measured"
    # An inventory-supplied label must itself be inside the controlled vocabulary.
    expect_catalog_error(parse_confidence, "", "parse-conf-inv", {"parse-conf-inv": {"confidence": "bogus"}})
    assert parse_confidence("", "parse-conf-inv-ok", {"parse-conf-inv-ok": {"confidence": "disputed"}}) == "disputed"

    # Malformed input must fail closed with a clear error, never silently skip.
    # Duplicate field labels inside one entry must not silently overwrite.
    expect_catalog_error(gen.parse_fields, "- **Mass:** 10 Msun\n- **Mass:** 20 Msun\n")
    # Duplicate inventory slugs must not silently overwrite.
    inv_dir = build / "catalog-inv-fixture"
    inv_dir.mkdir(parents=True, exist_ok=True)
    (inv_dir / "INVENTORY.tsv").write_text(
        "group\tslug\tname\tclass\tconfidence\tmass\n"
        "stellar\tdup-x\tDup X\tstellar\tmeasured\t10 Msun\n"
        "stellar\tdup-x\tDup X again\tstellar\testimated\t20 Msun\n", encoding="utf-8")
    saved_research = gen.RESEARCH
    gen.RESEARCH = inv_dir
    try:
        expect_catalog_error(gen.load_inventory)
    finally:
        gen.RESEARCH = saved_research

    # The C header emitter must reject non-numeric values in numeric columns and
    # invalid featured flags instead of emitting them into generated C code.
    def header_fixture(**overrides):
        row = {c: "" for c in gen.OBJECTS}
        row.update({"id": "fixture-x", "name": "Fixture X", "featured": "0",
                    "caption": "fixture", "confidence": "measured"})
        row.update(overrides)
        path = build / "catalog-header-fixture.tsv"
        gen.write_tsv(path, gen.OBJECTS, [[row[c] for c in gen.OBJECTS]])
        return path

    out_h = build / "catalog-fixture.h"
    expect_catalog_error(gen.emit_header, header_fixture(mass_best_msun="not-a-number"), out_h)
    expect_catalog_error(gen.emit_header, header_fixture(featured="2"), out_h)
    expect_catalog_error(gen.emit_header, header_fixture(distance_pc="1; system('x')"), out_h)
    gen.emit_header(header_fixture(mass_best_msun="21.2"), out_h)
    assert "21.2" in out_h.read_text(encoding="utf-8")
    # --header-only without --header must fail with a clear message, not a traceback.
    r = subprocess.run([sys.executable, str(root / "tools/bh_catalog_from_research.py"), "--header-only"],
                       capture_output=True, text=True)
    assert r.returncode != 0 and "requires --header" in r.stderr, r.stderr

    regen = build / "catalog-regenerated"
    regen.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(root/"tools/bh_catalog_from_research.py"), "--outdir", str(regen),
                    "--docs", str(regen / "BLACKHOLE-OBJECTS.md")], check=True)
    for name in ("blackhole-objects.tsv", "blackhole-sources.tsv"):
        assert (regen/name).read_bytes() == (root/"data"/name).read_bytes(), name
    # Ordering must be deterministic: a second run reproduces the first exactly.
    regen2 = build / "catalog-regenerated-2"
    regen2.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(root/"tools/bh_catalog_from_research.py"), "--outdir", str(regen2),
                    "--docs", str(regen2 / "BLACKHOLE-OBJECTS.md")], check=True)
    for name in ("blackhole-objects.tsv", "blackhole-sources.tsv", "BLACKHOLE-OBJECTS.md"):
        assert (regen2/name).read_bytes() == (regen/name).read_bytes(), f"non-deterministic {name}"
    print("test_blackhole_catalog: all assertions passed")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: test_blackhole_catalog.py <build-dir>")
    main(pathlib.Path(sys.argv[1]).resolve())

def test_companion_star_columns():
    root = pathlib.Path(__file__).resolve().parents[2]
    with (root / "data/blackhole-objects.tsv").open(encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    classes = {
        "red dwarf", "orange dwarf", "sun-like star", "A-type star", "blue giant",
        "blue supergiant", "Wolf-Rayet star", "red giant", "red supergiant", "hot subdwarf",
        "white dwarf", "none",
    }
    bases = {"catalog-text", "unverified", "unknown", "verified", "probable"}
    for r in rows:
        if r["companion_class"]:
            assert r["companion_class"] in classes, r["id"]
            assert r["companion_basis"] in bases, r["id"]
            # only a stellar-group record, a supernova or an isolated hole may carry a companion value
            assert r["group"] == "stellar", r["id"]
