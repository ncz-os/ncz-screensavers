#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Give every catalog object its own default look.

Writes src/blackhole_looks_gen.h: one row per object with the palette, view
elevation, disk size and thickness, jet, companion star and sky the engines use
for whatever the user left automatic. The pools an object draws from follow its
record (accretion state, spin, jet, orbital period, companion, measured
inclination); the rest is a hash of its id, so an object looks the same every
time. The looks are illustrations, not measurements.

Rows are assigned in catalog order, each as far as possible from the ones
before it, so a row appended to the catalog leaves the earlier ones alone.

usage: bh_looks_gen.py [--check]
"""

import argparse
import configparser
import hashlib
import pathlib
import random
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bh_objects_gen as gen  # noqa: E402

HEADER = ROOT / "src" / "blackhole_looks_gen.h"
# Public palette names only; no holiday or build-specific ones. ember and frost
# are left out because each needs its own ray-marcher program variant.
WARM = ("kipthorne", "stylized", "thermal")
COOL = ("thermal", "whitehole", "slingshot")
ALL = (
    "kipthorne",
    "stylized",
    "thermal",
    "slingshot",
    "whitehole",
    "singularity",
    "lilac",
)
ELEVATIONS = (8, 20, 32, 45, 58, 70, 82)
STARS = (0.45, 0.8, 1.2, 1.7)
NEBULA = (0.0, 0.35, 0.7, 1.1)
HUES = tuple((i + 0.5) / 12 for i in range(12))
TEMPERATURES = (0.85, 1.0, 1.2)
SCALES = (0.8, 1.0, 1.25)
COMPANIONS = (
    "red dwarf",
    "orange dwarf",
    "sun-like star",
    "A-type star",
    "blue giant",
    "blue supergiant",
    "Wolf-Rayet star",
    "red giant",
    "red supergiant",
    "hot subdwarf",
    "white dwarf",
)
# Where the record names no donor: mostly low-mass stars, as most such systems are.
UNKNOWN_COMPANIONS = (
    ("red dwarf", 4),
    ("orange dwarf", 4),
    ("sun-like star", 3),
    ("A-type star", 1),
    ("blue giant", 1),
    ("red giant", 1),
)
# Donors the engine reads from the record's text when it names no class.
TEXT_DONORS = (
    "wolf-rayet",
    "supergiant",
    "red giant",
    "blue giant",
    "giant star",
    "a-type",
    "small companion",
)
SEPARATIONS = (8.0, 10.0, 12.0, 14.0, 16.0)
RIPPLES = (0.4, 1.0, 1.6)
PHASES = tuple(i * 1.047 for i in range(6))
FIELDS = (
    "palette",
    "incl",
    "disk_outer",
    "thickness",
    "jet_len",
    "companion",
    "companion_scale",
    "stars",
    "nebula",
    "hue",
    "temperature",
    "separation",
    "ripples",
    "phase",
)


def seed_of(rid):
    return int.from_bytes(hashlib.sha256(rid.encode()).digest()[:4], "big") or 1


def traits(row, obj):
    """What the record says, as the pools the look is drawn from."""
    accretion, jet = obj["accretion"], obj["jet"]
    quasar = obj["scene"] == "quasar"
    stellar = obj["group"] == "stellar"
    spin = obj["spin"]
    if accretion == "riaf":
        palette = ("kipthorne", "stylized", "singularity", "lilac")
        disk, thick = (7, 8, 9), (1.2, 1.7)
    else:
        palette = ALL
        if spin is not None:
            palette = (
                COOL + ("lilac",)
                if spin >= 0.9
                else WARM + ("singularity",)
                if spin < 0.5
                else ALL
            )
        elif quasar:
            palette = COOL + ("kipthorne", "lilac", "singularity")
        disk, thick = (8, 11, 14, 18), (0.0, 0.35, 0.8, 1.3)
        if quasar:
            disk, thick = (14, 16, 20), (0.3, 0.7)
        period = gen.parse_float(
            row.get("orbital_period_h"), row["id"], "orbital_period_h"
        )
        if stellar and period:
            disk = (
                (7, 9) if period < 6 else (10, 12, 14) if period <= 48 else (16, 20, 24)
            )
    jet_len = (22.2,)
    if jet:
        jet_len = (18.0, 32.0, 52.0) if stellar else (90.0, 140.0, 210.0)
    companion = ("",)
    if stellar:
        recorded = obj["companion"]
        if recorded == "none" or recorded in COMPANIONS:
            companion = (recorded,)
        elif any(
            word in (obj["type"] + " " + obj["caption"]).lower() for word in TEXT_DONORS
        ):
            companion = ("",)
        else:
            names, weights = zip(*UNKNOWN_COMPANIONS)
            companion = (
                random.Random(seed_of(row["id"]) ^ 0x5A5A).choices(names, weights)[0],
            )
    pair = obj["scene"] in ("binary", "merger")
    stars, nebula = STARS, NEBULA
    if accretion == "none":
        # No disk: its size only sets how far out the companion orbits, and the sky carries the look.
        disk, stars, nebula = (7, 9, 11, 13), (0.8, 1.7, 2.6), (0.35, 0.7, 1.1)
    if obj["scene"] == "merger":
        nebula = (
            0.35,
            0.7,
            1.1,
        )  # no gas: the galaxy behind the pair is most of the picture
    elevation = obj["elevation"]
    return {
        "palette": palette,
        "incl": (round(float(elevation), 1),) if elevation is not None else ELEVATIONS,
        "disk_outer": disk,
        "thickness": thick,
        "jet_len": jet_len,
        "companion": companion,
        "companion_scale": SCALES if companion[0] not in ("", "none") else (1.0,),
        "stars": stars,
        "nebula": nebula,
        "hue": HUES,
        "temperature": TEMPERATURES,
        "separation": SEPARATIONS if pair else (0.0,),
        "ripples": RIPPLES if pair else (-1.0,),
        "phase": PHASES if companion[0] != "none" and stellar else (0.0,),
    }


def distance(a, b, dark):
    """How different two looks are on screen. A dormant hole draws no disk."""
    d = 0.0
    if abs(a["incl"] - b["incl"]) >= 10:
        d += 2
    d += 3 * (a["companion"] != b["companion"])
    d += 0.5 * (a["companion_scale"] != b["companion_scale"])
    d += a["stars"] != b["stars"]
    d += 2 * (a["separation"] != b["separation"])
    d += a["ripples"] != b["ripples"]
    d += 1.5 * (a["phase"] != b["phase"])
    if dark:
        d += 1.5 * (a["disk_outer"] != b["disk_outer"])
    d += a["nebula"] != b["nebula"]
    if a["nebula"] and b["nebula"]:
        hue = abs(a["hue"] - b["hue"])
        d += 1.5 * (min(hue, 1 - hue) > 0.12)
    if not dark:
        d += 3 * (a["palette"] != b["palette"])
        d += 1.5 * (a["disk_outer"] != b["disk_outer"])
        d += a["thickness"] != b["thickness"]
        d += a["jet_len"] != b["jet_len"]
        d += 0.5 * (a["temperature"] != b["temperature"])
    return d


def hand_looks():
    """The six hand-written presets keep what their conf says."""
    looks = []
    for pid in sorted(gen.HAND_PRESETS):
        conf = configparser.ConfigParser(inline_comment_prefixes=("#",))
        conf.read(gen.PRESET_DIR / f"{pid}.conf", encoding="utf-8")
        bh = conf["blackhole"]
        look = {
            "palette": bh.get("palette", "kipthorne"),
            "incl": bh.getfloat("inclination", -1.0),
            "disk_outer": bh.getfloat("disk-outer", 12),
            "thickness": 0.0,
            "jet_len": bh.getfloat("jet-length", 22.2),
            "companion": "",
            "companion_scale": 1.0,
            "stars": 1.0,
            "nebula": -1.0,
            "hue": 0.5,
            "temperature": 1.0,
            "separation": 0.0,
            "ripples": -1.0,
            "phase": 0.0,
        }
        if pid == "gw150914":
            look["nebula"], look["hue"] = 0.7, 0.55
        if pid == "cygnus-x-1":
            look["companion"] = "blue supergiant"
        rid = next((k for k, v in gen.ID_MAP.items() if v == pid), pid)
        looks.append((rid, look, False))
    return looks


# Records that describe the star in other words than the engine's class names
# (every value below is one of those classes).
STATED = {
    "lb-1": "blue giant",  # a Be star
    "gaia-bh14": "A-type star",  # about 2 solar masses
}


def build():
    sources, guesses = gen.read_sources(), []
    looks = hand_looks()
    for row in gen.read_catalog():
        obj = gen.build_object(row, sources, guesses)
        # None for the hand-written presets added above, so none appears twice.
        if obj is None:
            continue
        pools = traits(row, obj)
        dark = obj["accretion"] == "none"
        rng = random.Random(seed_of(row["id"]))
        best, score = None, -1.0
        for _ in range(600):
            look = {k: rng.choice(pools[k]) for k in FIELDS}
            near = min((distance(look, o, dark or d) for _, o, d in looks), default=99)
            if near > score:
                best, score = look, near
        best["companion"] = STATED.get(row["id"], best["companion"])
        looks.append((row["id"], best, dark))
    return looks


def header_text(looks):
    out = [
        "/* SPDX-License-Identifier: Apache-2.0 */",
        "/* Generated by tools/bh_looks_gen.py. Do not edit. */",
        "#ifndef BLACKHOLE_LOOKS_GEN_H",
        "#define BLACKHOLE_LOOKS_GEN_H",
        "",
        "/* {catalog id, seed, palette, elevation deg (-1: keep), disk outer, thickness,",
        ' *  jet length, companion ("": as the record), companion scale, star density,',
        " *  nebula amount (-1: keep), nebula hue, temperature, separation (0: keep),",
        " *  ripples (-1: keep), companion orbit phase} */",
        "static const BhObjectLook bh_object_looks[] = {",
    ]
    for rid, k, _ in sorted(looks):
        out.append(
            f'    {{"{rid}", {seed_of(rid)}u, "{k["palette"]}", {k["incl"]:.1f}f, '
            f"{k['disk_outer']:.1f}f, {k['thickness']:.2f}f, {k['jet_len']:.1f}f, "
            f'"{k["companion"]}", {k["companion_scale"]:.2f}f, {k["stars"]:.2f}f, '
            f"{k['nebula']:.2f}f, {k['hue']:.3f}f, {k['temperature']:.2f}f, "
            f"{k['separation']:.1f}f, {k['ripples']:.2f}f, {k['phase']:.3f}f}},"
        )
    out += ["};", "", "#endif", ""]
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    text = header_text(build())
    if not parser.parse_args().check:
        HEADER.write_text(text, encoding="ascii")
    elif not HEADER.is_file() or HEADER.read_text(encoding="ascii") != text:
        raise SystemExit(f"{HEADER.name} is out of date: run tools/bh_looks_gen.py")


if __name__ == "__main__":
    main()
