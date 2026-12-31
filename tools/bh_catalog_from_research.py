#!/usr/bin/env python3
"""Build the Black Hole object catalog from the checked research notes.

The curated TSV is the source for the shipped catalog. This historical importer
converts a complete archived set of research notes into a staging directory.
Each object is a block of bold-labelled bullets; this module parses
those fields literally rather than guessing numbers out of surrounding prose.
It emits data/blackhole-objects.tsv, data/blackhole-sources.tsv, the compact C
header (blackhole_catalog.h) and docs/BLACKHOLE-OBJECTS.md.

Design rules (see the review of the previous generator):
  * Mass is read only from explicit solar-mass expressions ("x e9 M_sun",
    "log M = ...", "N +/- e Msun", ranges and limits). Luminosities, error
    bars, exponent digits and mass functions are never mistaken for a mass.
  * Distance is read only from the distance / redshift field and always from
    the central value, never from an error bar. pc/kpc/Mpc/Gpc are supported.
  * Confidence is the entry's OWN controlled-vocabulary label, not a substring
    search over the whole confidence prose.
  * Horizontal rules ("---") never leak into captions or any other field.
  * Sources split on ';' in supermassive.md and on bullets elsewhere; DOI is
    matched with or without a colon and trailing periods are stripped.
  * group comes from the research file; the gw-exotic.md entries that are not
    GW detections (IMBH candidates, TDEs, an SMBH binary candidate) are emitted
    as "exotic" rather than "gw". environment/scene come from the class plus
    explicit overrides. A disputed or mass-less entry keeps that status and
    carries no invented mass.
  * When a field cannot be parsed the generator fails loudly (non-zero exit)
    naming the entry slug, instead of silently guessing.
"""
import argparse
import csv
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RESEARCH = ROOT / "docs/research/blackhole-objects"
OBJECTS = ["id", "name", "group", "class", "host", "constellation", "redshift",
           "distance_pc", "distance_method", "mass_best_msun", "mass_lo_msun",
           "mass_hi_msun", "mass_method", "confidence", "spin_best", "spin_lo",
           "spin_hi", "spin_basis", "inclination_lo_deg", "inclination_hi_deg",
           "inclination_axis", "environment", "scene", "featured", "caption",
           "sources", "caveats"]
SOURCES = ["key", "citation", "doi", "arxiv"]
FEATURED = {"sgr-a-star", "m87-star", "ton-618", "phoenix-a", "cyg-x1",
            "gw150914", "gw190521", "cyg-x3", "hlx-1", "omega-cen-imbh",
            "ngc-4889", "ngc-1277"}
CONFIDENCE_VOCAB = ("measured", "estimated", "model-dependent", "disputed",
                    "candidate")
# Most severe status wins when an entry's own confidence field lists several.
CONFIDENCE_PRIORITY = ("disputed", "candidate", "model-dependent", "estimated",
                       "measured")
# Entries whose mass field is a range/limit/model with no single best value.
# The number still comes from the source; we simply do not invent a "best".
NO_BEST_MASS = {"gx-339-4", "xte-j1118", "xte-j1650", "4u-1543", "maxi-j1820",
                "ogle-2011-blg-0462", "gro-j0422", "ic10-x1", "m33-x7",
                "ss-433", "ngc-6240", "ngc-1277", "oj-287", "uhz1", "h1821-643",
                "ic-1101", "4c-37-11", "mrk-421", "hlx-1", "omega-cen-imbh",
                "m82-x1", "ngc205-imbh", "g1-imbh", "at2022cmc", "pg1302-102",
                "sdss-j1201-30", "sdss-j1502-1115", "lb-1", "igr-j17091",
                "1e-1740", "gs-1354", "sn-1997d", "w49b", "cxou-j132527",
                "tde-first-context", "gw230529"}
# Explicit environment/scene overrides for objects whose class prose alone is
# ambiguous (IMBHs, TDEs and SMBH candidates living in gw-exotic.md).
ENV_OVERRIDE = {
    "phoenix-a": ("cluster-halo", "single"),
    "hlx-1": ("galaxy-halo", "single"),
    "omega-cen-imbh": ("cluster", "single"),
    "m82-x1": ("galaxy", "single"),
    "ngc205-imbh": ("galaxy-nucleus", "single"),
    "g1-imbh": ("cluster", "single"),
    "at2022cmc": ("galaxy-nucleus", "tidal-disruption"),
    "tde-first-context": ("galaxy-nucleus", "tidal-disruption"),
    "sdss-j1201-30": ("galaxy-nucleus", "tidal-disruption"),
    "pg1302-102": ("galaxy-nucleus", "binary-candidate"),
    "sdss-j1502-1115": ("galaxy-nucleus", "binary-candidate"),
    "sn-1997d": ("galaxy", "supernova"),
    "w49b": ("galaxy", "supernova-remnant"),
    "cxou-j132527": ("binary", "binary-candidate"),
    "ogle-2011-blg-0462": ("galaxy", "single"),
    "lb-1": ("galaxy", "binary"),
}
# Mass fields that record no measurable black-hole mass at all.
NO_MASS_MARKERS = ("no dynamical", "not measured", "no mass", "unverified",
                   "no best fit", "no published mass", "not a confirmed",
                   "no compact object", "not applicable", "no direct mass",
                   "possibly unconstrained")
CITATION_ONLY = {"gs-2000", "1e-1740"}
# arXiv-only source lines in the research notes (no DOI, no citation text) need
# a citation in the catalog so the docs table does not split the reference
# across an empty first cell. Every entry below was read from the research
# note's own "Primary sources" bullet for that paper; none are invented.
ARXIV_CITATIONS = {
    "0812.1000": "Cappellari et al. (2009), MNRAS 394, 660",
    "0906.0575": "Ghisellini et al. (2009), MNRAS Letters",
    "1408.4803": "Reynolds et al. (2014), ApJL 792, L41",
    "1811.11195": "GRAVITY Collaboration (2018), Nature 563, 657",
    "2112.13694": "Gamez Rosas et al. (2022), Nature 602, 403",
    "2205.12974": "Sisk-Reynes et al. (2022), MNRAS 514, 2568",
    "2305.15458": "Bogdan et al. (2024), Nature Astronomy 8, 126",
    "astro-ph/0201086": "Verolme et al. (2002), MNRAS 335, 517",
    "astro-ph/0211113": "Lodato & Bertin (2003), A&A 398, 517",
    "astro-ph/0302513": "Tadhunter et al. (2003), MNRAS 342, 861",
}
CAPTION_OVERRIDES = {}

