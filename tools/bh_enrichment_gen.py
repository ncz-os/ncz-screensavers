#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build src/blackhole_enrichment_gen.h from the catalog enrichment layer.

Inputs (written by the catalog audit, docs/BLACKHOLE-CATALOG-SOURCES.md):
  data/blackhole-enrichment.json   per object: values with uncertainty, method,
                                   confidence tags, references, summary, science note
  data/blackhole-references.tsv    one row per cited reference

The C side (src/blackhole_factengine.c) reads plain strings, so the numbers are
formatted here once: every field is label, value text with its uncertainty,
method text and the confidence tag. A field with no tag in field_confidence is
emitted as "unverified". Text is folded to printable ASCII.

usage: bh_enrichment_gen.py [--enrichment FILE] [--refs FILE] [--out FILE] [--check]
--check exits 1 when the header is out of date, 0 (with a notice) when the
inputs are not in this tree yet.
"""
import argparse
import csv
import json
import math
import pathlib
import sys
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bh_objects_gen as gen  # noqa: E402

ENRICH = ROOT / "data" / "blackhole-enrichment.json"
REFS = ROOT / "data" / "blackhole-references.tsv"
OUT = ROOT / "src" / "blackhole_enrichment_gen.h"

# label, schema key (field_confidence / illustrative_fields), bit
LABELS = [
    ("DISTANCE", "distance"),
    ("REDSHIFT", "redshift"),
    ("MASS", "mass"),
    ("SPIN", "spin"),
    ("INCLINATION", "inclination"),
    ("LUMINOSITY", "luminosity"),
    ("JETS", "jet"),
    ("DISCOVERY", "discovery"),
]
VALUE_MAX = 110
METHOD_MAX = 170
NOTE_MAX = 1500
REF_MAX = 140
MAX_REFS = 5
MAX_NOTABLE = 4


def num(v, digits=3):
    """Short number: 3 significant digits, no exponent below 1e6."""
    if v == 0:
        return "0"
    a = abs(v)
    if a >= 1e6 or a < 1e-3:
        s = f"{v:.{digits}g}"
        return s
    s = f"{v:.{digits}g}"
    if "e" in s:
        s = f"{v:.0f}"
    return s


def scaled(v, units):
    """v in the unit list [(divisor, name), ...] largest first; returns (text, unit)."""
    for div, name in units:
        if abs(v) >= div:
            return num(v / div), name, div
    div, name = units[-1]
    return num(v / div), name, div


MASS_UNITS = [(1e12, "trillion"), (1e9, "billion"), (1e6, "million"), (1.0, "")]
DIST_UNITS = [(1e9, "Gpc"), (1e6, "Mpc"), (1e3, "kpc"), (1.0, "pc")]


def pair(best, lo, hi, div, digits=4):
    """'value +/- err' or 'value (+hi/-lo)' with the value rounded to the precision of the
    smaller error (two significant figures of it), all in the unit div."""
    errs = [e for e in (lo, hi) if e]
    if not errs:
        return num(best / div, digits), ""
    emin = min(errs) / div
    dec = max(0, min(6, 1 - int(math.floor(math.log10(emin))))) if emin > 0 else 2

    def f(x):
        return f"{x:.{dec}f}"

    lo = lo if lo is not None else hi
    hi = hi if hi is not None else lo
    if abs(lo - hi) <= 1e-9 * max(abs(lo), abs(hi), 1e-300):
        return f(best / div), f" +/- {f(lo / div)}"
    return f(best / div), f" (+{f(hi / div)}/-{f(lo / div)})"


MASS_SCOPES = {
    "primary": "primary",
    "total": "system total",
    "remnant": "remnant",
    "southern-nucleus": "southern nucleus",
    "jet-aligned-orbit": "jet-aligned orbit",
    "compact-object": "compact object",
}


def fmt_mass(m):
    scope = MASS_SCOPES.get(m.get("scope"))
    suffix = f" ({scope})" if scope else ""
    if m.get("best_msun") is not None:
        _, name, div = scaled(m["best_msun"], MASS_UNITS)
        unit = (name + " Suns").strip()
        val, err = pair(m["best_msun"], m.get("err_lo_msun"), m.get("err_hi_msun"), div)
        return f"{val}{err} {unit}{suffix}"
    if m.get("lower_limit_msun") is not None:
        txt, name, div = scaled(m["lower_limit_msun"], MASS_UNITS)
        return f"> {txt} {(name + ' Suns').strip()}{suffix}"
    if m.get("upper_limit_msun") is not None:
        txt, name, div = scaled(m["upper_limit_msun"], MASS_UNITS)
        return f"< {txt} {(name + ' Suns').strip()}{suffix}"
    rng = m.get("range_msun") or (
        [m["range_lo_msun"], m["range_hi_msun"]] if m.get("range_lo_msun") is not None and m.get("range_hi_msun") is not None else None
    )
    if rng:
        t1, n1, d1 = scaled(rng[0], MASS_UNITS)
        t2, n2, d2 = scaled(rng[1], MASS_UNITS)
        if n1 == n2:
            return f"{t1} to {t2} {(n2 + ' Suns').strip()}{suffix}"
        return f"{t1} {n1} to {t2} {n2} Suns{suffix}".replace("  ", " ")
    if m.get("primary_best_msun") is not None:
        _, name, div = scaled(m["primary_best_msun"], MASS_UNITS)
        val, err = pair(m["primary_best_msun"], m.get("err_lo_msun"), m.get("err_hi_msun"), div)
        return f"{val}{err} {(name + ' Suns').strip()} (primary)"
    return ""


def fmt_distance(d):
    v = d.get("value_pc")
    if v is None:
        return ""
    _, unit, div = scaled(v, DIST_UNITS)
    val, err = pair(v, d.get("err_lo_pc"), d.get("err_hi_pc"), div)
    return f"{val}{err} {unit}"


def fmt_spin(s):
    if s.get("lower_limit") is not None:
        return f"a/M > {num(s['lower_limit'], 4)}"
    if s.get("value") is None:
        return ""
    val, err = pair(s["value"], s.get("err_lo"), s.get("err_hi"), 1.0)
    return f"a/M = {val}{err}"


def fmt_incl(i):
    if i.get("range_deg"):
        return f"{num(i['range_deg'][0])} to {num(i['range_deg'][1])} deg"
    if i.get("value_deg") is None:
        return ""
    val, err = pair(i["value_deg"], i.get("err_lo_deg"), i.get("err_hi_deg"), 1.0)
    prefix = {"lower": "at least ", "upper": "at most "}.get(i.get("bound"), "")
    return f"{prefix}{val}{err} deg"


def fmt_z(z):
    if z.get("value") is None:
        return ""
    if z.get("err_lo") is not None or z.get("err_hi") is not None:
        val, err = pair(z["value"], z.get("err_lo"), z.get("err_hi"), 1.0)
        return f"z = {val}{err}"
    err = f" +/- {num(z['err'], 2)}" if z.get("err") else ""
    return f"z = {z['value']:.5g}{err}"


def fmt_lum(lm):
    parts = []
    if lm.get("class"):
        parts.append(lm["class"])
    if lm.get("eddington_ratio") is not None:
        parts.append(f"about {num(lm['eddington_ratio'], 2)} of the Eddington rate")
    return "; ".join(parts)


PUNCT = {"\u2013": "-", "\u2014": "-", "\u2212": "-", "\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
         "\u00d7": "x", "\u00b1": "+/-", "\u2248": "~", "\u2264": "<=", "\u2265": ">=", "\u00b0": " deg", "\u00b7": ".",
         "\u03bc": "u", "\u00b5": "u", "\u2026": "...", "\u00a0": " "}


def fold(text):
    """Printable ASCII: accents dropped, common punctuation mapped, the rest becomes '?'."""
    out = []
    for ch in unicodedata.normalize("NFKD", text or ""):
        if ch in PUNCT:
            out.append(PUNCT[ch])
        elif unicodedata.combining(ch):
            continue
        elif 0x20 <= ord(ch) <= 0x7E:
            out.append(ch)
        elif ch in "\t\r\n":
            out.append(" ")
        else:
            out.append("?")
    return " ".join("".join(out).split())


def clip(text, n):
    text = fold(text)
    if len(text) <= n:
        return text
    cut = text[: n - 3]
    sp = cut.rfind(" ")
    if sp > n // 2:
        cut = cut[:sp]
    return cut.rstrip(" ,;.") + "..."


def fields_for(o):
    tags = o.get("field_confidence", {})
    out = []
    for label, key in LABELS:
        b = o.get(key)
        if not isinstance(b, dict):
            continue
        method = ""
        if key == "distance":
            value, method = fmt_distance(b), b.get("method", "")
        elif key == "redshift":
            value, method = fmt_z(b), b.get("method", "")
        elif key == "mass":
            value, method = fmt_mass(b), b.get("method", "")
            if b.get("ci"):
                method = f"{method}; interval: {b['ci']}" if method else f"interval: {b['ci']}"
        elif key == "spin":
            value, method = fmt_spin(b), b.get("method", "")
            if not value and tags.get(key) == "contested" and method:
                value = "model-dependent"
        elif key == "inclination":
            value, method = fmt_incl(b), b.get("what", "")
        elif key == "luminosity":
            value, method = fmt_lum(b), b.get("note", "")
        elif key == "jet":
            st = b.get("status")
            value = {"observed": "observed", "none": "none observed", "unknown": "not known"}.get(st, "")
            method = b.get("facts", "")
        elif key == "discovery":
            value = str(b["year"]) if b.get("year") else ""
            method = b.get("method", "")
        if not value:
            continue
        out.append((label, clip(value, VALUE_MAX), clip(method, METHOD_MAX), tags.get(key) or "unverified"))
    emission = o.get("emission", {})
    tag = tags.get("emission") or "unverified"
    if emission.get("accretion"):
        out.append(("OBSERVED EMISSION", clip(emission["accretion"], VALUE_MAX), "", tag))
    if emission.get("epoch"):
        out.append(("EMISSION EPOCH", clip(emission["epoch"], VALUE_MAX), "", tag))
    return out


def load_refs(path):
    refs = {}
    with open(path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f, delimiter="\t"):
            who = (r["authors"] or "").strip()
            first = who.split(",")[0].split(" &")[0].strip()
            if "," in who or "&" in who or " et al" in who:
                first = first.replace(" et al.", "").replace(" et al", "") + " et al."
            tail = f"doi:{r['doi']}" if r.get("doi") else (f"arXiv:{r['arxiv']}" if r.get("arxiv") else "")
            jr = r.get("journal") or "preprint"
            if (r.get("verify_note") or "").lower().startswith("temporarily withdrawn"):
                jr = "withdrawn preprint"
            refs[r["key"]] = clip(f"{first} {r['year']}, {jr}" + (f"; {tail}" if tail else ""), REF_MAX)
    return refs


def render(enrich_path, refs_path):
    data = json.load(open(enrich_path, encoding="utf-8"))
    refs = load_refs(refs_path)
    s = gen.c_string
    out = [
        "/* SPDX-License-Identifier: Apache-2.0 */",
        "/* Generated by tools/bh_enrichment_gen.py from data/blackhole-enrichment.json and",
        " * data/blackhole-references.tsv. Do not edit. */",
        "#ifndef BLACKHOLE_ENRICHMENT_GEN_H",
        "#define BLACKHOLE_ENRICHMENT_GEN_H",
        "",
        "typedef struct { const char *label, *value, *method, *tag; } bhe_field;",
        "typedef struct {",
        "    const char *id, *summary, *science_note, *last_verified;",
        "    const bhe_field *fields; unsigned char nfields;",
        "    const char *const *refs; unsigned char nrefs;",
        "    const char *const *notable; unsigned char nnotable;",
        "    /* bit i set: LABELS[i] is what the engine draws or defaults, not the object's value */",
        "    unsigned char illustrative;",
        "} bhe_record;",
        "",
    ]
    labels = [l for l, _ in LABELS]
    keybit = {k: i for i, (_, k) in enumerate(LABELS)}
    recs = []
    body = []
    for oid in sorted(data["objects"]):
        o = data["objects"][oid]
        ident = "e_" + "".join(c if c.isalnum() else "_" for c in oid)
        fl = fields_for(o)
        if fl:
            body.append(f"static const bhe_field {ident}_f[] = {{")
            for lab, val, meth, tag in fl:
                body.append(f"    {{{s(lab, 'label')}, {s(val, 'value')}, {s(meth, 'method')}, {s(tag, 'tag')}}},")
            body.append("};")
        rl = [refs[k] for k in o.get("refs", []) if k in refs][:MAX_REFS]
        if rl:
            body.append(f"static const char *const {ident}_r[] = {{")
            body += [f"    {s(r, 'ref')}," for r in rl]
            body.append("};")
        nl = [clip(f"{n['year']} {n['label']}" if n.get("year") else n["label"], 100) for n in o.get("notable", [])][:MAX_NOTABLE]
        if nl:
            body.append(f"static const char *const {ident}_n[] = {{")
            body += [f"    {s(n, 'notable')}," for n in nl]
            body.append("};")
        mask = 0
        for k in o.get("illustrative_fields", []):
            if k in keybit:
                mask |= 1 << keybit[k]
        recs.append(
            "    {%s, %s, %s, %s, %s, %d, %s, %d, %s, %d, %d},"
            % (
                s(oid, "id"),
                s(clip(o.get("summary", ""), NOTE_MAX), "summary"),
                s(clip(o.get("science_note", ""), NOTE_MAX), "science_note"),
                s(o.get("last_verified", ""), "last_verified"),
                f"{ident}_f" if fl else "0",
                len(fl),
                f"{ident}_r" if rl else "0",
                len(rl),
                f"{ident}_n" if nl else "0",
                len(nl),
                mask,
            )
        )
    out += body
    out += ["", "static const bhe_record bhe_records[] = {"] + recs + ["};"]
    out += ["#define BHE_RECORD_COUNT (sizeof bhe_records / sizeof bhe_records[0])", "", "#endif", ""]
    return "\n".join(out), labels


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--enrichment", default=str(ENRICH))
    ap.add_argument("--refs", default=str(REFS))
    ap.add_argument("--out", default=str(OUT))
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    if not pathlib.Path(a.enrichment).exists() or not pathlib.Path(a.refs).exists():
        if a.check:
            print("bh_enrichment_gen: enrichment inputs not in this tree; skipping check")
            return 0
        print("bh_enrichment_gen: missing inputs", file=sys.stderr)
        return 2
    text, _ = render(a.enrichment, a.refs)
    out = pathlib.Path(a.out)
    if a.check:
        if not out.exists() or out.read_text() != text:
            print(f"{out} is out of date; run tools/bh_enrichment_gen.py", file=sys.stderr)
            return 1
        return 0
    out.write_text(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
