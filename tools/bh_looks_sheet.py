#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Contact sheets of every catalog object in its own look.

usage: bh_looks_sheet.py <build-dir> <out-dir> [--jobs N] [--unthemed]

Draws each object in Voxel with its look from blackhole-looks.json and without
it, writes one sheet per scene, and writes flat-styles.json, the objects whose
style does not change the picture, for bh_looks_table.py. With --unthemed it instead draws each object in two color
sets and writes unthemed.json, the objects no color set changes (a hole with no
disk), for bh_looks_table.py. Needs Pillow.
"""

import argparse
import concurrent.futures
import json
import os
import pathlib
import subprocess
import sys

import bh_looks_matrix as matrix
import bh_looks_table as made
from PIL import Image, ImageChops, ImageDraw

PRESETS = matrix.ROOT / "assets/screensaver-chooser/options/presets/blackhole"


def style_options(style):
    """The lines of a style's file, as LookTable.options(ofStyle:) reads them."""
    inside, out = False, []
    for raw in (PRESETS / f"{style}.conf").read_text().splitlines():
        line = raw.strip()
        if line.startswith("["):
            inside = line == "[blackhole]"
        elif inside and line and not line.startswith("#") and "=" in line:
            name, value = (part.strip() for part in line.split("=", 1))
            if name not in ("scene", "mass", "palette", "telemetry"):
                out.append(f"--{name}={value}")
    return out


def arguments(item, look):
    out = [f"--preset={item}"]
    if look["style"]:
        out += style_options(look["style"]) + (
            ["--disk-blackbody=off"] if look["style"] == "cinematic-disk" else []
        )
    if look["theme"]:
        out.append(f"--palette={look['theme']}")
    return " ".join(out)


def run(build, d, name, scene, cases):
    d.mkdir(parents=True, exist_ok=True)
    (d / f"{name}.tsv").write_text("".join(f"{n}\t{o}\n" for n, o in cases))
    env = dict(
        os.environ,
        NCZ_BH_SCENE_MEMORY="off",
        NCZ_PRESET_DIR=str(build / "presets"),
        BH_SIZE="320x180",
        BH_ENGINE="voxel",
        BH_ONLY=f",{scene},",
        BH_PIN=matrix.PIN,
    )
    with open(d / f"{name}.out", "w") as log:
        command = [build / "engine_test", "matrix", d, d / f"{name}.tsv"]
        return subprocess.run(command, env=env, stdout=log, check=False).returncode


def unthemed(build, out, scenes, jobs):
    """The objects that two far-apart color sets draw alike."""
    chunks = [
        (s, ids[n : n + 30])
        for s, ids in scenes.items()
        for n in range(0, len(ids), 30)
    ]

    def draw(numbered):
        n, (scene, ids) = numbered
        cases = [
            (f"{i}~{p}", f"--preset={i} --palette={p}")
            for i in ids
            for p in ("frost", "thermal")
        ]
        return run(build, out / f"{n:02d}", "themes", scene, cases)

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        failed = sum(1 for code in pool.map(draw, enumerate(chunks)) if code)
    same = []
    for n, (scene, ids) in enumerate(chunks):
        for item in ids:
            a, b = (
                out / f"{n:02d}" / f"{scene}-voxel-{item}~{p}.ppm"
                for p in ("frost", "thermal")
            )
            if (
                a.exists()
                and b.exists()
                and matrix.changed(matrix.picture(a), matrix.picture(b)) <= matrix.FLOOR
            ):
                same.append(item)
    (out / "unthemed.json").write_text(json.dumps(sorted(same)) + "\n")
    print("no color set changes", len(same), "objects;", failed, "runs failed")
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build", type=pathlib.Path)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--unthemed", action="store_true")
    opts = ap.parse_args()
    build, out = opts.build.resolve(), opts.out.resolve()
    looks = json.loads(matrix.TABLE.read_text())["objects"]
    objects = json.loads(made.CATALOG.read_text())["objects"]
    scenes = {}
    for item in objects:
        scenes.setdefault(item["scene"], []).append(item["id"])
    if opts.unthemed:
        return unthemed(build, out, scenes, opts.jobs)

    def draw(scene):
        cases = [
            line
            for i in scenes[scene]
            for line in ((i, arguments(i, looks[i])), (f"{i}~plain", f"--preset={i}"))
        ]
        return run(build, out / scene, "cases", scene, cases)

    with concurrent.futures.ThreadPoolExecutor(opts.jobs) as pool:
        failed = [s for s, code in zip(scenes, pool.map(draw, scenes)) if code]
    same, columns = [], 6
    for scene, ids in scenes.items():
        rows = (len(ids) + columns - 1) // columns
        sheet = Image.new("RGB", (columns * 320, rows * 196), "black")
        pen = ImageDraw.Draw(sheet)
        for n, item in enumerate(ids):
            shot, plain = (
                out / scene / f"{scene}-voxel-{item}{tail}.ppm"
                for tail in ("", "~plain")
            )
            x, y = n % columns * 320, n // columns * 196
            if not shot.exists():
                failed.append(item)
                continue
            picture = Image.open(shot).convert("RGB")
            sheet.paste(picture, (x, y))
            look = looks[item]
            pen.text(
                (x + 4, y + 182),
                f"{item}: {look['theme'] or '-'} / {look['style'] or '-'}",
                fill="white",
            )
            if look["style"] and plain.exists():
                difference = ImageChops.difference(
                    picture, Image.open(plain).convert("RGB")
                )
                changed = sum(
                    1 for p in difference.get_flattened_data() if sum(p) > 24
                ) / (320 * 180)
                if changed * 100 <= matrix.FLOOR:
                    same.append(item)
        sheet.save(out / f"sheet-{scene}.jpg", quality=85)
    print("objects", len(objects), "failed", failed)
    (out / "flat-styles.json").write_text(json.dumps(sorted(same)) + "\n")
    print("style not visible:", same)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
