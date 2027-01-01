# SPDX-License-Identifier: Apache-2.0
"""Render the production Black Hole galactic nucleus with software GLES."""
import importlib.util
import math
import os
from pathlib import Path
import statistics
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT = 384, 256


@pytest.mark.parametrize("preset", ["quasar", "quasar-edge-on", "ton-618", "blazar", None])
def test_quasar_camera_up_angle(preset):
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    camera = shader.split("camV=rr*(cos(nu)*e1+sin(nu)*e2);", 1)[1]
    override, _, orbit_up = camera.partition("#else")
    assert "#if BH_SCENE==6 && defined(BH_AMBIENT_VOLUMES)" in override
    assert "camV=rr*vec3(cos(az)*cos(ii),sin(az)*cos(ii),sin(ii));" in override
    assert "upH=abs(sin(ii))>.98?vec3(-sin(az),cos(az),0.):vec3(0.,0.,1.);" in override
    assert "upH=nn;" in orbit_up.partition("#endif")[0]

    inclination = 45.0
    if preset is not None:
        path = ROOT / "assets/screensaver-chooser/options/presets/blackhole" / f"{preset}.conf"
        inclination = float(next(line.split("=", 1)[1] for line in path.read_text().splitlines()
                                 if line.startswith("inclination=")))
    elevation = math.radians(inclination)
    minimum_angle = math.radians(10)
    for degree in range(360):
        azimuth = math.radians(degree)
        sightline = (math.cos(azimuth) * math.cos(elevation),
                     math.sin(azimuth) * math.cos(elevation), math.sin(elevation))
        up = ((-math.sin(azimuth), math.cos(azimuth), 0.)
              if abs(math.sin(elevation)) > .98 else (0., 0., 1.))
        assert abs(sum(a * b for a, b in zip(sightline, up))) < math.cos(minimum_angle)


@pytest.fixture(scope="module")
def capture(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the built Black Hole binary")
    work = tmp_path_factory.mktemp("nucleus")
    spec = importlib.util.spec_from_file_location(
        "bh_measure", ROOT / "tools/bh-evidence/bh-measure.py")
    decoder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(decoder)
    env = {key: value for key, value in os.environ.items()
           if not key.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE="1", NCZ_ALLOW_SOFTWARE="1",
               EGL_PLATFORM="surfaceless", NCZ_GPU_CLASS="weak",
               NCZ_HARNESS_HEADLESS=f"{WIDTH}x{HEIGHT}",
               MESA_SHADER_CACHE_DIR=str(work),
               NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"))

    def render(name, *flags, raw=False, executable=binary, root=ROOT):
        image = work / f"{name}.png"
        # An empty home per capture: a random scene pick avoids the scenes the
        # per-user history lists, and no capture may write to the real one.
        home = work / f"home-{name}"
        home.mkdir(exist_ok=True)
        result = subprocess.run(
            [str(Path(executable).resolve()), f"--capture={image}",
             "--capture-frames=1", "--capture-at=6", "--capture-supersample=1",
             f"--capture-size={WIDTH}x{HEIGHT}", "--seed=22", "--randomize=off",
             "--telemetry=false", "--background-detail=off", "--jet=0",
             "--flyby=auto", "--flightcam=off", "--distance-min=60",
             "--distance-max=64", "--disk-outer=13", "--lens=4",
             "--environment=supermassive", "--scene=single",
             "--catalog-object=off", *flags],
            cwd=root, env={**env, "HOME": str(home)}, capture_output=True, text=True, timeout=90)
        unavailable = ("surfaceless EGL unavailable", "eglInitialize failed",
                       "no GLES3 EGL configs", "eglCreateContext failed",
                       "eglGetPlatformDisplay failed", "eglBindAPI failed",
                       "eglMakeCurrent failed")
        if result.returncode and any(reason in result.stderr for reason in unavailable):
            pytest.skip("software surfaceless GLES is unavailable")
        assert result.returncode == 0, result.stderr
        assert "blackhole shader=vendor/blackhole/blackhole.frag" in result.stderr
        assert "[opts] command line: invalid value" not in result.stderr, result.stderr
        if raw:
            return image.read_bytes()
        width, height, rows = decoder.read_png(image, rgb=True)
        assert (width, height) == (WIDTH, HEIGHT)
        return list(rows)

    return render


def disk_luminance(rows):
    return statistics.mean(.2126*r + .7152*g + .0722*b
                           for row in rows[HEIGHT//2-48:HEIGHT//2+48]
                           for r, g, b in row[WIDTH//2-48:WIDTH//2+48])


def test_torus_obscures_edge_on(capture):
    images = {}
    for angle in (20, 85):
        for torus in ("off", "rich"):
            images[angle, torus] = disk_luminance(capture(
                f"dust-{angle}-{torus}", "--quality=low", "--clouds=off",
                "--torus-opening=45", f"--torus={torus}",
                f"--disk-inclination={angle}", f"--inclination={90-angle}"))
    assert images[85, "rich"] < .55 * images[20, "rich"], images
    assert images[85, "rich"] < .68 * images[85, "off"], images
    assert abs(images[20, "rich"] - images[20, "off"]) < .02, images


def test_clouds_add_red_and_teal_on_both_sides(capture):
    options = ("--quality=high", "--flyby=slow-orbit", "--disk-inclination=70",
               "--lens=2", "--torus=off")
    clear = capture("clear", *options, "--clouds=off")
    clouds = capture("clouds", *options, "--clouds=rich")
    for start, end in ((0, HEIGHT//2-24), (HEIGHT//2+24, HEIGHT)):
        delta = [tuple(x-y for x, y in zip(a, b))
                 for cloud_row, clear_row in zip(clouds[start:end], clear[start:end])
                 for a, b in zip(cloud_row, clear_row)]
        reds = sum(r > .025 and r > 1.3*g and r > 1.18*b for r, g, b in delta)
        teals = sum(g > .025 and g > 1.4*r and b > 1.12*r for r, g, b in delta)
        assert reds > 100 and teals > 100, (reds, teals)


def test_environment_off_matches_base(capture):
    base_binary = os.environ.get("NCZ_BH_BASE_BINARY")
    base_root = os.environ.get("NCZ_BH_BASE_ROOT")
    if not base_binary or not base_root:
        pytest.skip("set NCZ_BH_BASE_BINARY and NCZ_BH_BASE_ROOT for base parity")
    options = ("--quality=low", "--disk-inclination=85", "--inclination=5")
    old = capture("base", *options, "--environment=off", raw=True,
                  executable=base_binary, root=Path(base_root))
    disabled = capture("disabled", *options, "--environment=off", raw=True)
    forced = capture("disabled-forced", *options, "--environment=off",
                     "--torus=rich", "--clouds=rich", raw=True)
    active = capture("enabled", *options, raw=True)
    assert old == disabled == forced
    assert active != old
    assert active == capture("enabled-again", *options, raw=True)
