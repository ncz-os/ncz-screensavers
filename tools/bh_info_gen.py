#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""C tables of the Info content for the Linux data page.

Reads the files the apps load, so both say the same:
  apple/Resources/blackhole-screens.json        sheets (tools/bh_screens_gen.py)
  apple/Resources/blackhole-illustrations.json  pictures (tools/bh_learn_gen.py)

Figures are written the way ports/ios/app/DataSheet.swift writes them (English).
--check exits 1 when src/blackhole_info_gen.h is out of date.
"""

import json
import math
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCREENS = ROOT / "apple" / "Resources" / "blackhole-screens.json"
PICTURES = ROOT / "apple" / "Resources" / "blackhole-illustrations.json"
OUT = ROOT / "src" / "blackhole_info_gen.h"

UNITS = {
    "Msun": ("solar mass", "solar masses"),
    "Msun per year": ("solar mass per year", "solar masses per year"),
    "Rsun": ("solar radius", "solar radii"),
    "pc": ("parsec", "parsecs"),
    "Mpc": ("megaparsec", "megaparsecs"),
    "kpc": ("kiloparsec", "kiloparsecs"),
    "ly": ("light-year", "light-years"),
    "au": ("astronomical unit", "astronomical units"),
    "d": ("day", "days"),
    "h": ("hour", "hours"),
    "yr": ("year", "years"),
    "s": ("second", "seconds"),
    "min": ("minute", "minutes"),
    "ms": ("millisecond", "milliseconds"),
    "deg": ("degree", "degrees"),
    "c": ("times light speed", "times light speed"),
    "x": ("times", "times"),
    "G": ("gauss", "gauss"),
    "Hz": ("hertz (turns per second)", "hertz (turns per second)"),
    "z": ("redshift", "redshift"),
    "km": ("km", "km"),
}


# Sheet sections the data page leaves out: it is read from across a room.
NOT_ON_THE_PAGE = ("Sources", "Articles")


def sig(value, digits=4):
    """Up to `digits` significant digits, with grouping."""
    if value == 0:
        return "0"
    places = max(0, digits - 1 - math.floor(math.log10(abs(value))))
    value = round(value, digits - 1 - math.floor(math.log10(abs(value))))
    text = f"{value:,.{places}f}"
    return text.rstrip("0").rstrip(".") if "." in text else text


def number(value):
    size = abs(value)
    if size >= 1e12 or (size != 0 and size < 1e-3):
        mantissa, exponent = f"{value:.2e}".split("e")
        return f"{mantissa.rstrip('0').rstrip('.')}E{int(exponent)}"
    if size >= 1e6:
        for limit, mark in ((1e9, "B"), (1e6, "M")):
            if size >= limit:
                return sig(value / limit, 3) + mark
    return sig(value)


def scale_of(figure):
    size = abs(next((figure[k] for k in ("value", "hi", "lo") if figure.get(k) is not None), 0))
    unit = figure.get("unit", "")
    if unit == "pc":
        if size >= 1e6:
            return 1e6, "", "Mpc"
        if size >= 1e4:
            return 1e3, "", "kpc"
    elif size >= 1e12:
        return 1, "", unit
    elif size >= 1e9:
        return 1e9, "billion", unit
    elif size >= 1e6:
        return 1e6, "million", unit
    return 1, "", unit


def qualified(text, qualifier):
    if qualifier is None:
        return text
    if qualifier == "extent of separate estimates":
        return f"extent of separate estimates, {text}"
    return f"{qualifier} {text}"


def scaled(figure, value):
    by = scale_of(figure)[0]
    value = value / by
    places = []
    for error in (figure.get("plus"), figure.get("minus")):
        if error is not None and error > 0:
            amount = error / by
            first = max(0, -math.floor(math.log10(amount)))
            digits = amount * 10.0**first
            places.append(first + (1 if digits < 10 and abs(digits - round(digits)) > 1e-8 else 0))
    if not places:
        return number(value)
    return f"{value:,.{max(places)}f}"


def quantity(text, value, unit, scale=1):
    one = value is not None and abs(value) == 1
    if scale > 1:
        name = "kilometers" if unit == "km" else UNITS.get(unit, (unit, unit))[1]
        magnitude = "billion" if scale == 1e9 else "million"
        return f"{text} {magnitude} {name}".rstrip()
    if unit == "":
        return text
    if unit == "km":
        return f"{text} km"
    if unit == "x":
        return f"{text} times"
    names = UNITS.get(unit)
    return f"{text} {names[0 if one else 1] if names else unit}"


def amount(figure):
    by, word, unit = scale_of(figure)
    value, lo, hi = figure.get("value"), figure.get("lo"), figure.get("hi")
    if figure.get("unit") == "year" and value is not None:
        return qualified(str(int(value)), figure.get("qualifier"))
    if value is not None:
        text = qualified(scaled(figure, value), figure.get("qualifier"))
    elif lo is not None and hi is not None:
        text = qualified(f"{scaled(figure, lo)} to {scaled(figure, hi)}", figure.get("qualifier"))
    else:
        return ""
    if figure.get("unit") == "year":
        return text
    return quantity(text, None if value is None else value / by, unit, by if word else 1)


def spread(figure):
    by, word, _unit = scale_of(figure)
    value, lo, hi = figure.get("value"), figure.get("lo"), figure.get("hi")
    plus, minus = figure.get("plus"), figure.get("minus")
    if plus is not None and minus is not None:
        text = f"±{scaled(figure, plus)}" if plus == minus else f"+{scaled(figure, plus)} / −{scaled(figure, minus)}"
    elif value is not None and lo is not None and hi is not None:
        text = f"{scaled(figure, lo)} to {scaled(figure, hi)}"
    else:
        return ""
    if word:
        text = quantity(text, None if plus is None else plus / by, "", by)
    level = {"68%": "68% confidence", "90%": "90% confidence", "95%": "95% confidence", "3sigma": "3 sigma", "3 sigma": "3 sigma"}
    interval = figure.get("interval")
    if interval is None:
        return text
    if interval in level:
        return f"{text} ({level[interval]})"
    if interval.startswith("1sigma"):
        return f"{text} (1 sigma)"
    if interval.startswith("stat 1sigma"):
        return f"{text} (1 sigma statistical uncertainty combined with systematic uncertainty)"
    return text


def c_str(text):
    out = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("??", "?\\?")
    return f'"{out}"'


def capitalized(text):
    return text[:1].upper() + text[1:]


def in_light_years(figure):
    """A distance in parsecs written in light-years, as the apps show it."""
    unit = figure.get("unit")
    if figure.get("key") != "distance" or unit not in ("pc", "kpc", "Mpc"):
        return figure
    out = dict(figure, unit="ly")
    for key, digits in (("value", 3), ("lo", 3), ("hi", 3), ("plus", 2), ("minus", 2)):
        v = figure.get(key)
        if isinstance(v, (int, float)) and v:
            v *= LIGHT_YEARS[unit]
            v = round(v, digits - 1 - int(math.floor(math.log10(abs(v)))))
            out[key] = int(v) if v == int(v) else v
    return out


def build():
    data = json.loads(SCREENS.read_text(encoding="utf-8"))
    pictures = json.loads(PICTURES.read_text(encoding="utf-8"))["items"]
    lines = [
        "/* SPDX-License-Identifier: Apache-2.0 */",
        "/* Generated by tools/bh_info_gen.py from apple/Resources/blackhole-screens.json and",
        " * blackhole-illustrations.json. Do not edit. */",
        "#ifndef BLACKHOLE_INFO_GEN_H",
        "#define BLACKHOLE_INFO_GEN_H",
        "",
        "typedef struct { const char *label, *value, *spread, *confidence; int mass; double number; } bhi_figure;",
        "typedef struct { const char *head; const char *const *items; int nitems; } bhi_group;",
        "typedef struct { const char *label, *source, *unit; } bhi_live;",
        "typedef struct {",
        "    const char *id, *title, *under, *summary, *confidence;",
        "    const char *look_back;                    /* how long ago its light left; NULL = none */",
        "    const char *picture;                      /* whose pictures; NULL = the drawn scene's, \"\" = none */",
        "    const bhi_figure *figures; int nfigures;",
        "    const bhi_group *groups; int ngroups;",
        "    const bhi_live *live; int nlive;",
        "} bhi_sheet;",
        "typedef struct { const char *scene, *match, *file, *caption; } bhi_picture;  /* match: ids, '|' separated */",
        "typedef struct { const char *from, *to; } bhi_name;",
        "typedef struct { const char *id, *term, *text, *imperial, *match; } bhi_definition;  /* '\\n' between lines */",
        "",
    ]
    rows = []
    strings = 0
    for index, (key, sheet) in enumerate(sorted(data["sheets"].items())):
        figures = []
        for f in sheet.get("figures", []):
            f = in_light_years(f)
            # A range across estimates is named under the figure, not inside it:
            # the figure's box holds the numbers at a size that can be read.
            note = spread(f)
            if f.get("qualifier") == "extent of separate estimates":
                note = ", ".join(x for x in (f["qualifier"], note) if x)
                text = amount(dict(f, qualifier=None))
            else:
                text = amount(f)
            if not text:
                continue
            conf = f.get("confidence")
            mass = 1 if f.get("key") == "mass" and f.get("unit") == "Msun" and f.get("qualifier") is None else 0
            figures.append(
                f"    {{{c_str(f['label'])}, {c_str(text)}, {c_str(note)}, "
                f"{c_str(capitalized(conf) if conf and conf != sheet.get('confidence') else '')}, {mass}, {f.get('value') or 0!r}}},"
            )
        dated = {d["label"] for d in sheet.get("dates", [])}
        events = list(dict.fromkeys(f"{d['date']}: {d['label']}" for d in sheet.get("dates", [])))
        groups = [(p["title"], p["items"]) for p in sheet.get("phases", [])]
        groups += [(s["heading"], s["items"]) for s in sheet.get("sections", [])]
        groups += [
            ("Facts", [f for f in sheet.get("facts", []) if f not in dated]),
            ("Dates", events),
        ]
        group_rows = []
        for head, items in groups:
            if head in NOT_ON_THE_PAGE:
                continue
            items = [i for i in items if i and i != sheet["summary"]]
            if not items:
                continue
            name = f"bhi_items_{strings}"
            strings += 1
            lines.append(f"static const char *const {name}[] = {{")
            lines += [f"    {c_str(i)}," for i in items]
            lines.append("};")
            group_rows.append(f"    {{{c_str(head)}, {name}, {len(items)}}},")
        live = [f"    {{{c_str(r['label'])}, {c_str(r['source'])}, {c_str(r.get('unit', ''))}}}," for r in sheet.get("live", [])]
        for kind, table, body in (("figure", "figures", figures), ("group", "groups", group_rows), ("live", "live", live)):
            if body:
                lines.append(f"static const bhi_{kind} bhi_{table}_{index}[] = {{")
                lines += body
                lines.append("};")

        def ref(table, body, index=index):
            return f"bhi_{table}_{index}, {len(body)}" if body else "0, 0"

        scene_sheet = data["scenes"].get(sheet.get("scene")) == key
        under = " · ".join(x for x in (None if scene_sheet else sheet.get("subtitle"), sheet.get("host")) if x)
        title = sheet["title"]
        ago = look_back(sheet, title, data["lookBack"])
        rows.append(
            f"    {{{c_str(key)}, {c_str(title)}, {c_str(under)}, {c_str(sheet['summary'])}, "
            f"{c_str(capitalized(sheet.get('confidence', '')))}, {c_str(ago) if ago else '0'}, "
            f"{c_str(sheet['picture']) if 'picture' in sheet else '0'},\n     {ref('figures', figures)}, "
            f"{ref('groups', group_rows)}, {ref('live', live)}}},"
        )
    lines += ["", "static const bhi_sheet bhi_sheets[] = {", *rows, "};", ""]
    for table, mapping in (("bhi_scenes", data["scenes"]), ("bhi_aliases", data["aliases"])):
        lines.append(f"static const bhi_name {table}[] = {{")
        lines += [f"    {{{c_str(k)}, {c_str(v)}}}," for k, v in sorted(mapping.items())]
        lines.append("};")
    lines.append("static const bhi_picture bhi_pictures[] = {")
    for p in pictures:
        if p["kind"] != "render":
            continue
        image = p["image"] if p["image"].endswith(".jpg") else p["image"] + ".jpg"
        lines.append(f"    {{{c_str(p['scene'])}, {c_str('|'.join(p.get('match', [])))}, {c_str(image)}, {c_str(p['caption'])}}},")
    lines.append("};")
    lines.append("static const bhi_definition bhi_definitions[] = {")
    for entry in data["definitions"]:
        text = "\n".join(entry["text"])
        imperial = "\n".join(entry["textImperial"]) if entry.get("textImperial") else None
        lines.append(
            f"    {{{c_str(entry['id'])}, {c_str(entry['term'])}, {c_str(text)}, "
            f"{c_str(imperial) if imperial else '0'}, {c_str('|'.join(entry.get('match', [])))}}},"
        )
    lines += ["};", "", "#endif", ""]
    return "\n".join(lines)


LIGHT_YEARS = {"pc": 3.261563777, "kpc": 3261.563777, "Mpc": 3261563.777, "ly": 1.0}


def look_back(sheet, title, words):
    """"The light you would see from X left it about N years ago", for a catalog
    distance near enough that the expansion of space does not matter."""
    for f in sheet.get("figures", []):
        unit, value = f.get("unit"), f.get("value")
        if f.get("key") != "distance" or unit not in LIGHT_YEARS or not isinstance(value, (int, float)):
            continue
        years = value * LIGHT_YEARS[unit]
        if not 0 < years <= words["maxMegaparsecs"] * LIGHT_YEARS["Mpc"]:
            return None
        digits = 2 - 1 - int(math.floor(math.log10(years)))
        years = round(years, digits)
        for limit, word in ((1e9, " billion"), (1e6, " million")):
            if years >= limit:
                number = f"{years / limit:g}{word}"
                break
        else:
            number = f"{int(years):,}"
        return words["text"].replace("{object}", title).replace("{years}", number)
    return None


def main():
    text = build()
    if "--check" in sys.argv[1:]:
        if not OUT.exists() or OUT.read_text(encoding="utf-8") != text:
            print(f"{OUT.relative_to(ROOT)} is out of date: run tools/bh_info_gen.py", file=sys.stderr)
            return 1
        return 0
    OUT.write_text(text, encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
