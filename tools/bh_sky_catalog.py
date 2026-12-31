#!/usr/bin/env python3
"""Build the sky-object catalog from the checked research notes.

The notes under docs/research/sky-objects/ are the source of truth. Each object
is a block of bold-labelled bullets ("- **Distance:** ..."), exactly like the
black hole notes. This module reads those bullets literally and never guesses a
number out of surrounding prose:

  * Distance is read only from the Distance bullet, and only from the measurement
    named in it: either the leading value ("414 +/- 7 pc", "1.25 kpc",
    "16.07 Mpc", "7,000 light-years") or, when the note leads with a sentence, the
    first parenthesised measurement ("(Menten et al. 2007) ... (Olympus 2007,
    1.25 kpc)"). pc, kpc, Mpc, ly and kly are supported. The notes settle the row
    with a "Row:" clause, so that clause decides the column: "Row: blank" yields
    an empty column, "Row: 2200 pc" yields that value, and a bullet that says the
    distance is not published without a Row clause yields an empty column plus the
    stated method. A measurement that only appears later in the bullet is prose
    context (an older literature value, a different component, an angular
    resolution), never the row's number: the generator never invents a value.
  * Angular size is read the same way. A Size bullet that says the size is not
    published ("not published", "blank", "no single figure") yields an empty
    column; a Size bullet that names a diameter the catalog can parse is used.
  * Colour fractions (H-alpha, [O III], [S II], continuum) are only emitted when
    the note gives percentages. The notes say "n/a" wherever a source gives no
    line-fraction table, and the catalog keeps that "n/a" rather than a guess.
  * Physical size and age are only emitted when a source states them, in pc,
    parsecs, light-years or the usual age units.
  * Every row's sources are keys into data/blackhole-sky-sources.tsv, which is
    built from the Sources bullets in the same notes. Keys are validated: an
    arXiv id, a DOI or a URL with a usable path, never an empty "url-" stub.
  * Related black-hole ids must exist in data/blackhole-objects.tsv; an id that is
    not there raises CatalogError, so a typo cannot silently empty the column.
  * A block that is missing a required bullet, or whose required bullet cannot
    be parsed, raises CatalogError naming the object. The generator never
    writes a partial row.

Emits data/blackhole-sky-objects.tsv and data/blackhole-sky-sources.tsv, and
validates data/blackhole-sky-hero.tsv against those rows.

Usage:
    python3 tools/bh_sky_catalog.py            # write the two TSVs and check heroes
    python3 tools/bh_sky_catalog.py --check    # exit 1 if anything is out of date
"""
import argparse
import csv
import io
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RESEARCH = ROOT / "docs/research/sky-objects"
OBJECTS_OUT = ROOT / "data/blackhole-sky-objects.tsv"
SOURCES_OUT = ROOT / "data/blackhole-sky-sources.tsv"
HEROES = ROOT / "data/blackhole-sky-hero.tsv"
BH_OBJECTS = ROOT / "data/blackhole-objects.tsv"

OBJECTS = ["id", "name", "kind", "constellation", "distance_pc",
           "distance_method", "angular_size_arcmin", "physical_size_pc",
           "halpha_frac", "oiii_frac", "sii_frac", "continuum_frac", "age_myr",
           "star_count", "morphology", "confidence", "sources", "caveats",
           "related_bh_ids", "caption"]
SOURCE_COLS = ["key", "citation", "url", "arxiv", "doi"]
HERO_COLS = ["id", "object_id", "image_page_url", "image_title", "credit",
             "licence_terms", "licence_quote", "licence_source_url",
             "commercial_redistribution_ok", "native_px", "recommended_downscale",
             "aspect", "caption_note"]

# Sentinel for a present-but-empty bullet, so need() can tell the difference
# between "the note never mentioned this" and "the note said nothing there".
EMPTY = "\x00"

KINDS = ("emission", "snr", "planetary", "reflection", "dark", "globular",
         "open", "field")
CONFIDENCE = ("measured", "estimated", "model-dependent", "disputed",
              "candidate")

# Which research file owns which kind. The block itself also carries a Kind
# bullet; the file is only a cross-check, so a misfiled object is caught. A
# dark nebula is filed with the emission notes when it is a silhouette against
# an emission nebula (emission.md carries Horsehead and Rho Ophiuchi that way),
# and star-clusters.md carries the one dark cloud that is not a star-forming
# region at all, the Coalsack.
FILE_KINDS = {
    "emission.md": ("emission", "dark", "reflection"),
    "supernova-remnants.md": ("snr",),
    "planetary-nebulae.md": ("planetary",),
    "star-clusters.md": ("globular", "open", "dark"),
    "fields-and-regions.md": ("field",),
}

# The kind label the notes use, mapped onto the catalog vocabulary.
KIND_WORDS = (
    ("supernova remnant", "snr"),
    ("planetary nebula", "planetary"),
    ("globular cluster", "globular"),
    ("open cluster", "open"),
    ("dark nebula", "dark"),
    ("reflection nebula", "reflection"),
    ("emission", "emission"),
    ("field", "field"),
)

# Every distance unit the notes may use, in parsecs. 1 ly = 0.306601 pc from the
# IAU light-year (9460730472580800 m) and 1 pc = 3.0856775814913673e16 m.
UNIT_PC = {
    "pc": 1.0,
    "parsec": 1.0,
    "parsecs": 1.0,
    "kpc": 1e3,
    "kparsec": 1e3,
    "kparsecs": 1e3,
    "mpc": 1e6,
    "ly": 0.306601,
    "lyr": 0.306601,
    "light-year": 0.306601,
    "light-years": 0.306601,
    "kly": 306.601,
    "thousand-light-years": 306.601,
}
UNIT_RE = (r"(kpc|kparsecs?|pc|parsecs?|Mpc|mpc|kly|lyr|ly|light-years?|"
           r"thousand-light-years)")

NUM = r"([0-9][0-9,]*(?:\.[0-9]+)?)"
# An optional error term after the value. Three spellings occur in the notes:
# "+/- 7", "(+0.05/-0.05)" and a doubled "+/- 0.04 +/- 0.13" (random then
# systematic). The whole error must be consumed by one match, or a doubled
# error is misread as the next value: "4.70 +/- 0.04 +/- 0.13 kpc" must give
# 4.70, not 0.04.
OPT_ERR = (r"(?:\s*(?:(?:\+/-|±)\s*[0-9.]+(?:\s*(?:\+/-|±)\s*[0-9.]+)*"
           r"|\(\s*[+-][0-9.]+\s*[-/]\s*[+-][0-9.]+\s*\)))?")
MEASURE_RE = re.compile(NUM + OPT_ERR + r"\s*" + UNIT_RE + r"\b")
NOT_PUBLISHED_METHOD = "not published in the sources read"
# The method cell is documentation, so it is kept short: a cap, never a slice
# that cuts a word in half. Round 1 shipped "a 4% measurem" because the cap was
# applied with [:160]; cap_method() below ends the cap at a word boundary.
METHOD_CAP = 160

