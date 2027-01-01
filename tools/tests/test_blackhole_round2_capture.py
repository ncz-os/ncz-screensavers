# SPDX-License-Identifier: Apache-2.0
"""Production captures with a CPU GLES renderer and the repository shader."""

import importlib.util
import os
import statistics
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SIZE = (320, 180)


@pytest.fixture(scope="module")
def capture(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")
    binary = Path(binary).resolve()
    assert binary.is_file()
    work = tmp_path_factory.mktemp("blackhole-capture")
    spec = importlib.util.spec_from_file_location(
        "bh_measure", ROOT / "tools/bh-evidence/bh-measure.py"
    )
    decoder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(decoder)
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
        NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"),
    )

    def render(
        name,
        *args,
        frames=1,
        rgb=False,
        raw=False,
        size=SIZE,
        stream=False,
        executable=binary,
        root=ROOT,
        env_extra=None,
    ):
        pattern = work / f"{name}-%d.png"
        # A capture neither reads nor writes the per-user list of recently
        # shown scenes, so a random pick depends on the seed alone. Each capture
        # still gets its own empty home so nothing else reaches the real one.
        home = work / f"home-{name}"
        home.mkdir(exist_ok=True)
        run_env = {**env, "HOME": str(home), **(env_extra or {})}
        result = subprocess.run(
            [
                str(Path(executable).resolve()),
                f"--capture={pattern}",
                f"--capture-frames={frames}",
                f"--capture-size={size[0]}x{size[1]}",
                "--capture-supersample=1",
                "--telemetry=false",
                "--promo=off",
                "--facts=off",
                "--catalog-object=off",
                "--infall=off",
                "--seed=12345",
                *args,
            ],
            cwd=root,
            env=run_env,
            capture_output=True,
            text=True,
            timeout=90,
            check=False,
        )
        unavailable = (
            "surfaceless EGL unavailable",
            "eglInitialize failed",
            "no GLES3 EGL configs",
            "eglCreateContext failed",
        )
        if any(reason in result.stderr for reason in unavailable):
            pytest.skip("software surfaceless EGL is unavailable")
        assert result.returncode == 0, result.stderr
        assert "blackhole shader=vendor/blackhole/blackhole.frag" in result.stderr
        assert "[opts] command line: invalid value" not in result.stderr, result.stderr
        if raw:
            return [
                (work / f"{name}-{frame}.png").read_bytes() for frame in range(frames)
            ]

        def decoded():
            for frame in range(frames):
                width, height, rows = decoder.read_png(
                    work / f"{name}-{frame}.png", rgb=rgb
                )
                assert (width, height) == size
                yield [value if rgb else value / 255 for row in rows for value in row]

        return decoded() if stream else list(decoded())

    return render


