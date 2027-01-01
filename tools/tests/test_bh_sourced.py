"""No catalog object shows a mass or distance without a source entry."""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import bh_objects_gen as gen
import bh_screens_gen as screens
import bh_sourced


def test_every_shown_mass_and_distance_has_a_source():
    data = screens.build()
    for row in screens.read_tsv(screens.OBJECTS):
        sheet = data["sheets"][gen.preset_id(row["id"])]
        for figure in sheet["figures"]:
            if figure["key"] in ("mass", "distance"):
                assert figure.get("cite") or sheet["sources"], (
                    row["id"],
                    figure["key"],
                )
        for key in ("mass_best_msun", "mass_lo_msun", "mass_hi_msun", "distance_pc"):
            assert not row[key] or row["sources"], (row["id"], key)


def test_every_estimate_is_complete_and_names_a_catalog_object():
    ids = {r["id"] for r in screens.read_tsv(screens.OBJECTS)}
    for row in bh_sourced.read(bh_sourced.ESTIMATES):
        assert row["object_id"] in ids, row
        assert row["quantity"] in ("mass", "distance"), row
        assert row["unit"] == {"mass": "Msun", "distance": "pc"}[row["quantity"]], row
        assert row["kind"] in ("measured", "model", "limit", "historical"), row
        assert row["secondary"] in ("0", "1"), row
        for key in ("authors", "year", "ref", "url", "quote"):
            assert row[key], (row["object_id"], key)
        assert row["url"].startswith("https://"), row
        numbers = [float(row[k]) for k in ("value", "lo", "hi") if row[k]]
        assert numbers and all(n > 0 for n in numbers), row


def test_articles_are_short_https_quotations():
    ids = {r["id"] for r in screens.read_tsv(screens.OBJECTS)}
    for row in bh_sourced.read(bh_sourced.ARTICLES):
        assert not row["object_id"] or row["object_id"] in ids, row
        assert row["url"].startswith("https://"), row
        assert row["title"] and row["outlet"], row
        assert len(row["excerpt"].split()) <= 30, row
        host = row["url"].split("/")[2]
        link_only = any(
            host == h or host.endswith("." + h) for h in bh_sourced.LINK_ONLY_HOSTS
        )
        assert link_only == (not row["excerpt"]), row


def test_every_source_has_a_link():
    for key, source in screens.build()["sources"].items():
        assert source["url"].startswith("https://"), key


def test_summaries_are_marked_as_ours():
    for row in bh_sourced.read(bh_sourced.ESTIMATES):
        if row["quote"].startswith("Summary, not a quotation."):
            assert row["note"], (row["object_id"], row["ref"])


def test_every_quotation_names_its_object():
    objects = {r["id"]: r for r in screens.read_tsv(screens.OBJECTS)}
    for row in bh_sourced.read(bh_sourced.ARTICLES):
        if row["excerpt"] and row["object_id"]:
            assert bh_sourced.names_object(row["excerpt"], objects[row["object_id"]]), (
                row
            )


def test_historical_masses_are_only_listed_as_history():
    rows = bh_sourced.by_object(bh_sourced.read(bh_sourced.ESTIMATES))
    assert not bh_sourced.mass_line(rows["mwc-656"])
    assert all(r["kind"] == "historical" for r in rows["mwc-656"] if r["quantity"] == "mass")
    projected = next(r for r in rows["gs-1354"]
                     if r["ref"] == "arXiv:astro-ph/0408331" and r["quantity"] == "mass")
    assert projected["kind"] == "limit" and projected["lo"] == "7.34" and not projected["value"]