# A solar-mass unit, written the many ways the notes use it.
_MSUN = r"(?:M_sun|Msun|M\s*sun|solar\s+masses|suns)"
_NUM = r"[0-9][0-9,]*(?:\.[0-9]+)?"


class CatalogError(Exception):
    """A research field could not be parsed; the message names the entry."""


def _clean(value):
    """Collapse whitespace, drop Markdown emphasis and trailing rule artifacts."""
    value = re.sub(r"\s+", " ", value).strip()
    value = value.replace("**", "")
    value = re.sub(r"\s*-{3,}\s*$", "", value).strip()
    return value


def parse_fields(body, context=""):
    """Parse a block of bold-labelled bullets into an ordered label->text map.

    A field runs from its ``- **Label:**`` bullet until the next top-level
    bullet, a horizontal rule (``---``) or a heading. Indented continuation
    lines and nested sub-bullets belong to the field; horizontal rules never
    do. Labels are lower-cased for lookup. The value keeps one line per part
    (each part is itself whitespace-collapsed) so that internal bullet
    structure is preserved for source splitting. A repeated label inside one
    entry is malformed input and fails closed rather than silently overwriting.
    """
    fields = {}
    order = []
    label = None
    parts = []

    def flush():
        if label is not None:
            # Keep one line per bullet so that internal bullet structure (e.g.
            # nested source lists) is preserved for split_sources.
            lines = [_clean(part) for part in parts if part.strip()]
            fields[label] = "\n".join(lines)

    for line in body.splitlines():
        if re.match(r"^\s*-{3,}\s*$", line) or re.match(r"^#{1,6} ", line):
            break
        # A field bullet is "- **Label:** value". The label is restricted to
        # label characters and must end in ":" (or "?", for question-style
        # labels). A bullet whose bold span is just a value containing a
        # colon -- e.g. "- **M33 X-7:** M33 X-7, the eclipsing black hole..."
        # -- is not a field and belongs to the current value.
        m = re.match(r"^[-*] \*\*([A-Za-z0-9 /()+&?,-]*)(?::|\?)\*\*\s*(.*)$", line)
        if m:
            flush()
            label = m.group(1).strip().lower()
            if label in fields:
                raise CatalogError(
                    f"fields, {context or 'entry'}: duplicate label {label!r}")
            parts = [m.group(2)]
            if label not in order:
                order.append(label)
        elif label is not None and (line.startswith((" ", "\t")) or not line.strip()):
            parts.append(line.strip())
        elif label is not None and line.strip():
            # A non-indented, non-bullet line ends the labelled block.
            break
    flush()
    return fields, order


def field(fields, *names):
    """Return a field flattened onto one line (TSV fields must not embed
    newlines); internal bullets become " - " separators.
    """
    for name in names:
        if name.lower() in fields:
            return " ".join(fields[name.lower()].split("\n"))
    return ""


def entries(path):
    """Yield (title, body) for each object section, skipping non-object sections."""
    text = path.read_text(encoding="utf-8")
    chunks = re.split(r"(?m)^(?:###? |## \d+\. )", text)
    heads = re.findall(r"(?m)^(?:###? |## \d+\. )(.+)$", text)
    for head, body in zip(heads, chunks[1:]):
        yield head.strip(), body


def slug_for(group, title, fields):
    slug = field(fields, "slug")
    if slug:
        ident = slug
    elif group == "gw":
        ident = re.sub(r"^\d+\.\s*", "", title).split()[0]
    else:
        ident = title
    ident = ident.strip(" `").lower().replace("_", "-")
    ident = re.sub(r"[()*]", "", ident)
    ident = re.sub(r"\s+", "-", ident).strip("-")
    return ident


def parse_number(text):
    return float(text.replace(",", ""))


def fmt(value):
    """Render a float without a trailing .0 so the TSV stays readable."""
    if value == int(value):
        return str(int(value))
    # Round to avoid floating-point noise (e.g. 8127.000000000001 -> 8127).
    rounded = round(value, 10)
    if rounded == int(rounded):
        return str(int(rounded))
    return repr(rounded)


def parse_distance(text, ident):
    """Return distance in parsecs from the distance/redshift field, or ''.

    Only the central value is used; error bars are ignored. A range written
    "a-b unit" (or "a to b unit") is not a central value and is left empty.
    A field that holds a number with a distance unit we cannot parse is a
    hard error.
    """
    if not text:
        return ""
    low = text.lower()
    if "unverified" in low or "not applicable" in low or "no parallax" in low:
        # A numeric distance may still follow (e.g. "no parallax. d > 7 kpc");
        # fall through and try to parse it, otherwise leave it empty.
        pass
    # A field that lists several measurements ("value ... (Author); value ...
    # (Author2)") names its central value with the FIRST complete expression.
    # The rest is dropped so that a second measurement -- or worse, the second
    # half of its "N +/- HI +/- LO unit" triple -- is never parsed as the
    # distance (NGC 4258 lists Reid 2019 first, then Humphreys 2013).
    text = re.split(r";", text, maxsplit=1)[0].strip()
    # A range "a-b unit" or "a to b unit" is not a central distance.
    if re.search(_NUM + r"\s*to\s+" + _NUM + r"\s*(?:Gpc|Mpc|kpc|pc)\b",
                 text, re.IGNORECASE) or \
       re.search(r"(?<![\d.(])" + _NUM + r"-" + _NUM + r"\s*(?:Gpc|Mpc|kpc|pc)\b",
                 text, re.IGNORECASE):
        return ""
    # The central value is the first number that is either directly followed
    # by a distance unit ("8.127 kpc") or followed by an error bar and then
    # the unit ("8277 +/- 9 pc", "8.127 ± 0.031 kpc", "450 +180 -190 Mpc").
    # A bare error bar ("9 pc" preceded by +/-) is never the central value.
    unit = r"(Gpc|Mpc|kpc|pc)\b"
    scale = {"pc": 1.0, "kpc": 1e3, "mpc": 1e6, "gpc": 1e9}
    # Error qualifiers ("(stat)", "(sys)") sit between the error and the unit
    # in "N +/- E (stat) +/- E (sys) Mpc" (NGC 4258); they are optional.
    stat = r"(?:\s*\(stat\))?"
    sysq = r"(?:\s*(?:\+/-|±)\s*" + _NUM + r"\s*\(sys\))?"
    # Try "N +/- E unit", "N ± E unit", "N +HI -LO unit", "N (+HI/-LO) unit",
    # each with the optional statistical/systematic qualifiers above.
    m = re.search(r"(" + _NUM + r")\s*(?:\+/-|±)\s*" + _NUM + stat + sysq + r"\s*" + unit,
                  text, re.IGNORECASE)
    if not m:
        m = re.search(r"(" + _NUM + r")\s*\+[0-9.]+\s+-[0-9.]+\s*" + unit,
                      text, re.IGNORECASE)
    if not m:
        m = re.search(r"(" + _NUM + r")\s*\(\+[0-9.]+/-[0-9.]+\)\s*" + unit,
                      text, re.IGNORECASE)
    if m:
        return fmt(parse_number(m.group(1)) * scale[m.group(2).lower()])
    # Try "N unit" where N is not an error bar.
    for m in re.finditer(r"(" + _NUM + r")\s*" + unit, text, re.IGNORECASE):
        prefix = text[:m.start()]
        if re.search(r"(?:±|\+/-|[+-])\s*$", prefix):
            continue  # this is an error bar, not the central value
        return fmt(parse_number(m.group(1)) * scale[m.group(2).lower()])
    if re.search(r"[0-9]\s*(Gpc|Mpc|kpc|pc)\b", text, re.IGNORECASE):
        raise CatalogError(f"distance, {ident}: unparseable distance {text!r}")
    return ""


