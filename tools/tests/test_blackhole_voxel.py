# SPDX-License-Identifier: Apache-2.0
"""The voxel renderer (render=voxel, also the thermal fallback) on software GL.

Every run goes through tests/bh_draw_guard.c, which stops the process at a draw
that would read address zero, whether or not the driver would crash on it.
"""

import glob
import os
import re
import subprocess
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
BINARY = os.environ.get("NCZ_BH_TEST_BINARY")
GUARD = os.environ.get("NCZ_BH_DRAW_GUARD")
SCENES = (
    "single",
    "binary",
    "merger",
    "tidal-disruption",
    "galaxy-zoom",
    "three-body",
    "quasar",
    "pulsar",
    "magnetar",
    "xray-binary",
    "precessing-jets",
    "colliding-winds",
    "birth-collapse",
    "birth-neutron",
    "supernova-remnant",
    "type-ia",
    "core-collapse",
    "grb",
)
UNAVAILABLE = (
    "surfaceless EGL unavailable",
    "eglInitialize failed",
    "no GLES3 EGL configs",
    "eglCreateContext failed",
)


def environment(work, **extra):
    env = {
        key: value
        for key, value in os.environ.items()
        if not key.startswith("NCZ_BLACKHOLE_")
    }
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS="320x180",
        NCZ_GPU_CLASS="weak",
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        HOME=str(work),
        NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"),
        LD_PRELOAD=GUARD,
        **extra,
    )
    return env


@pytest.fixture(autouse=True)
def need_binary():
    if not BINARY or not GUARD:
        pytest.skip("set NCZ_BH_TEST_BINARY and NCZ_BH_DRAW_GUARD")


