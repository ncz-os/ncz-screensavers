# SPDX-License-Identifier: Apache-2.0
"""The flight camera must see the disk in the plane its shots assume.

The flight plans and shots (edge, look-up, dread, wall, plunge, reveal,
flyby) place the eye assuming the disk normal is world +Z, and the host
pins the disk to +Z while the flight camera is active. The shader takes
the disk normal from u_spin_axis (diskNormalAtTime), so the host must pin
that uniform as well: when only u_disk_axis and u_disk_precess were
pinned, the classic style kept its seeded tilted spin axis and every
"edge" shot looked down onto a face-on disk with no lensed arc.

With the disk pinned, classic and enhanced fly the same shots past a disk
in the same plane. Give the two styles the same palette and tone map, and
remove the other light sources so bright rows measure the disk.
"""

import os
import runpy
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 320, 180
TIMES = (20, 40, 70, 100)
UNAVAILABLE = (
    "surfaceless EGL unavailable",
    "eglInitialize failed",
    "no GLES3 EGL configs",
    "eglCreateContext failed",
    "eglGetPlatformDisplay failed",
    "eglBindAPI failed",
    "eglMakeCurrent failed",
)

_decoder = runpy.run_path(str(ROOT / "tools/bh-evidence/bh-measure.py"))
_read_png = _decoder["read_png"]


def _luma(rgb):
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]


TOL = 0.1
# The smooth disk spreads its light evenly: its dim outer rows carry what
# bright clumps did before, so the footprint is measured at a low cut.
DISK_LUMA = 0.1


def row_share(path):
    """Share of image rows whose central 80% is mostly bright disk."""
    _, _, rows = _read_png(str(path), rgb=True)
    h, w = len(rows), len(rows[0])
    x0, x1 = int(w * 0.1), int(w * 0.9)
    lit = 0
    for y in range(h):
        row = rows[y]
        bright = sum(1 for x in range(x0, x1) if _luma(row[x]) > DISK_LUMA)
        if bright > 0.5 * (x1 - x0):
            lit += 1
    return lit / h


def render(executable, work, style, at, name):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        EGL_PLATFORM="surfaceless",
        NCZ_HARNESS_HEADLESS=f"{WIDTH}x{HEIGHT}",
        NCZ_GPU_CLASS="strong",
        NCZ_BLACKHOLE_QUALITY="full",
        NCZ_BH_SCENE_MEMORY="off",
        MESA_SHADER_CACHE_DIR=str(work),
        NCZ_BLACKHOLE_CONFIG=str(work / "absent.conf"),
        TMPDIR=str(work),
    )
    command = [
        str(executable),
        f"--style={style}",
        "--scene=single",
        "--flightplan=high-pass",
        "--spin=0",
        "--seed=12345",
        f"--capture-at={at}",
        f"--capture-size={WIDTH}x{HEIGHT}",
        "--capture-supersample=1",
        "--catalog-object=off",
        "--telemetry=off",
        "--promo=off",
        "--palette=stylized",
        "--tonemap=classic",
        "--jet=0",
        "--stars=off",
        "--nebula=0",
        "--sky-extras=off",
        "--flight-dust=off",
        "--infall=off",
        "--bloom=0",
        "--fringe=0",
        f"--capture={work / (name + '-%d.png')}",
    ]
    result = subprocess.run(
        command,
        cwd=ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=120,
        check=False,
    )
    if result.returncode and any(m in result.stderr for m in UNAVAILABLE):
        print("software surfaceless GLES unavailable")
        sys.exit(77)
    assert result.returncode == 0, result.stderr
    return work / f"{name}-0.png", result.stderr


def test(executable, work):
    worst = 0.0
    for at in TIMES:
        shares = {}
        for style in ("classic", "enhanced"):
            path, log = render(executable, work, style, at, f"{style}-{at}")
            assert "flightcam=1" in log, (style, at)
            shares[style] = row_share(path)
            assert shares[style] > 0, (style, at, "no bright disk rows")
        diff = abs(shares["classic"] - shares["enhanced"])
        worst = max(worst, diff)
        print(
            f"t={at}: classic={shares['classic']:.3f} "
            f"enhanced={shares['enhanced']:.3f} diff={diff:.3f}"
        )
        assert diff <= TOL, (at, shares)
    print(f"worst difference {worst:.3f} (limit {TOL})")


if __name__ == "__main__":
    import tempfile

    with tempfile.TemporaryDirectory(
        prefix="flight-disk-frame-", dir=sys.argv[2]
    ) as directory:
        test(Path(sys.argv[1]).resolve(), Path(directory))