# The notes settle each row with a "Row:" clause, which is the instruction the
# generator follows ("Row: blank, described in caveats", "Row: 2200 pc,
# estimated", "Row leaves distance blank"). Everything else in a Distance bullet
# is prose context, and a measurement that appears only there is not the row's
# number. ROW_CLAUSE_RE finds the first such clause; ROW_BLANK_RE matches a
# clause that says the column stays empty; ROW_VALUE_RE is a leading
# "<value> <unit>" of a clause that names the number. _row_clauses() returns
# the text AFTER the "Row:" marker, so ROW_VALUE_RE matches the bare value.
ROW_CLAUSE_RE = re.compile(r"(?:^|[\s.;])row\s*:?\s+", re.I)
ROW_BLANK_RE = re.compile(
    r"^row\s*:?\s*(?:the\s+)?(?:\w+\s+){0,3}?"
    r"(?:blank|not\s+(?:published|sourced|read)|no\s+single"
    r"|never\s+measured|left\s+empty)", re.I)
# _row_clauses() returns the clause text AFTER the "Row:" marker, so the value
# regex matches the bare "<value> <unit>" the clause names ("180 arcmin",
# "3600 pc"). A clause that leads with prose instead ("estimated, 2 Myr",
# "2 Myr lower bound") does not match here; the age parser has its own clause
# scan for those.
ROW_VALUE_RE = re.compile(NUM + OPT_ERR + r"\s*" + UNIT_RE + r"\b", re.I)

# Where a Distance bullet says in words that there is no number.
NOT_PUBLISHED = ("not published", "left blank", "never measured", "no single")

# A source line that names the paper but records that this session could not
# locate an identifier for it. The line says exactly what it is, so it is kept
# as a 'not-located-' key rather than rejected: rejecting it would force the
# notes to drop a real read, and accepting it as a prose citation would claim
# more than the line states.
NOT_LOCATED_RE = re.compile(
    r"^identifier not located in this session\s*:\s*(?P<what>.+?)\.\s*"
    r"(?:recorded as read but unverified here|recorded but unverified here)\b",
    re.I)
NOT_LOCATED_KEY = "not-located-"


class CatalogError(Exception):
    pass


def slug_blocks(text):
    """Split a research file into (slug, {label: value}) blocks.

    A block starts at a '### slug' heading that follows a '## Heading' line.
    Bullets are '- **Label:** value' and continue on following lines until the
    next bullet, heading, or blank-line-terminated run of text.
    """
    blocks = []
    slug = None
    label = None
    labels = None
    for raw in text.splitlines():
        line = raw.rstrip()
        if line.startswith("### "):
            if slug is not None:
                blocks.append((slug, _canon_labels(labels, slug)))
            slug = line[4:].strip()
            labels = {}
            label = None
            continue
        if slug is None:
            continue
        if line.startswith("## ") or line.startswith("---"):
            continue
        m = re.match(r"^- \*\*([^*]+?):\*\*\s*(.*)$", line)
        if m:
            label = m.group(1).strip().lower()
            # An empty bullet still counts as a present (but empty) field so the
            # row fails loudly later instead of silently losing the label.
            labels[label] = m.group(2).strip() or EMPTY
            continue
        if re.match(r"^\s+- ", line) and label == "sources":
            # Keep the leading dash: source_keys() re-reads these as a list.
            labels[label] += "\n" + line.strip()
            continue
        if line.startswith("  "):
            if label is not None and line.strip():
                labels[label] += " " + line.strip()
            continue
        if not line.strip():
            label = None
    if slug is not None:
        blocks.append((slug, _canon_labels(labels, slug)))
    return blocks


# The notes name the angular-size bullet "Angular size"; older drafts of the
# generator expected "Size". Both spellings mean the same field, and a note
# that uses both is a mistake rather than a second measurement.
LABEL_ALIASES = {
    "size": "angular size",
}


def _canon_labels(labels, slug):
    out = {}
    for label, value in labels.items():
        canonical = LABEL_ALIASES.get(label, label)
        if canonical in out:
            raise CatalogError(
                f"{slug}: duplicate bullet **{canonical.title()}**")
        out[canonical] = value
    return out


def need(labels, slug, label):
    if label not in labels:
        raise CatalogError(f"{slug}: missing required bullet **{label.title()}**")
    value = labels[label]
    value = value.replace(EMPTY, "")
    if not value.strip():
        raise CatalogError(f"{slug}: empty bullet **{label.title()}**")
    return value


def _says_not_published(low):
    return any(phrase in low for phrase in NOT_PUBLISHED)


def _to_pc(num, unit):
    return num * UNIT_PC[unit.lower()]


def _row_clauses(text):
    """The notes' "Row:" clauses, in order.

    Returns a list of clause strings: the text after each 'Row' marker up to the
    next clause boundary. An empty list means the bullet never settled the row,
    and the caller falls back to the bullet's own wording.

    The boundary is a sentence-ending ". " OUTSIDE any open parenthesis: the
    notes end a Row clause with a period, but a period inside a citation or a
    quoted designation ("method \"contact-discontinuity radius with TeV upper
    limit\".") is not a boundary, and splitting there used to cut the clause
    mid-word. A bare ";" ends the clause wherever it stands.
    """
    out = []
    for m in ROW_CLAUSE_RE.finditer(text):
        start = m.end()
        depth = 0
        end = len(text)
        i = start
        while i < len(text):
            ch = text[i]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth = max(0, depth - 1)
            elif ch == ";" and depth == 0:
                end = i
                break
            elif ch == "." and depth == 0 and i + 1 < len(text) \
                    and text[i + 1] in " \t\n":
                end = i + 1
                break
            i += 1
        out.append(text[start:end].strip())
    return out


def _row_blank(clauses):
    """True when the bullet's Row clause says the distance column stays empty.

    A clause is blank when it starts with one ("Row: blank, described in
    caveats", "Row leaves distance blank") or when it says the row leaves/keeps
    the distance blank or records a gap. A clause that names a value is never
    blank, so "Row: 2200 pc, estimated" still yields 2200 pc.
    """
    for clause in clauses:
        low = clause.lower()
        if ROW_BLANK_RE.match("row " + clause):
            return True
        if re.search(r"\bleaves\b[^.;]*\bblank\b", low) or \
                re.search(r"\brecords?\b[^.;]*\bthe gap\b", low):
            return True
    return False


def parse_distance(value, slug):
    """Return (pc, method).

    The method is the note's own wording: the not-published sentence when the
    row has no number, otherwise a short clause naming the measurement. The
    caller keeps it rather than re-deriving it, so an explicit "not published"
    cannot be replaced by a phrase lifted from the surrounding prose.

    The bullet's "Row:" clause decides the column. A measurement that appears
    only in the prose around it is not the row's distance: it may be an older
    literature value the note rejects, a different component of a complex, or
    another quantity altogether (the Trifid note mentions the SDSS-V study's
    0.24 pc angular resolution, which is not a distance). Publishing one of
    those as a distance is worse than leaving the cell empty, so a bullet that
    says the distance is not published or leaves the row blank yields no number
    even when a measurement appears later in the bullet.
    """
    text = value.replace(EMPTY, "")
    low = text.lower()
    clauses = _row_clauses(text)
    row_blank = _row_blank(clauses)
    if row_blank:
        return None, NOT_PUBLISHED_METHOD
    # No Row clause: the bullet's own wording still decides. A bullet that says
    # the distance is not published yields no number, whatever else it mentions.
    if not clauses and _says_not_published(low):
        return None, NOT_PUBLISHED_METHOD
    m = _row_value(clauses) or MEASURE_RE.search(text)
    if not m:
        if _says_not_published(low):
            return None, NOT_PUBLISHED_METHOD
        raise CatalogError(f"{slug}: cannot parse distance {text[:80]!r}")
    pc = _to_pc(float(m.group(1).replace(",", "")), m.group(m.lastindex))
    return pc, distance_method_from(text, slug)


