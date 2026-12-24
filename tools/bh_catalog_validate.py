#!/usr/bin/env python3
"""Validate the Black Hole catalog enrichment (data/blackhole-enrichment.json).

The enrichment is an additive, optional layer over data/blackhole-objects.tsv:
per catalog id it carries measured values with uncertainty, method, a
confidence tag, and references into data/blackhole-references.tsv. The engine
does not read it; the data panel does. This validator keeps it honest:

* every id exists in the object table and every reference key exists in the
  reference table, with a well-formed DOI / arXiv id / year / verified date;
* numbers are in range and units (pc, Msun, degrees, spin -1..1), with bounds
  ordered and uncertainties non-negative;
* a field tagged "measured" cites at least one reference, and a candidate or
  disputed object never carries a "measured" mass;
* an enriched mass or distance that differs from the TSV row must be listed
  as a correction (old and new value, evidence), never silently diverge;
* text is plain: sentence counts, no internal host names or LAN addresses.

Usage: bh_catalog_validate.py [--root DIR] [--json]; exit 1 on any problem.
"""
import argparse
import csv
from datetime import date
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONFIDENCE = ("measured", "estimated", "class-typical", "illustrative", "unverified", "contested")
AUDIT_STATUS = ("verified", "corrected", "unverified", "contested", "partly-verified")
NUMERIC_BLOCKS = {
    "distance": ("value_pc", "err_lo_pc", "err_hi_pc"),
    "redshift": ("value", "err", "err_lo", "err_hi"),
    "mass": ("best_msun", "err_lo_msun", "err_hi_msun", "lower_limit_msun",
             "upper_limit_msun", "range_lo_msun", "range_hi_msun", "primary_best_msun"),
    "spin": ("value", "err_lo", "err_hi", "lower_limit"),
    "inclination": ("value_deg", "err_lo_deg", "err_hi_deg"),
}
# Blocks that may be a limit or a range instead of a best value.
LIST_RANGES = {"mass": "range_msun", "inclination": "range_deg"}
REF_FIELDS = ("authors", "year", "journal", "title", "doi", "arxiv", "bibcode",
              "verified", "verify_note")
DOI_RE = re.compile(r"^10\.\d{4,9}/\S+$")
ARXIV_RE = re.compile(r"^(\d{4}\.\d{4,5}|[a-z\-]+(\.[A-Z]{2})?/\d{7})(v\d+)?$")
BIBCODE_RE = re.compile(r"^\d{4}[A-Za-z0-9.&]{15}$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
PRIVATE_RE = re.compile(r"\b(?:192\.168|10\.\d+\.\d+|172\.(?:1[6-9]|2\d|3[01]))\.\d+(?:\.\d+)?\b")
INTERNAL_HOSTS = Path(__file__).with_name("internal-hosts.txt")


def host_pattern(names):
    """Match private machine addresses: a URL whose host has no dot, a .local
    or .lan name, and each listed name in a URL, with a port or as "NAME host"."""
    forms = [r"\b[a-z][a-z0-9+]*://[a-z0-9-]+(?![\w.-])",
             r"\b[a-z0-9-]+\.(?:local|lan)\b"]
    if names:
        name = r"\b(?:" + "|".join(map(re.escape, names)) + r")"
        forms.append(name + r"(?::\d+\b|\s+(?:build\s+)?host\b)")
    return re.compile("|".join(forms), re.I)


def internal_hosts(path=INTERNAL_HOSTS):
    """Machine names to reject, one per line. The list is site configuration
    and is not part of the public tree; without it only the forms are checked."""
    if not path.exists():
        return []
    lines = (ln.split("#")[0].strip() for ln in path.read_text(encoding="utf-8").splitlines())
    return [ln for ln in lines if ln]


HOST_RE = host_pattern(internal_hosts())
BRITISH = ("colour", "grey ", "metre", "centre", "behaviour", "metres",
           "kilometre", "neighbour", "utilis", "recognis", "favour")
HYPE = ("mind-blowing", "incredible", "monster", "terrifying", "mysterious",
        "unimaginable", "mind-boggling", "cosmic giant")


def _num(v):
    return isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v)


def _date(v):
    return isinstance(v, str) and DATE_RE.fullmatch(v)


def sentences(text):
    parts = re.split(r"(?<=[.!?])\s+(?=[A-Z0-9\"'(])", text.strip())
    return [p for p in parts if p]


def load(root):
    root = Path(root)
    with (root / "data/blackhole-objects.tsv").open(encoding="utf-8", newline="") as f:
        objs = {r["id"]: r for r in csv.DictReader(f, delimiter="\t")}
    refs = {}
    p = root / "data/blackhole-references.tsv"
    if p.exists():
        with p.open(encoding="utf-8", newline="") as f:
            for r in csv.DictReader(f, delimiter="\t"):
                refs[r["key"]] = r
    enr = json.loads((root / "data/blackhole-enrichment.json").read_text(encoding="utf-8"))
    return objs, refs, enr


