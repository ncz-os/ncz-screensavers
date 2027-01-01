#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Write apple/Resources/blackhole-looks.json from measured renders.

usage: bh_looks_table.py <measured.json> <tv-measured.json> [<unthemed.json> [<flat-styles.json>]]

The measurements come from `bh_looks_matrix.py measure`: the first file holds
iPhone and iPad ("voxel", "ray"), the second Apple TV, whose voxel results are
stored as "tv". Each catalog object's look is chosen here too. Those choices are
artistic: they are not measured colors of the object.
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
TABLE = ROOT / "apple/Resources/blackhole-looks.json"
CATALOG = ROOT / "assets/screensaver-chooser/options/featured/blackhole-catalog.json"

# Settings that two held frames cannot show, from the code and not measured:
# each goes where another one does, {setting: (like, modes)}. Those that act
# over time; and the camera film of a Ray flight (bh_flight_active).
BY_CODE = {
    "cycle-palettes": ("theme", None),
    "cycle-interval": ("theme", None),
    "palette-transition": ("theme", None),
    "vignette": ("exposure", ("ray",)),
    "anamorphic": ("exposure", ("ray",)),
    "flight-glare": ("exposure", ("ray",)),
    "edge-ca": ("exposure", ("ray",)),
    "flight-dust": ("exposure", ("ray",)),
}
# A setting that changes nothing until another has a value ("*": any but off).
NEEDS = {
    "corona-extent": ["corona", "*"],
    "corona-temperature": ["corona", "*"],
    "cycle-interval": ["cycle-palettes", "*"],
    "palette-transition": ["cycle-palettes", "*"],
    "eht-beam": ["eht-look", "true"],
    "eht-distance": ["eht-look", "true"],
    "telemetry-font": ["hud-style", "classic"],
}

# Each object already has a color set from the engine's own look table (the one
# the other platforms use, tools/bh_looks_gen.py): that is its default. Objects
# without a row draw from these, which need no extra Ray shader variant.
ENGINE_LOOKS = ROOT / "src/blackhole_looks_gen.h"
THEMES = (
    "kipthorne",
    "thermal",
    "singularity",
    "slingshot",
    "whitehole",
    "stylized",
    "lilac",
)
# Styles that leave the object's own camera and spin alone.
STYLES = ["", "cinematic", "", "", "swirl", ""]
# Objects with a look people know them by.
KNOWN = {
    "m87-star": ("eht", ""),
    "sagittarius-a-star": ("eht", ""),
    "cygnus-x-1": ("whitehole", "cinematic"),
    "gw150914": ("singularity", ""),
    "3c-273": ("whitehole", "cinematic"),
    "grb-221009a": ("whitehole", ""),
}


def shown(measured, mode):
    return {
        scene: sorted(k for k, row in rows.items() if row["hit"])
        for scene, rows in measured["looks"].get(mode, {}).items()
    }


def engine_themes():
    rows = re.findall(
        r'^ +\{"([^"]+)", \d+u, "([a-z0-9]+)"', ENGINE_LOOKS.read_text(), re.MULTILINE
    )
    return dict(rows)


def object_looks(objects, looks, unthemed=(), flat=()):
    engine, out, last = engine_themes(), {}, None
    for n, item in enumerate(objects):
        seen = {key for mode in looks.get(item["scene"], {}).values() for key in mode}
        theme, style = KNOWN.get(item["id"], (None, None))
        if theme is None:
            theme, style = engine.get(item["id"]), STYLES[n % len(STYLES)]
            if theme is None:
                theme = next(t for t in THEMES[n % len(THEMES) :] + THEMES if t != last)
        if "theme" not in seen or item["id"] in unthemed:
            theme = ""
        if style and ("style." + style not in seen or item["id"] in flat):
            style = ""
        out[item["id"]] = {"theme": theme, "style": style}
        last = theme
    return out


def table(phone, tv=None, unthemed=(), flat=()):
    modes = {"voxel": shown(phone, "voxel"), "ray": shown(phone, "ray")}
    if tv:
        modes["tv"] = shown(tv, "voxel")
    scenes = sorted(
        {scene for by_scene in modes.values() for scene in by_scene} | {"traveler"}
    )
    looks = {
        s: {m: set(by_scene.get(s, [])) for m, by_scene in modes.items()}
        for s in scenes
    }
    by_code: dict = {}
    for setting, (like, only) in BY_CODE.items():
        for scene, by_mode in looks.items():
            for mode, keys in by_mode.items():
                if (
                    like in keys
                    and setting not in keys
                    and (only is None or mode in only)
                ):
                    keys.add(setting)
                    by_code.setdefault(scene, {}).setdefault(mode, []).append(setting)
    settings = set()
    for measured in filter(None, (phone, tv)):
        for by_scene in measured["looks"].values():
            for rows in by_scene.values():
                settings |= set(rows)
    settings |= set(BY_CODE)
    objects = json.loads(CATALOG.read_text())["objects"]
    return {
        "scenes": scenes,
        "settings": sorted(settings),
        "looks": {
            s: {m: sorted(v) for m, v in by_mode.items()}
            for s, by_mode in looks.items()
        },
        "needs": NEEDS,
        "byCode": by_code,
        "objects": object_looks(objects, looks, set(unthemed), set(flat)),
        # Objects no color set changes: the theme is not offered for them.
        "unthemed": sorted(unthemed),
    }


def main():
    if len(sys.argv) not in (3, 4, 5):
        sys.exit(__doc__.split("\n\n")[1])
    data = table(*(json.loads(pathlib.Path(p).read_text()) for p in sys.argv[1:]))
    TABLE.parent.mkdir(parents=True, exist_ok=True)
    TABLE.write_text(json.dumps(data, indent=1) + "\n")
    print(
        TABLE,
        len(data["scenes"]),
        "scenes",
        len(data["settings"]),
        "settings",
        len(data["objects"]),
        "objects",
    )


if __name__ == "__main__":
    main()