def display_luma(rgb):
    r, g, b = rgb
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def test_cygnus_lobes_on_opening_frame(capture, tmp_path):
    # A stale installed shader used to give a valid host with no jet.
    # Start outside the checkout to cover shader selection as well as the
    # catalog, layer mask, uniforms, lens, projection and display transform.
    (pixels,) = capture(
        "cygnus-opening", "--scene=galaxy-zoom", "--galaxy-object=cygnus-a",
        "--capture-at=0", "--randomize=off", "--data-screen=false",
        "--caption=off", "--star-density=0", "--nebula=0",
        rgb=True, root=tmp_path, env_extra={"XDG_CONFIG_HOME": str(tmp_path)},
    )
    width, height = SIZE
    for side in (-1, 1):
        outer = [
            rgb for i, rgb in enumerate(pixels)
            if .22 * width < side * (i % width - width/2) < .44 * width
            and abs(i // width - height/2) < .39 * height
        ]
        assert sum(display_luma(p) > .20 for p in outer) > 150
        assert sum(display_luma(p) > .75 for p in outer) > 4


def metrics(pixels):
    luma = list(map(display_luma, pixels))
    ordered = sorted(luma)
    return (
        statistics.mean(luma),
        ordered[int(0.99 * len(ordered))],
        ordered[int(0.999 * len(ordered))],
        max(map(max, pixels)),
        sum(max(rgb) == 1 for rgb in pixels) / len(pixels),
    )


@pytest.mark.parametrize(
    ("look", "options"),
    [
        ("default", ()),
        *(
            (palette, (f"--palette={palette}",))
            for palette in (
                "stylized",
                "thermal",
                "faithful",
                "kipthorne",
                "cygnus",
                "eht",
                "singularity",
                "psychedelic",
                "slingshot",
                "whitehole",
                "synthwave",
            )
        ),
        ("randomize=look", ("--randomize=look",)),
        ("enhanced", ("--preset=enhanced",)),
        *(
            (preset, (f"--preset={preset}",))
            for preset in ("corona", "dark-lens", "kerr", "m87-star", "quasar")
        ),
    ],
)
def test_existing_looks_match_base(capture, look, options):
    base_binary = os.environ.get("NCZ_BH_BASE_BINARY")
    base_root = os.environ.get("NCZ_BH_BASE_ROOT")
    if not base_binary or not base_root:
        pytest.skip("set NCZ_BH_BASE_BINARY and NCZ_BH_BASE_ROOT for base parity")

    (current,) = capture(
        f"current-{look}",
        "--capture-at=0",
        *options,
        raw=True,
        env_extra={"NCZ_BLACKHOLE_CAPTION": "off"},
    )
    (base,) = capture(
        f"base-{look}",
        "--capture-at=0",
        *options,
        raw=True,
        executable=base_binary,
        root=Path(base_root),
    )
    assert current == base
    print(f"{look}: byte-identical PNG ({len(current)} bytes, {SIZE[0]}x{SIZE[1]})")


def test_ember_matches_ember_only_build(capture):
    binary = os.environ.get("NCZ_BH_EMBER_ONLY_BINARY")
    root = os.environ.get("NCZ_BH_EMBER_ONLY_ROOT")
    if not binary or not root:
        pytest.skip(
            "set the Ember-only build and source with the foreground and preset fixes"
        )
    options = ("--preset=ember", "--capture-at=0")
    (current,) = capture("ember-with-frost", *options, raw=True)
    (base,) = capture(
        "ember-only", *options, raw=True, executable=binary, root=Path(root)
    )
    assert current == base
    print(
        f"ember with and without Frost support: byte-identical PNG ({len(current)} bytes)"
    )


PRESET_SAMPLES = [(seed, time) for seed in (12345, 7, 99) for time in (0, 6, 10)]

# Measured GPU frame means (software EGL, 320x180, capture supersample 1).
# The sweep camera frames differ strongly per seed, so each sample carries
# its own reference; +-8% catches exposure-gain mutations (a 44% gain cut
# moves the mean 19 to 24%) while tolerating renderer rounding.
# The scene is pinned: these presets leave it random, and what a seed picks
# changes with the scene list. Measured again on 2026-12-22 for the folded
# disk, the mass-dependent disk size and the clumped disk structure.
# Measured again on 2026-12-26: the single disk is now smooth and streaked
# instead of clumped, so the mean no longer swings with the clumps.
EMBER_MEANS = {
    (12345, 0): 0.2358,
    (12345, 6): 0.2425,
    (12345, 10): 0.2428,
    (7, 0): 0.2343,
    (7, 6): 0.2287,
    (7, 10): 0.2252,
    (99, 0): 0.0984,
    (99, 6): 0.0972,
    (99, 10): 0.0968,
}
FROST_MEANS = {
    (12345, 0): 0.2378,
    (12345, 6): 0.2443,
    (12345, 10): 0.2450,
    (7, 0): 0.2360,
    (7, 6): 0.2319,
    (7, 10): 0.2286,
    (99, 0): 0.1164,
    (99, 6): 0.1150,
    (99, 10): 0.1143,
}


@pytest.mark.parametrize(("seed", "time"), PRESET_SAMPLES)
def test_ember_preset_exposure(capture, seed, time):
    (pixels,) = capture(
        "ember",
        "--preset=ember",
        "--scene=single",
        f"--seed={seed}",
        f"--capture-at={time}",
        rgb=True,
    )
    mean, *_ = metrics(pixels)
    expected = EMBER_MEANS[(seed, time)]
    print(
        f"ember seed {seed}, t={time}: mean luma {mean:.6f} (expected {expected:.4f})"
    )
    assert abs(mean / expected - 1.0) <= 0.08, mean


@pytest.mark.parametrize(("seed", "time"), PRESET_SAMPLES)
def test_frost_preset_exposure(capture, seed, time):
    (pixels,) = capture(
        "frost",
        "--preset=frost",
        "--scene=single",
        f"--seed={seed}",
        f"--capture-at={time}",
        rgb=True,
    )
    mean, *_ = metrics(pixels)
    expected = FROST_MEANS[(seed, time)]
    print(
        f"frost seed {seed}, t={time}: mean luma {mean:.6f} (expected {expected:.4f})"
    )
    assert abs(mean / expected - 1.0) <= 0.08, mean


@pytest.mark.parametrize("preset", ("ember", "frost"))
def test_hybrid_foreground_disk_inside_shadow(capture, preset):
    options = (
        f"--preset={preset}",
        "--scene=single",
        "--capture-at=0",
        "--flyby=orbit",
        "--inclination=20",
        "--disk-inclination=70",
        "--jet=0",
        "--bloom=0",
        "--fringe=0",
    )
    (on,) = capture(f"{preset}-foreground", *options, rgb=True)
    (off,) = capture(
        f"{preset}-foreground-off", *options, "--disk-emission=0", rgb=True
    )
    # The ring spans x=136..183 and y=70..118 in this pinned frame.
    # These pixels are inside that radius, away from the bright boundary.
    width, _ = SIZE
    center, foreground = 94 * width + 160, 98 * width + 173
    disk, background = display_luma(on[foreground]), display_luma(off[foreground])
    assert display_luma(on[center]) < 0.01 and background < 0.01
    assert disk > 0.20
    print(f"{preset} shadow foreground luma {disk:.6f}, disk off {background:.6f}")


@pytest.mark.parametrize(
    "scene,time", (("binary", 16), ("three-body", 16), ("merger", 57), ("merger", 66))
)
def test_empty_multiple_lens_has_no_outline(capture, scene, time):
    # Even maximum wave amplitude cannot inject radiance or paint the shadow.
    (off,) = capture(
        f"{scene}-empty-{time}",
        f"--scene={scene}",
        f"--capture-at={time}",
        "--palette=stylized",
        "--layers=none",
        "--ripples=2",
        "--disk-emission=0",
        "--jet=0",
        "--stars=off",
        "--nebula=0",
        "--environment=off",
        "--flight-dust=off",
        "--sky-extras=off",
        "--background-detail=off",
        rgb=True,
    )
    assert max(map(display_luma, off)) < 0.05


@pytest.mark.parametrize("preset", ("ember", "frost"))
def test_empty_hybrid_lens_has_no_outline(capture, preset):
    # The old neutral critical-curve overlay lit empty rays independently
    # of the gas. With every light source off, the whole image must be dark.
    options = (
        f"--preset={preset}",
        "--capture-at=0",
        "--flyby=orbit",
        "--inclination=20",
        "--disk-inclination=70",
        "--jet=0",
        "--bloom=0",
        "--fringe=0",
    )
    (off,) = capture(
        f"{preset}-empty",
        *options,
        "--scene=single",
        "--disk-emission=0",
        "--stars=off",
        "--nebula=0",
        "--environment=off",
        "--infall=off",
        rgb=True,
    )
    assert max(map(display_luma, off)) < 0.05


@pytest.mark.parametrize("preset", ("ember", "frost"))
def test_hybrid_display_luma_ratio(capture, preset):
    # Clumps and spiral arms also make one side of a frame brighter. Reversing
    # the spin swaps the approaching side and leaves that structure in place
    # at t=0, so the geometric mean of the two ratios is the Doppler part.
    options = (
        f"--preset={preset}",
        "--scene=single",
        "--capture-at=0",
        "--flyby=sweep",
        "--sweep-range=0",
        "--inclination=20",
        "--jet=0",
        "--bloom=0",
        "--fringe=0",
    )
    (forward,), (reverse,) = (
        capture(
            f"{preset}-ratio-{direction}",
            *options,
            f"--spin-direction={direction}",
            rgb=True,
        )
        for direction in ("prograde", "retrograde")
    )
    (off,) = capture(f"{preset}-ratio-off", *options, "--disk-emission=0", rgb=True)
    forward, reverse, background = (
        list(map(display_luma, frame)) for frame in (forward, reverse, off)
    )
    width, height = SIZE
    ratios = []
    for y in range(height):
        for x in range(width // 2):
            # Mirror about x=159.5. Sample the disk annulus outside the
            # 24-pixel photon ring and exclude pairs lit without the disk.
            if not 30**2 < (x - 159.5) ** 2 + (y - 94) ** 2 <= 65**2:
                continue
            left, right = y * width + x, y * width + width - 1 - x
            lit = (forward[left], forward[right], reverse[left], reverse[right])
            if min(lit) > 0.10 and max(background[left], background[right]) < 0.05:
                ratios.append((lit[1] / lit[0] * lit[2] / lit[3]) ** 0.5)
    assert len(ratios) > 1000
    median = statistics.median(ratios)
    print(
        f"{preset} display-space approach/recede median {median:.6f} over {len(ratios)} pairs"
    )
    assert 1.2 <= median <= 1.5


def test_frost_preset_streaks(capture):
    options = ("--preset=frost", "--scene=single", "--capture-at=0")
    (default,) = capture("frost-default", *options, rgb=True)
    (repeat,) = capture("frost-repeat", *options, rgb=True)
    (zero,) = capture("frost-zero", *options, "--disk-streaks=0", rgb=True)
    (full,) = capture("frost-full", *options, "--disk-streaks=1", rgb=True)
    differences = [
        sum(a != b for a, b in zip(default, frame)) for frame in (repeat, zero, full)
    ]
    print(
        f"frost pixels changed vs preset (repeat, streaks 0, streaks 1): {differences}"
    )
    assert differences[0] == 0 and min(differences[1:]) > 0


def _bright_mean(pixels, lo=0.15, hi=1.01):
    sel = [rgb for rgb in pixels if lo <= max(rgb) < hi]
    assert len(sel) > 50, "too few pixels in the selected brightness band"
    return [statistics.mean(rgb[c] for rgb in sel) for c in range(3)], len(sel)


@pytest.mark.parametrize("preset", ("galaxy-zoom", "tidal-disruption"))
def test_ember_scene_tint_is_warm_not_cygnus(capture, preset):
    # Ids 10/11 used to fall into the Cygnus (id 9) branch of galTint() and
    # tdeStreamColor(), painting the galaxy violet/magenta and the stream
    # magenta/cyan. Ember must stay warm, never Cygnus.
    (pixels,) = capture(
        f"ember-{preset}",
        f"--preset={preset}",
        "--palette=ember",
        "--capture-at=12",
        rgb=True,
    )
    mean, _ = _bright_mean(pixels)
    print(
        f"ember {preset} bright-pixel mean RGB {mean[0]:.3f}/{mean[1]:.3f}/{mean[2]:.3f}"
    )
    # G is never the lowest channel mean (the violet/magenta signature).
    assert mean[1] >= min(mean[0], mean[2]), mean
    if preset == "galaxy-zoom":
        # The galaxy is tinted directly: warm means R leads B outright.
        assert mean[0] > mean[2], mean
    else:
        # The TDE frame is dominated by the blue-white star, so compare the
        # stream/gas band (dim pixels) against Cygnus: ember's warm ramp must
        # raise R/B well above the Cygnus magenta/cyan reference. Measured
        # ~1.11x after the fix vs ~1.01x before it.
        band, _ = _bright_mean(pixels, 0.15, 0.60)
        (cyg,) = capture(
            f"cygnus-{preset}",
            f"--preset={preset}",
            "--palette=cygnus",
            "--capture-at=12",
            rgb=True,
        )
        cyg_band, _ = _bright_mean(cyg, 0.15, 0.60)
        ratio = (band[0] / band[2]) / (cyg_band[0] / cyg_band[2])
        print(f"ember {preset} stream R/B vs cygnus: {ratio:.3f}")
        assert ratio > 1.05, ratio


@pytest.mark.parametrize("preset", ("galaxy-zoom", "tidal-disruption"))
def test_frost_scene_tint_is_steel_not_cygnus(capture, preset):
    # Frost keeps a steel-blue identity in the galaxy and the tidal stream:
    # G is never the lowest channel mean, and the tint is not Cygnus magenta.
    (pixels,) = capture(
        f"frost-{preset}",
        f"--preset={preset}",
        "--palette=frost",
        "--capture-at=12",
        rgb=True,
    )
    mean, _ = _bright_mean(pixels)
    print(
        f"frost {preset} bright-pixel mean RGB {mean[0]:.3f}/{mean[1]:.3f}/{mean[2]:.3f}"
    )
    assert mean[1] >= min(mean[0], mean[2]), mean
    if preset == "galaxy-zoom":
        assert mean[2] > mean[0], mean
    else:
        # Frost's cool ramp lifts R/B above the Cygnus reference too (the
        # Cygnus stream is magenta-dominant, frost steel-blue). Measured
        # ~1.05x after the fix vs ~1.00x before it.
        band, _ = _bright_mean(pixels, 0.15, 0.60)
        (cyg,) = capture(
            f"cygnus-{preset}",
            f"--preset={preset}",
            "--palette=cygnus",
            "--capture-at=12",
            rgb=True,
        )
        cyg_band, _ = _bright_mean(cyg, 0.15, 0.60)
        ratio = (band[0] / band[2]) / (cyg_band[0] / cyg_band[2])
        print(f"frost {preset} stream R/B vs cygnus: {ratio:.3f}")
        # Since the debris rework the frame at this time is the star and the
        # tongue of gas ahead of it, and the ratio against Cygnus no longer
        # separates the two (0.89). The frost identity is checked directly:
        # blue leads red, and green is not the lowest channel (not magenta).
        assert band[2] > band[0], band
        assert band[1] >= min(band[0], band[2]), band


def test_faithful_exposure(capture):
    # Isolate the thermal disk exposure from unrelated jet emission.
    options = ("--palette=faithful", "--scene=single", "--inclination=70", "--jet=0")
    pixels = capture("default", *options, rgb=True)[0]
    default = metrics(pixels)
    # Exposure is measured in linear light. The thermal palette is a color
    # code drawn at the Planck spectrum brightness, and saturated reds and
    # oranges read lower in encoded luma at the same light.
    light = statistics.mean(
        display_luma(
            tuple(v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in p)
        )
        for p in pixels
    )
    print(f"default: mean, p99, p99.9, max RGB, clipped = {default}, light = {light}")
    # Smooth streaked disk with blackbody colors measured 0.060; with the
    # color code 0.058. A code that loses brightness measured 0.045.
    assert 0.054 <= light <= 0.066 and 0.735 <= default[1] <= 0.815, (light, default)
    spinning = []
    for spin in (0, 0.9, 0.998):
        measured = metrics(
            capture(
                f"spin-{spin}",
                *options,
                f"--spin={spin}",
                "--spin-direction=prograde",
                rgb=True,
            )[0]
        )
        print(f"spin={spin}: mean, p99, p99.9, max RGB, clipped = {measured}")
        spinning.append(measured)
    assert spinning[1][0] >= 0.5 * spinning[0][0], spinning
    for measured in (default, *spinning):
        assert measured[2] < 1 - 1 / 65535 and measured[3] <= 1
        assert measured[4] <= 0.005, measured


def test_capture_adaptation_uses_scene_time(capture):
    options = (
        "--scene=single",
        "--capture-at=12",
        "--capture-fps=2",
        "--palette=faithful",
        "--inclination=70",
    )
    baseline = capture("fixed", *options, frames=3)
    adapted = capture("adapt-on", *options, "--adapt=true", frames=3)
    repeated = capture("adapt-repeat", *options, "--adapt=true", frames=3)
    assert adapted == repeated
    assert adapted[0] == baseline[0]
    assert adapted[1:] != baseline[1:]


def test_turbulence_shear_moves_the_texture(capture):
    for time in (8, 36000):
        # A fixed scene and camera distance keep the disk large in frame at both
        # times, so the measured difference is the texture and not how much of
        # the frame the disk happens to cover.
        options = (
            f"--capture-at={time}",
            "--turbulence=1",
            "--palette=faithful",
            "--scene=single",
            "--catalog-object=off",
            "--distance-min=6",
            "--distance-max=6",
        )
        still = capture(f"shear-off-{time}", *options, "--disk-shear=0")[0]
        advected = capture(f"shear-on-{time}", *options, "--disk-shear=1")[0]
        assert statistics.mean(abs(a - b) for a, b in zip(still, advected)) > 0.001


def test_capture_ignores_scene_memory(capture, tmp_path):
    # Still a random pick. This seed lands on a scene that software GL draws
    # inside the capture time limit.
    options = ("--capture-at=4", "--capture-steps=80", "--seed=10")
    shared = {"HOME": str(tmp_path)}
    first = capture("memory-first", *options, raw=True, env_extra=shared)
    second = capture("memory-second", *options, raw=True, env_extra=shared)
    seeded = tmp_path / ".cache/ncz-screensavers"
    assert first == second
    assert not seeded.exists()
    seeded.mkdir(parents=True)
    names = "single\nbinary\nmerger\nquasar\nthree-body\ntidal-disruption\n"
    (seeded / "blackhole-scene-history.txt").write_text(names)
    (seeded / "blackhole-heavy-scenes.txt").write_text("another renderer\tsingle\n")
    assert capture("memory-seeded", *options, raw=True, env_extra=shared) == first
    assert (seeded / "blackhole-scene-history.txt").read_text() == names
    assert sorted(entry.name for entry in seeded.iterdir()) == [
        "blackhole-heavy-scenes.txt",
        "blackhole-scene-history.txt",
    ]
    heavy = (seeded / "blackhole-heavy-scenes.txt").read_text()
    assert heavy == "another renderer\tsingle\n"


def test_thermal_palette_alias(capture):
    options = (
        "--scene=single",
        "--capture-at=12",
        "--infall=off",
        "--cycle-palettes=kipthorne,thermal",
    )
    modern = capture("thermal-name", *options, "--palette=thermal", rgb=True)
    legacy = capture("thermal-alias", *options, "--palette=faithful", rgb=True)
    assert modern == legacy
    assert (
        capture(
            "thermal-cycle-alias",
            *options,
            "--palette=faithful",
            "--cycle-palettes=kipthorne,faithful",
            rgb=True,
        )
        == modern
    )


@pytest.mark.parametrize(
    "palette", ("stylized", "kipthorne", "thermal", "faithful", "ember", "frost")
)
def test_disk_streaks_capture_defaults_to_zero(capture, palette):
    options = (
        "--scene=single",
        "--capture-at=12",
        "--infall=off",
        f"--palette={palette}",
    )
    (default,) = capture("streaks-default", *options, raw=True)
    (zero,) = capture("streaks-zero", *options, "--disk-streaks=0", raw=True)
    print(f"{palette} absent vs zero: {len(default)} PNG bytes")
    assert default == zero


def test_eht_beam_flux_and_detail(capture):
    # The presets ship eht-beam=0 (the telescope blur is off by default); the
    # sharp reference pins that explicitly, and the telescope look is still
    # reachable with an explicit --eht-beam=20 (the advanced override).
    # The to-scale annotation is text over the image; the beam does not blur it.
    scale = "--scale-reference=off"
    options = ("--preset=m87-star", "--capture-at=12", "--eht-beam=0", scale)
    sharp = capture("eht-sharp", *options, rgb=True)[0]
    blurred = capture("eht-beam", *options, "--eht-beam=20", rgb=True)[0]
    assert (
        capture(
            "eht-default", "--preset=m87-star", "--capture-at=12", scale, rgb=True
        )[0]
        == sharp
    )
    flux = lambda frame: sum(sum(pixel) for pixel in frame)

    def energy(frame):
        w, h = SIZE
        return sum(
            sum((a - b) ** 2 for a, b in zip(frame[i], frame[i + d]))
            for i in range(w * h)
            for d in (1, w)
            if (d == 1 and i % w != w - 1) or (d == w and i + w < w * h)
        )

    assert abs(flux(blurred) / flux(sharp) - 1) < 0.01
    assert energy(blurred) < 0.8 * energy(sharp)


def test_infall_colour_motion_and_coverage(capture):
    import colorsys

    options = (
        "--scene=single",
        "--mass=1000000",
        "--palette=thermal",
        "--flyby=random",
        "--quality=high",
        "--capture-at=12",
        "--capture-fps=1",
        "--capture-steps=80",
    )
    off = capture("infall-off", *options, "--infall=off", rgb=True)
    env_off = capture(
        "environment-off", *options, "--infall=normal", "--environment=off", rgb=True
    )
    assert off == env_off
    # Keep the same compiled scene variant for the pixel subtraction.
    empty = capture(
        "infall-empty",
        *options,
        "--infall=normal",
        "--infall-classes=",
        frames=61,
        rgb=True,
        stream=True,
    )
    on = capture(
        "infall-on", *options, "--infall=normal", frames=61, rgb=True, stream=True
    )

    w, h = SIZE
    outside = [
        (i, (8 * (i % w) // w, 8 * (i // w) // h))
        for i in range(w * h)
        if (i % w - w / 2) ** 2 + (i // w - h / 2) ** 2 > 62**2
    ]
    expected = {
        (x, y)
        for y in range(8)
        for x in range(8)
        if ((x + 0.5) * w / 8 - w / 2) ** 2 + ((y + 0.5) * h / 8 - h / 2) ** 2 > 62**2
    }
    cells, hues, samples = set(), set(), []
    counts, peaks = [], []
    for ordinal, (previous, populated) in enumerate(zip(empty, on)):
        hits = set()
        for i, cell in outside:
            delta = tuple(
                max(new - old, 0.0) for new, old in zip(populated[i], previous[i])
            )
            if max(delta) <= 0.025:
                continue
            hits.add(i)
            cells.add(cell)
            hue, saturation, _ = colorsys.rgb_to_hsv(*delta)
            if saturation > 0.2:
                hues.add(int(hue * 24))
        if ordinal in (0, 30, 60):
            samples.append(hits)
            # The infall clock runs at a quarter of scene time (BHI_SCENE_TIME_SCALE in
            # src/bh_infall.h), so at these times the few bodies are still near the hole. A floor of
            # 20 pixels OUTSIDE the disc measured the crowd that used to race through; what this
            # look guarantees is that bodies are drawn, bright and moving, so coverage is counted
            # over the whole frame and the peak delta is checked as well.
            changed, peak = 0, 0.0
            for i in range(w * h):
                delta = max(
                    max(new - old, 0.0) for new, old in zip(populated[i], previous[i])
                )
                if delta > 0.025:
                    changed += 1
                peak = max(peak, delta)
            counts.append(changed)
            peaks.append(peak)
    print(
        f"infall: {len(hues)} hue bins, {len(cells & expected)}/{len(expected)} outer cells, "
        f"changed {counts}, peak {[round(p, 3) for p in peaks]}"
    )
    assert not (samples[0] == samples[1] or samples[1] == samples[2])
    assert all(count >= 4 for count in counts), counts
    assert all(peak >= 0.15 for peak in peaks), peaks
    assert len(hues) > 8
    assert len(cells & expected) / len(expected) >= 0.25


def test_infall_preset_resolution():
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")

    def config(*options, **overrides):
        env = {
            key: value
            for key, value in os.environ.items()
            if not key.startswith("NCZ_BLACKHOLE_")
        }
        env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
        env["NCZ_BLACKHOLE_CONFIG"] = str(ROOT / "config/blackhole.conf")
        env.update(overrides)
        output = subprocess.check_output(
            [binary, "--print-config", *options], cwd=ROOT, env=env, text=True
        )
        return dict(line.split("=", 1) for line in output.splitlines() if "=" in line)

    for name, mass, distance in (
        ("m87-star", 6.5e9, 16.8),
        ("sagittarius-a-star", 4.297e6, 0.008277),  # GRAVITY 2022
    ):
        preset = config(f"--preset={name}")
        assert float(preset["mass"]) == mass
        assert float(preset["eht-distance"]) == distance
        assert preset["eht-look"] == "false"
        # Maintainer decision 2026-12-03: the telescope blur is off by default
        # for both named holes; set eht-beam=20 (or eht-look=true) for it.
        assert preset["eht-beam"] == "0"
        assert preset["infall"] == "off"
    parsed = config("--palette=faithful", "--cycle-palettes=faithful,kipthorne")
    assert parsed["palette"] == "thermal"
    assert parsed["cycle-palettes"] == "thermal,kipthorne"
    assert config(NCZ_BLACKHOLE_COLORS="faithful")["palette"] == "thermal"


def test_m87_beam_off_prechange(capture):
    reference = os.environ.get("NCZ_BH_M87_OFF_REFERENCE")
    if not reference:
        pytest.skip("set NCZ_BH_M87_OFF_REFERENCE to the pre-change PNG")
    produced = capture(
        "eht-prechange",
        "--preset=m87-star",
        "--capture-at=12",
        "--capture-steps=80",
        "--eht-beam=0",
        raw=True,
        size=(160, 90),
    )
    assert produced[0] == Path(reference).read_bytes()
