"""Tests for tools/bh_catalog_validate.py and the shipped enrichment data."""
import copy
import csv
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bh_catalog_validate as v  # noqa: E402
import bh_enrichment_gen as gen  # noqa: E402


def _data():
    objs, refs, enr = v.load(ROOT)
    return objs, refs, copy.deepcopy(enr)


def _check(oid, e, objs, refs):
    problems = []
    v.check_object(oid, e, objs[oid], refs, problems)
    return problems


def test_shipped_enrichment_is_clean():
    problems, stats = v.validate(ROOT)
    assert problems == []
    assert stats["objects_enriched"] >= 100
    assert stats["references"] >= 100


def test_reports_short_reference_rows_and_invalid_audit_together(tmp_path, capsys):
    objs, refs, data = _data()
    entry = data["objects"]["gaia-bh27"]
    entry["audit"] = []
    entry["last_verified"] = None
    datadir = tmp_path / "data"
    datadir.mkdir()
    (datadir / "blackhole-enrichment.json").write_text(json.dumps({"objects": {"gaia-bh27": entry}}))
    (datadir / "blackhole-objects.tsv").write_bytes((ROOT / "data/blackhole-objects.tsv").read_bytes())
    with (datadir / "blackhole-references.tsv").open("w", newline="") as f:
        writer = csv.writer(f, delimiter="\t")
        writer.writerow(("key", *v.REF_FIELDS))
        writer.writerow(("short", "An Author"))
        for key in entry["refs"]:
            writer.writerow((key, *(refs[key][field] for field in v.REF_FIELDS)))
    assert v.main(["--root", str(tmp_path), "--json"]) == 1
    problems = json.loads(capsys.readouterr().out)["problems"]
    for message in ("missing column year", "year is not an integer", "verified must be",
                    "audit must be an object", "last_verified must be"):
        assert any(message in problem for problem in problems)


def test_reference_year_allows_the_next_calendar_year():
    _, refs, _ = _data()
    ref = dict(refs["ref-zenodo-25084091"], year=str(v.date.today().year + 1))
    problems = []
    v.check_ref("future", ref, problems)
    assert problems == []
    ref["year"] = str(v.date.today().year + 2)
    v.check_ref("future", ref, problems)
    assert problems == [f"ref future: implausible year {ref['year']}"]


def test_astronomy_terms_are_valid_but_host_addresses_are_rejected(monkeypatch):
    monkeypatch.setattr(v, "HOST_RE", v.host_pattern(["builder", "hydra"]))
    objs, refs, data = _data()
    entry = data["objects"]["m87-star"]
    for text in ("An ultra-compact source in Hydra. Its host galaxy is bright.",
                 "Fitted with temperature:35000 and ratio 3:1."):
        entry["summary"] = text
        assert not _check("m87-star", entry, objs, refs)
    for host in ("https://hydra/path", "https://other/path", "other.local", "nas.lan",
                 "builder:22", "builder:443", "builder:8443", "the builder build host",
                 ".".join(("192", "168", "1", "5"))):
        entry["summary"] = f"The data came from {host}."
        assert any("internal host" in p for p in _check("m87-star", entry, objs, refs))


def test_the_host_list_is_optional(tmp_path):
    names = tmp_path / "hosts.txt"
    assert v.internal_hosts(names) == []
    assert not v.host_pattern([]).search("builder:22")
    assert v.host_pattern([]).search("builder.local")
    names.write_text("# comment\nbuilder  # note\n\n")
    assert v.internal_hosts(names) == ["builder"]


def test_emission_tags_and_mass_limits_preserve_display_context():
    emission = {"accretion": "Disk", "epoch": "Outburst"}
    for tag in (None, "", "estimated"):
        fields = gen.fields_for({"emission": emission, "field_confidence": {"emission": tag}})
        assert [(field[0], field[3]) for field in fields] == [
            ("OBSERVED EMISSION", tag or "unverified"), ("EMISSION EPOCH", tag or "unverified"),
        ]
    assert gen.fmt_mass({"lower_limit_msun": 12, "scope": "remnant"}) == "> 12 Suns (remnant)"
    assert gen.fmt_mass({"upper_limit_msun": 8, "scope": "compact-object"}) == "< 8 Suns (compact object)"


