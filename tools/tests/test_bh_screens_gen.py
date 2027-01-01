# SPDX-License-Identifier: Apache-2.0
"""The data screens: one source for the apps and the desktop panel."""

import json
import pytest
import subprocess
import sys
import shutil
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bh_screens_gen as screens

DATA = screens.build()


def test_outputs_are_current():
    for path, text in screens.outputs().items():
        assert path.read_text(encoding="utf-8") == text, (
            f"run tools/bh_screens_gen.py: {path}"
        )


def test_every_scene_of_the_engine_has_a_sheet():
    header = (ROOT / "src" / "blackhole_scenes.h").read_text(encoding="utf-8")
    for scene, sheet in DATA["scenes"].items():
        # The apps' own scenes: their Credits film, and two engine scenes side by side.
        assert scene in ("traveler", "birth-and-burst") or f'"{scene}"' in header, scene
        assert sheet in DATA["sheets"]


def test_sheet_shape():
    for sid, sheet in DATA["sheets"].items():
        assert sheet["title"] and sheet["summary"], sid
        assert sheet["confidence"] in screens.CONFIDENCE, sid
        for f in sheet["figures"]:
            assert f["confidence"] in screens.CONFIDENCE, (sid, f["key"])
            if "value" in f:
                assert isinstance(f["value"], (int, float)), (sid, f["key"])
            else:
                assert "lo" in f and "hi" in f, (sid, f["key"])
        for key in sheet["sources"] + [
            c for f in sheet["figures"] for c in f.get("cite", [])
        ]:
            assert key in DATA["sources"], (sid, key)


def test_notes_keep_every_sentence_and_invent_none():
    enrich = json.loads(screens.ENRICH.read_text(encoding="utf-8"))["objects"]
    for oid, extra in enrich.items():
        note = extra.get("science_note", "")
        got = [s for section in screens.headed(note) for s in section["items"]]
        assert sorted(got) == sorted(screens.sentences(note)), oid
        assert " ".join(screens.sentences(note)) == " ".join(note.split()), oid


def test_sentences_do_not_break_at_abbreviations():
    assert screens.sentences("Seen by J. Smith et al. 2019. A second one.") == [
        "Seen by J. Smith et al. 2019.",
        "A second one.",
    ]


def test_panel_pages_fit_the_panel():
    header = screens.OUT_H.read_text(encoding="utf-8")
    pages = re.findall(
        r'^    \{"(?:[^"\\]|\\.)*", "((?:[^"\\]|\\.)*)"\},$', header, re.MULTILINE
    )
    assert pages
    assert max(len(p.encode().decode("unicode_escape")) for p in pages) < 640


def test_birth_scene_titles():
    assert DATA["sheets"]["birth-collapse"]["title"] == "Black Hole Birth: Collapse"
    assert (
        DATA["sheets"]["birth-neutron"]["title"]
        == "Black Hole Birth: Neutron Star Merger"
    )


def test_object_titles_keep_their_parentheses_closed():
    for key, sheet in json.loads((ROOT / "apple/Resources/blackhole-screens.json").read_text())["sheets"].items():
        title = sheet["title"]
        assert title.count("(") == title.count(")"), (key, title)


def test_catalog_additions_are_sourced():
    extra = json.loads(screens.EXTRA.read_text(encoding="utf-8"))
    for pid, more in extra["sheets"].items():
        assert more["sources"], pid
        for key in more["sources"]:
            assert key in DATA["sources"], (pid, key)
        for figure in more.get("figures", []):
            assert figure["cite"], (pid, figure["key"])