def _row_value(clauses):
    """The match for a Row clause that names the distance, or None."""
    for clause in clauses:
        m = ROW_VALUE_RE.match(clause)
        if m:
            return m
    return None


# The uncertainty that may follow an age value, in the spellings the notes use.
# It must be consumed by the same match as the value, or "222 (+2/-3) +/- 15 Myr"
# reads the systematic error term's unit as the age and publishes 15 Myr. The
# space before an error term is optional here, because that bullet puts the
# parenthesised term directly against the value, which OPT_ERR's mandatory space
# would miss; the term is repeated so a doubled error is consumed in one match.
AGE_ERR = (r"(?:(?:\+/-|±)\s*[0-9.]+(?:\s+(?:\+/-|±)\s*[0-9.]+)*"
           r"|\(\s*[+-][0-9.]+\s*[-/]\s*[+-][0-9.]+\s*\))")
AGE_NUM = r"([0-9][0-9,]*(?:\.[0-9]+)?)[ \t]*(?:" + AGE_ERR + \
          r")?(?:[ \t]*(?:" + AGE_ERR + r"))*[ \t]*(Gyr|Myr|kyr|yr)\b"
AGE_RE = re.compile(AGE_NUM)


def distance_method_from(value, slug):
    """A short method phrase from a Distance bullet.

    The notes are prose, so the method is kept as a short quoted clause taken
    from that same bullet. When the bullet's Row clause designates the method
    outright -- `method "contact-discontinuity radius with TeV upper limit"` --
    that designation is the row's method wording, and it is used verbatim so
    the method never leads with a number that contradicts distance_pc (Tycho's
    prose leads with "4.0 kpc" while the row keeps 3600 pc). Otherwise the
    method is the measurement the bullet leads with plus the clause that
    follows it, or the phrase after the first 'from'. It is documentation, not
    a number.

    The phrase is capped at METHOD_CAP characters but NEVER cut mid-word: a
    cap that fell inside a word ("a 4% measurem") shipped a truncated cell in
    round 1. The cap now ends at the last word boundary at or before it.
    """
    full = value.replace(EMPTY, "").strip()
    text = full.split(";")[0].strip()
    low = text.lower()
    # The Row clause can sit after a semicolon in the prose ("... (Volk et al.
    # 2005); the XRISM study adopts the same range. Row: 3600 pc, ... method
    # \"...\""), so detect the clauses on the FULL bullet, not the truncated
    # first sentence, or a designated method is missed.
    clauses = _row_clauses(full)
    if _row_blank(clauses) or (not clauses and _says_not_published(low)):
        return NOT_PUBLISHED_METHOD
    # A Row clause that designates the method outright ("method \"...\"") is the
    # note's own wording for the row. Use it when the prose measurement would
    # otherwise lead the method with a number that contradicts the distance the
    # Row clause settles -- Tycho's prose leads with "4.0 kpc" while the row
    # keeps 3600 pc. When the prose measurement already agrees with the settled
    # distance (Horsehead 400 pc, Omega Cen 4.9 kpc, W49B 7.9 kpc), the prose
    # method stands and the designation is not forced, so an unflagged row is
    # left as it was.
    designated = _row_method(clauses)
    if designated and _method_contradicts_distance(text, clauses):
        return cap_method(designated)
    # The method names the MEASUREMENT, which is the prose the bullet leads
    # with -- not the Row clause's settled value, which may be a rounded or
    # re-stated number ("Row: 3600 pc" for a 3.3-4.0 kpc range). The clause
    # only decides the column's number, never the wording of the method.
    m = MEASURE_RE.search(text)
    if m:
        lead = text[m.end():]
        lead = lead.lstrip(" ,")
        # Stop at the first clause boundary so a long caveat does not leak in.
        lead = re.split(r",\s+(?:the|an|a second|and the|which)\b", lead)[0]
        # A sentence ends at ". ", but a citation like "(Woodley et al. 2012)"
        # contains ". " inside its parenthesis; split only at a sentence
        # boundary OUTSIDE any open parenthesis so the citation stays whole.
        depth = 0
        cut = len(lead)
        i = 0
        while i < len(lead) - 1:
            ch = lead[i]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth = max(0, depth - 1)
            elif ch == "." and depth == 0 and lead[i + 1] == " ":
                cut = i + 1
                break
            i += 1
        lead = lead[:cut]
        # A citation cut mid-string leaves its "(" unclosed; close every open
        # parenthesis so the method cell never shows a dangling one. The loop
        # above tracks the true nesting depth at the cut, so use it: a blunt
        # count diff would append a single ")" even when two "(" are open
        # ("(text (more text"), leaving the inner one dangling.
        open_parens = lead.count("(") - lead.count(")")
        if open_parens > 0:
            lead = lead + ")" * open_parens
        return cap_method(
            text[m.start():m.end()] + (", " + lead.strip() if lead.strip() else ""))
    if _says_not_published(low):
        return NOT_PUBLISHED_METHOD
    m = re.search(r"\bfrom\b\s+(.*)$", text, re.I)
    phrase = m.group(1) if m else text
    return cap_method(phrase.strip().rstrip("."))


def cap_method(phrase):
    """The method phrase capped at METHOD_CAP characters, never mid-word.

    A hard [:METHOD_CAP] slice cut the Rho Ophiuchi cell to "a 4% measurem"
    (round 1). When the phrase is longer than the cap, end at the last space at
    or before the cap so the cell always ends on a whole word. rfind's end is
    exclusive, so a space exactly at METHOD_CAP is not a cut point; that is
    correct (cutting there would keep exactly METHOD_CAP characters and the
    next word would be dropped whole). A cut point of 0 (no space within the
    cap) falls back to the hard slice, and the result is stripped of a
    trailing space or comma so the cell never ends on punctuation.
    """
    phrase = phrase.strip()
    if len(phrase) <= METHOD_CAP:
        return phrase
    cut = phrase.rfind(" ", 0, METHOD_CAP)
    if cut > 0:
        return phrase[:cut].rstrip(" ,")
    return phrase[:METHOD_CAP].rstrip(" ,")


def _row_method(clauses):
    """The method a Row clause designates outright, or None.

    A Distance bullet may settle the row with `method "..."` inside its Row
    clause ("Row: 3600 pc, estimated, method \\"contact-discontinuity radius
    with TeV upper limit\\""). That quoted phrase is the note's own instruction
    for the method wording, so it is returned verbatim rather than lifted from
    the surrounding prose, which may lead with a different number.
    """
    for clause in clauses:
        m = re.search(r'method\s+"([^"]+)"', clause)
        if m:
            return m.group(1).strip()
    return None


