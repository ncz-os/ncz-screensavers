#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the explanatory pictures of the Black Hole apps from one source.

Inputs:
  data/blackhole-illustrations.json  which still shows which scene and phase,
                                     with callouts and the text each rests on
  apple/Resources/blackhole-screens.json  the sourced text of the data screens
  data/blackhole-facts-*.tsv         sourced single facts
  src/bh_birth.h                     the timelines of the two birth scenes

Output:
  apple/Resources/blackhole-illustrations.json  pictures, placed callouts and
                                                vector diagrams for every front end

Nothing here states what the inputs do not: captions are the data screens' own
sentences, every callout names the sentence or fact behind it, and diagram
numbers are read from the figures.

usage: bh_learn_gen.py [--check] [--svg ID]
"""

import csv
import json
import math
import pathlib
import re
import sys
from xml.sax.saxutils import escape

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "data" / "blackhole-illustrations.json"
SCREENS = ROOT / "apple" / "Resources" / "blackhole-screens.json"
BIRTH = ROOT / "src" / "bh_birth.h"
OUT = ROOT / "apple" / "Resources" / "blackhole-illustrations.json"
IMAGES = ROOT / "apple" / "Resources" / "learn"

COLORS = {
    "ground": "#070a11",
    "ink": "#ffe9c9",
    "hot": "#ff9d4a",
    "line": "#8fb4ff",
    "measured": "#8fe3bf",
    "artistic": "#d7a6ff",
    "muted": "#9aa3b8",
}
R_SUN_AU = 0.00465047
KM_PER_LY = 9.4607e12


def load_facts():
    facts = {}
    for path in sorted((ROOT / "data").glob("blackhole-facts-*.tsv")):
        with path.open(newline="", encoding="utf-8") as fh:
            for row in csv.reader(fh, delimiter="\t", quoting=csv.QUOTE_NONE):
                if len(row) > 1:
                    facts[row[0]] = row[1]
    return facts


def sheet_text(sheet):
    parts = [sheet.get("title", ""), sheet.get("summary", ""), *sheet.get("facts", [])]
    for block in sheet.get("sections", []) + sheet.get("phases", []):
        parts.append(block.get("heading") or block.get("title", ""))
        parts.extend(block["items"])
    return " ".join(p for p in parts if isinstance(p, str))


def check_basis(basis, sheet, facts, where):
    if basis.startswith("fact:"):
        if basis[5:] not in facts:
            sys.exit(f"{where}: unknown fact {basis}")
    elif basis.lower() not in sheet_text(sheet).lower():
        sys.exit(f"{where}: the sheet does not say {basis!r}")


def place(callouts):
    """Labels go to the nearer side, clear of their own dot and of each other."""
    for side, x in (("left", 0.03), ("right", 0.97)):
        rows = sorted(
            (c for c in callouts if (c["at"][0] < 0.5) == (side == "left")),
            key=lambda c: c["at"][1],
        )
        y = 0.0
        for c in rows:
            want = c["at"][1]
            if abs(c["at"][0] - x) < 0.26:  # a level label would cover the dot
                want += -0.13 if want > 0.2 else 0.13
            y = max(want, y + 0.14, 0.08)
            c["label"], c["side"] = [x, round(y, 3)], side
        floor = 0.93
        for c in reversed(rows):
            c["label"][1] = round(min(c["label"][1], floor), 3)
            floor = c["label"][1] - 0.14
    return callouts


def phase_of(sheet, match):
    for phase in sheet.get("phases", []):
        if set(phase["match"]) & set(match):
            return phase
    return None


def section(sheet, heading):
    for block in sheet.get("sections", []):
        if block["heading"] == heading:
            return block["items"]
    return []


def render_item(item, sheet, facts):
    where = item["id"]
    phase = phase_of(sheet, item["match"])
    # Merger stages come from bh_merger_fields, without separate sheet sections.
    if item["match"] and not phase and item["scene"] != "merger":
        sys.exit(f"{where}: no phase of the sheet matches {item['match']}")
    seeing = section(sheet, "What you are seeing")
    out = {
        "id": item["id"],
        "kind": "render",
        "scene": item["scene"],
        "sheet": item["sheet"],
        "match": phase["match"] if phase else item["match"],
        "title": phase["title"] if phase else item.get("title", sheet["title"]),
        "caption": " ".join(phase["items"])
        if phase
        else (seeing or [sheet["summary"]])[0],
        "alt": item["alt"],
        "image": f"learn/learn-{item['id']}.jpg",
        "license": section(sheet, "Artistic license"),
    }
    marks = []
    for mark in item["callouts"]:
        check_basis(mark["basis"], sheet, facts, where)
        if not all(0.0 <= v <= 1.0 for v in mark["at"]):
            sys.exit(f"{where}: callout outside the picture")
        marks.append({"text": mark["text"], "at": mark["at"]})
    out["callouts"] = place(marks)
    return out


# ---- diagrams, in a 1600 x 1000 box ----------------------------------------


def circle(x, y, r, stroke, fill=None, dash=False, width=4):
    return {
        "t": "circle",
        "c": [round(x, 1), round(y, 1)],
        "r": round(r, 1),
        "stroke": stroke,
        "fill": fill,
        "dash": dash,
        "width": width,
    }


def line(x1, y1, x2, y2, stroke="muted", width=3, dash=False):
    return {
        "t": "line",
        "a": [round(x1, 1), round(y1, 1)],
        "b": [round(x2, 1), round(y2, 1)],
        "stroke": stroke,
        "width": width,
        "dash": dash,
    }


def text(x, y, words, role="label", color="ink", anchor="start"):
    return {
        "t": "text",
        "at": [round(x, 1), round(y, 1)],
        "text": words,
        "role": role,
        "color": color,
        "anchor": anchor,
    }


def figure(sheets, sheet, key):
    for f in sheets[sheet]["figures"]:
        if f["key"] == key:
            return f["value"]
    sys.exit(f"{sheet}: no figure {key}")


def hole_anatomy(sheets, facts):
    for need in ("photon-sphere", "shadow-size", "isco"):
        if need not in facts:
            sys.exit(f"hole-anatomy: fact {need} is gone")
    cx, cy, rs = 560.0, 500.0, 135.0
    rings = [
        (3.0, "line", True, "Innermost stable orbit", "3 horizon radii"),
        (
            2.6,
            "artistic",
            True,
            "Shadow as seen from far away",
            "about 2.6 (5.2 across)",
        ),
        (1.5, "hot", False, "Photon sphere: light can orbit", "1.5 horizon radii"),
        (1.0, "ink", False, "Event horizon", "1 horizon radius"),
    ]
    shapes = []
    for i, (r, color, dash, name, size) in enumerate(rings):
        shapes.append(
            circle(
                cx, cy, r * rs, color, fill="#000000" if r == 1.0 else None, dash=dash
            )
        )
        y = 200 + i * 200
        angle = math.asin(max(-1.0, min(1.0, (y - cy) / (r * rs * 1.25))))
        px, py = cx + r * rs * math.cos(angle), cy + r * rs * math.sin(angle)
        shapes += [
            line(px, py, 970, y, color, 2),
            text(990, y - 6, name, color=color),
            text(990, y + 34, size, "note", "muted"),
        ]
    return {
        "title": "Around a black hole",
        "scene": "single",
        "sheet": "scene-single",
        "caption": "A black hole that does not spin, drawn to scale in horizon radii.",
        "alt": "Four circles around a black disk: the event horizon, the photon sphere at 1.5 "
        "horizon radii, the apparent shadow at about 2.6 and the innermost stable orbit at 3.",
        "facts": ["photon-sphere", "shadow-size", "isco"],
        "shapes": shapes,
    }


def birth_phases(prefix):
    source = BIRTH.read_text(encoding="utf-8")
    names = re.search(rf"BHB_{prefix}_NAME\[\w+\] = \{{(.*?)\}};", source, re.DOTALL)
    starts = re.search(rf"BHB_{prefix}_START\[\w+\] = \{{(.*?)\}};", source, re.DOTALL)
    cycle = "BH_BIRTH_CYCLE" if prefix == "C" else "BH_BIRTH_NS_CYCLE"
    total = float(re.search(rf"#define {cycle} ([\d.]+)", source).group(1))
    return (
        re.findall(r'"([^"]+)"', names.group(1)),
        [float(v) for v in starts.group(1).split(",")],
        total,
    )


def timeline(sheets, scene, prefix, title):
    names, starts, total = birth_phases(prefix)
    x0, x1 = 660.0, 1520.0
    shapes = []
    for i, (name, start) in enumerate(zip(names, starts)):
        end = starts[i + 1] if i + 1 < len(starts) else total
        phase = phase_of(sheets[scene], [name])
        y = 130 + i * 115
        a, b = x0 + (x1 - x0) * start / total, x0 + (x1 - x0) * end / total
        shapes += [
            text(60, y + 12, phase["title"]),
            line(x0, y, x1, y, "muted", 1, True),
            line(a, y, max(b, a + 6), y, "hot", 22),
            text(a, y + 50, f"at {start:g} s", "note", "muted"),
        ]
    shapes.append(
        text(x1, 965, f"One cycle of the scene: {total:g} s", "note", "muted", "end")
    )
    return {
        "title": title,
        "scene": scene,
        "sheet": scene,
        "caption": "When each stage appears on screen. Hours to days of evolution run in a minute "
        "and a half.",
        "alt": "A timeline of the scene: "
        + ", ".join(f"{n} at {s:g} seconds" for n, s in zip(names, starts))
        + ".",
        "shapes": shapes,
    }


def remnant_shells(sheets):
    outer = figure(sheets, "supernova-remnant", "outer_shock")
    reverse = figure(sheets, "supernova-remnant", "reverse_shock")
    cx, cy, unit = 560.0, 500.0, 420.0 / outer
    shapes = [
        circle(cx, cy, outer * unit, "line", width=10),
        circle(cx, cy, reverse * unit, "hot", width=10),
        circle(cx, cy, 6, "ink", fill="ink"),
        line(cx + outer * unit * 0.82, cy - outer * unit * 0.57, 1040, 220, "line", 2),
        text(1060, 214, "Outer shock", color="line"),
        text(1060, 254, f"{outer:g} parsecs from the center", "note", "muted"),
        line(cx + reverse * unit, cy, 1040, 500, "hot", 2),
        text(1060, 494, "Reverse shock", color="hot"),
        text(
            1060, 534, f"{reverse:g} parsecs; the ejecta light up here", "note", "muted"
        ),
        line(cx, cy, 1040, 780, "ink", 2),
        text(1060, 774, "Where the star was"),
    ]
    return {
        "title": "Two shocks",
        "scene": "supernova-remnant",
        "sheet": "supernova-remnant",
        "caption": sheets["supernova-remnant"]["summary"],
        "alt": f"A cross-section of the remnant: an outer shock at {outer:g} parsecs and a reverse "
        f"shock inside it at {reverse:g} parsecs.",
        "shapes": shapes,
    }


def cygnus_scale(sheets):
    separation = figure(sheets, "xray-binary", "separation")
    radius = figure(sheets, "xray-binary", "radius_star")
    unit = 950.0 / separation
    r = radius * R_SUN_AU * unit
    cx, hole, cy = 60.0 + r, 60.0 + r + separation * unit, 460.0
    shapes = [
        circle(cx, cy, r, "line", fill="#13233f"),
        text(cx, cy + 10, "Blue supergiant", anchor="middle"),
        circle(hole, cy, 5, "hot", fill="hot"),
        text(hole, cy - 40, "Black hole", color="hot", anchor="middle"),
        text(hole, cy + 60, "too small to draw", "note", "muted", "middle"),
        line(cx, 900, hole, 900, "muted", 2),
        line(cx, 880, cx, 920, "muted", 2),
        line(hole, 880, hole, 920, "muted", 2),
        text((cx + hole) / 2, 960, f"{separation:g} au apart", "note", anchor="middle"),
    ]
    return {
        "title": "Cygnus X-1 to scale",
        "scene": "xray-binary",
        "sheet": "xray-binary",
        "caption": "The star and the distance to the black hole, to scale. The scene draws the hole "
        "and its disk about 13,000 times too large.",
        "alt": f"A large star of radius {radius:g} Suns and, {separation:g} astronomical units from "
        "its center, a point standing for the black hole.",
        "shapes": shapes,
    }


def crab_scale(sheets):
    star_km = 2 * figure(sheets, "pulsar", "radius")
    nebula_km = figure(sheets, "pulsar", "nebula") * KM_PER_LY

    def x(km):
        return 100 + 1400 * math.log10(km) / 15

    shapes = [line(100, 560, 1500, 560, "muted", 4)]
    for power in range(16):
        shapes.append(line(x(10**power), 540, x(10**power), 580, "muted", 3))
    for power, words in (
        (0, "1 km"),
        (5, "100,000 km"),
        (10, "10 billion km"),
        (15, "10^15 km"),
    ):
        shapes.append(text(x(10**power), 630, words, "note", "muted", "middle"))
    for km, name, size, color in (
        (star_km, "The neutron star", f"{star_km:g} km across", "hot"),
        (
            nebula_km,
            "Its nebula",
            f"{nebula_km / KM_PER_LY:g} light-years wide",
            "line",
        ),
    ):
        shapes += [
            circle(x(km), 560, 14, color, fill=color),
            line(x(km), 546, x(km), 390, color, 2),
            text(x(km), 330, name, color=color, anchor="middle"),
            text(x(km), 372, size, "note", "muted", "middle"),
        ]
    shapes.append(
        text(
            800, 780, "Each mark is ten times the one before.", "note", anchor="middle"
        )
    )
    return {
        "title": "Two very different sizes",
        "scene": "pulsar",
        "sheet": "pulsar",
        "caption": sheets["pulsar"]["summary"],
        "alt": f"A scale in powers of ten from 1 km: the neutron star at {star_km:g} km and the "
        "nebula about thirteen steps further.",
        "shapes": shapes,
    }


def build():
    data = json.loads(SOURCE.read_text(encoding="utf-8"))
    screens = json.loads(SCREENS.read_text(encoding="utf-8"))
    sheets, facts = screens["sheets"], load_facts()
    items = [render_item(i, sheets[i["sheet"]], facts) for i in data["items"]]
    diagrams = {
        "hole-anatomy": lambda: hole_anatomy(sheets, facts),
        "collapse-timeline": lambda: timeline(
            sheets, "birth-collapse", "C", "The collapse, step by step"
        ),
        "neutron-timeline": lambda: timeline(
            sheets, "birth-neutron", "N", "The collision, step by step"
        ),
        "remnant-shells": lambda: remnant_shells(sheets),
        "cygnus-scale": lambda: cygnus_scale(sheets),
        "crab-scale": lambda: crab_scale(sheets),
    }
    for name in data["diagrams"]:
        items.append({"id": name, "kind": "diagram", "match": [], **diagrams[name]()})
    return {"schema": 1, "size": data["size"], "colors": COLORS, "items": items}


def svg(out, item_id):
    """A diagram as SVG, for front ends without their own drawing code."""
    item = next(
        i for i in out["items"] if i["id"] == item_id and i["kind"] == "diagram"
    )
    color = lambda c: out["colors"].get(c, c)
    parts = [
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1600 1000">',
        f"<title>{escape(item['alt'])}</title>",
    ]
    for s in item["shapes"]:
        dash = ' stroke-dasharray="14 12"' if s.get("dash") else ""
        if s["t"] == "circle":
            fill = color(s["fill"]) if s["fill"] else "none"
            parts.append(
                f'<circle cx="{s["c"][0]}" cy="{s["c"][1]}" r="{s["r"]}" fill="{fill}" '
                f'stroke="{color(s["stroke"])}" stroke-width="{s["width"]}"{dash}/>'
            )
        elif s["t"] == "line":
            parts.append(
                f'<line x1="{s["a"][0]}" y1="{s["a"][1]}" x2="{s["b"][0]}" y2="{s["b"][1]}" '
                f'stroke="{color(s["stroke"])}" stroke-width="{s["width"]}"{dash}/>'
            )
        else:
            size = 38 if s["role"] == "label" else 30
            parts.append(
                f'<text x="{s["at"][0]}" y="{s["at"][1]}" font-size="{size}" '
                f'text-anchor="{s["anchor"]}" fill="{color(s["color"])}" '
                f'font-family="ui-rounded, sans-serif">{escape(s["text"])}</text>'
            )
    return "\n".join([*parts, "</svg>", ""])


def main(argv):
    out = build()
    if argv[:1] == ["--svg"]:
        sys.stdout.write(svg(out, argv[1]))
        return 0
    rendered = json.dumps(out, indent=1, ensure_ascii=False) + "\n"
    if "--check" in argv:
        missing = [
            i["image"]
            for i in out["items"]
            if i["kind"] == "render" and not (IMAGES.parent / i["image"]).is_file()
        ]
        if missing:
            print("missing pictures: " + " ".join(missing), file=sys.stderr)
        stale = not OUT.is_file() or OUT.read_text(encoding="utf-8") != rendered
        if stale:
            print(f"{OUT} is out of date; run tools/bh_learn_gen.py", file=sys.stderr)
        return 1 if missing or stale else 0
    OUT.write_text(rendered, encoding="utf-8")
    print(f"{len(out['items'])} pictures -> {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