def parse_redshift(text):
    if not text:
        return ""
    m = re.search(r"\bz\s*=\s*([0-9]+(?:\.[0-9]+)?)", text, re.IGNORECASE)
    if m:
        return m.group(1)
    m = re.fullmatch(r"(?:about\s+)?([0-9]+(?:\.[0-9]+)?)", text.strip(), re.IGNORECASE)
    if m:
        return m.group(1)
    return ""


def _mass_expression(text):
    """Parse the first explicit solar-mass expression in text.

    Returns (best, lo, hi, kind) where kind is 'value', 'range', 'limit' or
    'log'. best may be '' for ranges/limits. Raises ValueError if nothing
    matches. Units are mandatory so luminosities and exponent digits never
    match.
    """
    # log M = value (optionally with symmetric or asymmetric dex errors).
    m = re.search(r"log\s*(?:M\s*\(\s*M\s*/\s*Msun\s*\)|M|M_BH/Msun|\(M/Msun\))\s*=\s*"
                  r"([0-9]+(?:\.[0-9]+)?)"
                  r"(?:\s*(?:\+/-|±)\s*([0-9]+(?:\.[0-9]+)?))?"
                  r"(?:\s*\(\s*\+([0-9.]+)\s*/\s*-([0-9.]+)\s*\))?",
                  text, re.IGNORECASE)
    if m:
        val = float(m.group(1))
        best = 10.0 ** val
        if m.group(2):
            err = float(m.group(2))
            return fmt(best), fmt(10.0 ** (val - err)), fmt(10.0 ** (val + err)), "log"
        if m.group(3) and m.group(4):
            return (fmt(best), fmt(10.0 ** (val - float(m.group(4)))),
                    fmt(10.0 ** (val + float(m.group(3)))), "log")
        return fmt(best), "", "", "log"
    # log(M/Msun) = a-b  (a dex range, e.g. pg1302-102).
    m = re.search(r"log\s*\(\s*M\s*/\s*Msun\s*\)\s*=\s*([0-9.]+)\s*-\s*([0-9.]+)",
                  text, re.IGNORECASE)
    if m:
        return "", fmt(10.0 ** float(m.group(1))), fmt(10.0 ** float(m.group(2))), "range"
    # Range: "a to b Msun" or "a-b Msun" or "a Msun < M < b Msun".
    # The solar-mass unit is mandatory (a bare "3.4 -3.0" is an error bar, not
    # a range) and a leading number must not be followed by an asymmetric
    # error expression ("63.1 +3.4 -3.0 Msun" is N +HI -LO, handled below).
    m = re.search(r"(?<![-+.0-9])(" + _NUM + r")\s*(?:to|-)\s*(" + _NUM + r")\s*"
                  + _MSUN + r"(?!\s*[+-])", text, re.IGNORECASE)
    if m:
        return "", fmt(parse_number(m.group(1))), fmt(parse_number(m.group(2))), "range"
    # GW remnant mass: "M_f = N +HI -LO Msun" (or symmetric "N +/- E"). The
    # remnant is anchored by M_f so component masses (m1 = ...) are not taken.
    m = re.search(r"M_f\s*=\s*(" + _NUM + r")\s*"
                  r"(?:\(\s*\+([0-9.]+)\s*/\s*-([0-9.]+)\s*\)"
                  r"|\+([0-9.]+)\s+-([0-9.]+)"
                  r"|(?:\+/-|±)\s*(" + _NUM + r"))?"
                  r"(?:\s*e\s*([0-9]+))?\s*" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(7) or 0)
        center = parse_number(m.group(1)) * 10 ** exp
        if m.group(4) and m.group(5):
            return (fmt(center),
                    fmt(center - float(m.group(5)) * 10 ** exp),
                    fmt(center + float(m.group(4)) * 10 ** exp), "value")
        if m.group(2) and m.group(3):
            return (fmt(center),
                    fmt(center - float(m.group(3)) * 10 ** exp),
                    fmt(center + float(m.group(2)) * 10 ** exp), "value")
        if m.group(6):
            err = parse_number(m.group(6)) * 10 ** exp
            return fmt(center), fmt(center - err), fmt(center + err), "value"
        return fmt(center), "", "", "value"
    m = re.search(r"(" + _NUM + r")\s*" + _MSUN + r"\s*<\s*M\s*<\s*(" + _NUM + r")\s*" + _MSUN,
                  text, re.IGNORECASE)
    if m:
        return "", fmt(parse_number(m.group(1))), fmt(parse_number(m.group(2))), "range"
    # Upper / lower limits.
    m = re.search(r"(?:upper limit|<|less than|below)\s*(?:about\s+)?(" + _NUM +
                  r")\s*(?:e\s*([0-9]+)\s*)?" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(2) or 0)
        return "", "", fmt(parse_number(m.group(1)) * 10 ** exp), "limit"
    m = re.search(r"(?:lower limit|>|above|more than|at least|minimum of)\s*(?:about\s+)?("
                  + _NUM + r")\s*(?:e\s*([0-9]+)\s*)?" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(2) or 0)
        return "", fmt(parse_number(m.group(1)) * 10 ** exp), "", "limit"
    # Symmetric error with optional stat/sys and a shared exponent:
    #   N +/- E (stat) (+/- E (sys))? e EXP M_sun   or   N +/- E M_sun
    m = re.search(r"(" + _NUM + r")\s*(?:\+/-|±)\s*(" + _NUM + r")"
                  r"(?:\s*\(stat\))?"
                  r"(?:\s*(?:\+/-|±)\s*(" + _NUM + r")\s*\(sys\))?"
                  r"(?:\s*\(\s*\+([0-9.]+)/-([0-9.]+)\s+sys\s*\))?"
                  r"(?:\s*e\s*([0-9]+))?\s*" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(6) or 0)
        center = parse_number(m.group(1)) * 10 ** exp
        err = parse_number(m.group(2)) * 10 ** exp
        if m.group(3):
            err = (err ** 2 + (parse_number(m.group(3)) * 10 ** exp) ** 2) ** 0.5
        if m.group(4) and m.group(5):
            # Both a statistical and an asymmetric systematic error apply:
            # combine them in quadrature rather than discarding the stat.
            stat = err / 10 ** exp
            sys_hi = float(m.group(4))
            sys_lo = float(m.group(5))
            lo = center - (stat ** 2 + sys_lo ** 2) ** 0.5 * 10 ** exp
            hi = center + (stat ** 2 + sys_hi ** 2) ** 0.5 * 10 ** exp
            return fmt(center), fmt(lo), fmt(hi), "value"
        return fmt(center), fmt(center - err), fmt(center + err), "value"
    # Asymmetric error: N (+HI/-LO) e EXP M_sun  or  N +HI -LO e EXP M_sun.
    # The solar-mass unit must follow the error bar so that luminosities
    # ("1.2e42 erg/s") are not mistaken for masses.
    m = re.search(r"(" + _NUM + r")\s*(?:\(\s*\+([0-9.]+)\s*/\s*-([0-9.]+)\s*\)"
                  r"|\+([0-9.]+)\s+-([0-9.]+))"
                  r"(?:\s*e\s*([0-9]+))?\s*" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(6) or 0)
        hi = float(m.group(2) or m.group(4))
        lo = float(m.group(3) or m.group(5))
        center = parse_number(m.group(1)) * 10 ** exp
        return fmt(center), fmt(center - lo * 10 ** exp), fmt(center + hi * 10 ** exp), "value"
    # Scientific notation without error: N e EXP M_sun / N x 10^EXP M_sun.
    m = re.search(r"(?:about\s+)?(" + _NUM + r")\s*(?:e\s*([0-9]+)|x\s*10\s*\^?\s*([0-9]+))"
                  r"\s*" + _MSUN, text, re.IGNORECASE)
    if m:
        exp = int(m.group(2) or m.group(3))
        return fmt(parse_number(m.group(1)) * 10 ** exp), "", "", "value"
    # Plain number with a solar-mass unit (commas allowed).
    m = re.search(r"(?:about\s+)?(" + _NUM + r")\s*" + _MSUN, text, re.IGNORECASE)
    if m:
        return fmt(parse_number(m.group(1))), "", "", "value"
    raise ValueError("no solar-mass expression")


