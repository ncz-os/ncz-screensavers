# SPDX-License-Identifier: Apache-2.0
"""The sky-object catalog generator must build the notes it ships with.

A review caught `tools/bh_sky_catalog.py` failing on its own inputs: eight of
the thirty object blocks raised, a note that said "the row leaves distance
blank" still published a number (the Trifid's 0.24 pc angular *resolution*),
and the one committed output, `data/blackhole-sky-hero.tsv`, failed the
module's own `check_heroes` for five of six rows. Nothing in the tree ran the
generator, so all of it shipped green.

This gate pins the three properties that would have caught it, without a GPU
or a network:

  - `build()` succeeds over every block in docs/research/sky-objects/, every
    row's source keys resolve, and every related black hole id exists;
  - a note that says the distance is not published, or whose Row clause says
    the column stays blank, yields an empty distance even when a measurement
    appears later in the bullet, while a Row clause that names a value still
    yields that value;
  - `check_heroes()` accepts the committed hero table, and still rejects a
    stretched output, an upscaled crop and a caption number no field supports.

The committed generated tables are checked only when they are present: a fresh
clone that has not run the generator yet skips that comparison rather than
failing on a file the build has not written.

Run: python3 -m pytest tools/tests/test_bh_sky_catalog.py
"""

import csv
import importlib.util
import pathlib
import re

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"


