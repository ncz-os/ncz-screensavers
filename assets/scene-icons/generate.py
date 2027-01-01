#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Writes the scene icons: one outline SVG per scene beside this file (shared by
every edition) and the iOS asset catalog. Edit the shapes here and run it."""
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
CATALOG = HERE.parents[1] / "ports/ios/app/SceneIcons.xcassets"


def c(x, y, r):
    return f'<circle cx="{x}" cy="{y}" r="{r}"/>'


def e(x, y, rx, ry, turn=0):
    t = f' transform="rotate({turn} {x} {y})"' if turn else ""
    return f'<ellipse cx="{x}" cy="{y}" rx="{rx}" ry="{ry}"{t}/>'


def p(d):
    return f'<path d="{d}"/>'


def rays(x, y, inner, outer, count, start=0.0):
    out = []
    for i in range(count):
        a = math.radians(start + 360 * i / count)
        out.append(p(f"M{x + inner * math.cos(a):.1f} {y + inner * math.sin(a):.1f}"
                     f"L{x + outer * math.cos(a):.1f} {y + outer * math.sin(a):.1f}"))
    return "".join(out)


def inward(x, y, outer, inner):
    """Four arrows falling towards (x, y)."""
    out = []
    for dx, dy in ((0, -1), (1, 0), (0, 1), (-1, 0)):
        tip = (x + dx * inner, y + dy * inner)
        tail = (x + dx * outer, y + dy * outer)
        out.append(p(f"M{tail[0]} {tail[1]}L{tip[0]} {tip[1]}"))
        out.append(p(f"M{tip[0] + dx * 3 - dy * 3} {tip[1] + dy * 3 + dx * 3}L{tip[0]} {tip[1]}"
                     f"L{tip[0] + dx * 3 + dy * 3} {tip[1] + dy * 3 - dx * 3}"))
    return "".join(out)


# The disk seen nearly edge on, the far side bent up over the shadow.
DISK = (c(24, 22, 7) + p("M13 24C13 8 35 8 35 24")
        + p("M17 23C8 24 3 26 3 28c0 3 9 5 21 5s21-2 21-5c0-2-5-4-14-5"))

ICONS = {
    # The sail-shaped ship of the Credits film.
    "traveler": (p("M14 6c12 9 12 27 0 36") + p("M20 6c12 9 12 27 0 36") + p("M14 6h6M14 42h6")
                 + p("M22 11l18 13-18 13") + p("M29 24H5") + c(40, 24, 1.5)),
    "single": DISK,
    "binary": c(13, 24, 6) + c(35, 24, 6) + p("M13 14c8-7 24-5 30 4") + p("M35 34c-8 7-24 5-30-4"),
    "merger": (c(19, 24, 6) + c(30, 24, 4.5) + p("M10 10c-9 8-9 20 0 28") + p("M38 10c9 8 9 20 0 28")
               + p("M15 14c-3 2-5 4-6 6") + p("M33 34c3-2 5-4 6-6")),
    "tidal-disruption": (c(35, 24, 7) + p("M5 21c0-6 8-8 12-4 3 3 8 5 11 6-4 1-8 3-10 6-4 6-13 3-13-8Z")
                         + p("M28 23c2-10 16-9 16 2 0 8-7 13-16 12")),
    "galaxy-zoom": (c(24, 24, 3) + p("M27 24c0-9-14-9-15 1-1 9 9 15 18 11 6-3 10-8 11-14")
                    + p("M21 24c0 9 14 9 15-1 1-9-9-15-18-11-6 3-10 8-11 14")),
    "three-body": (c(24, 11, 5) + c(11, 34, 5) + c(37, 34, 5) + p("M18 13C10 17 7 22 8 28")
                   + p("M17 38c5 3 10 3 14 0") + p("M40 28c1-7-3-12-10-15")),
    "quasar": (c(24, 24, 5) + p("M17 23C9 24 4 26 4 28c0 3 9 5 20 5s20-2 20-5c0-2-5-4-13-5")
               + p("M22 18L20 3") + p("M26 18l2-15") + p("M22 36l-2 9") + p("M26 36l2 9")),
    "pulsar": (c(24, 24, 7) + p("M28 18L34 4l8 6-12 10") + p("M20 30l-6 14-8-6 12-10")
               + p("M11 15c4-4 9-5 13-4") + p("M37 33c-4 4-9 5-13 4")),
    "magnetar": (c(24, 24, 5) + p("M22 19C8 6 2 24 4 24s2 18 18 5") + p("M26 19c14-13 20 5 18 5s-2 18-18 5")
                 + p("M21 20C16 16 11 19 11 24s5 8 10 4") + p("M27 20c5-4 10-1 10 4s-5 8-10 4")),
    "xray-binary": (c(12, 24, 10) + c(36, 24, 3) + e(36, 24, 9, 4) + p("M21 20c5-2 10-1 13 1")
                    + p("M22 27c4 0 6 0 8-1")),
    "precessing-jets": (c(24, 27, 4) + e(24, 28, 13, 4) + p("M26 23L35 8") + p("M22 33l-7 12")
                        + e(24, 8, 12, 4) + p("M14 11l8 12")),
    "colliding-winds": (c(10, 30, 6) + c(37, 17, 3.5) + p("M27 4c-2 11 3 21 17 25")
                        + p("M19 25l6-2") + p("M17 18l5 1") + p("M14 40l5-3") + p("M30 16l-3-1")),
    "supernova-remnant": (p("M24 5c6-2 9 4 13 6s8 6 6 11 1 10-4 13-6 9-12 8-9 2-13-2-10-5-9-11-3-10 2-14 "
                            "5-10 10-9 4-1 7-2Z") + c(24, 24, 1.5) + p("M16 17c4-4 10-4 14-1")
                          + p("M32 31c-4 4-10 4-14 1")),
    "type-ia": c(24, 24, 6) + c(24, 24, 2) + rays(24, 24, 11, 20, 8, 22.5),
    "wormhole": (e(24, 9, 18, 5) + e(24, 39, 18, 5) + p("M6 9c0 9 11 10 11 15s-11 6-11 15")
                 + p("M42 9c0 9-11 10-11 15s11 6 11 15") + e(24, 24, 7, 2)),
    "birth-collapse": c(24, 24, 6) + inward(24, 24, 21, 11),
    "birth-neutron": c(24, 24, 2.5) + c(24, 24, 7) + inward(24, 24, 21, 12),
    "core-collapse": c(24, 24, 3.5) + c(24, 24, 10) + c(24, 24, 16) + rays(24, 24, 18, 22, 12),
    "grb-far": c(24, 24, 2.5) + p("M24 17V9") + p("M24 31v8") + p("M17 24H9") + p("M31 24h8") + c(24, 24, 19),
    "grb": (c(24, 24, 5) + p("M26 19L37 3l8 8-16 11") + p("M22 29L11 45l-8-8 16-11")
            + p("M31 16l5-5") + p("M17 32l-5 5")),
}


def svg(body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 48 48" '
            'fill="none" stroke="#000" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round">'
            f"{body}</svg>\n")


def main():
    CATALOG.mkdir(parents=True, exist_ok=True)
    info = {"info": {"author": "xcode", "version": 1}}
    (CATALOG / "Contents.json").write_text(json.dumps(info, indent=2) + "\n")
    for name, body in ICONS.items():
        (HERE / f"{name}.svg").write_text(svg(body))
        image = CATALOG / f"scene-{name}.imageset"
        image.mkdir(exist_ok=True)
        (image / f"{name}.svg").write_text(svg(body))
        contents = {"images": [{"filename": f"{name}.svg", "idiom": "universal"}], **info,
                    "properties": {"preserves-vector-representation": True,
                                   "template-rendering-intent": "template"}}
        (image / "Contents.json").write_text(json.dumps(contents, indent=2) + "\n")


if __name__ == "__main__":
    main()