def test_if_it_were_here_numbers_match_the_c_code(tmp_path):
    lum = screens.bh_ifhere
    objects = lum.load()["objects"]
    ton, sgr = lum.lsun_of(objects["ton-618"]), lum.lsun_of(objects["sgr-a-star"])
    assert 3.7e14 < ton < 3.8e14
    assert 125 < sgr < 135
    assert round(lum.apparent(ton, 10), 1) == -31.7
    assert lum.apparent(ton, lum.GALACTIC_CENTER_PC) < -12.74  # over the full Moon
    assert lum.apparent(sgr, lum.GALACTIC_CENTER_PC) > 6
    assert objects["gaia-bh1"]["dark"]
    text = " ".join(
        s for k in DATA["sheets"]["gaia-bh1"]["sections"] for s in k["items"]
    )
    assert "No light from the hole itself" in text
    cc = shutil.which("cc")
    if not cc:
        return
    probe = tmp_path / "probe.c"
    probe.write_text(
        '#include <stdio.h>\n#include "bh_ifhere.h"\n'
        "int main(void){\n"
        'const bh_luminosity *t=bhif_find("ton-618");\n'
        'bhif_glare q=bhif_glare_of("ton-618"),s=bhif_glare_of("sgr-a-star"),'
        'd=bhif_glare_of("gaia-bh1"),n=bhif_glare_of("cyg-x1");\n'
        'printf("%.6f %.6g %d %d %d %d",bhif_apparent(t->lsun,10.),'
        "bhif_suns_at(t->lsun,8277.),q.exposure>s.exposure&&s.exposure>d.exposure,"
        "q.bloom>s.bloom&&s.bloom>d.bloom,q.exposure>2.5f&&q.exposure<3.f&&q.bloom<1.7f&&q.core>2.f&&q.core<2.6f&&s.core==1.f,"
        "n.exposure==1.f&&n.bloom==1.f);return 0;}\n"
    )
    exe = tmp_path / "probe"
    subprocess.run(
        [cc, "-I", str(ROOT / "src"), str(probe), "-o", str(exe), "-lm"], check=True
    )
    m, suns, brighter, blooms, capped, neutral = (
        subprocess.check_output([str(exe)], text=True).split()
    )
    assert float(m) == pytest.approx(lum.apparent(ton, 10), abs=1e-3)
    assert float(suns) == pytest.approx(lum.suns_at(ton, 8277), rel=1e-4)
    assert (brighter, blooms, capped, neutral) == ("1", "1", "1", "1")


def test_whatif_table_uses_the_same_luminosity():
    subprocess.run(
        [sys.executable, str(ROOT / "tools/bh_whatif_gen.py"), "--check"], check=True
    )


def test_effects_on_earth_lines_are_sourced():
    def card(pid):
        sheet = DATA["sheets"][pid]
        items = [
            i
            for s in sheet["sections"]
            if s["heading"] == "If it were here"
            for i in s["items"]
        ]
        return " ".join(items), sheet["sources"]

    text, sources = card("grb")
    assert "6,500 light years" in text and "lum:thomas-2005" in sources
    merger, refs = card("birth-neutron")
    assert "ozone worldwide" in merger and "Two studies" in merger
    assert {"lum:melott-2011", "lum:perkins-2024"} <= set(refs)
    assert "26 light years" in card("core-collapse")[0]
    assert "1.6 light years" in card("magnetar")[0]
    text, sources = card("ton-618")
    assert "within about 3,000 light years" in text and "1,100" in text
    assert "lum:sippy-2024" in sources
    assert "From Earth, 27,000 light years" in card("sagittarius-a-star")[0]
    assert not card("type-ia")[0]
    for pid in screens.bh_ifhere.load()["effects"]:
        assert DATA["sheets"][pid]["sections"][-1]["heading"] != "If it were here"


def said(sheet, line):
    """The line as it stands beside the sheet's own figures."""
    lum = screens.bh_ifhere
    one = {"figures": sheet["figures"], "sections": [{"heading": "If it were here", "items": [line]}]}
    lum.reconcile({"one": one})
    return one["sections"][0]["items"][0]


def test_no_sheet_denies_a_mass_or_a_width_it_shows():
    lum = screens.bh_ifhere
    limits = 0
    for pid, sheet in DATA["sheets"].items():
        keys = {f["key"] for f in sheet.get("figures", ())}
        text = " ".join(x for s in sheet["sections"] if s["heading"] == "If it were here" for x in s["items"])
        if "mass" in keys:
            assert lum.UNMEASURED_SIZE not in text and lum.UNMEASURED_WIDTH not in text, pid
            limits += "not firmly measured" in text
        else:
            assert "not firmly measured" not in text, pid
        if "horizon" in keys:
            assert "no horizon size is given" not in text, pid
    assert limits >= 20


def test_if_here_lines_of_every_catalog_object():
    """Size first, then pull and light, computed from the catalog; an object too
    big for the Sun's place is never put there."""
    lum = screens.bh_ifhere
    data = lum.load()
    rows = screens.read_tsv(screens.OBJECTS)
    assert len(rows) > 190
    for row in rows:
        entry = data["objects"].get(row["id"])
        sheet = DATA["sheets"][screens.ALIASES.get(row["id"], row["id"])]
        items = next(s["items"] for s in sheet["sections"]
                     if s["heading"] == "If it were here")
        text = " ".join(items)
        n = lum.numbers(row, entry)
        assert items[0] == said(sheet, lum.size_line(n)), row["id"]
        assert not re.search(r"from (scaled|fitted|measured|based|added)\b", text), row["id"]
        assert "None" not in text and "nan " not in text, row["id"]
        if n["fits"] is False:
            assert "could not be put where the Sun is" in items[0], row["id"]
            assert "Put where the Sun is" not in text and "Its pull" not in text, row["id"]
        if n["fits"]:
            assert "Its pull would be" in text, row["id"]
        if not n["mass"]:
            assert ("unknown" in items[0] or "not confirmed" in items[0]
                    or "not firmly measured" in items[0]), row["id"]
        if n["lsun"]:
            assert n["sunlight_au"] == pytest.approx(n["lsun"] ** 0.5)
            assert lum.far(n["sunlight_au"]) in text and lum.far(n["plus10_au"]) in text, row["id"]
        else:
            assert "For Earth to get today" not in text, row["id"]