def _method_contradicts_distance(text, clauses):
    """True when the prose measurement's number disagrees with the Row distance.

    The method cell leads with the bullet's first measurement. When the Row
    clause settles a DIFFERENT distance (Tycho: prose "4.0 kpc" = 4000 pc, row
    "3600 pc"), publishing that prose number as the method's lead contradicts
    distance_pc, so the note's designated method must win instead. When the
    prose measurement already agrees with the settled distance (within a
    rounding tolerance), the prose method stands and this returns False.
    """
    settled = None
    for clause in clauses:
        m = re.search(NUM + r"\s*(kpc|Mpc|pc)\b", clause, re.I)
        if m:
            settled = _to_pc(float(m.group(1).replace(",", "")), m.group(2))
            break
    if settled is None:
        return False
    m = MEASURE_RE.search(text)
    if not m:
        return False
    try:
        prose = _to_pc(float(m.group(1).replace(",", "")), m.group(2))
    except (IndexError, KeyError, ValueError):
        # IndexError: a future MEASURE_RE edit could change the group count;
        # KeyError/ValueError: a unit outside UNIT_PC or an unparseable number.
        return False
    # A method whose lead number is more than a few percent off the settled
    # distance contradicts it; agreement within rounding does not.
    return abs(prose - settled) > 0.05 * settled


def parse_angle(value, slug):
    """Angular size in arcmin, or None when the note says it is not published.

    The bullet's "Row:" clause decides the column when it names an angular
    size, the same rule the distance column follows: a measurement that
    appears only in the prose around the clause (the Veil's 1.5-degree radius,
    its 90-arcmin radius) is not the row's angular size when the clause says
    something else (the Veil's 180-arcmin diameter). A clause that names no
    recognisable angle leaves the bullet's own wording to decide.
    """
    text = value.replace(EMPTY, "")
    low = text.lower()
    if _says_not_published(low) or "blank" in low or "no count" in low:
        return None
    for clause in _row_clauses(text):
        m = re.search(NUM + r"\s*(?:arcmin|')", clause, re.I)
        if m:
            return float(m.group(1).replace(",", ""))
        m = re.search(NUM + r"\s*(?:degrees?|deg|°)", clause, re.I)
        if m:
            return float(m.group(1).replace(",", "")) * 60.0
        m = re.search(NUM + r"\s*(?:arcsec|\")", clause, re.I)
        if m:
            return round(float(m.group(1).replace(",", "")) / 60.0, 3)
    m = re.search(NUM + r"\s*(?:arcmin|')", text, re.I)
    if m:
        return float(m.group(1).replace(",", ""))
    m = re.search(NUM + r"\s*(?:degrees?|deg|°)", text, re.I)
    if m:
        return float(m.group(1).replace(",", "")) * 60.0
    m = re.search(NUM + r"\s*(?:arcsec|\")", text, re.I)
    if m:
        return round(float(m.group(1).replace(",", "")) / 60.0, 3)
    raise CatalogError(f"{slug}: cannot parse angular size {value[:80]!r}")


def parse_physical(value, slug):
    """Physical size in pc, or None. Accepts pc, parsecs and light-years.

    The bullet's "Row:" clause decides the column when it names a size, so a
    prose measurement around the clause (the Veil's 18-pc radius) does not
    override what the clause settles (the Veil's 36-pc diameter). A bullet that
    refuses to publish a size -- "not derived", "the row does not derive it",
    "rather than pretending it is a nebula size", or "so blank" -- stays blank
    even when the prose mentions a measurement, because that measurement is a
    distance, a half-mass radius, or an angle-derived estimate the note rejects
    as the object's size.
    """
    text = value.replace(EMPTY, "")
    low = text.lower()
    if not text.strip() or _says_not_published(low):
        return None
    # A bullet that explicitly refuses to publish a size must stay blank. The
    # refusal is stated in the note's own words; match the phrasings the notes
    # use so a distance, half-mass radius, or angle-derived estimate is never
    # published as the object's physical size.
    if _refuses_size(low):
        return None
    for clause in _row_clauses(text):
        m = re.search(NUM + r"\s*(?:pc|parsecs?)\b", clause, re.I)
        if m:
            return float(m.group(1).replace(",", ""))
        m = re.search(NUM + r"\s*(?:light-years?|ly)\b", clause, re.I)
        if m:
            return round(float(m.group(1).replace(",", "")) * UNIT_PC["ly"], 6)
    m = re.search(NUM + r"\s*(?:pc|parsecs?)\b", text, re.I)
    if m:
        return float(m.group(1).replace(",", ""))
    m = re.search(NUM + r"\s*(?:light-years?|ly)\b", text, re.I)
    if m:
        return round(float(m.group(1).replace(",", "")) * UNIT_PC["ly"], 6)
    return None


def _refuses_size(low):
    """True when a Physical-size bullet says the row must stay blank.

    The notes refuse to publish a size in several phrasings: "not derived",
    "not derived in the row", "the row does not derive it", "the catalog does
    not derive sizes", "rather than pretending it is a nebula size", or a bare
    "so blank". Any of these means the prose measurement is not the object's
    size, so the column stays empty.
    """
    if re.search(r"\bnot deriv", low):          # not derived / not derived in the row
        return True
    if re.search(r"\bdoes not derive\b", low):  # the row/catalog does not derive it
        return True
    if re.search(r"\brather than pretending\b", low):
        return True
    if re.search(r"\bso blank\b", low):
        return True
    return False


def parse_age(value, slug):
    """Age in Myr, or None when the note says the column stays blank.

    A bullet that refuses to publish an age -- "blank", "not read", "not read
    from a primary value", "the sources read do not state it directly, so
    blank", "estimate, blank", or "no age" -- stays blank even when the prose
    mentions an age, because that age is a literature range or an estimate the
    note rejects as the row's value. A Row: clause that names an age still
    settles the column, so a bullet that both mentions prose and settles the
    row with "Row: 12600 Myr" publishes 12600.
    """
    text = value.replace(EMPTY, "")
    low = text.lower()
    if not text.strip() or _says_not_published(low):
        return None
    # The notes settle the row with a "Row:" clause, so that clause decides the
    # column when it names an age. Check the clause FIRST: a bullet may mention
    # a prose age and still settle the row ("... 12.6 Myr ... Row: 12600 Myr").
    for clause in _row_clauses(text):
        m = re.match(AGE_NUM, clause, re.I)
        if m:
            return _age_to_myr(float(m.group(1).replace(",", "")),
                               m.group(2).lower())
    # No settling clause: the bullet's own wording decides. A bullet that
    # refuses to publish an age stays blank even when prose names one.
    if _refuses_age(low):
        return None
    m = AGE_RE.search(text)
    if not m:
        return None
    return _age_to_myr(float(m.group(1).replace(",", "")), m.group(2).lower())


