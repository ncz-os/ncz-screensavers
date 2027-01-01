# SPDX-License-Identifier: Apache-2.0
"""Every palette must draw a disk in both engines, also in front of the hole."""

import colorsys
import importlib.util
import itertools
import os
import re
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
BINARY = os.environ.get("NCZ_BH_TEST_BINARY")
SIZE = (320, 180)
UNAVAILABLE = (
    "surfaceless EGL unavailable",
    "eglInitialize failed",
    "no GLES3 EGL configs",
    "eglCreateContext failed",
)


def palettes():
    source = (ROOT / "src/blackhole_opts.h").read_text(encoding="utf-8")
    return re.search(r'#define BH_PALETTES "([^"]+)"', source).group(1).split(",")


@pytest.fixture(scope="module")
def draw(tmp_path_factory):
    if not BINARY:
        pytest.skip("set NCZ_BH_TEST_BINARY")
    work = tmp_path_factory.mktemp("palettes")
    spec = importlib.util.spec_from_file_location(
        "bh_measure", ROOT / "tools/bh-evidence/bh-measure.py"
    )
    decoder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(decoder)
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS=f"{SIZE[0]}x{SIZE[1]}",
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        XDG_CONFIG_HOME=str(work / "config"),
        XDG_CACHE_HOME=str(work / "cache"),
        HOME=str(work),
        NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"),
    )

    def render(engine, palette, seed=5):
        out = work / f"{engine}-{palette}-{seed}.png"
        result = subprocess.run(
            [
                BINARY,
                f"--render={engine}",
                f"--palette={palette}",
                f"--capture={out}",
                f"--capture-size={SIZE[0]}x{SIZE[1]}",
                "--capture-supersample=1",
                "--capture-at=10",
                f"--seed={seed}",
                "--scene=single",
                "--flightcam=off",
                "--randomize=off",
                "--seasonal=off",
                "--kerr=off",
                "--companion=0",
                "--infall=off",
                "--jet=0",
                "--star-density=0",
                "--nebula=0",
                "--telemetry=false",
                "--scale-reference=false",
                "--data-screen=false",
                "--facts=off",
                "--promo=off",
                "--caption=off",
                "--catalog-object=off",
            ],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            timeout=300,
            check=False,
        )
        if any(reason in result.stderr for reason in UNAVAILABLE):
            pytest.skip("software surfaceless EGL is unavailable")
        assert result.returncode == 0, result.stderr
        assert "invalid value" not in result.stderr, result.stderr
        width, height, rows = decoder.read_png(out, rgb=True)
        assert (width, height) == SIZE
        return rows

    return render


def mean_luma(rows, left, top, right, bottom):
    total = 0.0
    for row in rows[top:bottom]:
        for r, g, b in row[left:right]:
            total += 0.2126 * r + 0.7152 * g + 0.0722 * b
    return total / ((right - left) * (bottom - top))


@pytest.mark.parametrize("palette", palettes())
def test_voxel_disk(draw, palette):
    """An empty color table once left lilac without a disk."""
    rows = draw("voxel", palette)
    # The disk across the middle, then the hole above its front edge.
    assert mean_luma(rows, 60, 85, 260, 115) > 0.06
    assert mean_luma(rows, 150, 76, 170, 88) < 0.12


@pytest.mark.parametrize(
    ("palette", "warm"), [("slingshot", True), ("whitehole", False)]
)
def test_voxel_disk_keeps_the_palette_hue(draw, palette, warm):
    """Voxel Slingshot once drew White Hole's blue table."""
    rows = draw("voxel", palette)
    red = sum(p[0] for row in rows[60:120] for p in row[60:260])
    blue = sum(p[2] for row in rows[60:120] for p in row[60:260])
    assert max(red, blue) > 0, "the disk must draw"
    assert (red > blue) is warm


@pytest.mark.parametrize("palette", palettes())
def test_raymarch_disk_in_front_of_the_hole(draw, palette):
    """The dark hole once covered the near side of the disk for 13 palettes."""
    rows = draw("raymarch", palette)
    front = mean_luma(rows, 135, 114, 175, 128)
    beside = mean_luma(rows, 205, 114, 245, 128)
    assert front > 0.12
    assert front > 0.5 * beside
    assert mean_luma(rows, 130, 65, 180, 98) < 0.06


def hues(rows):
    """Share of the lit disk pixels that read as each color."""
    counts = dict.fromkeys(("red", "green", "blue", "white", "colored"), 0)
    lit = 0
    for row in rows[40:150]:
        for r, g, b in row:
            hue, sat, value = colorsys.rgb_to_hsv(r, g, b)
            if value < 0.2:
                continue
            lit += 1
            degrees = hue * 360
            if sat < 0.18:
                counts["white"] += value > 0.55
                continue
            counts["colored"] += 1
            if sat > 0.4 and (degrees < 18 or degrees > 335):
                counts["red"] += 1
            elif sat > 0.3 and 80 < degrees < 165:
                counts["green"] += 1
            elif sat > 0.25 and 200 < degrees < 260:
                counts["blue"] += 1
    assert lit, "the disk must draw"
    return {name: count / lit for name, count in counts.items()}


@pytest.mark.parametrize("engine", ["raymarch", "voxel"])
def test_independence_shows_red_white_and_blue(draw, engine):
    share = hues(draw(engine, "independence"))
    assert min(share["red"], share["white"], share["blue"]) > 0.02, share


@pytest.mark.parametrize("engine", ["raymarch", "voxel"])
def test_christmas_shows_green_and_red(draw, engine):
    share = hues(draw(engine, "christmas"))
    assert share["green"] > 0.08, share
    assert share["red"] > 0.03, share


def mean_hue(rows):
    """Chroma-weighted mean color of the lit disk, as (red, green, blue)."""
    total = [0.0, 0.0, 0.0]
    weight = 0.0
    for row in rows[40:150]:
        for pixel in row:
            chroma = max(pixel) - min(pixel)
            if max(pixel) < 0.2:
                continue
            weight += chroma
            for k in range(3):
                total[k] += chroma * pixel[k]
    assert weight, "the disk must have color"
    return [value / weight for value in total]


def test_voxel_thermal_is_not_gray(draw):
    """It once ran to 16000 K and washed out."""
    red, _green, blue = mean_hue(draw("voxel", "thermal"))
    assert red - blue > 0.15


@pytest.mark.parametrize(("seed", "warm"), [(2, False), (3, True), (5, False)])
def test_stylized_has_the_same_seeded_color_in_both_engines(draw, seed, warm):
    """The cells once drew amber whatever the rays had drawn."""
    for engine in ("raymarch", "voxel"):
        red, _green, blue = mean_hue(draw(engine, "stylized", seed))
        assert (red > blue) is warm, (engine, seed, red, blue)


@pytest.mark.parametrize("engine", ["raymarch", "voxel"])
def test_holiday_sets_look_different(draw, engine):
    pictures = {
        name: draw(engine, name)[40:150]
        for name in ("lunarnew", "diwali", "thanksgiving", "christmas")
    }
    for a, b in itertools.combinations(pictures, 2):
        total = lit = 0
        for row_a, row_b in zip(pictures[a], pictures[b]):
            for p, q in zip(row_a, row_b):
                if max(max(p), max(q)) < 0.2:
                    continue
                lit += 1
                total += sum(abs(x - y) for x, y in zip(p, q))
        assert total / (3 * lit) > 0.05, (a, b)