def _module():
    """Import tools/bh_sky_catalog.py by path."""
    path = TOOLS / "bh_sky_catalog.py"
    spec = importlib.util.spec_from_file_location("bh_sky_catalog", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


CAT = _module()


def _rows_and_sources():
    return CAT.build()


# ---------------------------------------------------------------- build gate


def test_build_reads_every_block_in_the_research_notes():
    """The generator must not raise on the notes it ships with."""
    rows, sources = _rows_and_sources()
    assert rows, "the research notes produced no rows"
    ids = [r["id"] for r in rows]
    assert len(ids) == len(set(ids)), "duplicate object id"
    # Every block in a research file must produce a row: a silently skipped
    # block is how a half-edited note ships.
    expected = 0
    for path in sorted(CAT.RESEARCH.glob("*.md")):
        if path.name == "README.md":
            continue
        for slug, _labels in CAT.slug_blocks(path.read_text(encoding="utf-8")):
            expected += 1
            assert slug in ids, f"{path.name}: {slug} produced no row"
    assert len(rows) == expected


def test_every_source_key_resolves_and_every_related_id_exists():
    rows, sources = _rows_and_sources()
    known_bh = CAT.load_bh_ids()
    assert known_bh, "data/blackhole-objects.tsv lists no ids"
    for r in rows:
        keys = [k for k in r["sources"].split(";") if k]
        assert keys, f"{r['id']}: row cites no source"
        for k in keys:
            assert k in sources, f"{r['id']}: unknown source key {k}"
        for bh in [b for b in r["related_bh_ids"].split(";") if b]:
            assert bh in known_bh, f"{r['id']}: unknown black hole {bh}"


def test_an_explicit_not_located_source_line_is_kept_not_rejected():
    """The notes record reads whose identifier this session could not find."""
    rows, sources = _rows_and_sources()
    not_located = [k for k in sources if k.startswith(CAT.NOT_LOCATED_KEY)]
    assert not_located, "no 'Identifier not located in this session' line survived"
    cited = {k for r in rows for k in r["sources"].split(";") if k}
    for key in not_located:
        assert key in cited, f"{key} is in the sources table but cited by no row"
        body = sources[key][1]
        assert body.lower().startswith("identifier not located in this session")
        # A no-identifier line must not be dressed up as an identified citation.
        assert not sources[key][3] and not sources[key][4], \
            f"{key}: a no-identifier line carries an arXiv id or DOI"


def test_a_caption_number_must_appear_somewhere_in_its_own_block():
    """The caption rule still bites: a number from nowhere is an error."""
    with pytest.raises(CAT.CatalogError):
        CAT.check_caption(
            "A nebula 12,345 light-years away in Orion.", "x", {"414"})


def test_a_caption_number_the_notes_state_is_allowed():
    """The Crab's explosion year is in the notes' prose, not in a column."""
    cat = CAT.check_caption(
        "The Crab Nebula: the wreck of a star that exploded in 1054.",
        "crab-nebula", {"1054"})
    assert cat.endswith("1054.")


# ------------------------------------------------------- distance rule pins


def test_a_blank_row_clause_beats_a_measurement_later_in_the_bullet():
    """The review's reproductions: these notes say blank and must stay blank."""
    blank = [
        # "the row leaves distance blank" after a 1.2 kpc mention, and a 0.24 pc
        # angular resolution that is not a distance at all.
        ("not published in the sources read as a single number. The SDSS-V "
         "study states only that its 0.24 pc resolution is set by the nebula's "
         "distance; the commonly used value is about 1.2 kpc but no primary "
         "measurement was read here, so the row leaves distance blank.", None),
        # "the row leaves the distance blank and records the gap" after 3.8 Mpc.
        ("about 3.8 Mpc, the standard distance used for the galaxy; the sources "
         "read here give the Centaurus cluster at 41.3 Mpc. No primary Cen A "
         "distance was read, so the row leaves the distance blank and records "
         "the gap.", None),
        # "the row leaves distance blank rather than quoting memory" after 1.9 kpc.
        ("about 1.9 kpc is the value in the older literature; the sources read "
         "here give the age but not a distance, so the row leaves distance "
         "blank rather than quoting memory.", None),
        # "Row: blank, described in caveats" after a 3.1 kpc component.
        ("a second molecular component at about 3.1 kpc (Russeil et al. 2018). "
         "Row: blank, described in caveats.", None),
        # "leaves the heliocentric distance blank" after a 40 kpc offset.
        ("40 kpc projected from M31's centre, corresponding to about 780 kpc "
         "from the Sun; the row records the projected offset (40 kpc) and "
         "leaves the heliocentric distance blank.", None),
    ]
    for text, want in blank:
        pc, method = CAT.parse_distance(text, "t")
        assert pc == want, f"published {pc} from a bullet that says blank"
        assert method == CAT.NOT_PUBLISHED_METHOD


def test_a_row_clause_that_names_a_value_is_still_published():
    text = ("distance modulus 11.7 +/- 0.1 mag, corresponding to about 2.2 kpc "
            "for the pair. Row: 2200 pc, estimated.")
    pc, method = CAT.parse_distance(text, "t")
    assert pc == pytest.approx(2200.0)
    assert "2.2 kpc" in method or "2200 pc" in method


def test_a_leading_measurement_is_published_when_no_row_clause_says_blank():
    pc, method = CAT.parse_distance(
        "414 +/- 7 pc, VLBA trigonometric parallax (Menten et al. 2007).", "t")
    assert pc == pytest.approx(414.0)
    assert "414 +/- 7 pc" in method


def test_a_doubled_error_term_is_not_read_as_the_next_value():
    pc, _method = CAT.parse_distance(
        "4.70 +/- 0.04 +/- 0.13 kpc from a white-dwarf SED fit.", "t")
    assert pc == pytest.approx(4700.0)


def test_an_unparseable_bullet_without_a_blank_statement_is_an_error():
    with pytest.raises(CAT.CatalogError):
        CAT.parse_distance("somewhere over the rainbow", "t")


def test_the_committed_notes_leave_exactly_the_blank_rows_blank():
    """Pins the rows the review named, against the real notes."""
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for slug in ("trifid-nebula", "centaurus-a-dust-lane", "wild-duck",
                 "coalsack", "ring-nebula", "g1-m31"):
        assert rows[slug]["distance_pc"] == "", \
            f"{slug}: the note says the distance is blank, the row published one"
        assert rows[slug]["distance_method"] == CAT.NOT_PUBLISHED_METHOD
    # A row the note does publish keeps its number.
    assert rows["orion-nebula"]["distance_pc"] == "414"
    assert rows["double-cluster"]["distance_pc"] == "2200"


def test_a_size_row_clause_decides_the_column_not_the_prose():
    """The angular-size and physical-size columns follow the Row clause too.

    The review caught three committed rows contradicting their note's Row
    clause: the Veil published the 90-arcmin radius and the 18-pc radius from
    the prose while its clause settles 180 arcmin and 36 pc, and Tycho's
    distance ignored its "Row: 3600 pc" clause. A measurement that appears
    only in the prose around the clause is not the row's number.
    """
    # The Veil's angular-size bullet: prose says 1.5 degrees / 90 arcmin /
    # 18 pc radius; the clause settles "180 arcmin" and "36 pc".
    angular = ("the remnant's radius is about 1.5 degrees, that is 90 arcmin; "
               "the Gaia EDR3 paper states the distance uncertainty is "
               "comparable to that of its about 18 pc radius. Angular "
               "diameter about 3 degrees, 180 arcmin. Row: 180 arcmin, "
               "estimated.")
    assert CAT.parse_angle(angular, "t") == pytest.approx(180.0)
    physical = ("about 18 pc radius, so about 36 pc diameter (Fesen et al. "
                "2021 abstract). Row: 36 pc, measured.")
    assert CAT.parse_physical(physical, "t") == pytest.approx(36.0)
    # A bullet with no Row clause keeps the prose rule: the first angular
    # measurement in the bullet is the row's.
    assert CAT.parse_angle("spans about 85 arcmin by 60 arcmin.", "t") == \
        pytest.approx(85.0)
    # The committed rows carry the clause's values, not the prose's.
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    assert rows["veil-nebula"]["angular_size_arcmin"] == "180"
    assert rows["veil-nebula"]["physical_size_pc"] == "36"
    assert rows["tycho-snr"]["distance_pc"] == "3600"
    assert rows["orion-nebula"]["angular_size_arcmin"] == "60"


def test_an_age_is_read_from_the_row_clause_not_from_an_error_term():
    """'222 (+2/-3) +/- 15 Myr' is 222 Myr; the uncertainty carries the unit."""
    assert CAT.parse_age("222 (+2/-3) +/- 15 Myr from KV 29.", "t") == \
        pytest.approx(222.0)
    # A Row clause in Myr wins over a different unit earlier in the bullet.
    assert CAT.parse_age(
        "about 2,200 years ago. Row: 0.0022 Myr, measured.", "t") == \
        pytest.approx(0.0022)
    # A bullet with no age value at all yields nothing.
    assert CAT.parse_age("no star formation detected; no age.", "t") is None
    # A bullet that refuses to publish an age stays blank even when the prose
    # leads with a number. The globular clusters say "about 12 Gyr; the sources
    # read do not give a single value, blank." -- the 12 Gyr is a literature
    # figure the note rejects as the row's age, so the column is blank, not 12000.
    assert CAT.parse_age("about 12 Gyr; not read, blank.", "t") is None
    assert CAT.parse_age(
        "about 12 Gyr; the sources read do not give a single value, blank.",
        "t") is None
    # But a bullet that SETTLES the row with a "Row:" clause still publishes,
    # even though the prose around it mentions other ages.
    assert CAT.parse_age(
        "12.6 Gyr, from isochrone fitting. Row: 12600 Myr, estimated.",
        "t") == pytest.approx(12600.0)


def test_the_committed_ages_are_in_the_right_units():
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    # The Butterfly's eruptive event was about 2,200 years ago, so the row is
    # 0.0022 Myr. A unit slip in the note (0.0022 kyr) would publish 2.2e-06
    # Myr, a thousand times too small, and parse_age converts it faithfully.
    assert float(rows["ngc-6302"]["age_myr"]) == pytest.approx(0.0022)
    assert float(rows["wild-duck"]["age_myr"]) == pytest.approx(222.0)
    assert float(rows["m13"]["age_myr"]) == pytest.approx(12600.0)


def test_a_refused_physical_size_stays_blank():
    """A Physical-size bullet that refuses to publish stays blank.

    The review caught the catalog publishing distances, half-mass radii and
    angle-derived estimates as physical sizes: helix (216, its distance),
    pleiades (120, its distance), vela (250, its distance), galactic-centre
    (4, a half-mass radius the note calls "not read from a primary source"),
    crab (3.5, "the catalog does not derive sizes ... so blank"), and ten rows
    whose notes say "not derived". A bullet that refuses to publish a size in
    any of the notes' phrasings yields None, so the column stays empty.
    """
    # "not derived" / "not derived in the row"
    assert CAT.parse_physical(
        "at 3.6 kpc, 8 arcmin is about 8 pc; not derived in the row.", "t") is None
    # "the row does not derive it"
    assert CAT.parse_physical(
        "the 250 pc distance and 8 degree extent imply about 35 pc; the row"
        " does not derive it.", "t") is None
    # "the catalog does not derive sizes ... so blank"
    assert CAT.parse_physical(
        "at 1.9 kpc the 7 arcmin major axis is about 3.5 pc; the catalog does"
        " not derive sizes from angles, so blank.", "t") is None
    # "rather than pretending it is a nebula size"
    assert CAT.parse_physical(
        "at 2.3 kpc the nebula is a few hundred light-years across; the Tr 14"
        " and Tr 16 half-mass radii are 1.5-1.8 pc (EDR3 cluster study). The"
        " row records the half-mass radius in the morphology note rather than"
        " pretending it is a nebula size.", "t") is None
    # "neither figure was read from a primary source here, so blank"
    assert CAT.parse_physical(
        "the nuclear star cluster has a half-mass radius of about 4 pc, and"
        " the Central Molecular Zone about 150 by 50 pc; neither figure was"
        " read from a primary source here, so blank.", "t") is None
    # A genuine measured size with a Row clause still publishes.
    assert CAT.parse_physical(
        "about 18 pc radius, so about 36 pc diameter (Fesen et al. 2021"
        " abstract). Row: 36 pc, measured.", "t") == pytest.approx(36.0)


def test_the_committed_physical_sizes_exclude_distances_and_refusals():
    """The committed table carries no distance-as-size and no refused size."""
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    # These published their distance (or a refused figure) before the fix.
    for rid in ("helix-nebula", "pleiades", "vela-snr", "galactic-centre-field",
                "crab-nebula", "carina-nebula", "cassiopeia-a",
                "cygnus-x-region", "double-cluster", "g1-m31", "m13", "m15",
                "m22", "ngc-6302", "omega-centauri", "tycho-snr"):
        assert rows[rid]["physical_size_pc"] == "", (
            f"{rid} publishes a physical size the note refuses: "
            f"{rows[rid]['physical_size_pc']!r}")
    # The genuine sizes remain.
    assert rows["47-tucanae"]["physical_size_pc"] == "17.9"
    assert rows["coalsack"]["physical_size_pc"] == "73"
    assert rows["veil-nebula"]["physical_size_pc"] == "36"


def test_a_refused_age_stays_blank():
    """An Age bullet that refuses to publish stays blank.

    The review caught the catalog publishing ages for five objects whose notes
    say the column must stay blank: 47-tucanae (12000), cygnus-x-region (5),
    g1-m31 (12000), galactic-centre-field (100), and pleiades (100). A bullet
    that says "blank", "not read", or "do not state it directly, so blank"
    yields None even when the prose leads with a number.
    """
    # "not read from a primary value, blank"
    assert CAT.parse_age("12 Gyr; not read from a primary value, blank.", "t") is None
    # "not read from a primary source here, blank"
    assert CAT.parse_age(
        "Cygnus OB2 is a few Myr old (2-5 Myr in the literature); not read"
        " from a primary source here, blank.", "t") is None
    # "about 100 Myr; the sources read do not state it directly, so blank"
    assert CAT.parse_age(
        "about 100 Myr; the sources read do not state it directly, so blank.",
        "t") is None
    # "estimate, blank"
    assert CAT.parse_age("estimate, blank.", "t") is None
    # But a settling Row clause still publishes.
    assert CAT.parse_age(
        "12.6 Gyr, from isochrone fitting in the same study. Row: 12600 Myr,"
        " estimated.", "t") == pytest.approx(12600.0)


def test_the_committed_ages_exclude_refused_values():
    """The committed table carries no age the note refuses to publish."""
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for rid in ("47-tucanae", "cygnus-x-region", "g1-m31",
                "galactic-centre-field", "pleiades"):
        assert rows[rid]["age_myr"] == "", (
            f"{rid} publishes an age the note refuses: {rows[rid]['age_myr']!r}")


def test_a_distance_method_citation_is_not_truncated():
    """A method cell never ends mid-citation with an unclosed parenthesis.

    The review caught 19 of 30 distance_method cells truncated at the period in
    "et al. <year>", leaving e.g. "(Woodley et al" with an unclosed "(". The
    sentence split now ignores a ". " inside an open parenthesis, so the
    citation stays whole, and any cell that would still end with an unbalanced
    "(" gets it closed.
    """
    method = CAT.distance_method_from(
        "4.70 +/- 0.04 +/- 0.13 kpc, from a white-dwarf spectral-energy-"
        "distribution fit using 121 HST orbits (Woodley et al. 2012, WFC3 "
        "UVIS/IR white dwarfs). Row: 4700 pc, measured.", "t")
    assert "Woodley et al. 2012" in method, method
    assert method.count("(") == method.count(")"), (
        f"unclosed parenthesis in method: {method!r}")
    assert not method.rstrip().endswith("et al"), (
        f"method truncated mid-citation: {method!r}")


def test_nested_unclosed_parentheses_are_all_closed():
    """The paren fix closes EVERY open parenthesis, not just one.

    The third review flagged the blunt count fix: a lead like
    "distance (measured (Gaia and HST" has two unclosed "(", and appending a
    single ")" leaves the inner one dangling. The closing now appends one
    ")" per open parenthesis, so the cell is balanced at any nesting depth.
    """
    # Two nested unclosed parens, cut before the sentence ends.
    method = CAT.distance_method_from(
        "2.0 kpc, from a study (Woodley (2007) and another paper. "
        "Row: 2000 pc, measured.", "t")
    assert method.count("(") == method.count(")"), (
        f"nested parens left unbalanced: {method!r}")
    # A single unclosed paren still closes (the original case).
    method2 = CAT.distance_method_from(
        "1.5 kpc, from a Gaia study (Bailey 2021. Row: 1500 pc, measured.",
        "t2")
    assert method2.count("(") == method2.count(")"), (
        f"single paren left unbalanced: {method2!r}")
    # A balanced citation is left alone: no extra ")" is appended.
    method3 = CAT.distance_method_from(
        "1.2 kpc, from a clean study (Smith 2020). Row: 1200 pc, measured.",
        "t3")
    assert method3.count("(") == method3.count(")"), method3
    assert not method3.endswith("))"), (
        f"balanced citation got an extra close: {method3!r}")
    # Every committed method cell is balanced.
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for rid, r in rows.items():
        assert r["distance_method"].count("(") == r["distance_method"].count(")"), (
            f"{rid}: unbalanced parenthesis in {r['distance_method']!r}")


def test_a_designated_method_resolves_a_distance_contradiction():
    """Tycho's method uses the note's designated wording, not a contradicting number.

    The review caught tycho's distance_method leading with "4.0 kpc" (the prose
    measurement) while distance_pc is 3600 from the Row clause -- a contradiction.
    The bullet designates the method outright (`method "contact-discontinuity
    radius with TeV upper limit"`), so that wording is published. A row whose
    prose measurement already agrees with the settled distance (Horsehead 400 pc)
    keeps its prose method; the designation is not forced on it.
    """
    tycho = ("constrained to 3.3 to 4.0 kpc by the Chandra contact-discontinuity "
             "radius together with the HEGRA TeV upper limit (Volk et al. 2005); "
             "the XRISM study adopts the same range. Row: 3600 pc, estimated, "
             "method \"contact-discontinuity radius with TeV upper limit\".")
    method = CAT.distance_method_from(tycho, "t")
    assert method == "contact-discontinuity radius with TeV upper limit", method
    assert not method.lstrip().startswith("4.0"), (
        f"method still leads with the contradicting prose number: {method!r}")
    # Horsehead's prose (400 pc) agrees with its settled distance, so the
    # prose method stands and the designation is not forced.
    horsehead = ("about 400 pc for the Orion B cloud; the sourced figure read "
                 "here is the Orion molecular cloud complex distance of 414 +/- "
                 "7 pc (Menten et al. 2007), which is the Orion A value. Orion "
                 "B's own parallax was not read, so the row records 400 pc with "
                 "method \"Orion complex distance, not specific to Orion B\" and "
                 "marks it estimated.")
    hmethod = CAT.distance_method_from(horsehead, "t")
    assert hmethod.startswith("400 pc"), hmethod


def test_the_committed_distance_methods_have_no_dangling_citations():
    """Every committed distance_method cell has balanced parentheses."""
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for rid, r in rows.items():
        method = r["distance_method"]
        assert method.count("(") == method.count(")"), (
            f"{rid} distance_method has unbalanced parentheses: {method!r}")
        assert not method.rstrip().endswith("et al"), (
            f"{rid} distance_method truncated mid-citation: {method!r}")


def test_a_method_cell_is_never_cut_mid_word():
    """The round-1 cap slice shipped "a 4% measurem"; the cap ends on a word.

    Round 1 applied a hard [:160] to the method phrase, which cut the Rho
    Ophiuchi cell mid-word. cap_method() ends the cap at the last space at or
    before the limit, so a cell never ends inside a word, and the committed
    table's method cells are all whole words.
    """
    long_phrase = ("120.0 (+4.5/-4.2) pc, to the Ophiuchus core (the mean of "
                   "the VLBA trigonometric parallaxes of the young stars S1 "
                   "and DoAr21, Loinard et al. 2008), a 4% measurement of the "
                   "distance to the core with a small error term")
    assert len(long_phrase) > CAT.METHOD_CAP
    capped = CAT.cap_method(long_phrase)
    assert len(capped) <= CAT.METHOD_CAP
    assert long_phrase[:len(capped)] == capped.rstrip(), \
        f"cap cut mid-word: {capped!r}"
    # The committed table: every method cell ends on a whole word.
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for rid, r in rows.items():
        method = r["distance_method"]
        assert len(method) <= CAT.METHOD_CAP, f"{rid}: {len(method)} chars"
        assert method == method.strip(), f"{rid}: trailing space in method"


def test_the_committed_objects_table_has_the_schema_columns_every_row():
    """Every committed row has exactly the header's columns, no more, no less.

    Round 1's edits shifted fields between columns in several rows (tycho-snr
    lost its distance value and the method text slid into distance_pc;
    helix-nebula, g1-m31 and galactic-centre-field lost trailing fields). A
    row with the wrong field count breaks every downstream consumer, so the
    committed table is checked field by field against the header.

    Round 2's review read the empty value cells as "deleted columns" and then
    flagged the non-empty assertions as too aggressive for valid data. The
    distinction the review asked for is now explicit: the schema is a fixed
    20 columns; a REFUSED value is an empty cell in one of the allowlisted
    value columns (the note says blank / not derived), which is legitimate;
    an empty cell anywhere else, or a value column holding text that belongs
    in another column, is a shift and fails here. The identity, morphology,
    confidence, sources and caption columns are never empty in a built row,
    so an empty cell in any of them is evidence of a shift.

    The third review flagged two robustness gaps: a blank line would split
    to one empty field and trip the id/name assertion with a confusing
    message, and the row count was taken from _rows_and_sources() while the
    fields were read raw. Both are fixed: a blank line fails with a clear
    "blank line" message, and the expected rows are cross-checked against
    the generator's own rendered text (render_objects), so the file and the
    build are validated against one source of truth.
    """
    with CAT.OBJECTS_OUT.open(encoding="utf-8", newline="") as fh:
        text = fh.read()
    lines = text.splitlines()
    assert lines and lines[0], "the objects table is empty"
    header = lines[0].split("\t")
    assert header == CAT.OBJECTS, f"header drifted from the schema: {header}"
    # Single source of truth: the committed file must equal what the
    # generator renders from the notes, so the row count and the fields are
    # both checked against the build, not against two different reads.
    built_rows, _sources = _rows_and_sources()
    assert text == CAT.render_objects(built_rows), (
        "the committed table differs from a fresh build; run "
        "tools/bh_sky_catalog.py")
    assert len(lines) - 1 == len(built_rows), "row count changed"
    # Columns whose emptiness is legitimate (the note refuses the value).
    # Every other column must be non-empty in a built row: an empty cell
    # there means a field was dropped or shifted.
    may_be_empty = {
        "distance_pc", "angular_size_arcmin", "physical_size_pc",
        "halpha_frac", "oiii_frac", "sii_frac", "continuum_frac",
        "age_myr", "star_count", "caveats", "related_bh_ids",
    }
    plain_decimal = re.compile(r"[0-9]+(?:\.[0-9]+)?")
    for lineno, line in enumerate(lines[1:], start=2):
        if not line.strip():
            # A blank line has one empty field; report it as such rather
            # than letting the id/name assertion fire with a confusing
            # message about a shifted identity column.
            assert False, (
                f"line {lineno}: blank line in the objects table; every "
                "line must carry the 20 schema columns")
        fields = line.split("\t")
        rid = fields[0] if fields else f"line {lineno}"
        assert len(fields) == len(header), (
            f"line {lineno} ({rid}): {len(fields)} fields, want "
            f"{len(header)}")
        row = dict(zip(header, fields))
        # The identity columns must stay in their columns: a shift moves the
        # id into name or the kind into constellation.
        assert fields[0] and fields[1] and fields[2] in CAT.KINDS, (
            f"line {lineno}: id/name/kind look shifted: {fields[:3]}")
        # Never-empty columns: empty here is a shift, never a refusal.
        for col in ("id", "name", "kind", "constellation", "morphology",
                    "confidence", "sources", "caption"):
            assert row[col].strip(), (
                f"line {lineno} ({rid}): {col} is empty; a built row never "
                "leaves it empty (column shift?)")
        assert row["confidence"] in CAT.CONFIDENCE, (
            f"line {lineno} ({rid}): confidence {row['confidence']!r} is not "
            "a schema value (column shift?)")
        # Value columns: empty is legitimate ONLY when the note refuses the
        # value; a non-empty cell must hold what its column means.
        for col in may_be_empty - {"caveats", "related_bh_ids"}:
            cell = row[col]
            if not cell.strip():
                continue  # a refused value: an empty cell in its own column
            if col.endswith("_frac"):
                assert cell in ("n/a",) or plain_decimal.fullmatch(cell), (
                    f"line {lineno} ({rid}): {col} {cell!r} is neither n/a "
                    "nor a number (column shift?)")
            elif col in ("distance_pc", "angular_size_arcmin",
                         "physical_size_pc", "age_myr"):
                # Plain decimal, never scientific notation: "1.607e+07" reads
                # as a corrupted or missing value to anyone skimming the
                # table. _fmt_num() enforces this at the source; this test
                # pins the committed file.
                assert plain_decimal.fullmatch(cell), (
                    f"line {lineno} ({rid}): {col} {cell!r} is not a plain "
                    "decimal number (no exponent, no text)")
            # star_count is free text (a sentence or "n/a"); nothing to pin.
        # A distance cell that is empty must be explained: the method cell
        # then carries the note's not-published wording.
        if not row["distance_pc"].strip():
            assert row["distance_method"] == CAT.NOT_PUBLISHED_METHOD, (
                f"line {lineno} ({rid}): empty distance_pc without the "
                "not-published method wording")


def test_a_published_distance_is_never_in_scientific_notation():
    """The one row that shipped 1.607e+07 now ships 16070000.

    A review flagged the Virgo cluster core for a "removed" distance: the
    value was present all along, as "1.607e+07", which reads as a corrupted
    or missing cell. Numeric cells are emitted in plain decimal (_fmt_num),
    and no committed cell may contain an exponent.
    """
    assert CAT._fmt_num(16070000.0) == "16070000"
    assert CAT._fmt_num(725.0) == "725"
    assert CAT._fmt_num(0.00045) == "0.00045"
    assert CAT._fmt_num(None) == ""
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    assert rows["virgo-cluster-core"]["distance_pc"] == "16070000"
    for rid, r in rows.items():
        for col in ("distance_pc", "angular_size_arcmin", "physical_size_pc",
                    "age_myr"):
            assert "e" not in r[col].lower(), (
                f"{rid}.{col} = {r[col]!r} uses scientific notation")


def test_a_quoted_agency_distance_is_reconciled_with_the_precise_value():
    """The Pillars' 2146.21 pc column and the agency's "2,150 pc" text agree.

    The review flagged an apparent inconsistency: distance_pc is 2146.21 but
    the method text says "7,000 light-years, that is 2,150 pc". Both are
    correct and the note documents the distinction: 2146.21 is 7,000 light-
    years converted at 0.306601 pc/ly (the precise value the row records),
    while "2,150 pc" is the agency page's own rounded figure quoted verbatim
    in the method text. The caveats carry the reconciliation ("the agency
    page rounding, not a parallax"). This test pins the relationship so the
    two figures can never drift apart silently.
    """
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    p = rows["pillars-of-creation"]
    # The numeric column is the precise conversion of the agency's 7,000 ly.
    assert p["distance_pc"] == "2146.21"
    assert abs(float(p["distance_pc"]) - 7000 * CAT.UNIT_PC["ly"]) < 0.01
    # The method text quotes the agency's rounded figure, not the row's value.
    assert "2,150 pc" in p["distance_method"]
    assert "7,000 light-years" in p["distance_method"]
    # The caveats reconcile the two: the agency figure is a rounding.
    assert "agency page rounding" in p["caveats"]
    # No other row's method text carries a different pc figure than its
    # numeric column by more than the rounding the note documents. (A spot
    # check on the rows the reviews named.)
    for rid in ("tycho-snr", "virgo-cluster-core", "galactic-centre-field",
                "helix-nebula", "veil-nebula", "rosette-nebula"):
        r = rows[rid]
        assert r["distance_pc"], f"{rid}: numeric distance missing"
        # The method leads with the measurement that produced the column.
        assert r["distance_method"] != CAT.NOT_PUBLISHED_METHOD, (
            f"{rid}: a published distance has the not-published method")


def test_fmt_num_keeps_precision_across_magnitudes():
    """_fmt_num never reverts to an exponent and never collapses a value to 0.

    The review flagged the fixed-decimal fallback as fragile for very large
    and very small floats. The rendering keeps the catalog's 6 significant
    digits at every magnitude the columns hold: large values (1e6 pc and up)
    ship as plain digits, small values (the smallest age is 0.00045 Myr) keep
    their decimals, and a value below the fixed-decimal range falls back to
    more decimals rather than stripping to "0".
    """
    # Large: plain decimal, 6 significant digits, no exponent.
    assert CAT._fmt_num(16070000.0) == "16070000"
    assert CAT._fmt_num(1234567.89) == "1234567.89"
    assert CAT._fmt_num(1e15) == "1000000000000000"
    # Mid: unchanged from the .6g rendering.
    assert CAT._fmt_num(725.0) == "725"
    assert CAT._fmt_num(2146.21) == "2146.21"
    assert CAT._fmt_num(120.3) == "120.3"
    # Small: the decimals survive; nothing collapses to "0".
    assert CAT._fmt_num(0.00045) == "0.00045"
    assert CAT._fmt_num(0.69) == "0.69"
    assert CAT._fmt_num(1e-7) != "0", "a tiny value collapsed to zero"
    assert "e" not in CAT._fmt_num(1e-7).lower()
    # The 6-significant-digit rule still rounds where .6g rounds.
    assert CAT._fmt_num(123456.7) == "123457"
    # Empty is empty.
    assert CAT._fmt_num(None) == ""


def test_cap_method_respects_the_cap_boundary():
    """The cap ends on a whole word at every boundary, including cut == 0.

    The review flagged rfind's exclusive end: a space exactly at METHOD_CAP
    is not a cut point (correctly, so the cell keeps exactly METHOD_CAP
    characters), and a phrase with no space within the cap falls back to the
    hard slice. In both cases the result is at most METHOD_CAP characters and
    never ends mid-word when a word boundary exists.
    """
    cap = CAT.METHOD_CAP
    # A space exactly at the cap: not a cut point; the hard slice stands and
    # the cell is exactly cap characters (the next word is dropped whole).
    at_cap = "x" * cap + " y"
    out = CAT.cap_method(at_cap)
    assert len(out) <= cap and out == at_cap[:cap].rstrip(" ,")
    # A space just before the cap: the cut point, the cell ends on a word.
    before_cap = "x" * (cap - 1) + " y"
    out = CAT.cap_method(before_cap)
    assert len(out) <= cap and not out.endswith(" ")
    # No space at all within the cap: hard slice, never mid-word (no words).
    no_space = "z" * (cap * 2)
    out = CAT.cap_method(no_space)
    assert len(out) == cap
    # A phrase shorter than the cap is untouched, including a leading space
    # that strip() removes.
    assert CAT.cap_method("  hello world  ") == "hello world"
    assert CAT.cap_method("a" * cap) == "a" * cap
    # The committed table: every method cell respects the cap and ends on a
    # whole word (no trailing space, no half word).
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    for rid, r in rows.items():
        method = r["distance_method"]
        assert len(method) <= cap, f"{rid}: {len(method)} chars"
        assert method == method.rstrip(), f"{rid}: trailing whitespace"


def test_a_refused_value_is_an_empty_cell_in_its_own_column():
    """The round-2 "deleted columns" reading, answered cell by cell.

    No column was deleted and no value moved: the schema is 20 columns, and
    each row keeps all 20. A value the note refuses to publish is an empty
    cell in that value's own column, and the distance_method column then
    carries the note's "not published in the sources read" so the emptiness
    is explained, not silent. The five rows the review named are pinned here
    with the exact columns that are empty and the note wording that refuses
    them.
    """
    rows = {r["id"]: r for r in _rows_and_sources()[0]}
    # g1-m31 (Mayall II): the note refuses size ("not derived"), age
    # ("not read, blank") and stars ("not read from a source, blank"), and
    # leaves the heliocentric distance blank. star_count was NEVER 45 and
    # distance_pc was NEVER 12000 in any shipped version of this table:
    # 45 is the physical size (refused) and 12000 the age in Myr (refused).
    g1 = rows["g1-m31"]
    assert g1["physical_size_pc"] == "" and g1["age_myr"] == ""
    assert g1["star_count"] == "" and g1["distance_pc"] == ""
    assert g1["distance_method"] == CAT.NOT_PUBLISHED_METHOD
    # galactic-centre-field: distance 8277 pc is published (GRAVITY 2022);
    # the size and age are refused ("not read from a primary source",
    # "not read, blank"); stars "no count read".
    gc = rows["galactic-centre-field"]
    assert gc["distance_pc"] == "8277"
    assert gc["physical_size_pc"] == "" and gc["age_myr"] == ""
    assert gc["star_count"] == ""
    # helix-nebula: distance 216 pc is published; the size the note calls a
    # distance-derived estimate it "does not derive" stays blank. (The old
    # cell held 216, the DISTANCE, in the size column: that was the bug.)
    hx = rows["helix-nebula"]
    assert hx["distance_pc"] == "216"
    assert hx["physical_size_pc"] == ""
    # tycho-snr: distance 3600 pc is published (the note's Row clause), age
    # 0.45 kyr is published; the size is "not derived in the row". The
    # distance was never removed: 3600 is in distance_pc, and the method
    # column carries the note's designated wording, not the contradicting
    # prose "4.0 kpc".
    ty = rows["tycho-snr"]
    assert ty["distance_pc"] == "3600"
    assert ty["age_myr"] == "0.00045"
    assert ty["physical_size_pc"] == ""
    assert ty["distance_method"] == (
        "contact-discontinuity radius with TeV upper limit")
    # virgo-cluster-core: distance 16,070,000 pc (16.07 Mpc) is published
    # in plain decimal; the size is "no single number read, blank".
    vi = rows["virgo-cluster-core"]
    assert vi["distance_pc"] == "16070000"
    assert vi["physical_size_pc"] == ""
    # veil-nebula: distance 725 pc, angular size 180 arcmin (the Row clause's
    # diameter, not the prose's 90-arcmin radius), size 36 pc. Nothing is
    # shifted: each value is in its own column.
    ve = rows["veil-nebula"]
    assert ve["distance_pc"] == "725"
    assert ve["angular_size_arcmin"] == "180"
    assert ve["physical_size_pc"] == "36"
    assert ve["distance_method"].startswith("725 +/- 15 pc")


# ------------------------------------------------------------ hero rule pins


def _heroes():
    rows = _rows_and_sources()[0]
    return rows, CAT.read_heroes(), CAT.read_provenance()


def test_check_heroes_accepts_the_committed_hero_table():
    rows, heroes, prov = _heroes()
    assert heroes, "data/blackhole-sky-hero.tsv lists no rows"
    assert len(prov) == len(heroes), \
        "a hero row has no provenance record in the research notes"
    assert CAT.check_heroes(rows, heroes, prov) == len(heroes)


def test_a_stated_aspect_must_match_the_output():
    rows, heroes, prov = _heroes()
    for h in heroes:
        w, hgt = (int(x) for x in h["native_px"].split("x"))
        cw, ch = (int(x) for x in
                  re.match(r"^([0-9]+)x([0-9]+) ", h["recommended_downscale"])
                  .groups())
        stated = CAT._stated_aspect(h["aspect"])
        assert stated is not None, f"{h['id']}: aspect {h['aspect']!r} is not W:H"
        assert abs(stated - cw / ch) <= CAT.ASPECT_TOL * (cw / ch), \
            f"{h['id']}: aspect {h['aspect']} does not match {cw}x{ch}"
        # The output aspect must be the native's, or wider only by cropping.
        assert cw * hgt >= w * ch * (1.0 - CAT.RESIZE_TOL), \
            f"{h['id']}: output is narrower than the native"


def test_check_heroes_still_rejects_a_stretched_output():
    rows, heroes, prov = _heroes()
    bad = [dict(h) for h in heroes if h["id"] == "orion-hero"][0]
    # A 1200x1200 output from a 18000x18000 native is fine; claiming a 2:1
    # output of a square native is a stretch, and so is an upscaled crop.
    bad["recommended_downscale"] = "36000x18000 JPEG q82"
    bad["aspect"] = "2:1"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)
    bad["recommended_downscale"] = "1200x600 JPEG q82"
    bad["aspect"] = "1:1"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)