def parse_mass(text, ident):
    """Return (best, lo, hi) for an entry's mass field, or ('','','')."""
    if not text:
        return "", "", ""
    if ident == "phoenix-a":
        return "", "", ""
    # A "mass function" value is the binary mass function, not the black hole
    # mass. It must never be parsed into the entry's mass. For V404 Cyg the
    # field lists the dynamical BH mass (9.0 Msun) and, as a sub-bullet, the
    # mass function (6.08 Msun); dropping that bullet keeps the primary
    # statement intact.
    low = text.lower()
    if "mass function" in low and ident == "v404-cyg":
        # field() flattens bullets onto one line with " - " separators;
        # drop only the bullet that carries the mass function.
        parts = [p for p in re.split(r"\s+-\s+", text)
                 if "mass function" not in p.lower()]
        text = " - ".join(parts)
        low = text.lower()
    # An exclusion bound ("rules out masses > 50,000 Msun", "excluded above")
    # is an UPPER limit, not a lower one. The omega Centauri field states a
    # firm floor (8,200 Msun), lists a superseded "raised to" figure, and then
    # rules masses out above 50,000. Keeping only the firm-floor bullet leaves
    # the stated lower limit and prevents an inverted or superseded bound.
    if ident == "omega-cen-imbh":
        parts = [p for p in re.split(r"\s+-\s+", text)
                 if "rules out" not in p.lower()
                 and "raised to" not in p.lower()]
        text = " - ".join(parts)
        low = text.lower()
    if any(marker in low for marker in NO_MASS_MARKERS):
        # The primary statement is that no mass is measured/verified. Secondary
        # unverified numbers in the same field must not become a mass.
        if ident in NO_BEST_MASS or ident in {"phoenix-a", "lb-1", "gs-1354",
                                              "igr-j17091", "1e-1740", "ms0735",
                                              "hercules-a", "sn-1997d", "w49b",
                                              "cxou-j132527", "tde-first-context"}:
            return "", "", ""
    try:
        best, lo, hi, kind = _mass_expression(text)
    except ValueError:
        if re.search(r"[0-9]", text) and re.search(_MSUN, text, re.IGNORECASE):
            raise CatalogError(f"mass, {ident}: unparseable mass field {text!r}")
        return "", "", ""
    if ident in NO_BEST_MASS:
        # A range/limit/model with no single best value: keep the bounds,
        # do not invent a "best" out of them. For the omega Centauri floor
        # ("Firm lower limit of about 8,200 Msun"), the parser reads the
        # bound as a bare value; it is a lower limit, so move it to lo.
        if ident == "omega-cen-imbh" and best and not lo and not hi:
            best, lo = "", best
        best = ""
    return best, lo, hi


