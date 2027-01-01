#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Write the object catalog the apps share: which real objects each scene shows.

Nothing is typed in twice. Names, facts and the scene of each object come from
its preset (assets/.../presets/blackhole/<id>.conf); the class comes from the
group column of data/blackhole-objects.tsv. The tables below only say which
classes a scene may show, and which presets outside the TSV are real objects.

usage: bh_app_catalog.py [--check]
"""
import configparser
import csv
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "assets/screensaver-chooser/options/presets/blackhole"
OUT = ROOT / "assets/screensaver-chooser/options/featured/blackhole-catalog.json"

BLACK_HOLES = ["stellar", "supermassive"]
# Scene -> the classes of object it may show. An empty list: no real object yet.
SCENES = {
    "single": BLACK_HOLES + ["exotic"],
    "quasar": ["supermassive"],
    "binary": ["supermassive", "exotic"],     # binary candidates are "exotic" in the TSV
    "merger": ["gravitational-wave"],
    "tidal-disruption": ["tidal-disruption"],
    "grb": ["gamma-ray-burst"],
    "grb-far": [],
    "colliding-winds": ["massive-stars"],
    "precessing-jets": ["stellar"],
    "xray-binary": ["stellar"],
    "pulsar": ["neutron-star"],
    "magnetar": ["neutron-star"],
    "three-body": [],
    "galaxy-zoom": [],
    "type-ia": [],
    "supernova-remnant": [],
    "core-collapse": [],
    "wormhole": [],
    "birth-collapse": [],
    "birth-neutron": [],
}
# Real, named objects that have a preset but no TSV row, with their class.
HAND = {
    "sagittarius-a-star": "supermassive",
    "m87-star": "supermassive",
    "ton-618": "supermassive",
    "phoenix-a": "supermassive",
    "cygnus-x-1": "stellar",
    "grb-170817a": "gamma-ray-burst",
    "grb-221009a": "gamma-ray-burst",
    "colliding-winds-wr-140": "massive-stars",
    "precessing-jets": "stellar",   # SS 433
    "xray-binary": "stellar",       # Cygnus X-1
    "pulsar": "neutron-star",       # the Crab
    "magnetar": "neutron-star",
}
# Controls the engine's own help text ties to some scenes; hidden elsewhere.
OPTION_SCENES = {
    "supernova-type": ["core-collapse"],
    "grb-view": ["grb"],
    "grb-kind": ["grb", "grb-far"],
    "grb-burst": ["grb", "grb-far", "birth-collapse", "birth-neutron"],
    "quasar-glare": ["quasar"],
    "galaxy-object": ["galaxy-zoom"],
    "zoom-mode": ["galaxy-zoom"],
    "scene-quality": ["binary", "merger", "three-body"],
    "mass-ratio": ["binary", "merger"],
    "separation": ["binary", "merger", "three-body"],
    "scene-cycle": ["merger", "tidal-disruption", "galaxy-zoom"],
    "ripples": ["binary", "merger"],
}


def first_sentence(text):
    # A full stop followed by a capital: "M87*-like, 6.5 billion" stays whole.
    return re.split(r"(?<=[a-z0-9)\*]\.) (?=[A-Z])", text, maxsplit=1)[0]


def kind(ident, row, scene):
    if ident in HAND:
        return HAND[ident]
    if scene == "merger":
        return "gravitational-wave"
    if scene == "tidal-disruption":
        return "tidal-disruption"
    return row["group"]


# The heaviest holes the catalog has a number for: this many solar masses up.
HEAVY = 1e10
# Words of the catalog's mass method, and the short name each app says.
METHODS = [("lensing", "lensing"), ("binary model", "binary"), ("vlba orbital", "binary"), ("stellar dynamics", "stars"),
           ("reverberation", "echo"), ("core size", "core"), ("single-epoch", "gas"), ("virial", "gas")]


def heavyweights(objects):
    """The objects of HEAVY solar masses and up, heaviest first. A row with no
    best value but a range (a disputed model) stands at the range's low end."""
    # A method can run over two lines inside its quotes: read the quotes.
    with open(ROOT / "data/blackhole-objects.tsv", newline="", encoding="utf-8") as f:
        rows = {r["id"]: r for r in csv.DictReader(f, delimiter="\t")}
    out, errors = [], []
    for o in objects:
        row = rows.get(o["id"])
        value = row and (row["mass_best_msun"] or row["mass_lo_msun"])
        if not value or float(value) < HEAVY:
            continue
        words = row["mass_method"].lower()
        method = next((key for text, key in METHODS if text in words), None)
        if method is None:
            errors.append(f"{o['id']}: no short name for the mass method {words!r}")
            continue
        entry = {"id": o["id"], "billions": round(float(value) / 1e9, 1),
                 "confidence": row["confidence"], "method": method}
        # No best value and a wide range: both ends are said.
        top = round(float(row["mass_hi_msun"] or 0) / 1e9, 1)
        if not row["mass_best_msun"] and top > entry["billions"] + 0.5:
            entry["upTo"] = top
        out.append(entry)
    if errors:
        sys.exit("\n".join(errors))
    return sorted(out, key=lambda h: (-h["billions"], h["id"]))


def build():
    with open(ROOT / "data/blackhole-objects.tsv", newline="", encoding="utf-8") as f:
        rows = {r["id"]: r for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)}
    objects, errors = [], []
    for ident in sorted(set(rows) | set(HAND)):
        path = PRESETS / f"{ident}.conf"
        if not path.exists():
            continue
        conf = configparser.ConfigParser(interpolation=None, strict=False, delimiters=("=",))
        conf.read(path, encoding="utf-8")
        scene = conf.get("blackhole", "scene", fallback="single")
        cls = kind(ident, rows.get(ident), scene)
        if cls not in SCENES.get(scene, []):
            errors.append(f"{ident}: a {cls} object in scene {scene}")
            continue
        objects.append({"id": ident, "name": conf.get("preset", "name"), "type": cls, "scene": scene,
                        "fact": first_sentence(conf.get("preset", "description"))})
    if errors:
        sys.exit("\n".join(errors))
    objects.sort(key=lambda o: o["name"].casefold())
    # Presets that name no scene are styles of the picture, not objects.
    styles = []
    for path in sorted(PRESETS.glob("*.conf")):
        conf = configparser.ConfigParser(interpolation=None, strict=False, delimiters=("=",))
        conf.read(path, encoding="utf-8")
        if not conf.has_option("blackhole", "scene"):
            styles.append({"id": path.stem, "name": conf.get("preset", "name")})
    # The holes the galaxy zoom's scale tour can go to: Sagittarius A*, then
    # every row of the dive table.
    with open(ROOT / "data/blackhole-dive.tsv", newline="", encoding="utf-8") as f:
        tours = ["sagittarius-a-star"] + [r["id"] for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)]
    names = {o["id"]: o["name"] for o in objects}
    return json.dumps({"version": 1, "scenes": SCENES, "optionScenes": OPTION_SCENES, "objects": objects,
                       "styles": styles, "scaleTours": [{"id": t, "name": names[t]} for t in tours],
                       "heavyweights": heavyweights(objects)},
                      indent=1, ensure_ascii=False) + "\n"


if __name__ == "__main__":
    text = build()
    if "--check" in sys.argv:
        sys.exit(0 if OUT.exists() and OUT.read_text(encoding="utf-8") == text else f"{OUT} is out of date")
    OUT.write_text(text, encoding="utf-8")