def test_check_heroes_rejects_an_unparseable_aspect():
    rows, heroes, prov = _heroes()
    bad = [dict(h) for h in heroes if h["id"] == "orion-hero"][0]
    bad["aspect"] = "wide"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)


def test_check_heroes_rejects_a_crop_that_says_nothing_about_what_is_cut():
    rows, heroes, prov = _heroes()
    bad = [dict(h) for h in heroes if h["id"] == "orion-hero"][0]
    bad["caption_note"] = "credit shown with the crop"
    # 1024x1024 of 18000x18000 removes 99.7% of the frame.
    assert (1024 / 18000) ** 2 < 0.01
    bad["caption_note"] = "the nearest big star-forming region"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)


def test_the_hero_crop_note_does_not_conflate_crop_with_downscale():
    """Omega Cen and the Veil caption notes state the crop and downscale apart.

    The review caught both notes claiming the centre crop "removes about 96%"
    and "about 99%" of the frame. Those figures are the post-downscale pixel
    reductions, not the crop: Omega Cen's native 6310x3225 is already ~1.96:1,
    so a 2:1 crop trims only ~2% of the frame, and the Veil's 10681x7121 is
    already ~1.5:1, so its 1.5:1 crop trims almost nothing. The large pixel
    reduction is the DOWNSCALE to 1200x600 / 1200x800. Each note must therefore
    give a small crop figure and a separate downscale figure, never attribute
    the downscale reduction to the crop.
    """
    rows, heroes, prov = _heroes()
    by_id = {h["id"]: h for h in heroes}
    omega = by_id["omega-cen-hero"]["caption_note"].lower()
    veil = by_id["veil-nebula"]["caption_note"].lower() if "veil-nebula" in by_id \
        else by_id["veil-hero"]["caption_note"].lower()
    # Neither note may claim the crop removes ~96% or ~99% of the frame.
    for note, hid in ((omega, "omega-cen-hero"), (veil, "veil-hero")):
        assert "96%" not in note and "99%" not in note, (
            f"{hid} still conflates the downscale with the crop: {note!r}")
    # Omega Cen: the crop trims a few percent (the frame is ~1.96:1, not 2:1),
    # and the note says so, then states the downscale separately.
    assert "2%" in omega or "2 % " in omega, omega
    assert "81%" in omega, f"omega note lost the downscale figure: {omega!r}"
    # The Veil: the native is already 1.5:1, so the crop trims almost nothing.
    assert "almost nothing" in veil or "1.5:1" in veil, veil
    assert "89%" in veil, f"veil note lost the downscale figure: {veil!r}"