# The catalog carries a single mass-measurement method per object (the
# supermassive entries put it in their own "method / status" field). For
# stellar and gw/exotic entries the research notes record the method only as a
# "Method:" sub-bullet inside the mass field, or not at all, so the field is
# filled from explicit per-entry values taken verbatim from those notes.
# Entries with no measurable black-hole mass carry no method.
MASS_METHOD = {
    # Stellar entries: verbatim from the "Method:" sub-bullet of the mass field.
    "cyg-x1": "dynamical (optical light-curve and O-star radial-velocity refit)",
    "v404-cyg": "dynamical (near-infrared ellipsoidal light-curve modelling, corrected for disk light)",
    "grs-1915": "dynamical (donor radial-velocity solution combined with parallax distance and jet-based inclination)",
    "gx-339-4": "dynamical (mass function from donor radial-velocity curve; inclination 37 to 78 deg)",
    "a0620-00": "dynamical (inclination 51.0 +/- 0.9 deg from 30 years of light curves with disk light modelled)",
    "xte-j1118": "dynamical (ellipsoidal modelling)",
    "gro-j1655": "dynamical (quiescent ellipsoidal light curves)",
    "lmc-x1": "dynamical (optical spectroscopy and optical/NIR light curves)",
    "m33-x7": "dynamical plus stellar-atmosphere modelling of the donor",
    "maxi-j1820": "dynamical (radial velocity plus rotational broadening)",
    "ogle-2011-blg-0462": "microlensing light curve plus HST astrometric deflection",
    # Stellar entries: method stated inline in the mass field, not a bullet.
    "grs-1124": "dynamical (inclination 43.2 +/- 2.1 deg)",
    "v4641-sgr": "dynamical",
    "lmc-x3": "dynamical (inclination 69.24 +/- 0.72 deg)",
    "gaia-bh1": "Gaia astrometric orbit plus radial velocities",
    "gaia-bh2": "Gaia astrometric orbit plus radial velocities",
    "gaia-bh3": "pre-release Gaia DR4 astrometric orbit, validated by Gaia radial velocities",
    "xte-j1550": "dynamical",
    # Stellar entries: the research notes state no mass-measurement method.
    "ic10-x1": "none stated (radial-velocity claims disputed)",
    "ss-433": "none stated (disputed)",
    "gs-2000": "ellipsoidal light curves plus spectroscopy",
    "1e-1740": "none (no dynamical mass)",
    "gro-j0422": "none stated",
    "xte-j1650": "none stated (mass-function limit)",
    "4u-1543": "none stated (mass-range assumption)",
    "igr-j17091": "none stated",
    "sn-1997d": "none (candidate remnant)",
    "w49b": "none (candidate remnant)",
    "cxou-j132527": "none (candidate)",
    "lb-1": "none stated",
    "ngc300-x1": "dynamical (C IV emission-line radial velocity, line-tracing assumption)",
    "maxi-j1659": "dynamical (H-alpha K2 emission-line radial velocity)",
    "gs-1354": "none (no mass value verified)",
    # gw/exotic: gravitational-wave detections are all matched-filter waveform
    # parameter estimation (the notes cite matched-filter SNR for every event).
    "gw150914": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw151226": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw170104": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw170608": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw170814": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw190412": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw190521": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw190814": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw230529": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw231123": "matched-filter waveform parameter estimation (gravitational waves)",
    "gw250114": "matched-filter waveform parameter estimation (gravitational waves)",
    # Exotic (gw-exotic.md entries with no GW content): values taken verbatim
    # from each entry's own mass-field prose in the research notes.
    "hlx-1": "none (Eddington limit, disk-spectral fit, and radio-flare estimates disagree)",
    "omega-cen-imbh": "stellar kinematics (fast-star velocities near the cluster centre)",
    "m82-x1": "inverse-mass scaling of twin QPOs (X-ray timing)",
    "ngc205-imbh": "dynamical (spectroscopy and kinematics, model fit)",
    "g1-imbh": "dynamical (axisymmetric orbit models)",
    "at2022cmc": "none (upper limit only; model-dependent)",
    "tde-first-context": "none (historical context; no mass measured)",
    "sdss-j1201-30": "none (TDE flare; SMBH binary is a light-curve model, not a measurement)",
    "pg1302-102": "broad-line-region mass relation (quasar BLR dynamics)",
    "sdss-j1502-1115": "broad-line-region mass relation (dual-AGN BLR dynamics)",
}


def parse_mass_method(fields, ident, group):
    """Return the object's mass-measurement method, or '' when none applies.

    The research notes state the method in different places depending on the
    entry style: supermassive entries use a top-level "method / status" field;
    stellar entries hide it in a "Method:" sub-bullet inside the mass field.
    The gw/exotic notes never use a "Method:" bullet -- GW detections are all
    measured by matched-filter waveform fitting -- so they are filled from the
    explicit MASS_METHOD table.
    """
    # 1. A top-level method field ("method / status" or "method").
    for label in ("method / status", "method"):
        if label in fields and fields[label].strip():
            return fields[label].strip()
    # 2. A "Method:" sub-bullet inside the mass field.
    mass_field = field(fields, "mass", "bh mass", "compact object mass", "masses")
    if not mass_field:
        for label in fields:
            if label.startswith("masses") or label.startswith("mass ("):
                mass_field = fields[label]
                break
    for line in mass_field.splitlines():
        if "method:" in line.lower():
            return line.strip().lstrip("-").strip()
    # 3. Explicit per-entry table (stellar inline statements, gw/exotic events,
    #    and entries whose notes state no method at all).
    return MASS_METHOD.get(ident, "")


def parse_spin(text, ident):
    """Return the best dimensionless spin, or '' when none is measured.

    Lower bounds (a* > x) and conditional misalignment values are not a best
    spin. GW remnant spins use a_f / chi_f.
    """
    if not text:
        return ""
    low = text.lower()
    if "not measured" in low or "unverified" in low or "unknown" in low or "unconstrained" in low:
        return ""
    if ident == "cyg-x1":
        return ""  # only a lower bound a* > 0.9985 is published
    if ident == "v404-cyg":
        return ""  # no consensus spin value verified
    m = re.search(r"(?:a\*?|a_f|chi_f)\s*=\s*(-?[0-9]+(?:\.[0-9]+)?)", text)
    if m:
        return m.group(1)
    m = re.search(r"(?:a\*?|spin)\s+(-?[0-9]+(?:\.[0-9]+)?)", text)
    if m:
        return m.group(1)
    return ""


