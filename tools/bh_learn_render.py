#!/usr/bin/env python3
"""Render the explanatory stills listed in data/blackhole-illustrations.json.

Every picture is drawn by this repository's own engine at a fixed seed and scene
time, so it can be made again. Run from the repository root on a Linux host with
a GPU, with Pillow:

    tools/bh_learn_render.py BUILD_DIR/blackhole_gles3 [ID ...]

Writes apple/Resources/learn/learn-ID.jpg, the files the apps load; then run
tools/bh_learn_gen.py --check.
"""

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent


def capture_env(tmp):
    """A clean, headless environment: no saved settings reach a picture."""
    return dict(
        os.environ,
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS="64x64",
        NCZ_BLACKHOLE_CONFIG="/dev/null",
        XDG_CONFIG_HOME=str(tmp),
        XDG_RUNTIME_DIR=str(tmp),
    )


def capture(engine, png, env, seed, t, size, supersample, args):
    """One frame of the engine at a scene time, with no lettering over it."""
    return subprocess.run(
        [
            str(Path(engine).resolve()),
            f"--seed={seed}",
            f"--capture={png}",
            f"--capture-at={t}",
            f"--capture-size={size[0]}x{size[1]}",
            f"--capture-supersample={supersample}",
            "--telemetry=false",
            "--promo=false",
            "--facts=false",
            "--caption=off",
            "--randomize=off",
            "--scale-reference=false",
            *args,
        ],
        cwd=ROOT,  # the shader is read from vendor/, not from an installed copy
        env=env,
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )


def main(engine, *ids):
    data = json.loads((ROOT / "data/blackhole-illustrations.json").read_text())
    width, height = data["size"]
    out = ROOT / "apple/Resources/learn"
    out.mkdir(parents=True, exist_ok=True)
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        env = capture_env(tmp)
        for item in data["items"]:
            if item["kind"] != "render" or (ids and item["id"] not in ids):
                continue
            png = Path(tmp) / f"{item['id']}.png"
            run = capture(
                engine,
                png,
                env,
                data["seed"],
                item["t"],
                (width, height),
                2,
                item["args"],
            )
            used_repo_shader = "shader=/usr/" not in run.stderr
            if run.returncode or not png.exists() or not used_repo_shader:
                failed.append(item["id"])
                print(f"FAILED {item['id']}\n{run.stderr[-800:]}", file=sys.stderr)
                continue
            Image.open(png).convert("RGB").save(
                out / f"learn-{item['id']}.jpg", quality=82, optimize=True
            )
            png.unlink()
    if failed:
        sys.exit("failed: " + " ".join(failed))


if __name__ == "__main__":
    main(*sys.argv[1:])
