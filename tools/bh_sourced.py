"""Published estimates and articles of the catalog objects, for the data pages.

data/blackhole-estimates.tsv holds one row per published value: what, how much,
what kind (measured, model, limit, historical), who said it and the text the number was read
from. A quote that starts "Summary, not a quotation." is our own summary of a
table; the note column says so on the data page. data/blackhole-articles.tsv holds articles: a short
quotation, or only headline and link for LINK_ONLY_HOSTS. They are never
measurements. Both are listed newest first."""

import bh_news_gen
import csv
import pathlib
import re
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parents[1]
ESTIMATES = ROOT / "data" / "blackhole-estimates.tsv"
ARTICLES = ROOT / "data" / "blackhole-articles.tsv"
HEADER = ROOT / "src" / "blackhole_estimates_gen.h"
ARTICLE_MARK = "article, not a measurement"
QUANTITIES = (("mass", "Mass"), ("distance", "Distance"))


def plain(text):
    """Accents and curly punctuation folded for the desktop panel's ASCII."""
    for a, b in (
        ("\u2018", "'"),
        ("\u2019", "'"),
        ("\u201c", '"'),
        ("\u201d", '"'),
        ("\u2013", "-"),
        ("\u2014", "-"),
        ("\u2026", "..."),
        ("\u00a0", " "),
    ):
        text = text.replace(a, b)
    text = unicodedata.normalize("NFKD", text)
    return text.encode("ascii", "ignore").decode("ascii")


def read(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE))


def short(value):
    for size, name in ((1e9, "billion"), (1e6, "million")):
        if value >= size:
            return f"{value / size:.4g} {name}"
    return f"{value:,.0f}" if value >= 1000 else f"{value:.4g}"


def amount(row):
    """The value of one estimate in words, with its unit."""
    value, lo, hi = (float(row[k]) if row[k] else None for k in ("value", "lo", "hi"))
    unit = "suns" if row["unit"] == "Msun" else "parsecs"
    if value is not None:
        text = f"{short(value)} {unit}"
        if lo is not None and hi is not None:
            text += f" ({short(lo)} to {short(hi)})"
    elif lo is not None and hi is not None:
        text = f"{short(lo)} to {short(hi)} {unit}"
    elif hi is not None:
        text = f"at most {short(hi)} {unit}"
    else:
        text = f"at least {short(lo)} {unit}"
    return text


def quoted(text):
    """An excerpt that starts or stops inside a sentence gets an ellipsis."""
    if text[:1].islower() or text[:1] == "(":
        text = "... " + text
    if text[-1:] not in '.?!"':
        text += " ..."
    return text


def article_line(r):
    """One article on the data page; without an excerpt it is a link only."""
    who = f"{r['title']}, {r['outlet']}"
    who += f", {r['author']}" if r["author"] else ""
    who += f", {r['date']}" if r["date"] else ""
    if not r["excerpt"]:
        return f"{who} ({ARTICLE_MARK}; link only)."
    return f'"{quoted(r["excerpt"])}" {who} ({ARTICLE_MARK}).'


# Sites whose text is never copied: headline and link only.
LINK_ONLY_HOSTS = ("space.com",)

