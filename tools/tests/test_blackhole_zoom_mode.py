# SPDX-License-Identifier: Apache-2.0
"""The galaxy zoom's two modes (--zoom-mode).

Accelerated is the default. Scale tour draws true sizes for a hole with a row in
data/blackhole-dive.tsv (and Sagittarius A*) and is exactly the accelerated dive
everywhere else.

Run: NCZ_BH_TEST_BINARY=/path/to/blackhole_gles3 python3 -m pytest \
        tools/tests/test_blackhole_zoom_mode.py -q
"""

import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="module")
def draw(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")
    work = tmp_path_factory.mktemp("zoom-mode")
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env.update(
        NCZ_BLACKHOLE_BACKGROUND="off",
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS="320x180",
        NCZ_GPU_CLASS="strong",
        NCZ_BH_SCENE_MEMORY="off",
        NCZ_PRESET_DIR=str(
            ROOT / "assets/screensaver-chooser/options/presets/blackhole"
        ),
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        XDG_CONFIG_HOME=str(work / "config"),
    )
    count = iter(range(1000))

    def run(*options, at=12):
        out = work / f"{next(count)}.png"
        result = subprocess.run(
            [
                str(Path(binary).resolve()),
                f"--capture={out}",
                "--capture-size=320x180",
                "--capture-supersample=1",
                f"--capture-at={at}",
                "--seed=7",
                "--scene=galaxy-zoom",
                "--render=voxel",
                *options,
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
        return out.read_bytes()

    return run


def test_accelerated_is_the_default(draw):
    assert draw() == draw("--zoom-mode=accelerated")


@pytest.mark.parametrize(
    "preset", ["sagittarius-a-star", "cygnus-x-1", "gaia-bh1", "m87-star"]
)
def test_scale_tour_where_there_is_data(draw, preset):
    assert draw(f"--preset={preset}", "--zoom-mode=scale-tour") != draw(
        f"--preset={preset}"
    )


@pytest.mark.parametrize(
    "options",
    [
        ("--galaxy-object=cygnus-a",),
        ("--galaxy-object=ton-618",),
        ("--galaxy-object=random",),
        ("--preset=ton-618",),
        ("--galaxy-type=elliptical",),
    ],
)
def test_scale_tour_falls_back_without_data(draw, options):
    assert draw(*options, "--zoom-mode=scale-tour") == draw(*options)