def test_reviewed_mass_and_redshift_values_reach_the_data_panel():
    rows, _, data = _data()
    objects = data["objects"]
    uhz1 = {f[0]: f[1:] for f in gen.fields_for(objects["uhz1"])}["REDSHIFT"]
    assert uhz1[0] == "z = 10.073 +/- 0.002"
    assert "10.054" in uhz1[1] and "10.061" in uhz1[1]
    assert uhz1[2] == "contested"
    ghz9 = {f[0]: f[1:] for f in gen.fields_for(objects["ghz9"])}["MASS"]
    assert ghz9[0] == "48 (+48/-22) million Suns"
    assert "bolometric correction" in ghz9[1]
    assert (rows["ghz9"]["mass_lo_msun"], rows["ghz9"]["mass_hi_msun"]) == ("26000000", "96000000")
    assert gen.fmt_z(objects["gw231123"]["redshift"]) == "z = 0.40 (+0.27/-0.25)"
    assert gen.fmt_mass(objects["gw230529"]["mass"]) == "3.60 (+0.80/-1.20) Suns (primary)"


def test_rejects_incomplete_or_conflicting_redshift_errors():
    rows, refs, data = _data()
    event = data["objects"]["gw231123"]
    event["redshift"]["err"] = 0.25
    assert any("both asymmetric errors" in p for p in _check("gw231123", event, rows, refs))
    del event["redshift"]["err"]
    event["redshift"]["err_lo"] = -0.25
    assert any("non-negative" in p for p in _check("gw231123", event, rows, refs))
    del event["redshift"]["err_lo"]
    assert any("both asymmetric errors" in p for p in _check("gw231123", event, rows, refs))


def test_gw_distance_errors_match_the_published_lower_and_upper_excursions():
    _, _, data = _data()
    distances = {
        "gw190412": (740, 170, 140),
        "gw190521": (5300, 2600, 2400),
        "gw190814": (241, 45, 41),
        "gw230529": (201, 96, 102),
        "gw231123": (2200, 1500, 1900),
        "gw250114": (403, 70, 74),
    }
    for oid, values in distances.items():
        distance = data["objects"][oid]["distance"]
        keys = ("value_pc", "err_lo_pc", "err_hi_pc")
        assert tuple(distance[k] / 1e6 for k in keys) == values


def test_gaia_companion_descriptions_follow_the_orbit_paper():
    rows, _, data = _data()
    for oid in ("gaia-bh13", "gaia-bh14", "gaia-bh17"):
        assert rows[oid]["companion_class"] == "star"
        assert "orbited by a star" in rows[oid]["caption"]
    assert all(" a orange dwarf " not in row["caption"] for row in rows.values())
    giant = rows["gaia-bh15"]
    assert giant["companion_class"] == "red giant"
    assert "spectroscopy" in giant["caveats"]
    assert giant["distance_pc"] == "2710"
    assert "2.76 kpc" in data["objects"]["gaia-bh15"]["distance"]["method"]


def test_reviewed_reference_metadata_matches_the_source_catalog():
    _, refs, _ = _data()
    assert refs["ref-2302.07880"]["journal"] == "MNRAS 521, 4323"
    assert refs["ref-2308.02750"]["doi"] == "10.3847/2041-8213/acf7c5"
    assert refs["ref-2308.03302"]["journal"] == "ApJ 955, 116"
    assert refs["ref-1507.02290"]["doi"] == "10.1126/science.aaa4506"
    with (ROOT / "data/blackhole-sources.tsv").open(newline="") as f:
        primary = {r["key"]: r for r in csv.DictReader(f, delimiter="\t")}
    for aid in ("2209.10395", "2504.07169"):
        reference = refs["ref-" + aid]
        source = primary["src-arxiv-" + aid]
        assert reference["journal"] in source["citation"]
        assert source["doi"] == reference["doi"]