@pytest.mark.parametrize("at", (30, 50))  # wide view, then the full near view
@pytest.mark.parametrize("scene", ("xray-binary", "precessing-jets", "colliding-winds"))
def test_binary_scenes_stay_finite_with_gas_around_the_camera(tmp_path, scene, at):
    """Gas trails cross the eye plane; the capture stops at a pixel that is not finite."""
    result = subprocess.run(
        [
            BINARY,
            f"--scene={scene}",
            "--seed=12345",
            f"--capture={tmp_path / 'frame-%d.png'}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            f"--capture-at={at}",
            "--capture-frames=8",
            "--capture-fps=1",
        ],
        env=environment(tmp_path),
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    if any(marker in result.stderr for marker in UNAVAILABLE):
        pytest.skip("software GL unavailable")
    assert "nonfinite" not in result.stderr
    assert result.returncode == 0, result.stderr[-2000:]
    assert len(list(tmp_path.glob("frame-*.png"))) == 8


@pytest.mark.parametrize("scene", SCENES)
def test_voxel_capture_with_default_settings(tmp_path, scene):
    """Default settings: flight camera, flight optics, ticker and HUD all on."""
    result = subprocess.run(
        [
            BINARY,
            "--render=voxel",
            f"--scene={scene}",
            "--seed=12345",
            f"--capture={tmp_path / 'frame.png'}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            "--capture-at=20",
        ],
        cwd=ROOT,
        env=environment(tmp_path),
        capture_output=True,
        text=True,
        timeout=240,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr
    assert f"render=voxel scene={scene}" in result.stderr
    assert "draw-guard: active" in result.stderr
    if scene == "merger":
        # Its cells are the sky its holes bend, drawn in one screen pass, not
        # as points: the picture itself has to show that sky.
        image = pytest.importorskip("PIL.Image")
        levels = image.open(tmp_path / "frame.png").convert("L").histogram()
        assert sum(levels[25:]) > 0.3 * sum(levels)
    else:
        assert "draw-guard: cell draw" in result.stderr
    assert "fine-cell renderer unavailable" not in result.stderr
    assert (tmp_path / "frame.png").stat().st_size > 0


GALAXY_SHAPES = [
    "spiral",
    "flocculent",
    "barred",
    "lenticular",
    "elliptical",
    "irregular",
    "ring",
    "edge-on",
    "interacting",
    "multi-arm",
    "weak-bar",
    "ringed-bar",
    "starburst",
    "e0",
    "e1",
    "e2",
    "e3",
    "e4",
    "e5",
    "e6",
    "e7",
]


@pytest.mark.parametrize(
    "setting",
    (
        ("--galaxy-object=m87",),
        ("--galaxy-object=ton-618",),
        ("--galaxy-object=random",),
        ("--galaxy-object=m87", "--galaxy-type=barred"),
    ),
)
def test_both_engines_show_the_same_galaxy(tmp_path, setting):
    """A named host drew another shape in cells than in the ray marcher."""
    shapes = {}
    for engine in ("raymarch", "voxel"):
        result = subprocess.run(
            [
                BINARY,
                f"--render={engine}",
                "--scene=galaxy-zoom",
                "--seed=12345",
                *setting,
                f"--capture={tmp_path / 'frame.png'}",
                "--capture-size=160x90",
                "--capture-supersample=1",
                "--capture-at=5",
            ],
            cwd=ROOT,
            env=environment(tmp_path),
            capture_output=True,
            text=True,
            timeout=240,
            check=False,
        )
        if any(reason in result.stderr for reason in UNAVAILABLE):
            pytest.skip("software surfaceless EGL is unavailable")
        assert result.returncode == 0, result.stderr
        ray = re.search(r"galaxy cycle=\d+ type=(\d+)", result.stderr)
        cell = re.search(r"voxel galaxy cycle=\d+ shape=(\S+)", result.stderr)
        assert cell if engine == "voxel" else ray, result.stderr
        shapes[engine] = cell[1] if engine == "voxel" else GALAXY_SHAPES[int(ray[1])]
    assert shapes["voxel"] == shapes["raymarch"]


def test_cube_fallback_still_draws(tmp_path):
    """The cubes remain behind the cells, for a GPU that cannot build them."""
    result = subprocess.run(
        [
            BINARY,
            "--render=voxel",
            "--scene=single",
            "--seed=12345",
            f"--capture={tmp_path / 'frame.png'}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            "--capture-at=20",
        ],
        cwd=ROOT,
        env=environment(tmp_path, NCZ_BH_VOXEL_CUBES="1"),
        capture_output=True,
        text=True,
        timeout=240,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr
    assert "draw-guard: cube draw" in result.stderr
    assert (tmp_path / "frame.png").stat().st_size > 0


def test_engine_default_is_auto_and_captures_ray_march(tmp_path):
    """With no --render a capture is the ray marcher: no voxel line, no cells."""
    result = subprocess.run(
        [
            BINARY,
            "--scene=single",
            "--seed=12345",
            f"--capture={tmp_path / 'frame.png'}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            "--capture-at=2",
        ],
        cwd=ROOT,
        env=environment(tmp_path),
        capture_output=True,
        text=True,
        timeout=240,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr
    assert "render=voxel" not in result.stderr
    assert "draw-guard: cell draw" not in result.stderr


def run_on_known_hot_model(tmp_path, wanted, **extra):
    """Start with no engine setting on a MacBookPro16,1; return the log."""
    dmi = tmp_path / "dmi"
    empty = tmp_path / "empty"
    dmi.mkdir()
    empty.mkdir()
    (dmi / "product_name").write_text("MacBookPro16,1\n")
    log = tmp_path / "stderr.log"
    with log.open("wb") as stream:
        process = subprocess.Popen(
            [BINARY, "--scene=single", "--seed=12345"],
            cwd=ROOT,
            env=environment(
                tmp_path,
                NCZ_BH_DMI_ROOT=str(dmi),
                NCZ_BH_HWMON_ROOT=str(empty),
                NCZ_BH_THERMAL_ROOT=str(empty),
                NCZ_BH_OFFSCREEN="1",
                **extra,
            ),
            stdout=stream,
            stderr=stream,
        )
        try:
            deadline = time.monotonic() + 120
            while process.poll() is None and time.monotonic() < deadline:
                if wanted in log.read_bytes():
                    break
                time.sleep(0.5)
        finally:
            process.kill()
            process.wait()
    text = log.read_text(errors="replace")
    if any(reason in text for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    if "a hardware GPU is present" in text:
        pytest.skip("the live loop refuses software GL on a host with a GPU")
    assert "engine=voxel reason=default setting=auto" in text, text
    assert "draw-guard: cube draw" not in text, text
    return text


def test_auto_on_a_known_hot_model_draws_cells(tmp_path):
    text = run_on_known_hot_model(tmp_path, b"draw-guard: cell draw")
    assert "render=voxel scene=single" in text, text
    assert "draw-guard: cell draw" in text, text


def test_auto_never_falls_back_to_cubes(tmp_path):
    """Without the cells, auto ray marches; the cubes need the voxel setting."""
    text = run_on_known_hot_model(
        tmp_path, b"cells unavailable: ray marching", NCZ_BH_VOXEL_NO_CELLS="1"
    )
    assert "cells unavailable: ray marching" in text, text
    assert "render=voxel" not in text, text


def test_auto_without_cells_waits_for_the_background_build(tmp_path):
    """The shipped path: no cubes while the ray marcher is built, then a switch.

    Only a host with a GPU can see the switch: the builder is not told that
    software rendering is allowed, so without one the preparing view stays."""
    env = environment(tmp_path, NCZ_BH_VOXEL_NO_CELLS="1", NCZ_BH_OFFSCREEN="1")
    del env["NCZ_BLACKHOLE_BACKGROUND"]
    gpu = bool(glob.glob("/dev/dri/renderD*"))
    if gpu:  # never software render beside a GPU
        del env["LIBGL_ALWAYS_SOFTWARE"]
        del env["NCZ_ALLOW_SOFTWARE"]
    log = tmp_path / "stderr.log"
    ready = b"ray marcher ready: switching" if gpu else b"preparing view:"
    with log.open("wb") as stream:
        process = subprocess.Popen(
            [BINARY, "--scene=single", "--seed=12345"],
            cwd=ROOT,
            env=env,
            stdout=stream,
            stderr=stream,
        )
        try:
            deadline = time.monotonic() + 600
            while process.poll() is None and time.monotonic() < deadline:
                if ready in log.read_bytes():
                    time.sleep(3 if gpu else 20)  # frames after that line
                    break
                time.sleep(0.5)
            alive = process.poll() is None
        finally:
            process.kill()
            process.wait()
    text = log.read_text(errors="replace")
    if any(reason in text for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert alive, text
    assert "preparing view: a star field" in text, text
    assert "reason=ray marcher not ready setting=auto" in text, text
    if gpu:
        assert ready.decode() in text, text
        assert "engine=raymarch reason=start setting=auto" in text, text
    assert "setting=voxel" not in text, text
    assert "draw-guard: cube draw" not in text, text
    assert "compiling the ray marcher in this process" not in text, text


def test_voxel_setting_without_cells_draws_cubes(tmp_path):
    result = subprocess.run(
        [
            BINARY,
            "--render=voxel",
            "--scene=single",
            "--seed=12345",
            f"--capture={tmp_path / 'frame.png'}",
            "--capture-size=320x180",
            "--capture-supersample=1",
            "--capture-at=20",
        ],
        cwd=ROOT,
        env=environment(tmp_path, NCZ_BH_VOXEL_NO_CELLS="1"),
        capture_output=True,
        text=True,
        timeout=240,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr
    assert "draw-guard: cube draw" in result.stderr


def test_thermal_fallback_in_the_middle_of_a_run(tmp_path):
    """Ray marching first, then the sensors run hot and the cells take over.

    This is the live draw loop (no capture). It runs until it is stopped or
    reaches the harness's headless frame cap; either way it must not fault.
    A surfaceless run has no default framebuffer, so the view stops before
    drawing there; the draws themselves are checked by the captures above.
    """
    hwmon = tmp_path / "hwmon"
    sensor = hwmon / "hwmon0"
    sensor.mkdir(parents=True)
    (sensor / "name").write_text("coretemp\n")
    (sensor / "temp1_max").write_text("80000\n")
    (sensor / "temp1_crit").write_text("100000\n")
    (sensor / "temp1_input").write_text("40000\n")
    empty = tmp_path / "empty"
    empty.mkdir()
    log = tmp_path / "stderr.log"
    with log.open("wb") as stream:
        process = subprocess.Popen(
            [BINARY, "--scene=single", "--seed=12345", "--render=raymarch"],
            cwd=ROOT,
            env=environment(
                tmp_path,
                NCZ_BH_HWMON_ROOT=str(hwmon),
                NCZ_BH_THERMAL_ROOT=str(empty),
                NCZ_BH_DMI_ROOT=str(empty),
            ),
            stdout=stream,
            stderr=stream,
        )
        try:
            try:
                process.wait(timeout=8)
            except subprocess.TimeoutExpired:
                pass
            (sensor / "temp1_input").write_text("90000\n")
            # The fallback engages after 15 s of continuous heat. Wait for
            # it (a loaded host draws slowly), then let the voxel view run.
            deadline = time.monotonic() + 180
            while process.poll() is None and time.monotonic() < deadline:
                if b"blackhole switched to voxel" in log.read_bytes():
                    break
                time.sleep(0.5)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
            returncode = process.poll()
        finally:
            process.kill()
            process.wait()
    text = log.read_text(errors="replace")
    if any(reason in text for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    if "a hardware GPU is present" in text:
        pytest.skip("the live loop refuses software GL on a host with a GPU")
    capped = "headless run ended without the hack exiting" in text
    assert returncode is None or (returncode == 1 and capped), text
    assert "draw-guard: active" in text
    assert "blackhole switched to voxel" in text, text


def shell_share(tmp_path, scene, at, *extra):
    """Share of the picture below the readouts that shows the green element shells."""
    image = pytest.importorskip("PIL.Image")
    out = tmp_path / f"{scene}-{at}.png"
    result = subprocess.run(
        [
            BINARY,
            f"--scene={scene}",
            *extra,
            "--seed=7",
            f"--capture={out}",
            "--capture-size=480x270",
            "--capture-supersample=1",
            f"--capture-at={at}",
        ],
        cwd=ROOT,
        env=environment(tmp_path),
        capture_output=True,
        text=True,
        timeout=240,
        check=False,
    )
    if any(reason in result.stderr for reason in UNAVAILABLE):
        pytest.skip("software surfaceless EGL is unavailable")
    assert result.returncode == 0, result.stderr[-2000:]
    frame = image.open(out).convert("RGB").crop((90, 70, 480, 270))
    pixels = [frame.getpixel((x, y)) for y in range(frame.height) for x in range(frame.width)]
    return sum(1 for r, g, _ in pixels if g > r + 30 and g > 50) / len(pixels)


def test_burst_scene_does_not_look_like_core_collapse(tmp_path):
    """The supernova scene shows its element shells; a long burst never does."""
    # the whole cut star is in frame, so the shells are a smaller share of it
    assert shell_share(tmp_path, "core-collapse", 22) > 0.025
    for at in (5, 14):
        assert shell_share(tmp_path, "grb", at, "--grb-kind=long") < 0.005
