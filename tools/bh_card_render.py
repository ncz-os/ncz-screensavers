#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Render the card pictures listed in data/blackhole-cards.json.

One master set for every front end: the scene and featured cards of the apps.
Each is drawn by this repository's own engine with no saved settings, at a fixed
seed and scene time, so it can be made again. The voxel renderer is named in the
data: left to choose, the engine draws with rays once it has a ray shader cached,
and the same command would then give another picture. Cards are cropped to anything from
square to 2:1, so keep the subject in the middle. Run on a Linux host with a
GPU, with Pillow:

    tools/bh_card_render.py BUILD_DIR/blackhole_gles3 [ID ...]

Writes apple/Resources/cards/card-ID.jpg, and with no IDs a contact sheet
beside the build (BUILD_DIR/cards-sheet.jpg).

Per item: "t" scene time, "args" engine options, "zoom" (crop factor, rendered
larger so nothing is scaled up), "center" of the crop as fractions of the frame,
"gain" (brightness), or "split": two captures side by side, for the app view
that draws two pictures at once.
"""

import json
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageEnhance

from bh_learn_render import ROOT, capture, capture_env

OUT = ROOT / "apple/Resources/cards"


def frame(engine, tmp, seed, part, size, common):
    zoom = part.get("zoom", 1)
    full = (round(size[0] * zoom), round(size[1] * zoom))
    png = Path(tmp) / "frame.png"
    png.unlink(missing_ok=True)
    run = capture(
        engine,
        png,
        capture_env(tmp),
        seed,
        part["t"],
        full,
        2 if zoom <= 1.3 else 1,
        [*part["args"], *common],
    )
    if run.returncode or not png.exists() or "shader=/usr/" in run.stderr:
        raise RuntimeError(run.stderr[-800:])
    picture = Image.open(png).convert("RGB")
    x, y = part.get("center", (0.5, 0.5))
    left = min(max(round(x * full[0] - size[0] / 2), 0), full[0] - size[0])
    top = min(max(round(y * full[1] - size[1] / 2), 0), full[1] - size[1])
    return picture.crop((left, top, left + size[0], top + size[1]))


def card(engine, tmp, seed, item, size, common):
    if "split" in item:
        picture = Image.new("RGB", size)
        half = size[0] // 2
        for i, part in enumerate(item["split"]):
            picture.paste(
                frame(engine, tmp, seed, part, size, common).crop(
                    (half // 2, 0, half // 2 + half, size[1])
                ),
                (i * half, 0),
            )
        ImageDraw.Draw(picture).line(
            [(half, 0), (half, size[1])], fill=(143, 180, 255), width=4
        )
        return picture
    picture = frame(engine, tmp, seed, item, size, common)
    return (
        ImageEnhance.Brightness(picture).enhance(item["gain"])
        if "gain" in item
        else picture
    )


def contact_sheet(ids, path, cell=(320, 200), across=5):
    rows = (len(ids) + across - 1) // across
    sheet = Image.new(
        "RGB", (across * (cell[0] + 8), rows * (cell[1] + 24)), (70, 70, 78)
    )
    draw = ImageDraw.Draw(sheet)
    for i, name in enumerate(ids):
        x, y = i % across * (cell[0] + 8) + 4, i // across * (cell[1] + 24) + 2
        sheet.paste(
            Image.open(OUT / f"card-{name}.jpg").resize(cell, Image.LANCZOS), (x, y)
        )
        draw.text((x + 2, y + cell[1] + 5), name, fill=(255, 255, 255))
    sheet.save(path, quality=90)


def main(engine, *ids):
    data = json.loads((ROOT / "data/blackhole-cards.json").read_text())
    size = tuple(data["size"])
    OUT.mkdir(parents=True, exist_ok=True)
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        for item in data["items"]:
            if ids and item["id"] not in ids:
                continue
            try:
                card(engine, tmp, data["seed"], item, size, data["args"]).save(
                    OUT / f"card-{item['id']}.jpg", quality=86, optimize=True
                )
            except RuntimeError as error:
                failed.append(item["id"])
                print(f"FAILED {item['id']}\n{error}", file=sys.stderr)
    if failed:
        sys.exit("failed: " + " ".join(failed))
    if not ids:
        contact_sheet(
            [i["id"] for i in data["items"]],
            Path(engine).resolve().parent / "cards-sheet.jpg",
        )


if __name__ == "__main__":
    main(*sys.argv[1:])