def test_reviewed_legacy_values_and_prose():
    rows, _, data = _data()
    objects = data["objects"]
    assert rows["ngc-4261"]["mass_hi_msun"] == "2070000000"
    assert tuple(objects["ngc-6240"]["mass"]["range_msun"]) == (870000000, 2000000000)
    assert rows["lmc-x3"]["spin_best"] == "0.21"
    assert objects["lmc-x3"]["audit"]["status"] == "corrected"
    assert float(rows["grs-1009"]["mass_lo_msun"]) == objects["grs-1009"]["mass"]["lower_limit_msun"] == 4.2
    assert "11.2 Msun" in objects["grs-1915"]["audit"]["notes"]
    assert ",," not in objects["poniuaena"]["science_note"]
    correction = next(c for c in objects["ogle-2011-blg-0462"]["audit"]["corrections"]
                      if c["field"] == "distance_pc")
    assert "1.58" in correction["why"] and "1.52" in correction["why"]


def test_every_reference_has_a_provenance_date():
    _, refs, _ = _data()
    for key, r in refs.items():
        assert v.DATE_RE.fullmatch(r["verified"]), key
        assert r["verify_note"], key


def test_every_enriched_value_has_a_tag_and_unverified_values_are_not_measured():
    objs, refs, enr = _data()
    for oid, e in enr["objects"].items():
        assert e["field_confidence"], oid
        for blk in ("mass", "distance", "spin", "inclination", "redshift"):
            if blk in e and e["field_confidence"][blk] == "measured":
                assert e[blk]["refs"], (oid, blk)


def test_applied_corrections_are_in_the_engine_table():
    objs, _, enr = _data()
    want = {
        "s5-0014-81": {"mass_best_msun": 7.5e9, "mass_lo_msun": 7e9, "mass_hi_msun": 1e10},
        "gro-j1719": {"mass_best_msun": 6.4, "mass_lo_msun": 4.4, "mass_hi_msun": 9.6},
        "grs-1915": {"mass_best_msun": 12.4, "mass_lo_msun": 10.6, "mass_hi_msun": 14.4},
        "ogle-2011-blg-0462": {"mass_best_msun": 7.15, "distance_pc": 1520},
    }
    for oid, cols in want.items():
        for col, val in cols.items():
            assert abs(float(objs[oid][col]) - val) <= 1e-9 * max(1, val), (oid, col)
        assert enr["objects"][oid]["audit"]["status"] == "corrected", oid
        listed = {c["field"] for c in enr["objects"][oid]["audit"]["corrections"]}
        assert set(cols) <= listed, oid


def test_rejects_unknown_reference_and_missing_tag():
    objs, refs, enr = _data()
    e = enr["objects"]["m87-star"]
    e["mass"]["refs"] = ["ref-does-not-exist"]
    assert any("unknown reference" in p for p in _check("m87-star", e, objs, refs))
    e = copy.deepcopy(enr["objects"]["m87-star"])
    e["field_confidence"]["mass"] = "certain"
    assert any("not one of" in p for p in _check("m87-star", e, objs, refs))


def test_rejects_measured_without_reference():
    objs, refs, enr = _data()
    e = enr["objects"]["m87-star"]
    e["mass"]["refs"] = []
    e["field_confidence"]["mass"] = "measured"
    assert any("cites no reference" in p for p in _check("m87-star", e, objs, refs))


def test_rejects_silent_divergence_from_the_engine_table():
    objs, refs, enr = _data()
    e = enr["objects"]["m87-star"]
    e["mass"]["best_msun"] = 5.0e9
    assert any("not a listed correction" in p for p in _check("m87-star", e, objs, refs))
    e["audit"]["corrections"] = [{"field": "mass_best_msun", "old": "6.5e9", "new": "5.0e9",
                                  "why": "test", "evidence_refs": e["mass"]["refs"]}]
    assert not any("not a listed correction" in p for p in _check("m87-star", e, objs, refs))


def test_rejects_out_of_range_numbers():
    objs, refs, enr = _data()
    e = enr["objects"]["cyg-x1"]
    e["spin"]["value"] = 1.4
    assert any("outside -1..1" in p for p in _check("cyg-x1", e, objs, refs))
    e = copy.deepcopy(enr["objects"]["cyg-x1"])
    e["mass"]["err_lo_msun"] = -1
    assert any("non-negative" in p for p in _check("cyg-x1", e, objs, refs))
    inc = next(i for i, x in enr["objects"].items() if "value_deg" in x.get("inclination", {}))
    e = copy.deepcopy(enr["objects"][inc])
    e["inclination"]["value_deg"] = 200
    assert any("outside 0..180" in p for p in _check(inc, e, objs, refs))


