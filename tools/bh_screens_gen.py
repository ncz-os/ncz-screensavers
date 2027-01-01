#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the data screens of every Black Hole front end from one source.

Inputs:
  data/blackhole-screens.json      sheets of the scenes, hand-maintained
  data/blackhole-screens-catalog.json
                                   additions to catalog objects' sheets
  data/blackhole-objects.tsv       the object catalog
  data/blackhole-enrichment.json   values with uncertainty, methods, notes
  data/blackhole-references.tsv    structured citations
  data/blackhole-sources.tsv       citation strings of the catalog
  data/blackhole-not-shown.tsv     what a picture leaves out

Outputs:
  apple/Resources/blackhole-screens.json   what the apps render: typed numbers,
                                           sections of one sentence per item
  src/blackhole_screens_gen.h              the same text as C tables for the
                                           desktop data screen

Nothing is written by this script that the inputs do not say: long notes are
cut into sentences and filed under headings, numbers stay numbers, and a field
the inputs leave empty is left out.

usage: bh_screens_gen.py [--check] [--gaps]
--check exits 1 when an output is missing or out of date.
--gaps prints what the inputs lack.
"""

import csv
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import bh_ifhere
import bh_objects_gen as gen
import bh_sourced

SCREENS = ROOT / "data" / "blackhole-screens.json"
EXTRA = ROOT / "data" / "blackhole-screens-catalog.json"
OBJECTS = ROOT / "data" / "blackhole-objects.tsv"
ENRICH = ROOT / "data" / "blackhole-enrichment.json"
REFS = ROOT / "data" / "blackhole-references.tsv"
SOURCES = ROOT / "data" / "blackhole-sources.tsv"
# What the picture of an object leaves out or stands in for.
NOT_SHOWN = ROOT / "data" / "blackhole-not-shown.tsv"
# Discovery years the enrichment does not carry, each with its catalog page.
DISCOVERY = ROOT / "data" / "blackhole-discovery.tsv"
OUT_JSON = ROOT / "apple" / "Resources" / "blackhole-screens.json"
OUT_H = ROOT / "src" / "blackhole_screens_gen.h"

CONFIDENCE = ("measured", "inferred", "artistic", "disputed")
TAGS = {
    "measured": "measured",
    "estimated": "inferred",
    "model-dependent": "inferred",
    "class-typical": "inferred",
    "candidate": "inferred",
    "hypothetical": "inferred",
    "unverified": "inferred",
    "disputed": "disputed",
    "contested": "disputed",
    "illustrative": "artistic",
}
# The preset names the engine has beside the catalog's own ids.
ALIASES = {"sgr-a-star": "sagittarius-a-star", "cyg-x1": "cygnus-x-1"}
# Longest page of one section on the desktop panel, characters.
PAGE_MAX = 340

# A sentence that starts with one of these speaks of the one before it and
# stays under its heading.
FOLLOWS = re.compile(
    r"(?i)^(this|these|that|those|it|its|they|the result|both|so|but|however|the paper|the authors)\b"
)
HEADINGS = (
    (
        "Open questions",
        r"disput|uncertain|not settled|debat|caveat|unverified|cannot|not confirmed|depends|superseded|not yet|challeng",
    ),
    ("Mass", r"\bmass|solar|msun|weigh"),
    ("Distance", r"distance|parallax|\b[kMG]?pc\b|redshift|light.years"),
    ("Spin", r"\bspin|kerr"),
    (
        "Light and jets",
        r"\bjet|x-ray|radio|emission|disk|accretion|flare|luminos|optical|infrared|spectr",
    ),
    ("Discovery", r"discover|\bfirst\b|detected|announced|identified"),
)
ABBREVIATIONS = (
    "al.",
    "e.g.",
    "i.e.",
    "approx.",
    "vs.",
    "cf.",
    "ca.",
    "no.",
    "St.",
    "Dr.",
    "Fig.",
    "Sec.",
    "Eq.",
)


def sentences(text):
    """The sentences of a paragraph, unchanged, in order."""
    words = text.split()
    out, cur = [], []
    for i, word in enumerate(words):
        cur.append(word)
        if not re.search(r"[.?!][\")\]]?$", word):
            continue
        if word.lstrip("([") in ABBREVIATIONS or re.fullmatch(r"\(?[A-Z]\.", word):
            continue
        nxt = words[i + 1] if i + 1 < len(words) else ""
        if nxt and not re.match(r"[\"(\[]?[A-Z0-9]", nxt):
            continue
        out.append(" ".join(cur))
        cur = []
    if cur:
        out.append(" ".join(cur))
    return out


def first_name(names):
    """The name before the first comma that is not inside parentheses."""
    depth = 0
    for i, c in enumerate(names):
        depth += (c == "(") - (c == ")")
        if c == "," and depth <= 0:
            return names[:i].strip()
    return names.strip()


def headed(text):
    """A note as sections; a heading appears once, its sentences in order."""
    found, order, last = {}, [], None
    for s in sentences(text):
        head = None
        if last and FOLLOWS.match(s):
            head = last
        else:
            for name, pattern in HEADINGS:
                if re.search(pattern, s, re.IGNORECASE):
                    head = name
                    break
        head = head or last or "Overview"
        if head not in found:
            found[head] = []
            order.append(head)
        found[head].append(s)
        last = head
    return [{"heading": h, "items": found[h]} for h in order]


def number(text):
    try:
        v = float(text)
    except (TypeError, ValueError):
        return None
    return int(v) if v == int(v) else v


def confidence(tag, default="inferred"):
    return TAGS.get((tag or "").strip(), default)


def figure(key, label, value, unit, conf, cite=(), **extra):
    out = {"key": key, "label": label}
    if value is not None:
        out["value"] = value
    out["unit"] = unit
    out["confidence"] = conf
    out.update({k: v for k, v in extra.items() if v is not None})
    if cite:
        out["cite"] = list(cite)
    return out


def measured_figure(key, label, unit, block, names, conf):
    """One enrichment block (mass, distance, ...) as a typed figure, or None."""
    value = block.get(names["value"]) if names["value"] else None
    extra = {}
    for out_key, in_key in (("minus", names.get("lo")), ("plus", names.get("hi"))):
        if in_key and block.get(in_key) is not None:
            extra[out_key] = block[in_key]
    both = names.get("err")
    if both and block.get(both) is not None:
        extra["minus"] = extra["plus"] = block[both]
    if block.get(names.get("range", "")):
        extra["lo"], extra["hi"] = block[names["range"]]
    elif block.get(names.get("range_lo", "")) is not None:
        extra["lo"], extra["hi"] = (
            block[names["range_lo"]],
            block.get(names["range_hi"]),
        )
    if value is None:
        for limit, qualifier in (
            (names.get("lower"), "at least"),
            (names.get("upper"), "at most"),
        ):
            if limit and block.get(limit) is not None:
                value, extra["qualifier"] = block[limit], qualifier
                break
    if value is None:
        value = block.get(names.get("fallback", ""))
    if value is None and "lo" not in extra:
        return None
    if block.get("ci"):
        extra["interval"] = block["ci"]
    return figure(key, label, value, unit, conf, block.get("refs", ()), **extra)


def source_url(entry):
    """The page a reader opens for a source, or "" when there is none."""
    if entry.get("url"):
        return entry["url"]
    if entry.get("doi"):
        return "https://doi.org/" + entry["doi"]
    if entry.get("arxiv"):
        return "https://arxiv.org/abs/" + entry["arxiv"]
    venue = entry.get("venue", "")
    if re.match(r"[a-z0-9-]+(\.[a-z0-9-]+)*\.[a-z]{2,}/\S*$", venue):
        return "https://" + venue
    return ""


def object_sheet(row, extra, refs, sources):
    oid = row["id"]
    pid = gen.preset_id(oid)
    conf = confidence(row["confidence"])
    tags = extra.get("field_confidence", {})
    drawn = set(extra.get("illustrative_fields", []))
    figures, used = [], set()

    def add(f):
        if f:
            figures.append(f)
            used.update(f.get("cite", ()))

    def tag(key):
        return confidence(tags.get(key), conf)

    mass = extra.get("mass", {})
    f = None
    if "mass" not in drawn:
        f = measured_figure(
            "mass",
            "Mass",
            "Msun",
            mass,
            {
                "value": "best_msun",
                "lo": "err_lo_msun",
                "hi": "err_hi_msun",
                "range": "range_msun",
                "range_lo": "range_lo_msun",
                "range_hi": "range_hi_msun",
                "lower": "lower_limit_msun",
                "upper": "upper_limit_msun",
                "fallback": "primary_best_msun",
            },
            tag("mass"),
        )
    if "mass" not in drawn and not f and number(row["mass_best_msun"]) is not None:
        f = figure(
            "mass",
            "Mass",
            number(row["mass_best_msun"]),
            "Msun",
            conf,
            lo=number(row["mass_lo_msun"]),
            hi=number(row["mass_hi_msun"]),
        )
    # A record that gives only a range is what the scene goes by: one study's
    # value outside it stays among the estimates, not on the mass tile.
    lo, hi = number(row["mass_lo_msun"]), number(row["mass_hi_msun"])
    if (f and lo and hi and number(row["mass_best_msun"]) is None
            and isinstance(f.get("value"), (int, float)) and not lo <= f["value"] <= hi):
        f = figure("mass", "Mass", None, "Msun", conf, lo=lo, hi=hi)
    add(f)

    f = None
    if "distance" not in drawn:
        f = measured_figure(
            "distance",
            "Distance",
            "pc",
            extra.get("distance", {}),
            {
                "value": "value_pc",
                "lo": "err_lo_pc",
                "hi": "err_hi_pc",
                "range": "range_pc",
                "lower": "lower_limit_pc",
                "upper": "upper_limit_pc",
            },
            tag("distance"),
        )
        if not f and number(row["distance_pc"]) is not None:
            f = figure("distance", "Distance", number(row["distance_pc"]), "pc", conf)
    add(f)

    z = extra.get("redshift", {})
    f = measured_figure(
        "redshift",
        "Redshift",
        "z",
        z,
        {"value": "value", "lo": "err_lo", "hi": "err_hi", "err": "err"},
        tag("redshift"),
    )
    if not f and number(row["redshift"]) is not None:
        f = figure("redshift", "Redshift", number(row["redshift"]), "z", conf)
    add(f)

    if "spin" not in drawn:
        f = measured_figure(
            "spin",
            "Spin",
            "",
            extra.get("spin", {}),
            {
                "value": "value",
                "lo": "err_lo",
                "hi": "err_hi",
                "lower": "lower_limit",
                "upper": "upper_limit",
                "range": "range",
            },
            tag("spin"),
        )
        if not f and not extra.get("spin") and number(row["spin_best"]) is not None:
            f = figure(
                "spin",
                "Spin",
                number(row["spin_best"]),
                "",
                conf,
                lo=number(row["spin_lo"]),
                hi=number(row["spin_hi"]),
            )
        add(f)

    inc = extra.get("inclination", {})
    axis = inc.get("axis") or re.split(r"[ ;]", inc.get("what", ""))[0]
    label = axis.capitalize() + " inclination" if axis and axis != "other" else "Inclination"
    f = measured_figure(
        "inclination",
        label,
        "deg",
        inc,
        {
            "value": "value_deg",
            "lo": "err_lo_deg",
            "hi": "err_hi_deg",
            "range": "range_deg",
        },
        tag("inclination"),
    )
    if f:
        f["axis"] = axis
        if inc.get("bound") == "lower":
            f.update(bound="lower", qualifier="at least", label="Minimum " + label.lower())
        elif inc.get("bound") == "upper":
            f.update(bound="upper", qualifier="at most", label="Maximum " + label.lower())
        add(f)
    period = number(row["orbital_period_h"])
    if period:
        add(figure("period", "One orbit", period, "h", conf))

    sections = headed(extra["science_note"]) if extra.get("science_note") else []
    methods = []
    for name, key in (("Mass", "mass"), ("Distance", "distance"), ("Spin", "spin")):
        method = extra.get(key, {}).get("method") or row.get(f"{key}_method", "")
        if key == "spin" and not method:
            method = row["spin_basis"]
        if method:
            methods.append(f"{name}: {method}")
            used.update(extra.get(key, {}).get("refs", ()))
    if methods:
        sections.append({"heading": "How it is known", "items": methods})
    jet = extra.get("jet", {})
    if jet.get("facts"):
        sections.append({"heading": "Jets", "items": sentences(jet["facts"])})
        used.update(jet.get("refs", ()))
    companion = [
        c for c in (row["companion_class"], row["companion_type"]) if c and c != "none"
    ]
    if companion:
        basis = f" ({row['companion_basis']})" if row["companion_basis"] else ""
        sections.append(
            {"heading": "Companion", "items": [": ".join(companion) + basis]}
        )
    left_out = [r["text"] for r in read_tsv(NOT_SHOWN) if r["id"] == oid]
    if left_out:
        sections.append({"heading": "Artistic license", "items": left_out})
    if row["caveats"]:
        sections.append({"heading": "Caveats", "items": sentences(row["caveats"])})

    dates = []
    found = extra.get("discovery", {})
    if found.get("year"):
        label = "Discovery"
        if found.get("method"):
            label = f"Discovery: {found['method']}"
        dates.append({"label": label, "date": str(found["year"])})
        used.update(found.get("refs", ()))
    facts = []
    for note in extra.get("notable", []):
        if not note.get("label"):
            continue
        facts.append(note["label"])
        used.update(note.get("refs", ()))
        if note.get("year"):
            dates.append({"label": note["label"], "date": str(note["year"])})
    used.update(extra.get("refs", ()))
    for key in row["sources"].split(";"):
        if key and not extra and key in sources:
            used.add(key)

    # The name the readouts print, so the two never differ.
    name = gen.display_name(row["name"], pid)
    subtitle = sentences(row["class"])[0].rstrip(".") if row["class"] else ""
    return pid, {
        "title": name,
        "subtitle": subtitle[:1].upper() + subtitle[1:],
        "host": row["host"],
        "summary": row["caption"],
        "summarySources": [k for k in row["sources"].split(";") if k in refs or k in sources],
        "confidence": conf,
        "scene": row["scene"],
        "figures": figures,
        "live": [
            {
                "key": "view_deg",
                "label": "View above the disk",
                "source": "view_deg",
                "unit": "deg",
            },
            {"key": "phase", "label": "Now showing", "source": "shot", "unit": ""},
        ],
        "phases": [],
        "sections": sections,
        "facts": facts,
        "dates": dates,
        "sources": sorted(k for k in used if k in refs or k in sources),
    }


def merge(sheet, more):
    """An object's sheet with what its own sources add. A figure replaces the
    catalog's figure of the same key; dropped sections and the catalog's mass
    method line go where the sources have overtaken them."""
    for key in ("summary", "subtitle", "confidence"):
        if key in more:
            sheet[key] = more[key]
    if "summary" in more:
        sheet["summarySources"] = more["sources"]
    keys = {f["key"] for f in more.get("figures", [])}
    sheet["figures"] = [f for f in sheet["figures"] if f["key"] not in keys]
    sheet["figures"] += more.get("figures", [])
    old = [s for s in sheet["sections"] if s["heading"] not in more.get("drop", [])]
    if more.get("replace_method"):
        old = [
            {**s, "items": [i for i in s["items"] if not i.startswith("Mass: none")]}
            for s in old
        ]
    sheet["sections"] = more.get("sections", []) + old
    have = {(d["date"], d["label"]) for d in sheet["dates"]}
    sheet["dates"] += [d for d in more.get("dates", []) if (d["date"], d["label"]) not in have]
    sheet["sources"] = sorted(set(sheet["sources"]) | set(more["sources"]))


# Scenes with no black hole on screen: no horizon to size (bh_object_no_hole).
NO_HOLE = (
    "pulsar",
    "magnetar",
    "colliding-winds",
    "supernova-remnant",
    "type-ia",
    "wormhole",
)
# Widths of a non-spinning hole per solar mass, km: horizon 4GM/c^2, shadow
# 6 sqrt(3) GM/c^2.
SIZES = (
    ("horizon", "Horizon width (calculated)", 5.9065),
    ("shadow", "Shadow width (calculated)", 15.345),
)


def estimate_key(row, refs, cited):
    """The source key of one estimate row, adding its entry when new."""
    ref = row["ref"]
    if ref.startswith("arXiv:") and f"ref-{ref[6:]}" in refs:
        return f"ref-{ref[6:]}"
    key = f"est:{ref}"
    cited[key] = {
        "citation": f"{row['authors']} ({row['year']}), {ref}",
        "url": row["url"],
    }
    return key


def estimate_figure(key, label, unit, rows, conf, refs, cited):
    """Published values as one figure: the value when they agree, else the range
    over all of them and their stated bounds. Limits are used only when
    alone."""
    rows = [r for r in rows if r["kind"] != "historical"]
    points = bh_sourced.stated(rows)
    use = points or rows
    if not use:
        return None
    cite = list(dict.fromkeys(estimate_key(r, refs, cited) for r in use))
    if not points:
        row = max(use, key=lambda r: r["year"])
        return figure(
            key,
            label,
            number(row["lo"] or row["hi"]),
            unit,
            conf,
            [estimate_key(row, refs, cited)],
            qualifier="at least" if row["lo"] else "at most",
        )
    both = bh_sourced.span(points)
    if len(points) == 1 and points[0]["value"]:
        one = points[0]
        return figure(
            key,
            label,
            number(one["value"]),
            unit,
            conf,
            cite,
            lo=number(one["lo"]),
            hi=number(one["hi"]),
        )
    if min(both) == max(both):
        return figure(key, label, number(both[0]), unit, conf, cite)
    return figure(
        key,
        label,
        None,
        unit,
        conf,
        cite,
        lo=number(min(both)),
        hi=number(max(both)),
        qualifier="extent of separate estimates" if len(points) > 1 else None,
    )


def rounded(value):
    return number(float(f"{value:.3g}"))


def size_figures(mass):
    """Horizon and shadow widths worked out from the mass figure."""
    out = []
    for key, label, km in SIZES:
        ends = {
            k: rounded(mass[k] * km) for k in ("value", "lo", "hi") if k in mass
        }
        if "value" in ends:
            ends.pop("lo", None)
            ends.pop("hi", None)
        if not ends:
            continue
        out.append(
            figure(
                key,
                label,
                ends.pop("value", None),
                "km",
                "inferred",
                mass.get("cite", ()),
                qualifier=mass.get("qualifier"),
                **ends,
            )
        )
    return out


MASS_LABELS = {
    "total": "Total system mass",
    "primary": "Primary mass",
    "secondary": "Secondary mass",
    "remnant": "Remnant mass",
}


def complete(sheets, rows, refs, sources, cited, enrich):
    """Every object's sheet gets a mass and a distance where anything has been
    published, the widths that follow from the mass, and a source on each."""
    estimates = bh_sourced.by_object(bh_sourced.read(bh_sourced.ESTIMATES))
    discovery = {r["object_id"]: r for r in read_tsv(DISCOVERY)}
    for row in rows:
        sheet = sheets[gen.preset_id(row["id"])]
        figures = sheet["figures"]
        have = {f["key"]: f for f in figures}
        disputed = row["confidence"] == "disputed"
        published = estimates.get(row["id"], [])
        masses = [r for r in published if r["quantity"] == "mass"]
        if "mass" not in have:
            label = "Mass estimate"
            if disputed:
                label = "Mass: disputed, not directly measured"
            elif masses and all(r["kind"] == "limit" for r in masses):
                label = "Mass limit"
            f = estimate_figure(
                "mass",
                label,
                "Msun",
                masses,
                "disputed" if disputed else "inferred",
                refs,
                cited,
            )
            if f:
                figures.insert(0, f)
        elif disputed:
            have["mass"]["label"] = "Mass (disputed)"
            have["mass"]["confidence"] = "disputed"
        if "distance" not in have:
            distances = [r for r in published if r["quantity"] == "distance"]
            label = "Distance estimate"
            if "redshift" in have and bh_sourced.stated(distances):
                # Keep a single definition. Other determinations stay in the list.
                latest = max(bh_sourced.stated(distances), key=lambda r: r["year"])
                distances = [latest]
                if latest["ref"] == "arXiv:1903.12308":
                    label = "Transverse comoving distance"
                elif latest["note"]:
                    label += " (" + latest["note"] + ")"
            f = estimate_figure(
                "distance",
                label,
                "pc",
                distances,
                "measured" if "redshift" in have and len(distances) == 1 and distances[0]["kind"] == "measured" else "inferred",
                refs,
                cited,
            )
            if f:
                figures.append(f)
        own = [k for k in row["sources"].split(";") if k in refs or k in sources]
        for f in figures:
            if not f.get("cite") and own:
                f["cite"] = own
        mass = next((f for f in figures if f["key"] == "mass"), None)
        if mass:
            block = enrich.get(row["id"], {}).get("mass", {})
            role = block.get("scope", "individual")
            if "primary_best_msun" in block:
                role = "primary"
            if role not in MASS_LABELS:
                role = "individual"
            mass["role"] = role
            if role in MASS_LABELS:
                mass["label"] = MASS_LABELS[role] + (" (disputed)" if disputed else "")
        if mass and mass["role"] != "total" and row["scene"] not in NO_HOLE:
            at = figures.index(mass) + 1
            figures[at:at] = size_figures(mass)
        found = discovery.get(row["id"])
        if found:
            key = "est:" + found["url"]
            cited[key] = {"citation": found["citation"], "url": found["url"]}
            sheet["dates"].append({"label": found["label"], "date": found["year"]})
            sheet["sources"].append(key)
        sheet["sources"] = sorted(
            set(sheet["sources"]) | set(sheet["summarySources"]) | {c for f in figures for c in f.get("cite", [])}
        )


def read_tsv(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def picture_scene(sid, klass):
    """Whose illustrations a sheet of the catalog's "binary" kinds may show.
    The catalog's "binary" covers any two bodies; the "binary" pictures are of
    two black holes. "" is no picture."""
    if sid == "scene-binary" or gen.SMBH_BINARY.search(klass):
        return "binary"
    # The X-ray binary scene is this system.
    if sid == "cygnus-x-1":
        return "xray-binary"
    return ""



def build():
    """The whole data set the apps and the desktop panel are generated from."""
    screens = json.loads(SCREENS.read_text(encoding="utf-8"))
    rows = read_tsv(OBJECTS)
    enrich = json.loads(ENRICH.read_text(encoding="utf-8"))["objects"]
    refs = {r["key"]: r for r in read_tsv(REFS)}
    sources = {r["key"]: r for r in read_tsv(SOURCES)}
    sheets = dict(screens["sheets"])
    aliases = {}
    for row in rows:
        pid, sheet = object_sheet(row, enrich.get(row["id"], {}), refs, sources)
        if pid in sheets:
            raise SystemExit(f"{pid}: a scene sheet and a catalog object share this id")
        sheets[pid] = sheet
        if row["id"] in ALIASES:
            aliases[ALIASES[row["id"]]] = pid
    extra = json.loads(EXTRA.read_text(encoding="utf-8"))
    for pid, more in extra["sheets"].items():
        if pid not in sheets or pid in screens["sheets"]:
            raise SystemExit(f"{pid}: not a catalog object")
        merge(sheets[pid], more)
    cited = {**screens["sources"], **extra["sources"], **bh_ifhere.add(sheets, rows, ALIASES)}
    bh_sourced.add(sheets, {r["id"]: gen.preset_id(r["id"]) for r in rows})
    complete(sheets, rows, refs, sources, cited, enrich)
    classes = {gen.preset_id(r["id"]): r["class"] for r in rows}
    for sid, sheet in sheets.items():
        if sheet["scene"] in ("binary", "binary-candidate"):
            sheet["picture"] = picture_scene(sid, classes.get(sid, ""))
    bh_ifhere.reconcile(sheets)
    for pid, more in extra["sheets"].items():
        for f in sheets[pid]["figures"]:
            if f["key"] in more.get("estimate_labels", {}):
                f["label"] = more["estimate_labels"][f["key"]]
    for scene, key, oid, field in (
        ("xray-binary", "mass_bh", "cyg-x1", "mass"),
        ("precessing-jets", "distance", "ss-433", "distance"),
    ):
        record = sheets[gen.preset_id(oid)]
        target = next(f for f in sheets[scene]["figures"] if f["key"] == key)
        target["confidence"] = next(f["confidence"] for f in record["figures"] if f["key"] == field)
    grb = sheets["grb"]
    for kind, summary in grb.pop("summaries").items():
        sheets["grb-" + kind] = dict(
            grb, summary=summary, burst=kind,
            phases=[p for p in grb["phases"] if p.get("burst", kind) == kind],
        )
    grb["phases"] = [p for p in grb["phases"] if "burst" not in p]
    classes = {gen.preset_id(r["id"]): r["class"] for r in rows}
    for sid, sheet in sheets.items():
        if sheet["scene"] in ("binary", "binary-candidate"):
            sheet["picture"] = picture_scene(sid, classes.get(sid, ""))
    for sheet in sheets.values():
        for key in sheet["sources"] + [
            c for f in sheet["figures"] for c in f.get("cite", [])
        ]:
            if key in cited:
                continue
            if key in refs:
                r = refs[key]
                entry = {
                    "authors": r["authors"],
                    "year": number(r["year"]),
                    "title": r["title"],
                    "venue": r["journal"],
                    "doi": r["doi"],
                    "arxiv": r["arxiv"],
                }
            elif key in sources:
                r = sources[key]
                entry = {
                    "citation": r["citation"],
                    "doi": r["doi"],
                    "arxiv": r["arxiv"],
                }
            else:
                raise SystemExit(f"unknown source key {key}")
            cited[key] = {k: v for k, v in entry.items() if v}
    for key, entry in cited.items():
        entry = cited[key] = dict(entry)
        entry["url"] = source_url(entry)
        if not entry["url"]:
            raise SystemExit(f"source {key} has no link")
    return {
        "schema": screens["schema"],
        "scenes": screens["scenes"],
        "aliases": aliases,
        "sheets": sheets,
        "definitions": screens["definitions"],
        "lookBack": screens["lookBack"],
        "sources": {k: cited[k] for k in sorted(cited)},
    }


def render_json(data):
    return (
        json.dumps(data, ensure_ascii=False, separators=(",", ":"), sort_keys=True)
        + "\n"
    )


# ---- the C tables ----------------------------------------------------------


def c_text(text):
    text = (
        gen.one_line(text)
        if "\n" not in text
        else "\n".join(gen.one_line(p) for p in text.split("\n"))
    )
    text = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
    return f'"{text}"'


def pages(section):
    """A section as pages of the desktop panel: whole items, one per line."""
    out, page = [], ""
    for item in section["items"]:
        line = f"- {gen.one_line(item)}"
        if page and len(page) + 1 + len(line) > PAGE_MAX:
            out.append(page)
            page = ""
        page = f"{page}\n{line}" if page else line
    if page:
        out.append(page)
    return out


def figure_text(f):
    """All parts of a figure share one multiplier and unit."""
    unit = f["unit"].replace("Msun", "Suns")
    size = abs(f.get("value", f.get("hi", 0)))
    scale, word = (1e9, "billion") if size >= 1e9 else (1e6, "million") if size >= 1e6 else (1, "")

    def num(key):
        x = f[key] / scale
        if unit == "year":
            return str(int(x))
        return f"{int(x):,}" if x.is_integer() and abs(x) >= 1000 else f"{x:.4g}"

    text = num("value") if "value" in f else f"{num('lo')} to {num('hi')}"
    if "minus" in f and "plus" in f:
        if f["plus"] == f["minus"]:
            text += f" +/- {num('plus')}"
        else:
            text += f" (+{num('plus')} -{num('minus')})"
    elif "value" in f and "lo" in f and "hi" in f:
        text += f" ({num('lo')} to {num('hi')})"
    parts = [f.get("qualifier"), text, word, "" if unit in ("year", "z") else unit]
    return " ".join(filter(None, parts)) + f" [{f['confidence']}]"


def span_text(f):
    return figure_text(f)


def render_header(data, scene_ids):
    """Sheets of the scenes (with their figures) and of the catalog (sections
    only: the panel's rows of a catalog object come from the fact engine)."""
    alias_of = {v: k for k, v in data["aliases"].items()}
    body, table = [], []
    # Append the two live variants without renumbering the catalog tables.
    ids = sorted(data["sheets"], key=lambda key: (key in ("grb-short", "grb-long"), key))
    for n, sid in enumerate(ids):
        sheet = data["sheets"][sid]
        scene_sheet = sid in scene_ids or sheet["scene"] == "grb"
        sizes = [
            f"{f['label']}: {figure_text(f) if 'value' in f else span_text(f)}"
            for f in sheet["figures"]
            if f["key"] in ("horizon", "shadow")
        ]
        sections = sheet["sections"]
        if sid in ("grb-short", "grb-long"):
            sections = [{"heading": "Current burst", "items": [sheet["summary"]]}] + sections
        if sizes:
            sections = [{"heading": "Size", "items": sizes}] + sections
        parts = [(s["heading"].upper(), p) for s in sections for p in pages(s)]
        figs = (
            [
                (f["label"].upper(), figure_text(f) if "value" in f else span_text(f))
                for f in sheet["figures"]
                if "value" in f or ("lo" in f and "hi" in f)
            ]
            if scene_sheet
            else []
        )
        for label, value in figs:
            # bhd_row and the smaller buffers on the way to bhh_row.
            if len(gen.one_line(label).encode()) >= 64 or len(gen.one_line(value).encode()) >= 96:
                raise ValueError(f"{sid}: figure does not fit: {label} {value}")
        if parts:
            body.append(f"static const bh_screen_page bh_screen_pages_{n}[] = {{")
            body += [f"    {{{c_text(h)}, {c_text(t)}}}," for h, t in parts]
            body.append("};")
        if figs:
            body.append(f"static const bh_screen_figure bh_screen_figures_{n}[] = {{")
            body += [f"    {{{c_text(a)}, {c_text(b)}}}," for a, b in figs]
            body.append("};")
        for name in [sid] + ([alias_of[sid]] if sid in alias_of else []):
            cells = [
                c_text(name),
                c_text(
                    sheet["scene"] if data["scenes"].get(sheet["scene"]) == sid else ""
                ),
                c_text(sheet["summary"]) if scene_sheet else '""',
                f"bh_screen_pages_{n}" if parts else "0",
                str(len(parts)),
                f"bh_screen_figures_{n}" if figs else "0",
                str(len(figs)),
            ]
            table.append(f"    {{{', '.join(cells)}}},")
    head = [
        "/* SPDX-License-Identifier: Apache-2.0 */",
        "/* Generated by tools/bh_screens_gen.py from data/blackhole-screens.json and",
        " * the catalog. Do not edit. */",
        "#ifndef BLACKHOLE_SCREENS_GEN_H",
        "#define BLACKHOLE_SCREENS_GEN_H",
        "#include <string.h>",
        "",
        "typedef struct { const char *head, *text; } bh_screen_page;",
        "typedef struct { const char *label, *value; } bh_screen_figure;",
        "typedef struct {",
        "    const char *id;",
        '    const char *scene;          /* set on the sheet a scene shows without a preset, else "" */',
        "    const char *summary;        /* scene sheets only */",
        "    const bh_screen_page *pages;",
        "    int npages;",
        "    const bh_screen_figure *figures;",
        "    int nfigures;",
        "} bh_screen_sheet;",
        "",
    ]
    tail = [
        "",
        "/* The sheet of a preset, else of a scene, else 0. */",
        "static inline const bh_screen_sheet *bh_screen_find(const char *preset, const char *scene)",
        "{",
        "    const size_t n = sizeof bh_screen_sheets / sizeof bh_screen_sheets[0];",
        "    for (size_t i = 0; preset && preset[0] && i < n; i++)",
        "        if (!strcmp(bh_screen_sheets[i].id, preset)) return &bh_screen_sheets[i];",
        "    for (size_t i = 0; scene && scene[0] && i < n; i++)",
        "        if (!strcmp(bh_screen_sheets[i].scene, scene)) return &bh_screen_sheets[i];",
        "    return 0;",
        "}",
        "#endif",
    ]
    return (
        "\n".join(
            head
            + body
            + ["", "static const bh_screen_sheet bh_screen_sheets[] = {"]
            + table
            + ["};"]
            + tail
        )
        + "\n"
    )


def outputs():
    data = build()
    scene_ids = set(json.loads(SCREENS.read_text(encoding="utf-8"))["sheets"])
    return {
        OUT_JSON: render_json(data),
        OUT_H: render_header(data, scene_ids),
        bh_ifhere.HEADER: bh_ifhere.c_header(),
        bh_sourced.HEADER: bh_sourced.header(
            {r["id"]: gen.preset_id(r["id"]) for r in read_tsv(OBJECTS)}
        ),
    }


def gaps(data):
    out = []
    sheets = data["sheets"]
    for label, test in (
        ("no figures", lambda s: not s["figures"]),
        ("no sections", lambda s: not s["sections"]),
        ("no sources", lambda s: not s["sources"]),
        ("no dates", lambda s: not s["dates"]),
    ):
        ids = sorted(i for i, s in sheets.items() if test(s))
        out.append(f"{label}: {len(ids)}: {' '.join(ids)}")
    no_title = sorted(k for k, s in data["sources"].items() if "title" not in s)
    out.append(
        f"sources without a structured title: {len(no_title)}: {' '.join(no_title)}"
    )
    loose = sorted(
        i
        for i, s in sheets.items()
        if any(f.get("cite") == [] or "cite" not in f for f in s["figures"])
    )
    out.append(
        f"sheets with a figure without a citation: {len(loose)}: {' '.join(loose)}"
    )
    return "\n".join(out)


def main(argv):
    if "--gaps" in argv:
        print(gaps(build()))
        return 0
    stale = []
    for path, text in outputs().items():
        if "--check" in argv:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                stale.append(str(path.relative_to(ROOT)))
        else:
            path.write_text(text, encoding="utf-8")
    if stale:
        print(
            f"out of date, run tools/bh_screens_gen.py: {' '.join(stale)}",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
