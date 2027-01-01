# SPDX-License-Identifier: Apache-2.0
"""Production shader checks on surfaceless software GLES."""
import os
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 320, 240
UNAVAILABLE = (
    "surfaceless EGL unavailable", "eglInitialize failed",
    "no GLES3 EGL configs", "eglCreateContext failed",
    "eglGetPlatformDisplay failed", "eglBindAPI failed", "eglMakeCurrent failed",
)


def shadow(path):
    decoder = runpy.run_path(str(ROOT / "tools/bh-evidence/bh-measure.py"))
    width, height, rows = decoder["read_png"](path, rgb=True)
    assert (width, height) == (WIDTH, HEIGHT)
    pixels = [(x, y) for y, row in enumerate(rows)
              for x, rgb in enumerate(row) if rgb[2] < 16 / 255]
    assert 800 < len(pixels) < 1500, len(pixels)
    xx, yy = zip(*pixels)
    return sum(xx) / len(xx), (max(xx) - min(xx) + 1) / (max(yy) - min(yy) + 1)


def _lum(rgb):
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]


def disk_ratio(path):
    """Right/left mean luminance of the whole frame: the Doppler asymmetry.

    The shadow is dark and contributes almost nothing to either mean, so no
    mask is needed (a blue-channel mask would swallow the red thermal disk).
    """
    decoder = runpy.run_path(str(ROOT / "tools/bh-evidence/bh-measure.py"))
    _, _, rows = decoder["read_png"](path, rgb=True)
    height = len(rows)
    width = len(rows[0])
    cx = width / 2
    left = sum(_lum(rgb) for row in rows for x, rgb in enumerate(row) if x < cx)
    right = sum(_lum(rgb) for row in rows for x, rgb in enumerate(row) if x >= cx)
    left_mean = left / (height * cx)
    right_mean = right / (height * (width - cx))
    # A black half means the disk did not render at all; fail loudly instead
    # of dividing by zero (the ratio would be meaningless either way).
    assert left_mean > 0, "left half is black: no disk emission"
    return right_mean / left_mean


def disk_difference(a, b):
    """Mean absolute luminance difference over the emitting disk region
    (pixels bright in either frame), where Kerr transport must show up."""
    decoder = runpy.run_path(str(ROOT / "tools/bh-evidence/bh-measure.py"))
    _, _, ra = decoder["read_png"](a, rgb=True)
    _, _, rb = decoder["read_png"](b, rgb=True)
    total = 0.0
    n = 0
    for rowa, rowb in zip(ra, rb):
        for pa, pb in zip(rowa, rowb):
            la, lb = _lum(pa), _lum(pb)
            if max(la, lb) > 0.02:
                total += abs(la - lb)
                n += 1
    assert n
    return total / n