def test_the_giant_quasar_figures():
    lum = screens.bh_ifhere
    row = next(r for r in screens.read_tsv(screens.OBJECTS) if r["id"] == "smss-j2157")
    n = lum.numbers(row, lum.load()["objects"]["smss-j2157"])
    assert n["radius_au"] == pytest.approx(671, rel=0.005)
    assert n["radius_au"] / 30.07 == pytest.approx(22.3, rel=0.01)
    assert n["sunlight_au"] == pytest.approx(2.04e7, rel=0.01)
    assert n["sunlight_au"] / lum.AU_PER_LY == pytest.approx(323, rel=0.01)


def test_how_wide_every_object_would_look_from_the_suns_light():
    """With a light figure: how wide from where it gives the Sun's light. Without
    one, or without a mass: said to be unknown, never made up."""
    lum = screens.bh_ifhere
    data = lum.load()
    lit = dark = 0
    for row in screens.read_tsv(screens.OBJECTS):
        sheet = DATA["sheets"][screens.ALIASES.get(row["id"], row["id"])]
        text = " ".join(next(s["items"] for s in sheet["sections"]
                             if s["heading"] == "If it were here"))
        n = lum.numbers(row, data["objects"].get(row["id"]))
        if not n["mass"] and not n["not_a_hole"]:
            keys = {f["key"] for f in sheet["figures"]}
            assert ("How wide it would look is not worked out here" if "mass" in keys
                    else "How wide it would look is unknown") in text, row["id"]
        if not n["mass"] or n["not_a_hole"]:
            assert "as wide as the full Moon" not in text, row["id"]
        if n["lsun"]:
            lit += 1
            assert "today's sunlight from" in text, row["id"]
            assert not n["radius_au"] or "From that distance" in text, row["id"]
        else:
            dark += 1
            assert "From that distance" not in text, row["id"]
            assert ("no light figure" in text
                    or "no sunlight distance" in text), row["id"]
    assert lit >= 10 and dark > 100


@pytest.mark.parametrize("oid, au, moons", [
    ("ton-618", 306 * 63241.077, 1 / 68),
    ("m87-star", 26600, 1.05),
])
def test_widths_from_the_suns_light(oid, au, moons):
    lum = screens.bh_ifhere
    row = next(r for r in screens.read_tsv(screens.OBJECTS) if r["id"] == oid)
    n = lum.numbers(row, lum.load()["objects"][oid])
    assert n["sunlight_au"] == pytest.approx(au, rel=0.01)
    assert lum.moons(2 * n["radius_au"], n["sunlight_au"]) == pytest.approx(moons, rel=0.02)


def test_diagrams_are_to_scale_and_only_from_known_figures():
    lum = screens.bh_ifhere
    data = lum.load()
    rows = list(screens.read_tsv(screens.OBJECTS))

    def drawn(oid):
        sheet = DATA["sheets"][screens.ALIASES.get(oid, oid)]
        section = next(s for s in sheet["sections"] if s["heading"] == "If it were here")
        return {d["id"]: d for d in section.get("diagrams", [])}

    for row in rows:
        n = lum.numbers(row, data["objects"].get(row["id"]))
        d = drawn(row["id"])
        assert ("sky" in d) == bool(n["radius_au"] and n["sunlight_au"]), row["id"]
        assert ("unknown" in d) == (not n["mass"] and not n["not_a_hole"]), row["id"]
        for diagram in d.values():
            for c in diagram["circles"]:
                assert c["r"] >= 0 and c["x"] - c["r"] >= 0 and c["x"] + c["r"] <= 1, row["id"]
                assert c["y"] - c["r"] >= 0 and c["y"] + c["r"] <= 0.5, row["id"]
        if "sky" in d:
            moon, shadow, horizon = (c["r"] for c in d["sky"]["circles"])
            across = 2 * n["radius_au"]
            assert horizon / moon == pytest.approx(lum.moons(across, n["sunlight_au"]), rel=1e-2), row["id"]
            assert shadow / horizon == pytest.approx(lum.SHADOW, rel=1e-2), row["id"]
        if "orbits" in d:
            hole, neptune, earth, _sun = (c["r"] for c in d["orbits"]["circles"])
            assert hole / earth == pytest.approx(n["radius_au"], rel=1e-2), row["id"]
            assert neptune / earth == pytest.approx(30.07, rel=1e-2), row["id"]
    assert set(drawn("ton-618")) == {"sky", "orbits"}
    assert set(drawn("gaia-bh1")) == {"sky"}