# Names a quotation may use for an object, beyond those in its catalog name.
OTHER_NAMES = {
    "3a-1524-617": ["KY TrA", "A 1524-61"],
    "gw230529": ["GW230529"],
    "gw231123": ["GW231123"],
    "swift-j174510-8-262411": ["Swift J1745-26"],
    "tde-first-context": ["tidal disruption"],
    "sdss-j1201-30": ["SDSS J120136"],
    "cxou-j174805-0-244643": ["CXOU J174805"],
    "sgr-a-star": ["Sagittarius A", "Sgr A"],
    "m87-star": ["M87", "M 87", "Messier 87"],
    "m31-star": ["M31", "Andromeda"],
    "m104": ["M104", "Messier 104", "Sombrero"],
    "m32": ["M32", "NGC 221", "Messier 32"],
    "m82-x1": ["M82 X-1", "M82 X1"],
    "cyg-x1": ["Cygnus X-1", "Cyg X-1"],
    "cyg-x3": ["Cygnus X-3", "Cyg X-3"],
    "v404-cyg": ["V404 Cyg"],
    "v4641-sgr": ["V4641 Sgr"],
    "a0620-00": ["A0620-00", "A 0620-00", "V616 Mon"],
    "gro-j1655": ["GRO J1655", "J1655-40"],
    "gro-j0422": ["J0422+32"],
    "grs-1915": ["GRS 1915", "1915+105"],
    "gs-2000": ["GS 2000"],
    "gs-1354": ["GS 1354"],
    "gro-j1719": ["GRS 1716", "GRO J1719"],
    "grs-1124": ["Nova Muscae", "GS 1124", "GRS 1124"],
    "grs-1009": ["GRS 1009", "Nova Velorum", "MM Vel"],
    "h1705-250": ["H 1705", "Nova Oph"],
    "ss-433": ["SS 433", "SS433"],
    "4c-37-11": ["0402+379", "4C +37.11", "4C 37.11"],
    "ngc-1275": ["NGC 1275", "Perseus A", "3C 84"],
    "cl-cam": ["CI Cam", "Cl Cam", "XTE J0421"],
    "oj-287": ["OJ 287", "OJ287"],
    "3c-273": ["3C 273", "3C273"],
    "centaurus-a": ["Centaurus A", "Cen A"],
    "ngc-1068": ["NGC 1068", "Messier 77", "M77"],
    "cygnus-a": ["Cygnus A", "Cyg A"],
    "mrk-421": ["Mrk 421", "Markarian 421"],
    "h1821-643": ["H1821", "H 1821"],
    "ulas-j1120": ["J1120"],
    "apm-08279": ["APM 08279"],
    "j0529-4351": ["J0529"],
    "smss-j2157": ["J2157"],
    "poniuaena": ["J1007+2115", "niu", "Poniuaena"],
    "s5-0014-81": ["0014+81", "0014+813"],
    "ngc-4258": ["NGC 4258", "M106"],
    "1e-1740": ["1E 1740", "1E1740", "Great Annihilator"],
    "xte-j1118": ["J1118"],
    "hlx-1": ["HLX-1", "HLX1"],
    "omega-cen-imbh": ["Omega Centauri", "Omega Cen", "ω Cen"],
    "holm-15a": ["Holm 15A", "Abell 85"],
    "ngc205-imbh": ["NGC 205", "M110"],
    "g1-imbh": ["Mayall II", "G1"],
    "phoenix-a": ["Phoenix"],
    "ms0735": ["MS 0735", "MS0735", "MS 0735.6"],
    "ansky": ["Ansky", "SDSS1335"],
    "ngc300-x1": ["NGC 300 X-1", "NGC300 X-1"],
    "ic10-x1": ["IC 10 X-1", "IC10 X-1"],
    "lmc-x1": ["LMC X-1"],
    "lmc-x3": ["LMC X-3"],
    "m33-x7": ["M33 X-7"],
    "at2022cmc": ["AT2022cmc", "AT 2022cmc"],
    "uhz1": ["UHZ1", "UHZ-1"],
    "ogle-2011-blg-0462": ["OGLE-2011", "OGLE-11-462"],
    "maxi-j1305": ["J1305"],
    "maxi-j1659": ["J1659"],
    "maxi-j1820": ["J1820"],
    "xte-j1859": ["J1859"],
    "xte-j1650": ["J1650"],
    "xte-j1550": ["J1550"],
    "xte-j1908": ["J1908"],
    "xte-j2012": ["J2012"],
    "exo-1846-031": ["EXO 1846"],
    "4u-1543": ["4U 1543"],
    "4u-1630-472": ["4U 1630"],
    "4u-1957-115": ["4U 1957"],
    "gx-339-4": ["GX 339"],
    "h-1743-322": ["H 1743", "H1743"],
    "igr-j17091": ["IGR J17091"],
}


def object_names(row):
    out = list(OTHER_NAMES.get(row["id"], []))
    for part in re.split(r"[,;]|\(|\)", row["name"]):
        part = part.strip().rstrip(".")
        if 3 <= len(part) <= 28 and (re.search(r"\d", part) or not out):
            out.append(part)
    for name in list(out):
        short_form = re.match(r"(?:MAXI|Swift|XTE|IGR|SAX|GRS|CXOU) J\d{4,6}", name)
        if short_form:
            out.append(short_form[0])
    return out


def names_object(text, row):
    """Whether a quotation names the object it is shown for."""
    text = text.replace("$", "").replace("\u2212", "-").replace("\u2013", "-")
    for name in object_names(row):
        words = re.findall(r"[^\W\d_]+|\d+|\*", name)
        pattern = r"(?<![A-Za-z0-9])" + r"[\s\-+]*".join(map(re.escape, words))
        if words and re.search(pattern + r"(?![0-9])", text, re.IGNORECASE):
            return True
    return False


def newest_first(rows, key):
    return sorted(rows, key=lambda r: r[key], reverse=True)