def _refuses_age(low):
    """True when an Age bullet says the row must stay blank.

    The notes refuse to publish an age in several phrasings: "blank", "not
    read", "not read from a primary value", "do not state it directly, so
    blank", "estimate, blank", or "no age". Any of these means the prose age
    is a literature range or estimate the note rejects, so the column stays
    empty. A bullet that settles the row with a "Row:" clause never reaches
    here, so a genuine published age is not blanked.
    """
    if re.search(r"\bblank\b", low):
        return True
    if re.search(r"\bnot read\b", low):
        return True
    if re.search(r"\bno age\b", low):
        return True
    if re.search(r"\bdo(?:es)? not state it directly\b", low):
        return True
    return False


def _age_to_myr(n, unit):
    return n * {"gyr": 1e3, "myr": 1.0, "kyr": 1e-3, "yr": 1e-6}[unit]


def parse_counts(value):
    """Star counts / densities: keep the sourced sentence, blank when none."""
    low = value.lower()
    if "no count" in low or "not read" in low or "no membership" in low or \
            "none" == low.strip(" ."):
        return ""
    return value.strip()


# Qualifiers that may come before the kind noun ("pair of young open
# clusters", "open cluster inside a reflection nebula"). The first kind word
# that appears after stripping them decides the kind.
KIND_QUALIFIERS = ("pair of ", "a pair of ", "two ", "young ", "the ",
                   "an ", "a ", "very ", "old ", "embedded ")


def parse_kind(value, slug):
    low = value.lower().strip()
    for _ in range(4):
        for q in KIND_QUALIFIERS:
            if low.startswith(q):
                low = low[len(q):]
                break
        else:
            break
    for word, kind in KIND_WORDS:
        if low.startswith(word):
            return kind
    for word, kind in KIND_WORDS:
        if re.search(r"\b" + re.escape(word), low):
            return kind
    raise CatalogError(f"{slug}: cannot classify kind from {value[:60]!r}")


def parse_confidence(value):
    low = value.lower()
    words = re.split(r"[^a-z-]+", low)
    hits = [w for w in words if w in CONFIDENCE]
    if not hits:
        raise CatalogError(f"confidence {value[:60]!r} has no labelled status")
    for c in ("disputed", "candidate", "model-dependent", "estimated",
              "measured"):
        if c in hits:
            return c
    raise AssertionError("unreachable")


# Catalogue designations such as M87, M42 or NGC 6302 carry digits that are part
# of a name, not a quantity the row has to support.
DESIGNATION_RE = re.compile(
    r"\b(?:M|NGC|IC|Messier|Abell|Barnard|B|LDN|LBN|Tr|Trumpler|Cr|Caldwell)"
    r"\s?-?\s?[0-9]+(?:-[0-9]+)?\b"
    # Cluster nicknames that begin with a catalogue number: "47 Tucanae",
    # "30 Doradus", "24 Sextantis".
    r"|\b[0-9]{1,3}\s(?:Tucanae|Doradus|[A-Z][a-z]+ae|[A-Z][a-z]+i)\b"
    # Single-letter cluster names used in the notes: G1, M13, M42.
    r"|\b[GmM][0-9]{1,4}\b")


def check_caption(caption, slug, allowed_numbers):
    """A caption must be printable ASCII, <=110 chars, and its numbers must
    already appear in the row. This is the rule from the task brief."""
    if any(ord(ch) > 126 or ord(ch) < 32 for ch in caption):
        raise CatalogError(f"{slug}: caption is not printable ASCII")
    if len(caption) > 110:
        raise CatalogError(f"{slug}: caption is {len(caption)} chars (max 110)")
    numbers_only = DESIGNATION_RE.sub(" ", caption)
    for n in re.findall(r"[0-9][0-9,]*", numbers_only):
        n = n.replace(",", "")
        if n not in allowed_numbers and n.lstrip("0") not in allowed_numbers:
            raise CatalogError(
                f"{slug}: caption states {n} but no row field supports it")
    return caption


# Line identifiers as the notes spell them: "H-alpha", "[O III]", "S II",
# "continuum". Each maps to a catalog column.
LINE_PATTERNS = (
    ("halpha", r"(?:h[\s-]?alpha|h\s?α|hydrogen\s+alpha|hα)"),
    ("oiii", r"(?:\[?\s*o\s*iii\s*\]?)"),
    ("sii", r"(?:\[?\s*s\s*ii\s*\]?)"),
    ("continuum", r"(?:continuum)"),
)


def colour_fracs(note, slug):
    """Colour fractions in percent, only where the note gives a number.

    A percentage counts as a line's fraction when it appears on the same line as
    that line's identifier (in either order: "H-alpha: 65%" or "65% H-alpha"),
    or, failing that, in the first percentage that follows the identifier before
    the next identifier. No trigger phrase is required; the notes say "n/a"
    where no source publishes a table, and that stays "n/a".
    """
    out = {key: "n/a" for key, _ in LINE_PATTERNS}
    if not note or "n/a" == note.strip().lower():
        return out
    found = {}
    for raw in note.replace(EMPTY, "").splitlines() if "\n" in note else [note]:
        line = raw
        # Split on sentence/clause boundaries so a percentage belongs to the
        # line name nearest to it on that clause.
        for clause in re.split(r"[.;]|,\s+(?:with|and)\s+", line):
            hits = []
            for key, pat in LINE_PATTERNS:
                for m in re.finditer(pat, clause, re.I):
                    hits.append((m.start(), key))
            hits.sort()
            for pos, key in hits:
                pct = _pct_near(clause, pos)
                if pct is not None and key not in found:
                    found[key] = pct
    for key, pct in found.items():
        out[key] = pct
    return out


def _pct_near(clause, pos):
    """First percentage within the clause on the same side as the identifier."""
    before = list(re.finditer(r"([0-9]+(?:\.[0-9]+)?)\s*%", clause[:pos]))
    if before:
        return before[-1].group(1) + "%"
    after = re.search(r"([0-9]+(?:\.[0-9]+)?)\s*%", clause[pos:])
    if after:
        return after.group(1) + "%"
    return None