def test_every_object_sheet_is_the_one_the_readouts_name():
    """The panel looks a sheet up by the drawn object's preset; its title must
    be the name the on-screen readouts print for that preset."""
    data = screens.build()
    names = {}
    for header in ("blackhole_objects.h", "blackhole_objects_gen.h",
                   "bh_exotic_binaries_objects.h", "bh_exotic_bursts_objects.h"):
        text = (screens.ROOT / "src" / header).read_text(encoding="utf-8")
        names.update(re.findall(
            r'\.preset\s*=\s*"([^"]+)",\s*\.name\s*=\s*"((?:[^"\\]|\\.)*)"', text))
    assert len(names) > 190
    for preset, name in names.items():
        sheet_id = data["aliases"].get(preset, preset)
        title = data["sheets"][sheet_id]["title"]
        assert title == name.replace('\\"', '"'), preset


def test_the_app_panel_asks_for_the_drawn_object():
    app = screens.ROOT / "ports/ios/app"
    panel = (app / "DataPanel.swift").read_text(encoding="utf-8")
    model = (app / "EngineModel.swift").read_text(encoding="utf-8")
    assert "EngineModel.shared.dataSheet" in panel
    assert "sheet(preset: drawnObject," in model


def test_every_figure_carries_a_source():
    data = screens.build()
    for sheet_id, sheet in data["sheets"].items():
        for f in sheet["figures"]:
            assert f.get("cite"), (sheet_id, f["key"])
    phoenix = {f["key"]: f for f in data["sheets"]["phoenix-a"]["figures"]}
    assert (phoenix["mass"]["lo"], phoenix["mass"]["hi"]) == (6e9, 100e9)
    assert phoenix["mass"]["confidence"] == "disputed"
    assert len(phoenix["mass"]["cite"]) == 2


def test_a_limit_is_not_an_estimate():
    rows = [{"quantity": "mass", "kind": "limit", "value": "", "lo": "", "hi": "6000", "year": "2025"},
            {"quantity": "mass", "kind": "measured", "value": "47000", "lo": "", "hi": "", "year": "2017"},
            {"quantity": "mass", "kind": "model", "value": "40000", "lo": "", "hi": "", "year": "2015"}]
    assert screens.bh_sourced.span(screens.bh_sourced.stated(rows)) == [47000.0, 40000.0]
    assert screens.bh_sourced.mass_line(rows) == "estimates 4e+04-4.7e+04"


def test_one_estimate_keeps_its_value_and_bounds():
    row = {"value": "5.8", "lo": "3.4", "hi": "8.8", "kind": "measured", "ref": "x",
           "authors": "A", "year": "2023", "url": "https://example.org/x"}
    f = screens.estimate_figure("mass", "Mass estimate", "Msun", [row], "inferred", {}, {})
    assert (f["value"], f["lo"], f["hi"]) == (5.8, 3.4, 8.8)


def test_mass_scope_and_evidence():
    def figures(key):
        return {f["key"]: f for f in DATA["sheets"][key]["figures"]}

    pair = figures("4c-37-11")
    assert pair["mass"]["role"] == "total"
    assert not {"horizon", "shadow"} & pair.keys()
    assert figures("gw150914")["mass"]["role"] == "remnant"
    event = figures("gw230529")
    assert [event[k]["role"] for k in ("mass", "secondary_mass", "total_mass")] == [
        "primary", "secondary", "total"
    ]
    for key in ("mwc-656", "gaia-bh27"):
        assert not {"mass", "horizon", "shadow"} & figures(key).keys()
    assert "distance" not in figures("gaia-bh27")
    hlx = figures("hlx-1")
    assert hlx["mass"]["qualifier"] == "at least" and "lo" not in hlx["mass"]
    assert hlx["mass_spectrum"]["interval"] == "90%"
    assert hlx["mass_spectrum"]["cite"] != hlx["mass"]["cite"]
    assert DATA["sheets"]["m87-star"]["summarySources"][0].endswith("ab1141")
    assert len(figures("maxi-j1348-630")["mass"]["cite"]) == 3
    inc = figures("xte-j1650")["inclination"]
    assert (inc["axis"], inc["bound"], inc["qualifier"]) == ("orbital", "lower", "at least")
    assert figures("grs-1915")["inclination"]["axis"] == "jet"
    assert figures("xray-binary")["mass_bh"]["confidence"] == figures("cygnus-x-1")["mass"]["confidence"]
    assert figures("precessing-jets")["distance"]["confidence"] == figures("ss-433")["distance"]["confidence"]


