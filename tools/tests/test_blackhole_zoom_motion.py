# SPDX-License-Identifier: Apache-2.0
"""The galaxy zoom moves within a second of its first frame.

It used to hold the wide view still for 12.8 seconds. The test draws the first
frame and the frame one second later for every galaxy shape and every object and
measures how much larger the second picture is. The noise in the stars changes
many pixels of a still camera, so a count of changed pixels proves nothing. tests/test_blackhole_pass6.c bounds the path itself.

Run: NCZ_BH_TEST_BINARY=/path/to/blackhole_gles3 python3 -m pytest \
        tools/tests/test_blackhole_zoom_motion.py -q
"""

import importlib.util
import os
import re
import subprocess
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[2]
SIZE = (320, 180)
# Growth of the picture in the first second. The still opening measured 1.00 for
# every shape and object, and the dive 1.11 or more.
GROWTH = 1.08
OPTIONS = (ROOT / "src/blackhole_opts.h").read_text()


def choices(option):
    found = re.search(r'\{"' + option + r'", NCZ_OPT_ENUM, "[^"]*", 0, 0, "([^"]+)"', OPTIONS)
    return found.group(1).split(",")


SHAPES = [("random", shape) for shape in choices("galaxy-type") if shape != "auto"]
# "off" draws no galaxy: distant stars and a hole that is still a point.
OBJECTS = [(name, "auto") for name in choices("galaxy-object") if name != "off"]


def smooth(a):
    for axis in (0, 1):
        for _ in range(3):
            a = (np.roll(a, 1, axis) + 2 * a + np.roll(a, -1, axis)) / 4
    return a


def growth(first, later):
    """The enlargement about the center that turns `first` into `later` best."""
    first, later = smooth(first), smooth(later)
    height, width = first.shape
    y, x = np.mgrid[10 : height - 10, 10 : width - 10].astype(float)
    cy, cx = (height - 1) / 2, (width - 1) / 2
    errors = {}
    for scale in np.arange(1.0, 1.31, 0.01):
        v, u = cy + (y - cy) / scale, cx + (x - cx) / scale
        j, i = v.astype(int), u.astype(int)
        b, a = v - j, u - i
        top = first[j, i] * (1 - a) + first[j, i + 1] * a
        bottom = first[j + 1, i] * (1 - a) + first[j + 1, i + 1] * a
        error = top * (1 - b) + bottom * b - later[10 : height - 10, 10 : width - 10]
        errors[scale] = (error**2).sum()
    return min(errors, key=errors.get)


@pytest.fixture(scope="module")
def draw(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")
    work = tmp_path_factory.mktemp("zoom-motion")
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
        NCZ_GPU_CLASS="strong",
        NCZ_BH_SCENE_MEMORY="off",
        NCZ_BH_SPEC="0",
        NCZ_PRESET_DIR=str(ROOT / "assets/screensaver-chooser/options/presets/blackhole"),
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        XDG_CONFIG_HOME=str(work / "config"),
    )

    def run(name, shape, at):
        out = work / f"{name}-{shape}-{at}.png"
        result = subprocess.run(
            [
                str(Path(binary).resolve()),
                f"--capture={out}",
                f"--capture-size={SIZE[0]}x{SIZE[1]}",
                "--capture-supersample=1",
                "--seed=7",
                "--scene=galaxy-zoom",
                f"--galaxy-object={name}",
                f"--galaxy-type={shape}",
                f"--capture-at={at}",
                "--caption=off",
                "--facts=off",
                "--telemetry=off",
                "--promo=off",
            ],
            env=env,
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=300,
        )
        if (
            "surfaceless EGL unavailable" in result.stderr
            or "eglInitialize failed" in result.stderr
        ):
            pytest.skip("software surfaceless EGL is unavailable")
        assert result.returncode == 0, result.stderr[-3000:]
        width, height, rows = decoder.read_png(out, rgb=True)
        assert (width, height) == SIZE
        pixels = np.array([list(row) for row in rows], float).reshape(height, width, -1)
        return 255 * pixels.mean(axis=2)

    return run


def test_every_shape_is_listed():
    assert len(SHAPES) == 21
    assert {"ton-618", "cygnus-a", "auto"} <= {name for name, _ in OBJECTS}


@pytest.mark.parametrize("name,shape", SHAPES + OBJECTS)
def test_moves_in_the_first_second(draw, name, shape):
    first, later = draw(name, shape, 0), draw(name, shape, 1)
    assert (first > 10).sum() > 100, "the opening picture is black"
    grown = growth(first, later)
    print(f"{name}/{shape}: {grown:.2f} times larger after 1 s")
    assert grown > GROWTH