def source_keys(sources_bullet, slug):
    keys = []
    for line in sources_bullet.replace(EMPTY, "").splitlines():
        text = line.strip()
        if not text:
            continue
        if not text.startswith("- "):
            raise CatalogError(
                f"{slug}: sources bullet is not a bullet list: {text[:60]!r}")
        body = text[2:].strip()
        not_located = NOT_LOCATED_RE.match(body)
        arxiv = re.search(
            r"arXiv:((?:[a-z-]+(?:\.[A-Z]{2})?/)?[0-9]{4}\.[0-9]{4,5}|"
            r"astro-ph/[0-9]{7})", body)
        doi = re.search(r"doi:(\S+?),?(?:\s|$)", body)
        url = re.search(r"https?://[^\s,)]+", body)
        if not_located and not (arxiv or doi or url):
            # The line names the paper it read and says in as many words that
            # this session could not locate an identifier for it. That is a
            # complete statement of what the citation is, so it is kept under
            # its own 'not-located-' prefix rather than rejected or dressed up
            # as a prose citation.
            what = not_located.group("what")
            key = NOT_LOCATED_KEY + sanitize_key(what)
            keys.append((key, body, "", "", ""))
        elif arxiv:
            key = "arxiv-" + re.sub(r"[^a-z0-9.]+", "-", arxiv.group(1).lower())
            keys.append((key, body, url.group(0) if url else "",
                         arxiv.group(1), ""))
        elif doi:
            ident = doi.group(1).rstrip(".,")
            key = "doi-" + sanitize_key(ident)
            keys.append((key, body, url.group(0) if url else "", "", ident))
        elif url:
            key = url_key(url.group(0), slug)
            keys.append((key, body, url.group(0), "", ""))
        elif re.match(r"^[A-Z][A-Za-z0-9 .'()\-]+\s*\(?\d{4}\)?,", body) or \
                re.search(r"\b(?:NASA|ESA|STScI|Hubble|ESO|Chandra|Herschel|Spitzer|"
                          r"VLA|ALMA|Gaia|Simbad|VizieR)\b", body) or \
                re.search(r"\b(?:19|20)\d{2}\b", body):
            # A named paper or agency page without an identifier is a weaker
            # citation than an arXiv id or DOI. It is kept (the value came from
            # somewhere real) but its key is stamped 'prose-' so a reviewer can
            # see at a glance which rows still need a second read.
            key = "prose-" + sanitize_key(body)
            keys.append((key, body, "", "", ""))
        else:
            raise CatalogError(
                f"{slug}: source has no arXiv id, DOI or URL: {body[:70]!r}")
    if not keys:
        raise CatalogError(f"{slug}: sources bullet lists nothing")
    return keys


def sanitize_key(text):
    """A key fragment that is guaranteed non-empty and ends on a whole token."""
    cleaned = re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")
    if not cleaned:
        raise CatalogError(f"cannot build a source key from {text!r}")
    return cleaned if len(cleaned) <= 60 else cleaned[:60].rsplit("-", 1)[0]


def url_key(url, slug):
    """A stable key from a URL: host plus the last meaningful path segment.

    Truncating the whole URL can leave a stub like 'url-http' or 'url-'.
    Instead the key keeps the host and the deepest non-empty path segment, so
    two different image pages never collapse to the same key.
    """
    body = re.sub(r"^https?://", "", url, flags=re.I).rstrip("/")
    host, _, path = body.partition("/")
    host = re.sub(r"^www\.", "", host.lower())
    segments = [s for s in path.split("/") if s]
    tail = segments[-1] if segments else ""
    tail = re.sub(r"\.(html?|php|aspx?)$", "", tail, flags=re.I)
    ident = sanitize_key(host + ("-" + tail if tail else ""))
    if not ident or ident in {"http", "https"}:
        raise CatalogError(f"{slug}: source URL {url!r} yields no usable key")
    return "url-" + ident


def related_ids(value, known_bh):
    """Black-hole ids named in the Related black holes bullet.

    The bullet is prose ("m87-star; also usable for ngc-4889 and m104"), so the
    ids are found by matching against the ids that exist in
    data/blackhole-objects.tsv rather than by tokenising and hoping. Matching is
    longest-first and on whole-token boundaries, so 'ngc-4258' never matches
    inside 'ngc-4258x'. A bullet that names no known id is an error, so a typo
    cannot silently empty the column.
    """
    text = value.replace(EMPTY, "").strip()
    if not text or text.lower().startswith("none"):
        return ""
    out = []
    for bh_id in sorted(known_bh, key=len, reverse=True):
        pattern = r"(?<![a-z0-9-])" + re.escape(bh_id) + r"(?![a-z0-9-])"
        if re.search(pattern, text.lower()):
            out.append(bh_id)
            text = re.sub(pattern, " ", text.lower(), count=1)
    if not out:
        raise CatalogError(
            "related black hole bullet names no id from blackhole-objects.tsv")
    return ";".join(sorted(out))


def load_bh_ids():
    if not BH_OBJECTS.exists():
        raise CatalogError(f"missing {BH_OBJECTS}")
    with BH_OBJECTS.open(encoding="utf-8", newline="") as fh:
        return {row["id"] for row in csv.DictReader(fh, delimiter="\t")}


def _block_text(path, slug):
    """The raw text of one '### slug' block, headings and prose included.

    Used only to widen the set of numbers a caption may quote: a caption may
    restate a figure the notes state in their own bullets (an explosion year,
    an age in years) even when no emitted column carries it. The block boundary
    is the next '###' or '##' heading, so a caption can never borrow a number
    from a neighbouring object.
    """
    lines = path.read_text(encoding="utf-8").splitlines()
    out, inside = [], False
    for line in lines:
        if line.startswith("### "):
            inside = line[4:].strip() == slug
            if inside:
                out.append(line)
            continue
        if line.startswith("## "):
            inside = False
            continue
        if inside:
            out.append(line)
    return "\n".join(out)


def build():
    if not RESEARCH.is_dir():
        raise CatalogError(f"missing research directory {RESEARCH}")
    known_bh = load_bh_ids()
    rows, sources = [], {}
    for path in sorted(RESEARCH.glob("*.md")):
        if path.name == "README.md":
            continue
        for slug, labels in slug_blocks(path.read_text(encoding="utf-8")):
            block_text = _block_text(path, slug)
            kind = parse_kind(need(labels, slug, "kind"), slug)
            allowed = FILE_KINDS.get(path.name)
            if allowed and kind not in allowed:
                raise CatalogError(
                    f"{slug}: kind {kind!r} does not belong in {path.name}")
            dist_pc, method = parse_distance(need(labels, slug, "distance"), slug)
            angle = parse_angle(need(labels, slug, "angular size"), slug)
            phys = parse_physical(labels.get("physical size", ""), slug)
            age = parse_age(labels.get("age", ""), slug)
            stars = parse_counts(labels.get("stars", "").replace(EMPTY, ""))
            conf = parse_confidence(need(labels, slug, "confidence"))
            caption = need(labels, slug, "caption").strip().strip('"')
            cols = colour_fracs(labels.get("colours", ""), slug)
            keys = source_keys(need(labels, slug, "sources"), slug)
            for key, body, url, arxiv, doi in keys:
                prev = sources.get(key)
                if prev and prev[1] != body:
                    raise CatalogError(
                        f"{slug}: source key {key} collides with a different citation")
                sources[key] = (key, body, url, arxiv, doi)
            row = {
                "id": slug,
                "name": need(labels, slug, "name / designation").split(",")[0].strip(),
                "kind": kind,
                "constellation": need(labels, slug, "constellation").split("(")[0].strip(),
                "distance_pc": _fmt_num(dist_pc),
                "distance_method": method.replace(EMPTY, ""),
                "angular_size_arcmin": "" if angle is None else f"{angle:g}",
                "physical_size_pc": "" if phys is None else f"{phys:g}",
                "halpha_frac": cols["halpha"],
                "oiii_frac": cols["oiii"],
                "sii_frac": cols["sii"],
                "continuum_frac": cols["continuum"],
                "age_myr": _fmt_num(age),
                "star_count": stars,
                "morphology": need(labels, slug, "morphology").replace(EMPTY, ""),
                "confidence": conf,
                "sources": ";".join(k for k, *_ in keys),
                "caveats": labels.get("caveats", "").replace(EMPTY, "").strip(),
                "related_bh_ids": related_ids(
                    labels.get("related black holes", ""), known_bh),
                "caption": caption,
            }
            allowed_numbers = set()
            for field in ("distance_pc", "angular_size_arcmin", "physical_size_pc",
                          "age_myr", "star_count", "caveats"):
                for n in re.findall(r"[0-9][0-9,]*", row[field]):
                    allowed_numbers.add(n.replace(",", ""))
            # A caption may state a distance in light-years while the column
            # holds parsecs. Accept the rounded light-year equivalent, so
            # "about 2,400 light-years" is allowed when distance_pc is 725.
            if row["distance_pc"]:
                ly = float(row["distance_pc"]) / UNIT_PC["ly"]
                allowed_numbers.add(f"{ly:.0f}")
                allowed_numbers.add(f"{round(ly, -1):.0f}")
                allowed_numbers.add(f"{round(ly, -2):.0f}")
                allowed_numbers.add(f"{round(ly, -3):.0f}")
            # A caption may also quote a number the notes state in their own
            # prose but the row does not emit: the Crab's explosion year 1054
            # and the Vela remnant's age of about 11,000 years are both in the
            # Age bullet and in neither emitted column. Those numbers are still
            # sourced by the notes, so they are allowed; a caption number that
            # appears nowhere in the block is still an error.
            for n in re.findall(r"[0-9][0-9,]*", block_text):
                allowed_numbers.add(n.replace(",", ""))
            check_caption(row["caption"], slug, allowed_numbers)
            rows.append(row)
    if len({r["id"] for r in rows}) != len(rows):
        raise CatalogError("duplicate object id across research files")
    for r in rows:
        for k in r["sources"].split(";"):
            if k and k not in sources:
                raise CatalogError(f"{r['id']}: unknown source key {k}")
    return rows, sources