def test_burst_timelines_follow_the_event():
    for kind, event in (("short", "grb-170817a"), ("long", "grb-221009a")):
        sheet = DATA["sheets"]["grb-" + kind]
        assert kind in sheet["summary"]
        assert sheet["phases"] == DATA["sheets"][event]["phases"]
        titles = {p["title"] for p in sheet["phases"]}
        assert ("Merger" in titles) == (kind == "short")
        assert ("A stripped star" in titles) == (kind == "long")


def test_scene_figures_reach_both_outputs():
    header = screens.OUT_H.read_text()
    sheets = json.loads(screens.OUT_JSON.read_text())["sheets"]
    for sid in set(json.loads(screens.SCREENS.read_text())["sheets"]) | {"grb-long", "grb-short"}:
        figs = sheets[sid]["figures"]
        if not figs:
            continue
        table = re.search(r'^    \{"' + re.escape(sid) + r'", .*?, (bh_screen_figures_\d+), \d+\},$', header, re.M)
        assert table, sid
        rows = header.split(table[1] + "[] = {\n", 1)[1].split("};", 1)[0].splitlines()
        assert len(rows) == len(figs), sid
        for row, f in zip(rows, figs):
            assert row.startswith("    {" + screens.c_text(f["label"].upper()) + ", "), (sid, f["key"])
            assert len(screens.gen.one_line(f["label"].upper()).encode()) < 64
            assert len(screens.figure_text(f).encode()) < 96
    assert "6.5 +/- 0.7 billion Suns" in header
    assert "1 to 3 Suns" in header and "5 to 10 s" in header


def test_distances_and_separate_studies():
    cyg = {f["key"]: f for f in DATA["sheets"]["cygnus-a"]["figures"]}
    assert "redshift" in cyg and cyg["distance"]["label"] == "Transverse comoving distance"
    assert cyg["distance"]["value"] == 261e6 and len(cyg["distance"]["cite"]) == 1
    swift = DATA["sheets"]["swift-j1910-2-0546"]
    distance = next(f for f in swift["figures"] if f["key"] == "distance")
    assert distance["qualifier"] == "extent of separate estimates"
    assert len(distance["cite"]) == 2
    assert {(float(r["lo"]), float(r["hi"])) for r in swift["estimates"] if r["quantity"] == "distance"} == {
        (2800, 4000), (4500, 20800)
    }


def test_phase_identifiers_are_unique_and_emitted():
    engine = "\n".join((ROOT / "src" / name).read_text() for name in (
        "gles3_blackhole.c", "bh_exotic_binaries.h", "bh_exotic_bursts.h", "bh_exotic_collapse.h", "bh_compact.h",
        "bh_grb_far.h"
    ))
    for sid, sheet in DATA["sheets"].items():
        seen = set()
        for phase in sheet["phases"]:
            assert phase["ids"], sid
            for key in phase["ids"]:
                assert key not in seen and f'"{key}"' in engine, (sid, key)
                seen.add(key)
    assert DATA["sheets"]["xray-binary"]["phases"][0]["ids"] == ["orbit-day"]
    assert DATA["sheets"]["precessing-jets"]["phases"][0]["ids"] == ["jet-day"]


def test_a_quasar_seen_long_ago_is_said_to_be_dark_now():
    row = {"class": "quasar (radio-loud, hyperluminous)", "redshift": "2.219"}
    then = screens.bh_ifhere.as_it_was(row)
    assert then[0] == "You see it as it was. Today it is probably dark."
    assert "10.8 billion years" in then[1] or "11 billion years" in then[1]
    assert screens.bh_ifhere.as_it_was({**row, "redshift": "0.056"}) == []
    assert screens.bh_ifhere.as_it_was({**row, "class": "radio galaxy"}) == []
    data = DATA
    sheet = data["sheets"]["ton-618"]
    assert sheet["sections"][0]["heading"] == "As it was"
    assert data["sources"]["lum:king-2016"]["url"] == "https://arxiv.org/abs/1511.08502"
    assert set(screens.bh_ifhere.AS_IT_WAS) <= set(sheet["sources"])
    assert "lum:shemmer-2004" in sheet["sources"]