def parse_confidence(text, ident, inventory):
    """The entry's OWN confidence label from the controlled vocabulary.

    The vocabulary is matched as explicit labels, not by substring search over
    prose: "not measured" must not match "measured". Negated plurals ("not
    candidates") and negation with intervening words ("not directly measured",
    "not a candidate") are rejected too. Negation is scoped to its own clause
    so a "not ..." about one quantity cannot cancel another quantity's label.
    When a field lists several labels, the most severe status wins.
    """
    if ident in inventory and inventory[ident].get("confidence"):
        label = inventory[ident]["confidence"].strip()
        if label not in CONFIDENCE_VOCAB:
            raise CatalogError(
                f"confidence, {ident}: inventory label {label!r} outside vocabulary")
        return label
    if not text:
        raise CatalogError(f"confidence, {ident}: missing confidence field")
    found = set()
    # Punctuation separates clauses; hyphens stay inside words ("model-dependent",
    # "not-measured") so the lookbehind below can reject hyphenated negations.
    for clause in re.split(r"[^\w\s-]+", text.lower()):
        low = " " + re.sub(r"\s+", " ", clause).strip() + " "
        # Strip negated spans before scanning: "not measured", "not candidates",
        # "not directly measured", "not a candidate". At most two intervening
        # words, and only within this clause.
        for label in CONFIDENCE_PRIORITY:
            low = re.sub(r"\b(?:not|never)\s+(?:[\w-]+\s+){0,2}?"
                         + re.escape(label) + r"s?(?![\w-])", " ", low)
        for label in CONFIDENCE_PRIORITY:
            # The label may stand alone or as a plural ("candidates");
            # "not-measured", "unmeasured" and "measurement" do not count.
            if re.search(r"(?<![\w-])" + re.escape(label) + r"s?(?![\w-])", low):
                found.add(label)
    if not found:
        raise CatalogError(f"confidence, {ident}: no controlled label in {text!r}")
    for label in CONFIDENCE_PRIORITY:
        if label in found:
            return label


def split_sources(block, group):
    """Split a sources field into individual citations.

    ``parse_fields`` keeps one line per bullet, so every "- " line (and the
    first bullet's tail) is one citation. In supermassive.md citations are
    separated by ';' instead of bullets.
    """
    out = []
    for line in block.split("\n"):
        line = line.strip()
        if not line:
            continue
        if group == "supermassive":
            # Supermassive sources are separated by ';'.
            for chunk in line.split(";"):
                chunk = re.sub(r"\s+", " ", chunk).strip(" -").strip()
                if chunk:
                    out.append(chunk)
        else:
            # Drop the bullet marker; keep the first bullet's tail intact.
            chunk = re.sub(r"^\s*-\s+", "", line)
            chunk = re.sub(r"\s+", " ", chunk).strip()
            if chunk:
                out.append(chunk)
    return out


_PROSE_RE = re.compile(
    r"^(the|this|see|for|a|an|it|we|they|our|that|these|which)\b",
    re.IGNORECASE)


def parse_sources(block, group, ident, sourcemap):
    keys = []
    for line in split_sources(block, group):
        doi = re.search(r"\bdoi:?\s*([^,; )]+)", line, re.IGNORECASE)
        arxiv = re.search(r"\barXiv:\s*([^,; )]+)", line, re.IGNORECASE)
        doi_id = doi.group(1).rstrip(".") if doi else ""
        arxiv_id = arxiv.group(1).rstrip(".") if arxiv else ""
        # Skip prose continuation notes (sub-bullets of the primary source
        # field) that contain a stray "DOI was" fragment but no real citation.
        stripped = line.lstrip("- ").strip()
        is_prose = bool(_PROSE_RE.match(stripped))
        if (doi_id or arxiv_id) and not is_prose:
            citation = re.sub(r",?\s*(?:doi:?\s*[^,; )]+|arXiv:\s*[^,; )]+)",
                              "", line, flags=re.IGNORECASE)
            citation = _clean(citation).rstrip(".").strip()
            # Drop stray commas left behind when a number was removed.
            citation = re.sub(r"\s*,\s*$", "", citation)
            citation = re.sub(r",\s*,\s*", ", ", citation)
            # Close a truncated parenthetical (e.g. "Bosman et al. (published
            # in Nature Astronomy per the repository record" missing ").").
            citation = re.sub(r"\(([^()]+)$", r"(\1)", citation)
            if not citation:
                # An arXiv-only line with no paper citation text: fill it from
                # the research note's own source bullet so docs/BLACKHOLE-
                # OBJECTS.md renders one continuous citation instead of an
                # empty cell splitting the reference.
                citation = ARXIV_CITATIONS.get(arxiv_id, "")
            key = "src-" + (doi_id.lower().replace("/", "-") if doi_id
                            else "arxiv-" + arxiv_id.lower())
            sourcemap[key] = (citation, doi_id, arxiv_id)
            if key not in keys:
                keys.append(key)
        elif ident in CITATION_ONLY and not is_prose:
            key = "citation-only-" + ident
            sourcemap[key] = (_clean(line).rstrip("."), "", "")
            if key not in keys:
                keys.append(key)
    if not keys:
        raise CatalogError(f"sources, {ident}: no source key parsed")
    return keys


def constellation_for(host, group):
    if not host:
        return ""
    # Strip verification parentheticals from the WHOLE host string first, with
    # the note's content included (the constellation it describes was not
    # re-verified). Splitting on "," or ";" before this left a truncated,
    # unbalanced parenthesis when the note followed a comma ("Sagittarius,
    # not re-verified)") and the note could no longer be removed.
    host = re.sub(r"\([^)]*(?:not re-verified|unverified)[^)]*\)", "", host,
                  flags=re.IGNORECASE).strip()
    if group == "supermassive":
        const = host.split(";")[-1].strip() if ";" in host else host.strip()
    else:
        const = host.split(",")[0].strip()
    return const.strip()


def classify(klass, ident, group):
    if ident in ENV_OVERRIDE:
        return ENV_OVERRIDE[ident]
    low = klass.lower()
    if group == "gw" and re.search(r"\bmerger\b", low):
        return "merger", "merger"
    if group == "gw" and re.search(r"\bbinary\b", low):
        return "binary", "binary"
    if re.search(r"\bbinary\b", low):
        return "binary", "binary"
    if group == "exotic":
        # A "gw/exotic" research entry that is not a GW detection: IMBH
        # candidates live in clusters/halos/galaxies, TDEs and binary
        # candidates in galactic nuclei.
        if re.search(r"\bintermediate-mass\b|\bimbh\b", low):
            return ("cluster", "single") if "cluster" in low else ("galaxy", "single")
        if re.search(r"\btidal\b|\bdisruption\b|\btde\b", low):
            return "galaxy-nucleus", "tidal-disruption"
        return "galaxy-nucleus", "binary-candidate"
    if group == "stellar":
        return "stellar", "single"
    if group == "supermassive":
        return "supermassive", "single"
    return "galaxy", "single"