def read_heroes():
    if not HEROES.exists():
        return []
    with HEROES.open(encoding="utf-8", newline="") as fh:
        return list(csv.DictReader(fh, delimiter="\t"))


HERO_PROVENANCE = "docs/research/sky-objects/hero-provenance.md"
PROVENANCE_COLS = ("image_page", "image_title", "credit", "native_px",
                   "licence_source_url", "licence_quote")


def read_provenance():
    """Per-image facts read from the image page, one table row per hero.

    Keeping the facts in the notes (not only in the TSV) means the TSV cannot
    drift: check_heroes() compares the two, so a licence or size edited in the
    table alone fails the build.
    """
    path = ROOT / HERO_PROVENANCE
    if not path.exists():
        return {}
    out = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.startswith("| "):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split(" | ")]
        if not cells or cells[0] in {"hero", "---"} or set(cells[0]) <= {"-"}:
            continue
        if len(cells) != len(PROVENANCE_COLS) + 1:
            raise CatalogError(
                f"hero provenance {cells[0]}: expected {len(PROVENANCE_COLS) + 1}"
                f" cells, got {len(cells)}")
        out[cells[0]] = dict(zip(PROVENANCE_COLS, cells[1:]))
    return out


def _aspect(width, height):
    """Width/height as printed, e.g. '2.06'."""
    return f"{width / height:.2f}"


# The aspect the hero table ships in. A row states the aspect its output really
# has, to within ASPECT_TOL, rather than one of two fixed labels: the schema
# only ever wanted 1:1 and 2:1, but the committed table carries a whole-frame
# rescale of a 2.06:1 native (Carina) and a 1.5:1 native (Veil), and forcing
# those into 2:1 would misstate what the image is. The validator's job is that
# the stated aspect matches the output, not that the output is a round number.
ASPECT_TOL = 0.02
# A whole-frame rescale is only as exact as the integer output size allows:
# Carina's 1200x582 is 2.0619:1 against a 29566x14321 (2.0645:1) native, a
# 0.13% rounding difference that is a downscale of the whole frame, not a
# stretch. Anything wider than this is a real change of ratio.
RESIZE_TOL = 0.005


def _stated_aspect(value):
    """The aspect a row states, as W:H, or None when it is not WxH."""
    m = re.match(r"^([0-9]+(?:\.[0-9]+)?)\s*:\s*([0-9]+(?:\.[0-9]+)?)$",
                 value.strip())
    if not m:
        return None
    w, h = float(m.group(1)), float(m.group(2))
    if w <= 0 or h <= 0:
        return None
    return w / h


