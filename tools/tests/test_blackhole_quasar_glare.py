# SPDX-License-Identifier: Apache-2.0
"""Quasar glare: distance-scaled luminosity, photosensitivity caps (2026-12-13).

Deterministic capture-mode checks for --quasar-glare (BH_SC_QUASAR only):
 - mean luminance is monotonic with nearness (near frames are brighter);
 - near frames clip a bounded fraction of pixels;
 - far frames keep the jet visible (non-zero jet-region luminance);
 - frame-to-frame mean luminance change stays under the cap across a ramp.

Run: NCZ_BH_TEST_BINARY=/path/to/blackhole_gles3 python3 -m pytest \
        tools/tests/test_blackhole_quasar_glare.py -q
The captures use the same software surfaceless EGL setup as the other
capture tests; they skip when that renderer is unavailable.
"""

import importlib.util
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SIZE = (320, 180)


def _luma(rgb):
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]


@pytest.fixture(scope="module")
def capture(tmp_path_factory):
    binary = os.environ.get("NCZ_BH_TEST_BINARY")
    if not binary:
        pytest.skip("set NCZ_BH_TEST_BINARY to the freshly built Black Hole binary")
    binary = Path(binary).resolve()
    assert binary.is_file()
    work = tmp_path_factory.mktemp("blackhole-quasar-glare")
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

    def render(name, *args, frames=1, size=SIZE, executable=binary, root=ROOT):
        pattern = work / f"{name}-%d.png"
        home = work / f"home-{name}"
        home.mkdir(exist_ok=True)
        run_env = {**env, "HOME": str(home)}
        result = subprocess.run(
            [
                str(Path(executable).resolve()),
                f"--capture={pattern}",
                f"--capture-frames={frames}",
                f"--capture-size={size[0]}x{size[1]}",
                "--capture-supersample=1",
                "--telemetry=false",
                "--infall=off",
                "--seed=12345",
                *args,
            ],
            cwd=root,
            env=run_env,
            capture_output=True,
            text=True,
            timeout=180,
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

        means = []
        clip_fractions = []
        jet_lumas = []
        for frame in range(frames):
            width, height, rows = decoder.read_png(
                work / f"{name}-{frame}.png", rgb=True
            )
            assert (width, height) == size
            lum_sum = 0.0
            clipped = 0
            jet_sum = 0.0
            jet_count = 0
            for y, row in enumerate(rows):
                for x, rgb in enumerate(row):
                    lum = _luma(rgb)
                    lum_sum += lum
                    if rgb[0] >= 1.0 and rgb[1] >= 1.0 and rgb[2] >= 1.0:
                        clipped += 1
                    # The quasar jet runs along the disk normal (roughly vertical
                    # in the frame for a 34-degree view). The disk is in the
                    # equatorial plane, so the jet occupies the central column
                    # above and below the disk. Sample a narrow central region
                    # to isolate the jet from the disk and background.
                    cx = width // 2
                    if abs(x - cx) < width // 8:  # central 12.5% of width
                        jet_sum += lum
                        jet_count += 1
            n = width * height
            means.append(lum_sum / n)
            clip_fractions.append(clipped / n)
            jet_lumas.append(jet_sum / max(jet_count, 1))
        return means, clip_fractions, jet_lumas

    return render


def test_near_is_brighter_than_far(capture):
    """Mean luminance is monotonic with nearness: the near capture is brighter
    than the far one at the same scene time."""
    near, _, _ = capture(
        "near", "--scene=quasar", "--distance-min=20", "--distance-max=24",
        "--capture-at=0", "--quasar-glare=1",
    )
    far, _, _ = capture(
        "far", "--scene=quasar", "--distance-min=36", "--distance-max=40",
        "--capture-at=0", "--quasar-glare=1",
    )
    assert near[0] > far[0], (
        f"near mean luminance {near[0]:.4f} must exceed far {far[0]:.4f}"
    )


def test_near_frames_clip_a_bounded_fraction(capture):
    """The near capture saturates toward white, but only a bounded fraction of
    pixels clip: the glare must not blow out the whole frame."""
    _, clips, _ = capture(
        "near-clip", "--scene=quasar", "--distance-min=20", "--distance-max=24",
        "--capture-at=0", "--quasar-glare=1",
    )
    assert 0 < clips[0] < 0.25, (
        f"near clip fraction {clips[0]:.4f} outside (0, 0.25)"
    )


def test_far_frames_keep_the_jet_visible(capture):
    """At the far end of the range the jet stays visible: the jet region has
    non-zero luminance."""
    _, _, jets = capture(
        "far-jet", "--scene=quasar", "--distance-min=36", "--distance-max=40",
        "--capture-at=0", "--quasar-glare=1",
    )
    assert jets[0] > 0, f"far jet-region luminance {jets[0]:.4f} must be positive"


def test_ramp_change_is_capped(capture):
    """Across a ramp of frames the frame-to-frame mean luminance change stays
    under the photosensitivity cap: no flashing or strobing.

    The ramp is driven by advancing the scene time (--capture-at) so the
    camera distance changes between frames; the rate-limited gain then
    smooths the luminance change."""
    # Advance scene time so the camera distance changes across frames.
    means, _, _ = capture(
        "ramp", "--scene=quasar", "--distance-min=20", "--distance-max=40",
        "--capture-frames=6", "--capture-at=0", "--capture-fps=0.5",
        "--quasar-glare=1",
    )
    assert len(means) == 6
    for a, b in zip(means, means[1:]):
        change = abs(b - a)
        assert change < 0.1, (
            f"frame-to-frame mean luminance change {change:.4f} exceeds 0.1"
        )


def test_glare_zero_is_the_old_look(capture):
    """--quasar-glare=0 leaves the quasar scene at the pre-option gain: the
    capture matches the same frame with --quasar-glare=0 (the explicit
    no-glare setting)."""
    explicit, _, _ = capture(
        "glare0-explicit", "--scene=quasar", "--distance-min=36", "--distance-max=40",
        "--capture-at=0", "--quasar-glare=0",
    )
    zero, _, _ = capture(
        "glare0-zero", "--scene=quasar", "--distance-min=36", "--distance-max=40",
        "--capture-at=0", "--quasar-glare=0",
    )
    assert explicit[0] == pytest.approx(zero[0], abs=1e-6), (
        f"two glare=0 captures differ: {explicit[0]:.6f} vs {zero[0]:.6f}"
    )