def check_ref(key, r, problems):
    for c in REF_FIELDS:
        if r.get(c) is None:
            problems.append(f"ref {key}: missing column {c}")
    if not r.get("authors") or not r.get("title") or not r.get("journal"):
        problems.append(f"ref {key}: authors, title and journal are required")
    try:
        y = int(r.get("year", ""))
        if not 1900 <= y <= date.today().year + 1:
            problems.append(f"ref {key}: implausible year {y}")
    except (TypeError, ValueError):
        problems.append(f"ref {key}: year is not an integer")
    doi, arx, bib = r.get("doi", ""), r.get("arxiv", ""), r.get("bibcode", "")
    if not (doi or arx or bib):
        problems.append(f"ref {key}: needs a DOI, arXiv id or bibcode")
    if doi and not DOI_RE.match(doi):
        problems.append(f"ref {key}: malformed DOI {doi!r}")
    if arx and not ARXIV_RE.match(arx):
        problems.append(f"ref {key}: malformed arXiv id {arx!r}")
    if bib and not BIBCODE_RE.match(bib):
        problems.append(f"ref {key}: malformed bibcode {bib!r}")
    if not _date(r.get("verified")):
        problems.append(f"ref {key}: verified must be YYYY-MM-DD (opened and checked)")
    if not r.get("verify_note"):
        problems.append(f"ref {key}: verify_note is required")


