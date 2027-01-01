# SPDX-License-Identifier: Apache-2.0
"""Regressions from the review of all Black Hole scenes: what a viewer must see."""

import os
import re
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
BINARY = os.environ.get("NCZ_BH_TEST_BINARY")
UNAVAILABLE = (
    "surfaceless EGL unavailable",
    "eglInitialize failed",
    "no GLES3 EGL configs",
    "eglCreateContext failed",
)
SHADERS = [
    ROOT / "vendor/blackhole/blackhole.frag",
    ROOT / "src/gles3_blackhole.c",
    *sorted((ROOT / "src").glob("bh_*.h")),
    *sorted((ROOT / "src").glob("bh_*.c")),
]
NUMBER = re.compile(r"-?(\d+\.\d*|\.\d+|\d+)$")


def smoothstep_edges(text):
    """The first two arguments of every smoothstep() call."""
    for found in re.finditer(r"\bsmoothstep\(", text):
        depth, start, args = 0, found.end(), []
        for at in range(found.end(), min(len(text), found.end() + 400)):
            char = text[at]
            if char == "(":
                depth += 1
            elif char == ")" and depth:
                depth -= 1
            elif char in ",)" and not depth:
                args.append(text[start:at].strip())
                start = at + 1
                if char == ")" or len(args) == 2:
                    break
        if len(args) >= 2:
            yield args[0], args[1], text.count("\n", 0, found.start()) + 1


def reversed_edges(low, high):
    """True when the order can be told from the text and is descending."""
    if NUMBER.match(low) and NUMBER.match(high):
        return float(low) >= float(high)
    # "S, S*.93": the same value scaled down.
    scaled = re.match(re.escape(low) + r"\*(\d*\.\d+)$", high)
    return bool(scaled) and float(scaled.group(1)) < 1.0


def test_no_descending_smoothstep_edges():
    """GLSL ES leaves smoothstep() undefined unless edge0 < edge1."""
    bad = [
        f"{path.name}:{line}: smoothstep({low},{high},…)"
        for path in SHADERS
        for low, high, line in smoothstep_edges(path.read_text(errors="replace"))
        if reversed_edges(low, high)
    ]
    assert not bad, "\n".join(bad)


def capture(work, scene, at, render, **extra):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS="320x180",
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        HOME=str(work),
        NCZ_ASSET_DIR=str(ROOT / "vendor/blackhole"),
        NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"),
        **extra,
    )
    out = work / "frame.png"
    result = subprocess.run(
        [
            BINARY,
            f"--render={render}",
            f"--scene={scene}",
            "--seed=12345",
            f"--capture={out}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            f"--capture-at={at}",
            "--telemetry=off",
            "--facts=off",
            "--promo=off",
            "--scale-reference=off",
        ],
        cwd=ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr[-2000:]
    return out, result.stderr


def luminance(path):
    image = pytest.importorskip("PIL.Image")
    picture = image.open(path).convert("L")
    return picture.load(), picture.size


def share(pixels, box, test):
    x0, y0, x1, y1 = box
    values = [pixels[x, y] for y in range(y0, y1) for x in range(x0, x1)]
    return sum(1 for v in values if test(v)) / len(values)


# Measured on 2026-12-24: before the fixes 0.00, 0.03/0.04 and 1.00.
SHADOW_DARK = 0.15
MERGER_LIT = {"raymarch": 0.3, "voxel": 0.1}
GALAXY_EDGE = 0.3


needs_binary = pytest.mark.skipif(not BINARY, reason="set NCZ_BH_TEST_BINARY")


@needs_binary
def test_companion_leaves_the_shadow_dark(tmp_path):
    """Single hole, companion behind it: the shadow must still read as a shadow."""
    path, _ = capture(tmp_path, "single", 45, "raymarch")
    pixels, (w, h) = luminance(path)
    box = (w * 42 // 100, h * 38 // 100, w * 58 // 100, h * 52 // 100)
    assert share(pixels, box, lambda v: v < 40) > SHADOW_DARK


@needs_binary
@pytest.mark.parametrize("render", ("raymarch", "voxel"))
def test_merger_stands_out_from_the_sky(tmp_path, render):
    path, _ = capture(tmp_path, "merger", 45, render)
    pixels, (w, h) = luminance(path)
    assert share(pixels, (0, 0, w, h), lambda v: v > 16) > MERGER_LIT[render]


@needs_binary
def test_galaxy_zoom_cells_frame_the_whole_disk(tmp_path):
    path, _ = capture(tmp_path, "galaxy-zoom", 30, "voxel")
    pixels, (w, h) = luminance(path)
    edges = [(0, 0, w // 16, h), (w - w // 16, 0, w, h)]
    assert max(share(pixels, box, lambda v: v > 40) for box in edges) < GALAXY_EDGE


@needs_binary
def test_cells_lost_in_mid_run_shows_the_single_hole(tmp_path):
    """The replacement process must not pick a cells-only scene again, or quit."""
    _, log = capture(
        tmp_path, "pulsar", 20, "auto", NCZ_BLACKHOLE_SCENE_LAST="cells-lost"
    )
    assert "showing the single hole instead of pulsar" in log