def load_inventory():
    inv = {}
    path = RESEARCH / "INVENTORY.tsv"
    if not path.exists():
        return inv
    with path.open(encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            slug = (row.get("slug") or "").strip()
            if slug:
                if slug in inv:
                    raise CatalogError(f"inventory: duplicate slug {slug!r}")
                inv[slug] = row
    return inv


def make_entry(group, title, body, inventory, sourcemap):
    fields, _order = parse_fields(body, title)
    ident = slug_for(group, title, fields)
    name = field(fields, "name / designation", "designation / date") or title
    # The field keeps one line per bullet; take the first line. If that line
    # starts with a bullet (designation given as a bullet list, e.g. HLX-1 or
    # the TDE context entry), strip the marker.
    name = name.split("\n")[0].strip(" -").strip()
    klass = field(fields, "class")
    host = field(fields, "host / constellation", "constellation / host")
    constellation = constellation_for(host, group)
    dist_field = field(fields, "distance", "distance / redshift")
    if not dist_field:
        for label in fields:
            if label.startswith("distance / redshift"):
                dist_field = fields[label]
                break
    redshift = parse_redshift(field(fields, "redshift") or dist_field)
    distance = parse_distance(dist_field, ident)
    mass_field = field(fields, "mass", "bh mass", "compact object mass", "masses")
    if not mass_field:
        for label in fields:
            if label.startswith("masses") or label.startswith("mass ("):
                mass_field = fields[label]
                break
    best, lo, hi = parse_mass(mass_field, ident)
    method = parse_mass_method(fields, ident, group)
    confidence = parse_confidence(field(fields, "confidence"), ident, inventory)
    spin = field(fields, "spin", "spins")
    spin_best = parse_spin(spin, ident)
    caption = field(fields, "caption").strip('"').strip()
    caption = CAPTION_OVERRIDES.get(ident, caption)
    if not caption:
        raise CatalogError(f"caption, {ident}: missing caption")
    if re.search(r"-{3,}", caption):
        raise CatalogError(f"caption, {ident}: horizontal rule leaked into caption")
    # The sources field is parsed from its raw multi-line value (parse_fields
    # keeps one line per bullet); other fields are flattened via field().
    src_block = ""
    for src_name in ("sources", "primary sources", "primary source"):
        if src_name in fields:
            src_block = fields[src_name]
            break
    srcs = parse_sources(src_block, group, ident, sourcemap)
    caveats = field(fields, "caveats")
    if len(caption) > 90:
        caveats = (caveats + "; " if caveats else "") + "caption-wrap: over 90 characters; wrap in HUD"
    env, scene = classify(klass, ident, group)
    return [ident, name, group, klass, host, constellation, redshift, distance,
            "", best, lo, hi, method, confidence, spin_best, "", "", spin,
            "", "", "", env, scene, str(int(ident in FEATURED)), caption,
            ";".join(srcs), caveats]


SKIP_TITLES = {"Core list", "Addendum 1 (coordinator checklist)", "Addendum 2",
               "Addendum 3", "Addendum 4", "Could not verify"}
# gw-exotic.md is a research file, not a group label: it mixes gravitational-wave
# detections (GWTC events) with electromagnetic-only entries (IMBH candidates,
# TDEs, an SMBH binary candidate). The research file itself calls its section
# "gw/exotic", and none of those ten are GW detections, so they are emitted
# under "exotic" while the actual merger rows keep "gw".
_EXOTIC_NOT_GW = {"hlx-1", "omega-cen-imbh", "m82-x1", "ngc205-imbh",
                  "g1-imbh", "at2022cmc", "tde-first-context",
                  "sdss-j1201-30", "pg1302-102", "sdss-j1502-1115"}


def _group_for_entry(fname, ident, row_group):
    if fname != "gw-exotic.md":
        return row_group
    return "exotic" if ident in _EXOTIC_NOT_GW else row_group


def generate(outdir):
    sourcemap = {}
    inventory = load_inventory()
    rows = []
    for fname, group in (("supermassive.md", "supermassive"),
                         ("stellar.md", "stellar"), ("gw-exotic.md", "gw")):
        for title, body in entries(RESEARCH / fname):
            if title in SKIP_TITLES:
                continue
            if fname == "supermassive.md" and title.startswith(("Compiled", "Conventions")):
                continue
            if fname == "gw-exotic.md" and not re.match(r"\d+\. ", title):
                continue
            row = make_entry(group, re.sub(r"^\d+\.\s*", "", title), body,
                            inventory, sourcemap)
            row[2] = _group_for_entry(fname, row[0], row[2])
            rows.append(row)
    ids = [r[0] for r in rows]
    if len(ids) != len(set(ids)):
        raise CatalogError("id: duplicate identifiers")
    outdir.mkdir(parents=True, exist_ok=True)
    write_tsv(outdir / "blackhole-objects.tsv", OBJECTS, rows)
    write_tsv(outdir / "blackhole-sources.tsv", SOURCES,
              [[k, *v] for k, v in sorted(sourcemap.items())])
    return rows, sourcemap


def write_tsv(path, columns, rows):
    with path.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(columns)
        w.writerows(rows)


def emit_header(tsv, out):
    with tsv.open(encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f, delimiter="\t")
        rows = list(reader)
        columns = set(reader.fieldnames or [])
    missing = [c for c in OBJECTS if c not in columns]
    if missing:
        raise CatalogError(f"header, {tsv}: missing columns {', '.join(missing)}")

    def cstr(v):
        v = v.replace('\\', '\\\\').replace('"', '\\"')
        v = re.sub(r"[\r\n\t]", " ", v)
        return '"' + v + '"'

    def numval(v, ident, col):
        # Numeric columns are emitted verbatim into C initializers: anything
        # that is not a finite number is malformed input and fails closed.
        if not v:
            return "NAN"
        try:
            finite = math.isfinite(float(v))
        except ValueError:
            finite = False
        if not finite:
            raise CatalogError(f"header, {ident}: {col} is not a finite number: {v!r}")
        return v

    fields = ["id", "name", "group", "class", "host", "constellation"]
    numeric = ["redshift", "distance_pc", "mass_best_msun", "mass_lo_msun", "mass_hi_msun"]
    tail = ["mass_method", "confidence"]
    sn = ["spin_best", "spin_lo", "spin_hi"]
    with out.open("w", encoding="utf-8") as f:
        f.write('#ifndef BLACKHOLE_CATALOG_H\n#define BLACKHOLE_CATALOG_H\n'
                '#include <math.h>\n#include <stddef.h>\n#include <string.h>\n'
                'typedef struct bh_object { const char *id,*name,*group,*klass,*host,*constellation; '
                'double redshift,distance_pc; double mass_best,mass_lo,mass_hi; '
                'const char *mass_method,*confidence; double spin_best,spin_lo,spin_hi; '
                'const char *spin_basis; double incl_lo,incl_hi; '
                'const char *incl_axis,*environment,*scene; int featured; '
                'const char *caption,*sources,*caveats; } bh_object;\n'
                'static const bh_object bh_objects[] = {\n')
        for r in rows:
            ident = r["id"] or "<missing id>"
            vals = [cstr(r[x]) for x in fields]
            vals += [numval(r[x], ident, x) for x in numeric]
            vals += [cstr(r[x]) for x in tail]
            vals += [numval(r[x], ident, x) for x in sn]
            vals += [cstr(r["spin_basis"]),
                     numval(r["inclination_lo_deg"], ident, "inclination_lo_deg"),
                     numval(r["inclination_hi_deg"], ident, "inclination_hi_deg")]
            vals += [cstr(r[x]) for x in ("inclination_axis", "environment", "scene")]
            if r["featured"] not in ("0", "1"):
                raise CatalogError(
                    f"header, {ident}: featured must be 0 or 1, got {r['featured']!r}")
            vals += [r["featured"], cstr(r["caption"]), cstr(r["sources"]), cstr(r["caveats"])]
            f.write("{" + ",".join(vals) + "},\n")
        f.write('};\n'
                'static inline size_t bh_catalog_count(void) { return sizeof(bh_objects)/sizeof(bh_objects[0]); }\n'
                'static inline const bh_object *bh_catalog_at(size_t i) { return i < bh_catalog_count() ? &bh_objects[i] : NULL; }\n'
                'static inline const bh_object *bh_object_find(const char *id) { if (!id) return NULL; '
                'for (size_t i=0;i<bh_catalog_count();i++) if (!strcmp(id,bh_objects[i].id)) return &bh_objects[i]; return NULL; }\n'
                'static inline int bh_object_known(double v) { return !isnan(v); }\n#endif\n')


def _doc_mass(r):
    if r["mass_best_msun"]:
        mass = f'{r["mass_best_msun"]} M☉'
    elif r["mass_lo_msun"] and r["mass_hi_msun"]:
        mass = f'{r["mass_lo_msun"]}–{r["mass_hi_msun"]} M☉'
    elif r["mass_hi_msun"]:
        mass = f'< {r["mass_hi_msun"]} M☉'
    elif r["mass_lo_msun"]:
        mass = f'> {r["mass_lo_msun"]} M☉'
    else:
        mass = "—"
    method = r["mass_method"] or "method not stated"
    return f"{mass} ({method}; {r['confidence']})"


def _doc_distance(r):
    parts = []
    if r["distance_pc"]:
        parts.append(f'{r["distance_pc"]} pc')
    if r["redshift"]:
        parts.append(f'z={r["redshift"]}')
    return "; ".join(parts) if parts else "—"


def emit_docs(tsv, sources_tsv, out):
    with tsv.open(encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    with sources_tsv.open(encoding="utf-8", newline="") as f:
        sourcemap = {r["key"]: r for r in csv.DictReader(f, delimiter="\t")}
    lines = [
        "# Black Hole object catalog",
        "",
        "This catalog covers every researched entry in "
        "[docs/research/blackhole-objects](research/blackhole-objects/README.md). "
        "The research notes are the source of truth; `data/blackhole-objects.tsv` and "
        "`data/blackhole-sources.tsv` are converted by `tools/bh_catalog_from_research.py`. "
        "A consistency test regenerates both TSVs and compares them byte-for-byte.",
        "",
        "Confidence: **measured** means directly constrained by dynamics, geometry or "
        "gravitational waves; **estimated** means derived using assumptions such as a virial "
        "relation; **model-dependent** means the value varies materially with the physical "
        "model; **disputed** means published results conflict or the interpretation is "
        "questioned; **candidate** means the black-hole interpretation is unconfirmed. "
        "Unknown numerics are empty in TSV and `NAN` in C. Captions above 90 characters "
        "carry `caption-wrap:` in caveats for HUD wrapping.",
        "",
        "Group: **supermassive**, **stellar** and **gw** follow the research files "
        "(supermassive.md, stellar.md, gw-exotic.md). gw-exotic.md also holds "
        "electromagnetic-only entries (IMBH candidates, tidal-disruption events and an "
        "SMBH binary candidate) that have no gravitational-wave content; they are emitted "
        "under the group **exotic**, while the eleven actual GW detections keep **gw**.",
        "",
        "The two citation-only source keys are intentional. GS 2000+25 has a paper citation "
        "but no DOI/arXiv identifier found in the research, and 1E 1740.7-2942 cites a source "
        "without a traceable identifier. Their identifiers remain blank.",
        "",
        "| ID | Name | Class | Mass (method; confidence) | Distance / redshift | Spin | Sources |",
        "|---|---|---|---|---|---|---|",
    ]
    for r in rows:
        citations = []
        for key in r["sources"].split(";"):
            src = sourcemap.get(key)
            if not src:
                continue
            text = src["citation"]
            if src["doi"]:
                text += f', DOI {src["doi"]}'
            if src["arxiv"]:
                text += f', arXiv:{src["arxiv"]}'
            citations.append(text)
        spin = r["spin_best"] if r["spin_best"] else "—"
        cells = [r["id"], r["name"], r["class"], _doc_mass(r), _doc_distance(r),
                 spin, "; ".join(citations)]
        cells = [c.replace("|", "\\|") for c in cells]
        lines.append("| " + " | ".join(cells) + " |")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--outdir", type=Path, help="staging directory for a historical import")
    p.add_argument("--header", type=Path)
    p.add_argument("--header-only", action="store_true")
    p.add_argument("--docs", type=Path)
    a = p.parse_args()
    if a.header_only and a.header is None:
        p.error("--header-only requires --header")
    try:
        if a.header_only:
            emit_header(ROOT / "data/blackhole-objects.tsv", a.header)
            return 0
        if a.outdir is None:
            p.error("--outdir is required for a historical import")
        if a.outdir.resolve() == ROOT / "data":
            p.error("choose a staging directory outside the curated catalog directory")
        rows, sourcemap = generate(a.outdir)
        if a.header:
            emit_header(a.outdir / "blackhole-objects.tsv", a.header)
        if a.docs:
            emit_docs(a.outdir / "blackhole-objects.tsv",
                      a.outdir / "blackhole-sources.tsv", a.docs)
    except (CatalogError, FileNotFoundError) as exc:
        print(f"bh_catalog_from_research: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())