def check_object(oid, e, row, refs, problems):
    def bad(msg):
        problems.append(f"{oid}: {msg}")

    def refkeys(block, where):
        for k in block.get("refs", []):
            if k not in refs:
                bad(f"{where} cites unknown reference {k}")

    audit = e.get("audit", {})
    if not isinstance(audit, dict):
        bad("audit must be an object")
        audit = {}
    if audit.get("status") not in AUDIT_STATUS:
        bad(f"audit.status must be one of {AUDIT_STATUS}")
    if not _date(e.get("last_verified")):
        bad("last_verified must be YYYY-MM-DD")
    fc = e.get("field_confidence", {})
    if not isinstance(fc, dict) or not fc:
        bad("field_confidence is required")
        fc = {}
    for fld, tag in fc.items():
        if tag not in CONFIDENCE:
            bad(f"field_confidence.{fld}={tag!r} is not one of {CONFIDENCE}")
    for k in e.get("refs", []):
        if k not in refs:
            bad(f"refs cites unknown reference {k}")

    for blk, keys in NUMERIC_BLOCKS.items():
        b = e.get(blk)
        if b is None:
            continue
        for k in keys:
            if k in b and b[k] is not None and not _num(b[k]):
                bad(f"{blk}.{k} is not a finite number")
        for k in keys[1:]:
            if _num(b.get(k)) and b[k] < 0:
                bad(f"{blk}.{k} must be a non-negative magnitude")
        refkeys(b, blk)
        if blk not in fc:
            bad(f"{blk} has no field_confidence entry")
        if fc.get(blk) == "measured" and not b.get("refs"):
            bad(f"{blk} is tagged measured but cites no reference")
        if fc.get(blk) in ("measured", "estimated") and not (b.get("method") or b.get("what")) and blk != "redshift":
            bad(f"{blk} has no method")

    m = e.get("mass")
    z = e.get("redshift") or {}
    asymmetric = [z.get(k) is not None for k in ("err_lo", "err_hi")]
    if any(asymmetric) and (not all(asymmetric) or z.get("err") is not None):
        bad("redshift requires both asymmetric errors or a single symmetric error")
    if m and row["confidence"] in ("candidate", "disputed") and fc.get("mass") == "measured":
        bad("a candidate or disputed object cannot carry a measured mass")
    if m:
        lower = m.get("lower_limit_msun", m.get("range_lo_msun"))
        upper = m.get("upper_limit_msun", m.get("range_hi_msun"))
        if _num(lower) and _num(upper) and lower > upper:
            bad("mass limits are reversed")
        if m.get("upper_limit_msun") is not None and m.get("best_msun") is not None:
            bad("an upper limit cannot also supply a best mass")
    withdrawn = {key for key, ref in refs.items()
                 if (ref.get("verify_note") or "").lower().startswith("temporarily withdrawn")}
    for field, confidence in fc.items():
        if confidence != "measured":
            continue
        block = e.get(field)
        keys = block.get("refs", []) if isinstance(block, dict) else e.get("refs", [])
        if keys and set(keys) <= withdrawn:
            bad(f"{field} is tagged measured with only withdrawn evidence")
    if m and _num(m.get("best_msun")):
        if not 0.5 <= m["best_msun"] <= 1e12:
            bad(f"mass.best_msun {m['best_msun']} out of range")
    d = e.get("distance")
    if d and _num(d.get("value_pc")) and not 0 < d["value_pc"] <= 1.5e10:
        bad(f"distance.value_pc {d['value_pc']} out of range")
    z = e.get("redshift")
    if z and _num(z.get("value")) and not 0 <= z["value"] <= 20:
        bad(f"redshift.value {z['value']} out of range")
    s = e.get("spin")
    if s and _num(s.get("value")):
        # Reported statistical errors can extend beyond the physical spin.
        lo = s["value"] - (s["err_lo"] if _num(s.get("err_lo")) else 0)
        if not -1 <= s["value"] <= 1:
            bad(f"spin.value {s['value']} outside -1..1")
        if lo < -1.5:
            bad("spin lower bound is not plausible")
    i = e.get("inclination")
    if i and _num(i.get("value_deg")) and not 0 <= i["value_deg"] <= 180:
        bad(f"inclination.value_deg {i['value_deg']} outside 0..180")
    for blk in ("discovery", "jet", "luminosity", "emission"):
        if blk in e:
            refkeys(e[blk], blk)
    if "emission" in e:
        emission = e["emission"]
        if not (emission.get("accretion") and emission.get("epoch") and emission.get("refs")):
            bad("emission requires an accretion description, epoch, and source reference")
    if "jet" in e and e["jet"].get("status") not in ("observed", "none", "unknown"):
        bad("jet.status must be observed, none or unknown")
    for n in e.get("notable", []):
        refkeys(n, "notable")
        if not n.get("label"):
            bad("notable entry without a label")
    # illustrative_fields names what the ENGINE draws or defaults for the scene
    # (the UI labels those illustrative); field_confidence describes the
    # published value. They are different questions, so only the vocabulary
    # of the list is checked.
    for fld in e.get("illustrative_fields", []):
        if not isinstance(fld, str) or not fld:
            bad("illustrative_fields entries must be field names")

    # Silent divergence from the engine table is not allowed.
    corrected = {c.get("field") for c in audit.get("corrections", [])}
    for c in audit.get("corrections", []):
        for k in ("field", "old", "new", "why"):
            if not c.get(k) and c.get(k) != 0:
                bad(f"correction missing {k}")
        for k in c.get("evidence_refs", []):
            if k not in refs:
                bad(f"correction cites unknown reference {k}")
        if not c.get("evidence_refs"):
            bad(f"correction of {c.get('field')} has no evidence_refs")
    if audit.get("status") == "corrected" and not corrected:
        bad("audit.status is corrected but lists no corrections")
    try:
        tm = float(row["mass_best_msun"]) if row["mass_best_msun"] else None
    except ValueError:
        tm = None
    if m and _num(m.get("best_msun")) and tm and "mass_best_msun" not in corrected:
        if abs(m["best_msun"] - tm) / tm > 0.02:
            bad(f"mass.best_msun {m['best_msun']} differs from the table {tm} and is not a listed correction")
    try:
        td = float(row["distance_pc"]) if row["distance_pc"] else None
    except ValueError:
        td = None
    if d and _num(d.get("value_pc")) and td and "distance_pc" not in corrected:
        if abs(d["value_pc"] - td) / td > 0.05:
            bad(f"distance.value_pc {d['value_pc']} differs from the table {td} and is not a listed correction")

    # Target 2-3 and 4-8 sentences; the hard limits are a little wider.
    for fld, lo, hi in (("summary", 1, 4), ("science_note", 3, 12)):
        t = e.get(fld)
        if t is None:
            continue
        n = len(sentences(t))
        if not lo <= n <= hi:
            bad(f"{fld} has {n} sentences, expected {lo}-{hi}")
        low = t.lower()
        if PRIVATE_RE.search(t) or HOST_RE.search(t):
            bad(f"{fld} names an internal host or address")
        if re.search(r"\banalys(e|ed|ing)\b", low):
            bad(f"{fld} uses non-US spelling (analyse)")
        for w in BRITISH:
            if w in low:
                bad(f"{fld} uses non-US spelling ({w.strip()})")
        for w in HYPE:
            if w in low:
                bad(f"{fld} uses hype wording ({w})")
        if "\n" in t or "\t" in t:
            bad(f"{fld} must be a single line without tabs")


def validate(root=ROOT):
    objs, refs, enr = load(root)
    problems = []
    for key, r in refs.items():
        check_ref(key, r, problems)
    ids = enr.get("objects", enr)
    for oid, e in ids.items():
        if oid.startswith("_"):
            continue
        if oid not in objs:
            problems.append(f"{oid}: not in data/blackhole-objects.tsv")
            continue
        check_object(oid, e, objs[oid], refs, problems)
    stats = {"objects_in_catalog": len(objs), "objects_enriched": len([k for k in ids if not k.startswith('_')]),
             "references": len(refs)}
    return problems, stats


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(ROOT))
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args(argv)
    problems, stats = validate(a.root)
    if a.json:
        print(json.dumps({"problems": problems, "stats": stats}, indent=1))
    else:
        for p in problems:
            print("PROBLEM:", p)
        print(f"enrichment: {stats['objects_enriched']}/{stats['objects_in_catalog']} objects, "
              f"{stats['references']} references, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