def test(executable, work):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE="1", NCZ_ALLOW_SOFTWARE="1", EGL_PLATFORM="surfaceless",
               NCZ_HARNESS_HEADLESS=f"{WIDTH}x{HEIGHT}", MESA_SHADER_CACHE_DIR=str(work),
               NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"), TMPDIR=str(work))

    def render(name, spin, mode, gpu="mid", extra=(), frames=1, at=2, env_extra=None):
        path = work / f"{name}-0.png"
        command = [
            str(executable), f"--capture={work / (name + '-%d.png')}",
            f"--capture-frames={frames}", f"--capture-at={at}", f"--capture-size={WIDTH}x{HEIGHT}",
            "--capture-supersample=1", "--scene=single", "--catalog-object=off", "--flyby=orbit", "--disk-inclination=90",
            "--disk-position-angle=0", "--distance-min=16", "--distance-max=16",
            "--mass=off", "--infall=off", "--seed=42", "--randomize=off", "--no-telemetry",
            "--jet=0", "--palette=slingshot", "--disk-emission=0", "--flightcam=off",
            "--spin-direction=prograde", "--exposure=4", "--nebula=0", "--star-density=0",
            "--bloom=0", "--fringe=0", "--promo=off", "--facts=off", f"--kerr={mode}", *extra,
        ]
        if spin is not None:
            command.append(f"--spin={spin}")
        result = subprocess.run(command, cwd=ROOT,
                                env=dict(env, NCZ_GPU_CLASS=gpu, **(env_extra or {})),
                                capture_output=True, text=True, timeout=90)
        if result.returncode and any(msg in result.stderr for msg in UNAVAILABLE):
            print("software surfaceless GLES unavailable")
            sys.exit(77)
        assert result.returncode == 0, result.stderr
        assert "blackhole shader=vendor/blackhole/blackhole.frag" in result.stderr
        return path, result.stderr

    zero, zero_log = render("zero", 0, "on")
    zero_off, _ = render("zero-off", 0, "off")
    legacy, _ = render("legacy", .998, "off")
    kerr, log = render("kerr", .998, "on", gpu="weak")
    assert "Kerr bake" not in zero_log
    assert zero.read_bytes() == zero_off.read_bytes() == legacy.read_bytes()
    assert "blackhole Kerr bake " in log and "i=90.00 deg" in log, log
    assert kerr.read_bytes() != legacy.read_bytes()

    # Alpha increases along azimuth, which points screen-left in this shot.
    old_x, old_ratio = shadow(legacy)
    kerr_x, kerr_ratio = shadow(kerr)
    print(f"shadow x {old_x:.2f} -> {kerr_x:.2f}, aspect {old_ratio:.3f} -> {kerr_ratio:.3f}")
    assert .97 <= old_ratio <= 1.03
    assert kerr_ratio < .94 and old_x - kerr_x > 5

    auto_weak, log = render("weak-auto", .998, "auto", gpu="weak")
    off_weak, off_log = render("weak-off", .998, "off", gpu="weak")
    assert "Kerr bake" not in log + off_log
    assert auto_weak.read_bytes() == off_weak.read_bytes()
    auto_strong, log = render("strong-auto", .998, "auto", gpu="strong")
    assert "blackhole Kerr bake " in log and shadow(auto_strong)[1] < .94

    volume, log = render("volume", .998, "on", extra=("--synchrotron",))
    volume_off, _ = render("volume-off", .998, "off", extra=("--synchrotron",))
    assert "Kerr unavailable" in log and "Kerr bake" not in log
    assert volume.read_bytes() == volume_off.read_bytes()

    sweep_flags = ("--flyby=sweep", "--sweep-range=60", "--duration=8",
                   "--disk-inclination=-1", "--spin-axis-inclination=20",
                   "--capture-fps=1")
    _, log = render("sweep", .998, "on", extra=sweep_flags, frames=4)
    # Frames at 2 and 4 seconds bake new geometry. At 3 seconds the
    # previous atlas is stale and the rate limit keeps the legacy path.
    assert log.count("blackhole Kerr bake ") == 2, log
    at_three, _ = render("sweep-off", .998, "off", extra=sweep_flags, at=3)
    assert (work / "sweep-1.png").read_bytes() == at_three.read_bytes()

    # Emission-on disk path. With --disk-emission=0 nothing exercised the
    # shader's g-factor, orbital direction or hit selection under Kerr; two
    # sign mutations stayed green. Prograde and retrograde must brighten
    # opposite halves, and Kerr-on must differ from Kerr-off in the disk
    # region (spin 0.9, inclination 75, orbit flyby, thermal palette).
    # --folded-disk=off pins the plain thin disk: the default folded disc
    # adds an azimuthally asymmetric emission whose brightness swamps the
    # Doppler beaming asymmetry this check measures. The fold is on by
    # default and is not gated off on weak GPUs, so a software-GL run would
    # otherwise render it and the prograde/retrograde halves come out near
    # equal.
    disk_flags = (
        "--disk-emission=1", "--palette=thermal", "--disk-inclination=75",
        "--exposure=1", "--folded-disk=off"
    )
    pro, pro_log = render("disk-pro", .9, "on",
                          extra=disk_flags + ("--spin-direction=prograde",))
    retro, retro_log = render("disk-retro", .9, "on",
                              extra=disk_flags + ("--spin-direction=retrograde",))
    disk_off, _ = render("disk-off", .9, "off",
                         extra=disk_flags + ("--spin-direction=prograde",))
    assert "blackhole Kerr bake " in pro_log and "i=75.00 deg" in pro_log, pro_log
    assert "blackhole Kerr bake " in retro_log, retro_log
    ratio_pro = disk_ratio(pro)
    ratio_retro = disk_ratio(retro)
    print(f"disk R/L prograde {ratio_pro:.2f}, retrograde {ratio_retro:.2f}")
    # Measured about 38 prograde and 0.14 retrograde on software GLES (the
    # brief's reference hosts measured about 11 and 0.17); the bounds leave
    # room for driver rounding, but a flipped g-factor or orbit sign lands
    # on the opposite side of 1 and fails.
    assert ratio_pro > 4.0, ratio_pro
    assert ratio_retro < 0.5, ratio_retro
    difference = disk_difference(pro, disk_off)
    print(f"disk Kerr-on vs Kerr-off mean |dL| {difference:.4f}")
    assert difference > 0.05, difference

    # Exercise Kerr transport and fallback in the emitting hybrid palettes.
    # The critical curve is visible through the lensed disk and sky, so this
    # compares actual transport with the same thin disk on both paths.
    for preset in ("ember", "frost"):
        flags = (
            f"--preset={preset}", f"--palette={preset}",
            "--disk-emission=1", "--folded-disk=off"
        )
        hybrid, log = render(f"{preset}-kerr", None, "on", extra=flags)
        assert "blackhole Kerr bake " in log, log
        legacy_hybrid, log = render(f"{preset}-legacy", None, "off", extra=flags)
        assert "Kerr bake" not in log, log
        difference = disk_difference(hybrid, legacy_hybrid)
        print(f"{preset} disk Kerr-on vs Kerr-off mean |dL| {difference:.4f}")
        assert difference > 0.05, (preset, difference)

        outline_flags = (f"--preset={preset}", "--palette=slingshot", "--disk-emission=0")
        circular, _ = render(f"{preset}-circular", None, "off", extra=outline_flags)
        bent, _ = render(f"{preset}-bent", None, "on", extra=outline_flags)
        circular_x, _ = shadow(circular)
        bent_x, _ = shadow(bent)
        assert circular_x - bent_x > 1., (preset, circular_x, bent_x)

    # Forced timeout exercises the documented fallback: the diagnostic
    # expires the bake before the first row, both attempts fail without the
    # 8 s backoff, Kerr is disabled for the launch, and the frame is the
    # Schwarzschild image byte for byte.
    timeout, timeout_log = render("timeout", .998, "on", frames=2,
                                  env_extra={"NCZ_BH_KERR_FORCE_TIMEOUT": "0"})
    assert timeout_log.count("Kerr bake unavailable") == 2, timeout_log
    assert "Kerr disabled for this launch" in timeout_log, timeout_log
    timeout_off, _ = render("timeout-off", .998, "off", frames=2)
    assert (work / "timeout-1.png").read_bytes() == (work / "timeout-off-1.png").read_bytes()



if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="kerr-render-", dir=sys.argv[2]) as directory:
        test(Path(sys.argv[1]).resolve(), Path(directory))