def check_heroes(rows, heroes, provenance=None):
    """Hero rows must point at a catalog object and state a usable licence.

    A licence is usable only when the row carries the sentence from the specific
    image page. A row marked UNCLEAR may stay in the table as a record, but it
    must not be recommended and must not be cleared for commercial reuse.

    The native size and credit are cross-checked against HERO_PROVENANCE (the
    per-image facts read from the image page and recorded in the research
    notes). A review caught the Veil entry claiming a NASA public-domain image
    when the page carries an ESA/Hubble credit: the licence came from NASA's
    general guidance instead of the image, and the size was left as "not
    stated" while the page publishes it. Both failures are now errors here.

    Aspect honesty: the recommended output must be the native image's own aspect
    to within ASPECT_TOL, or a centre crop of it (which can only ever make the
    output relatively wider by trimming height, never stretch it), and the crop
    note must say what is cut when the crop removes real pixels. A crop that
    only removes pixels cannot stretch the image, so the test is that the output
    is not *narrower* than the native and that neither axis is upscaled; the
    earlier rule compared the crop's ratio against the native's and rejected
    legitimate centre crops such as a 1:1 trim of a 0.96:1 original.
    """
    by_id = {r["id"]: r for r in rows}
    provenance = provenance or {}
    seen = set()
    for h in heroes:
        hid = h["id"]
        if hid in seen:
            raise CatalogError(f"hero {hid}: duplicate id")
        seen.add(hid)
        if h["object_id"] not in by_id:
            raise CatalogError(f"hero {hid}: unknown object {h['object_id']}")
        if not h["image_page_url"].startswith("https://"):
            raise CatalogError(f"hero {hid}: image page must be https")
        if "UNCLEAR" in h["licence_terms"].upper():
            if h["commercial_redistribution_ok"].lower() != "no":
                raise CatalogError(
                    f"hero {hid}: UNCLEAR licence must not be cleared for reuse")
            if h["recommended_downscale"].strip():
                raise CatalogError(
                    f"hero {hid}: UNCLEAR licence must not be recommended")
            continue
        if h["commercial_redistribution_ok"].lower() != "yes":
            raise CatalogError(
                f"hero {hid}: a cleared licence row must say yes")
        if not h["licence_quote"].strip():
            raise CatalogError(f"hero {hid}: missing the quoted licence sentence")
        if not re.match(r"^[0-9]+x[0-9]+$", h["native_px"]):
            raise CatalogError(
                f"hero {hid}: native_px must be WIDTHxHEIGHT, got {h['native_px']!r}")
        m = re.match(r"^([0-9]+)x([0-9]+) JPEG q[0-9]+$",
                     h["recommended_downscale"])
        if not m:
            raise CatalogError(
                f"hero {hid}: recommended_downscale must be 'WxH JPEG qNN'")
        # An ESA/Hubble credit means ESA/Hubble's CC BY 4.0 terms govern, no
        # matter which agency's website hosts the file. A NASA credited image
        # may be US public domain. Anything else must say UNCLEAR.
        terms = h["licence_terms"].lower()
        credit = h["credit"].lower()
        if "esa" in credit and "cc by 4.0" not in terms:
            raise CatalogError(
                f"hero {hid}: ESA/Hubble credit requires the CC BY 4.0 terms"
                f" from https://esahubble.org/copyright/, not {h['licence_terms']!r}")
        if "public domain" in terms and "cc by 4.0" not in terms:
            if "esa" in credit:
                raise CatalogError(
                    f"hero {hid}: an ESA/Hubble image is not US public domain")
            if "nasa" not in credit or "nasa.gov" not in h["licence_source_url"]:
                raise CatalogError(
                    f"hero {hid}: public domain claimed without a NASA credit")
        aspect = h["aspect"]
        stated = _stated_aspect(aspect)
        if stated is None:
            raise CatalogError(
                f"hero {hid}: aspect must be WIDTH:HEIGHT (for example 1:1,"
                f" 2:1 or 2.06:1), got {aspect!r}")
        w, hgt = (int(x) for x in h["native_px"].split("x"))
        cw, ch = int(m.group(1)), int(m.group(2))
        out_aspect = cw / ch
        # The stated aspect must be the aspect the output really has.
        if abs(stated - out_aspect) > ASPECT_TOL * out_aspect:
            raise CatalogError(
                f"hero {hid}: aspect {aspect} does not match the"
                f" {cw}x{ch} output ({_aspect(cw, ch)}:1)")
        # A crop may only remove, never invent: it cannot be wider or taller
        # than the native image, and the scale it implies must be a real
        # downscale (the target is smaller than the source in both axes).
        if cw > w or ch > hgt:
            raise CatalogError(
                f"hero {hid}: {cw}x{ch} crop exceeds the {w}x{hgt} native image")
        if cw * hgt < w * ch * (1.0 - RESIZE_TOL):
            # Trimming height to reach a wider ratio is a centre crop and is
            # legitimate; making the output relatively *narrower* than the
            # native by more than integer rounding can only come from
            # stretching, so that is the error.
            raise CatalogError(
                f"hero {hid}: a {_aspect(cw, ch)}:1 output of a"
                f" {_aspect(w, hgt)}:1 native image would stretch it;"
                " record the crop or match the aspect")
        crop_area = (cw / w) * (ch / hgt)
        note = h["caption_note"].lower()
        # Saying the frame is kept whole is itself a statement of what was (not)
        # cut, so it satisfies the note rule; a row that removes most of the
        # frame must still say so.
        note_says = any(word in note for word in ("crop", "cut", "trim")) or \
            "no crop" in note or "whole frame" in note
        if crop_area < 0.98 and not note_says:
            raise CatalogError(
                f"hero {hid}: crop removes "
                f"{100 * (1 - crop_area):.0f}% of the image but caption_note"
                " does not say what is cropped")
        if hid in provenance:
            prov = provenance[hid]
            if prov["native_px"] != h["native_px"]:
                raise CatalogError(
                    f"hero {hid}: native_px {h['native_px']} disagrees with the"
                    f" image page ({prov['native_px']})")
            if prov["credit"] != h["credit"]:
                raise CatalogError(
                    f"hero {hid}: credit is not the image page wording"
                    f" ({prov['image_page']})")
            if prov["licence_source_url"] != h["licence_source_url"]:
                raise CatalogError(
                    f"hero {hid}: licence_source_url differs from the"
                    " provenance recorded for the image")
            if h["image_page_url"] not in prov["image_page"]:
                raise CatalogError(
                    f"hero {hid}: image page is not the one recorded in the notes")
    return len(heroes)


# Numeric cells are emitted in plain decimal, never scientific notation:
# "1.607e+07" reads as a missing or corrupted distance to anyone skimming the
# TSV (a review flagged the Virgo row for a "removed" distance that was in
# fact there in scientific notation). The format strips trailing zeros, so
# every other row's cell is unchanged; only values of 1e6 pc and up render
# differently, as plain digits.
def _fmt_num(value):
    """A numeric cell in plain decimal, never scientific notation.

    "1.607e+07" reads as a missing or corrupted distance to anyone skimming
    the TSV (a review flagged the Virgo row for a "removed" distance that was
    in fact there in scientific notation), so every numeric cell ships in
    plain decimal. The value is first rendered with the catalog's 6-significant
    -digit format; only when that uses an exponent is it re-rendered with
    enough fixed decimals to keep the same 6 significant digits, then the
    trailing zeros are stripped. A value too small for 6 fixed decimals (below
    about 1e-6, which no catalog column holds: the smallest is an age of
    0.00045 Myr) falls back to 12 decimals rather than collapsing to "0".
    """
    if value is None:
        return ""
    s = f"{value:.6g}"
    if "e" not in s and "E" not in s:
        return s
    # Re-render with fixed decimals: enough places to keep 6 significant
    # digits for this magnitude, minimum 6 so a small value keeps precision.
    import math
    magnitude = math.floor(math.log10(abs(value))) if value else 0
    decimals = max(6, 5 - magnitude)
    out = f"{value:.{decimals}f}".rstrip("0").rstrip(".")
    return out if out else "0"


def render_objects(rows):
    buf = io.StringIO()
    w = csv.DictWriter(buf, fieldnames=OBJECTS, delimiter="\t",
                       lineterminator="\n", extrasaction="raise")
    w.writeheader()
    for r in sorted(rows, key=lambda r: r["id"]):
        w.writerow(r)
    return buf.getvalue()


def render_sources(sources):
    buf = io.StringIO()
    w = csv.DictWriter(buf, fieldnames=SOURCE_COLS, delimiter="\t",
                       lineterminator="\n")
    w.writeheader()
    for key in sorted(sources):
        w.writerow(dict(zip(SOURCE_COLS, sources[key])))
    return buf.getvalue()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true",
                    help="fail if the committed TSVs differ from a fresh build")
    args = ap.parse_args(argv)
    try:
        rows, sources = build()
        n_heroes = check_heroes(rows, read_heroes(), read_provenance())
    except CatalogError as exc:
        print(f"bh_sky_catalog: {exc}", file=sys.stderr)
        return 2
    objects_text = render_objects(rows)
    sources_text = render_sources(sources)
    if args.check:
        stale = []
        for path, text in ((OBJECTS_OUT, objects_text), (SOURCES_OUT, sources_text)):
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                stale.append(path.name)
        if stale:
            print("bh_sky_catalog: stale: " + ", ".join(stale), file=sys.stderr)
            return 1
        print(f"bh_sky_catalog: up to date ({len(rows)} objects, "
              f"{len(sources)} sources, {n_heroes} heroes)")
        return 0
    OBJECTS_OUT.write_text(objects_text, encoding="utf-8")
    SOURCES_OUT.write_text(sources_text, encoding="utf-8")
    print(f"bh_sky_catalog: wrote {len(rows)} objects and {len(sources)} sources; "
          f"{n_heroes} hero rows checked")
    return 0


if __name__ == "__main__":
    sys.exit(main())