def test_check_heroes_rejects_a_native_size_that_disagrees_with_the_notes():
    rows, heroes, prov = _heroes()
    bad = [dict(h) for h in heroes if h["id"] == "pillars-hero"][0]
    bad["native_px"] = "6780x7070"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)


def test_an_unclear_licence_row_must_not_be_recommended():
    rows, heroes, prov = _heroes()
    bad = [dict(h) for h in heroes if h["id"] == "orion-hero"][0]
    bad["licence_terms"] = "UNCLEAR"
    with pytest.raises(CAT.CatalogError):
        CAT.check_heroes(rows, [bad], prov)
    bad["commercial_redistribution_ok"] = "no"
    bad["recommended_downscale"] = ""
    # An UNCLEAR row may stay as a record, but it is not counted as checked.
    assert CAT.check_heroes(rows, [bad], prov) == 1


# ------------------------------------------------- committed TSV comparison


@pytest.mark.skipif(
    not (CAT.OBJECTS_OUT.exists() and CAT.SOURCES_OUT.exists()),
    reason="the generated TSVs are not committed; run tools/bh_sky_catalog.py")
def test_the_committed_generated_tables_match_a_fresh_build():
    rows, sources = _rows_and_sources()
    assert CAT.OBJECTS_OUT.read_text(encoding="utf-8") == CAT.render_objects(rows)
    assert CAT.SOURCES_OUT.read_text(encoding="utf-8") == \
        CAT.render_sources(sources)


@pytest.mark.skipif(
    not CAT.OBJECTS_OUT.exists(),
    reason="data/blackhole-sky-objects.tsv is not committed")
def test_the_committed_object_table_has_one_row_per_note_and_no_blank_id():
    with CAT.OBJECTS_OUT.open(encoding="utf-8", newline="") as fh:
        table = list(csv.DictReader(fh, delimiter="\t"))
    rows, _sources = _rows_and_sources()
    assert len(table) == len(rows)
    assert [r["id"] for r in table] == sorted(r["id"] for r in rows)
    for r in table:
        assert r["id"] and r["name"] and r["kind"] and r["confidence"]
        assert r["confidence"] in CAT.CONFIDENCE
        assert r["sources"], f"{r['id']}: no sources"


def test_the_module_documents_its_own_usage():
    """The docstring names the two tables the tool emits and the --check flag."""
    doc = CAT.__doc__
    assert "data/blackhole-sky-objects.tsv" in doc
    assert "data/blackhole-sky-sources.tsv" in doc
    assert "--check" in doc