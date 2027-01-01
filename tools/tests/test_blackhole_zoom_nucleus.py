# SPDX-License-Identifier: Apache-2.0
"""The black hole at the end of the galaxy zoom is the one its own scene draws.

Both are drawn by the same shader code, so equal uniforms mean an equal disk and
equal jets. The test draws each nucleus in the zoom and in its own scene, reads
back every uniform the two programs share and allows only the ones named below to
differ: the camera, the galaxy and the time. A new setting that reaches one scene
and not the other fails here.

Run: NCZ_BH_TEST_BINARY=/path/to/blackhole_gles3 python3 -m pytest \
        tools/tests/test_blackhole_zoom_nucleus.py -q
"""

import importlib.util
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SIZE = (320, 180)

# The zoom has its own camera path, and the galaxy around the hole.
VIEW = {
    "u_close_distance", "u_dmin", "u_dmax", "u_incl", "u_inclination", "u_drift",
    "u_fly_t", "u_flyby", "u_zoom", "u_gal", "u_gal2", "u_galaxy_kind",
    "u_galaxy_nucleus", "u_star_density", "u_closing",
}  # fmt: skip
# Style of the whole picture, which the wide view shares. The feeding disk reads
# none but the tone curve.
STYLE = {"u_tonemap", "u_structure", "u_photon_ring"}

# galaxy object -> preset of its own scene, settings that may differ
HOSTS = {
    "ton-618": ("ton-618", set()),
    # Software rendering turns off a jet that the preset does not ask for. The
    # zoom shows the jets the catalog knows.
    "3c-273": ("3c-273", STYLE | {"u_jet"}),
    # The Quasar preset has no mass, and the gas is cooler around a heavy hole.
    "cygnus-a": ("quasar", STYLE | {"u_temperature"}),
    "centaurus-a": ("quasar", STYLE | {"u_temperature"}),
    # The flare of Sgr A* and the glare law of the quasar scene. The jet of M87
    # is the projected one, over its whole length.
    "sgra": ("sagittarius-a-star", {"u_disk_emission", "u_quasar_glare"}),
    "m87": ("m87-star", {"u_quasar_glare", "u_jet"}),
}
ZOOM = ("--scene=galaxy-zoom", "--capture-at=45")


@pytest.fixture(scope="module")
def draw(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")
    work = tmp_path_factory.mktemp("zoom-nucleus")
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
        NCZ_HARNESS_HEADLESS="320x180",
        NCZ_GPU_CLASS="strong",
        NCZ_BH_SCENE_MEMORY="off",
        NCZ_BH_SPEC="0",
        NCZ_BH_DUMP_UNIFORMS="1",
        NCZ_PRESET_DIR=str(ROOT / "assets/screensaver-chooser/options/presets/blackhole"),
        MESA_SHADER_CACHE_DIR=str(work),
        XDG_RUNTIME_DIR=str(work),
        XDG_CONFIG_HOME=str(work / "config"),
        HOME=str(work),
    )
    cache = {}

    def run(*args, config=None):
        key = (args, config)
        if key in cache:
            return cache[key]
        out = work / f"{len(cache)}.png"
        conf = work / f"{len(cache)}.conf"
        if config:
            conf.write_text(config)
        result = subprocess.run(
            [
                str(Path(binary).resolve()),
                f"--capture={out}",
                f"--capture-size={SIZE[0]}x{SIZE[1]}",
                "--capture-supersample=1",
                "--telemetry=off",
                "--facts=off",
                "--seed=7",
                *args,
            ],
            cwd=ROOT,
            env={**env, "NCZ_BLACKHOLE_CONFIG": str(conf)},
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
            timeout=400,
        )
        if "surfaceless EGL unavailable" in result.stderr or "eglInitialize failed" in result.stderr:
            pytest.skip("software surfaceless EGL is unavailable")
        assert result.returncode == 0, result.stderr[-3000:]
        uniforms = {}
        for line in result.stderr.splitlines():
            if line.startswith("[uniform] "):
                name, *values = line.split()[1:]
                uniforms[name] = [float(v) for v in values]
        width, height, rows = decoder.read_png(out, rgb=True)
        assert (width, height) == SIZE
        cache[key] = uniforms, [list(row) for row in rows], result.stderr
        return cache[key]

    return run


@pytest.mark.parametrize("host", sorted(HOSTS))
def test_same_settings_as_its_own_scene(draw, host):
    preset, may_differ = HOSTS[host]
    zoom, _, log = draw(*ZOOM, f"--galaxy-object={host}")
    own, _, _ = draw(f"--preset={preset}", "--capture-at=45")
    assert f"nucleus settings={preset} " in log
    shared = (set(zoom) & set(own)) - VIEW - may_differ - {"u_feed"}
    assert {"u_disk_out", "u_density", "u_palette", "u_radius", "u_exposure"} <= shared
    wrong = {
        name: (zoom[name], own[name])
        for name in sorted(shared)
        if zoom[name] != pytest.approx(own[name], rel=1e-3, abs=1e-4)
    }
    assert not wrong
    assert zoom["u_closing"][1] == pytest.approx(1.0)
    # A radio core has no feeding disk, and its own scene no such code.
    zoom_feed, own_feed = zoom["u_feed"], own.get("u_feed", [0.0] * 4)
    assert (zoom_feed[0] > 0.5) == (own_feed[0] > 0.5)
    if own_feed[0] > 0.5:
        # Outer edge of the gas. The clock and the flare follow time and mass.
        assert zoom_feed[3] == pytest.approx(own_feed[3])


def test_ordinary_nucleus_has_the_quasar_disk(draw):
    zoom, _, log = draw(*ZOOM, "--galaxy-object=random")
    own, _, _ = draw("--preset=quasar", "--capture-at=45")
    assert "nucleus settings=quasar " in log
    assert zoom["u_feed"][0] > 0.5
    for name in ("u_disk_out", "u_palette", "u_radius", "u_exposure"):
        assert zoom[name] == pytest.approx(own[name], rel=1e-3), name


def test_saved_flow_does_not_reach_the_zoom(draw):
    _, plain, _ = draw(*ZOOM, "--galaxy-object=ton-618")
    _, saved, _ = draw(*ZOOM, "--galaxy-object=ton-618", config="[blackhole]\nflow=riaf\n")
    assert plain == saved


def _luma(p):
    return 255 * (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2])


def test_closing_shot_looks_like_the_quasar(draw):
    """A black shadow, white-hot gas beside it, and brown streaked gas outside."""
    _, zoom, _ = draw(*ZOOM, "--galaxy-object=ton-618")
    _, own, _ = draw("--preset=ton-618", "--capture-at=45")
    for rows in (zoom, own):
        middle = SIZE[0] // 2
        # Beside the jet, in the shadow.
        assert min(_luma(rows[y][middle + 16]) for y in range(75, 105)) < 12
        near = [rows[y][x] for y in range(85, 105) for x in range(middle + 34, middle + 50)]
        assert max(map(_luma, near)) > 225
        outer = [rows[y][x] for y in range(110, 135) for x in range(20, 100)]
        mean = [sum(p[c] for p in outer) / len(outer) for c in range(3)]
        assert mean[0] > 1.3 * mean[2]
    lum = [sum(_luma(p) for row in rows for p in row) for rows in (zoom, own)]
    assert 0.6 < lum[0] / lum[1] < 1.6