def test_candidate_cannot_carry_a_measured_mass():
    objs, refs, enr = _data()
    cand = next(i for i, r in objs.items() if r["confidence"] == "candidate" and i in enr["objects"] and "mass" in enr["objects"][i])
    e = enr["objects"][cand]
    e["field_confidence"]["mass"] = "measured"
    assert any("candidate or disputed" in p for p in _check(cand, e, objs, refs))


def test_text_rules(monkeypatch):
    monkeypatch.setattr(v, "HOST_RE", v.host_pattern(["builder"]))
    objs, refs, enr = _data()
    e = enr["objects"]["m87-star"]
    e["summary"] = "Runs on the builder build host. Second sentence."
    assert any("internal host" in p for p in _check("m87-star", e, objs, refs))
    e["summary"] = "A bright colour. Another sentence."
    assert any("non-US" in p for p in _check("m87-star", e, objs, refs))
    e["summary"] = "A mind-blowing object. Another sentence."
    assert any("hype" in p for p in _check("m87-star", e, objs, refs))
    e["summary"] = "The plural analyses is fine. Another sentence."
    assert not any("non-US" in p for p in _check("m87-star", e, objs, refs))


def test_reference_format_rules():
    problems = []
    good = {"authors": "A", "year": "2020", "journal": "J", "title": "T", "doi": "10.1000/x",
            "arxiv": "2001.00001", "bibcode": "", "verified": "2026-12-13", "verify_note": "n"}
    v.check_ref("k", good, problems)
    assert problems == []
    for patch, needle in (({"doi": "doi:10"}, "malformed DOI"), ({"arxiv": "x"}, "malformed arXiv"),
                          ({"year": "20x"}, "year"), ({"verified": "yesterday"}, "verified"),
                          ({"doi": "", "arxiv": ""}, "needs a DOI"), ({"verify_note": ""}, "verify_note")):
        bad = dict(good, **patch)
        problems = []
        v.check_ref("k", bad, problems)
        assert any(needle in p for p in problems), (patch, problems)


def test_unknown_object_id_is_reported(tmp_path):
    (tmp_path / "data").mkdir()
    for n in ("blackhole-objects.tsv", "blackhole-references.tsv"):
        (tmp_path / "data" / n).write_text((ROOT / "data" / n).read_text(encoding="utf-8"), encoding="utf-8")
    (tmp_path / "data" / "blackhole-enrichment.json").write_text(json.dumps({"objects": {"nope": {}}}), encoding="utf-8")
    problems, _ = v.validate(tmp_path)
    assert any("not in data/blackhole-objects.tsv" in p for p in problems)


def test_enrichment_ids_exist_and_catalog_untouched_columns():
    objs, _, enr = _data()
    assert set(enr["objects"]) <= set(objs)
    header = next(csv.reader((ROOT / "data/blackhole-objects.tsv").open(encoding="utf-8"), delimiter="\t"))
    assert header[:3] == ["id", "name", "group"] and len(header) == 31


def test_upper_limit_remains_a_limit():
    objs, refs, enr = _data()
    obj = copy.deepcopy(enr["objects"]["at2022cmc"])
    assert "best_msun" not in obj["mass"]
    obj["mass"]["best_msun"] = obj["mass"]["upper_limit_msun"]
    assert any("upper limit" in p for p in _check("at2022cmc", obj, objs, refs))


def test_withdrawn_source_does_not_establish_a_measurement():
    objs, refs, enr = _data()
    obj = copy.deepcopy(enr["objects"]["gaia-bh27"])
    obj["refs"] = ["ref-2612.05617"]
    obj["field_confidence"]["summary"] = "measured"
    refs["ref-2612.05617"]["verify_note"] = "Temporarily withdrawn by its authors."
    assert any("withdrawn evidence" in p for p in _check("gaia-bh27", obj, objs, refs))