def span(rows):
    """Every number the estimates state: central values and their bounds."""
    return [float(r[k]) for r in rows for k in ("value", "lo", "hi") if r[k]]


def stated(rows):
    """The estimates that give a value or an interval: a limit is not one."""
    return [
        r for r in rows
        if r["kind"] not in ("limit", "historical") and (r["value"] or (r["lo"] and r["hi"]))
    ]


def mass_line(rows):
    """The newest mass estimate for the on-screen readout, 26 characters at
    most; '' when there is none."""

    def brief(text):
        v = float(text)
        for size, name in ((1e9, "bn"), (1e6, "m")):
            if v >= size:
                return f"{v / size:.3g}{name}"
        return f"{v:.4g}"

    masses = [r for r in rows if r["quantity"] == "mass" and r["kind"] != "historical"]
    usual = stated(masses)
    masses = usual or masses
    points = span(usual)
    if len(usual) > 1 and min(points) != max(points):
        return f"estimates {brief(min(points))}-{brief(max(points))}"[:26]
    for row in newest_first(masses, "year"):
        value, lo, hi = row["value"], row["lo"], row["hi"]
        if value:
            text = brief(value)
        elif lo and hi:
            text = f"{brief(lo)}-{brief(hi)}"
        else:
            text = f"under {brief(hi)}" if hi else f"over {brief(lo)}"
        return f"{row['year']} {row['kind']} {text}"[:26]
    return ""


def by_object(rows):
    out = {}
    for row in rows:
        out.setdefault(row["object_id"], []).append(row)
    return out


def add(sheets, preset_of):
    """Put estimates and articles on the sheets; preset_of maps object ids."""
    for oid, rows in by_object(read(ESTIMATES)).items():
        sheet = sheets[preset_of[oid]]
        rows = newest_first(rows, "year")
        sheet["estimates"] = [
            {k: v for k, v in row.items() if v and k not in ("object_id", "quote")}
            for row in rows
        ]
        for quantity, label in QUANTITIES:
            items = []
            for r in rows:
                if r["quantity"] != quantity:
                    continue
                second = ", secondary source" if r["secondary"] == "1" else ""
                if r.get("note"):
                    second += f"; {r['note']}"
                items.append(
                    plain(
                        f"{amount(r)}: {r['kind']}, {r['authors']} {r['year']}, "
                        f"{r['ref']}{second}."
                    )
                )
            if items:
                sheet["sections"].append(
                    {"heading": f"{label} estimates", "items": items}
                )
    for oid, rows in by_object(read(ARTICLES)).items():
        sheet = sheets[preset_of[oid]]
        rows = newest_first(rows, "date")
        sheet["articles"] = [
            {k: v for k, v in row.items() if v and k not in ("object_id", "added")}
            for row in rows
        ]
        for entry in sheet["articles"]:
            # A short quotation only, never more of the source's words.
            if "excerpt" in entry:
                entry["excerpt"] = bh_news_gen.cut(entry["excerpt"])
            if bh_news_gen.license_of(entry["url"]):
                entry["license"] = bh_news_gen.license_of(entry["url"])
        for entry in sheet["articles"]:
            entry["type"] = "article"
            if "excerpt" not in entry:
                entry["link_only"] = True
        items = [
            plain(article_line({**r, "excerpt": e.get("excerpt", "")}))
            for r, e in zip(rows, sheet["articles"])
        ]
        sheet["sections"].append({"heading": "Articles", "items": items})


def header(preset_of):
    lines = [
        "/* Generated by tools/bh_screens_gen.py from data/blackhole-estimates.tsv. */",
        "#ifndef BLACKHOLE_ESTIMATES_GEN_H",
        "#define BLACKHOLE_ESTIMATES_GEN_H",
        "#include <string.h>",
        "",
        "/* The newest published mass estimate of a preset that has no single",
        ' * catalog value, or "". */',
        "static inline const char *bh_mass_estimate_line(const char *preset)",
        "{",
        "    static const struct { const char *preset, *line; } t[] = {",
    ]
    for oid, rows in sorted(by_object(read(ESTIMATES)).items()):
        line = mass_line(rows)
        if line:
            lines.append(f'        {{"{preset_of[oid]}", "{line}"}},')
    lines += [
        "    };",
        "    for (size_t i = 0; preset && i < sizeof t / sizeof t[0]; i++)",
        "        if (!strcmp(t[i].preset, preset)) return t[i].line;",
        '    return "";',
        "}",
        "#endif",
        "",
    ]
    return "\n".join(lines)
