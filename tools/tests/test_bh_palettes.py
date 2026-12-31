# SPDX-License-Identifier: Apache-2.0
"""Every palette must draw a disk in both engines, also in front of the hole."""

import importlib.util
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

    def render(engine, palette):
        out = work / f"{engine}-{palette}.png"
        result = subprocess.run(
            [
                BINARY,
                f"--render={engine}",
                f"--palette={palette}",
                f"--capture={out}",
                f"--capture-size={SIZE[0]}x{SIZE[1]}",
                "--capture-supersample=1",
                "--capture-at=10",
                "--seed=5",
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


@pytest.mark.parametrize("palette", palettes())
def test_raymarch_disk_in_front_of_the_hole(draw, palette):
    """The dark hole once covered the near side of the disk for 13 palettes."""
    rows = draw("raymarch", palette)
    front = mean_luma(rows, 135, 114, 175, 128)
    beside = mean_luma(rows, 205, 114, 245, 128)
    assert front > 0.12
    assert front > 0.5 * beside
    assert mean_luma(rows, 130, 65, 180, 98) < 0.06