def test_reviewed_scopes_and_limits_reach_the_data_panel():
    _, _, data = _data()
    objects = data["objects"]
    for oid, suffix in {
        "ngc-6240": "(southern nucleus)",
        "maxi-j1820": "(jet-aligned orbit)",
        "cyg-x3": "(compact object)",
        "gw150914": "(remnant)",
        "gw151226": "(remnant)",
        "gw170104": "(remnant)",
        "gw170608": "(remnant)",
    }.items():
        assert gen.fmt_mass(objects[oid]["mass"]).endswith(suffix)
    assert gen.fmt_mass(objects["gs-1354"]["mass"]) == "> 7.34 Suns"
    for oid, limit in {"cyg-x1": "0.9985", "grs-1915": "0.98"}.items():
        assert gen.fmt_spin(objects[oid]["spin"]) == "a/M > " + limit
    spin = next(f for f in gen.fields_for(objects["4u-1543"]) if f[0] == "SPIN")
    assert spin[1] == "model-dependent" and spin[3] == "contested"


def test_reviewed_historical_sources_and_prose():
    rows, refs, data = _data()
    objects = data["objects"]
    assert not rows["ngc-1277"]["mass_lo_msun"] and not rows["ngc-1277"]["mass_hi_msun"]
    assert "8 million" in rows["ngc-1068"]["caption"]
    assert objects["j0529-4351"]["mass"]["best_msun"] == 17.4e9
    assert "ref-0802.3882" in objects["gx-339-4"]["spin"]["refs"]
    assert "ref-0802.3882" in refs
    assert "12-year orbit" in rows["gaia-bh3"]["caption"]
    assert "when announced" in rows["gaia-bh3"]["class"]
    assert "constellation" not in objects["ogle-2011-blg-0462"]
    assert "Reviewer should decide" not in objects["gw190521"]["audit"]["notes"]
    assert "Gaia astrometric solution" in objects["gaia-bh17"]["science_note"]
    with (ROOT / "data/blackhole-sources.tsv").open(newline="") as f:
        primary = {r["key"]: r for r in csv.DictReader(f, delimiter="\t")}
    assert "ApJ 930, 9" in primary["src-arxiv-2201.13201"]["citation"]
    assert "not peer reviewed" in gen.load_refs(ROOT / "data/blackhole-references.tsv")["ref-2612.05617"]


def test_spin_errors_allow_null_and_documented_statistical_excursions():
    rows, refs, data = _data()
    entry = data["objects"]["lmc-x3"]
    entry["spin"]["err_lo"] = None
    entry["spin"]["err_hi"] = 0.81
    assert not _check("lmc-x3", entry, rows, refs)
    entry["spin"]["value"] = 1.01
    assert any("outside -1..1" in error for error in _check("lmc-x3", entry, rows, refs))


def test_gaia_bh27_exposes_the_unreviewed_fit_and_keeps_withdrawal_context():
    rows, _, data = _data()
    gaia = data["objects"]["gaia-bh27"]
    assert gaia["mass"]["best_msun"] == 8.9
    assert gaia["distance"]["value_pc"] == 129.4
    assert gaia["distance"]["refs"] == ["ref-2612.05617"]
    assert gaia["field_confidence"]["distance"] == "estimated"
    assert "El-Badry" in rows["gaia-bh27"]["distance_method"]
    assert gaia["mass"]["refs"] == ["ref-2612.05617"]
    assert gaia["field_confidence"]["mass"] == "estimated"
    assert "reposted on 2026-12-24" in gaia["science_note"]
    assert rows["gaia-bh27"]["mass_best_msun"] == "8.9"


def test_catalog_formats_and_audit_history_are_documented():
    _, _, data = _data()
    schema = ROOT / data["_schema"]
    assert schema.is_file()
    assert all(name in schema.read_text() for name in
               ("lower_limit_msun", "range_lo_msun", "primary_best_msun", "catalog_checks"))


def test_revised_m33_spin_and_ghz9_spectral_model_are_explicit():
    rows, _, data = _data()
    objects = data["objects"]
    assert rows["m33-x7"]["spin_best"] == ""
    assert "0.84" in objects["m33-x7"]["science_note"]
    assert gen.fmt_spin(objects["m33-x7"]["spin"]) == "a/M = 0.6"
    assert "Gamma = 1.8" in objects["ghz9"]["science_note"]
    assert "softer" in objects["ghz9"]["science_note"]


def test_adopted_4c_redshift_carries_its_provenance():
    _, _, data = _data()
    row = next(row for row in gen.fields_for(data["objects"]["4c-37-11"])
               if row[0] == "REDSHIFT")
    assert row[1] == "z = 0.055"
    assert "adopted" in row[2] and "uncertainty" in row[2]
    assert row[3] == "estimated"
