#!/usr/bin/env python3
"""Swirl metric: how much the disk texture is combed along one direction.

The disk option ``disk-swirl`` replaces the combed, near-concentric orbital
streaks with spiral filaments. A circle sampled around the frame centre cannot
measure that: at the golden harness geometry the disk is tilted and partly
outside the frame, so such a circle crosses the shadow and the sky and its
luminance variance is the same with and without the option (the first version
of this tool measured CV 0.97 for the baseline and 0.96 for the swirl).

This tool measures the texture itself, inside the disk only. It builds the
gradient structure tensor of the luminance, averages it over a small window and
takes the coherence ``sqrt((jxx-jyy)^2 + 4 jxy^2) / (jxx + jyy)`` per pixel:
1.0 when the local texture runs along one direction (combed streaks), lower
when the filaments bend and cross. The disk mask is every pixel that is bright
and blue-dominant (the stylized palette used by the golden harness), eroded so
the shadow edge and the photon ring do not count.

A second measure covers the arms. The swirl is drawn as bright spiral arms of
fine strands with dark lanes between them, and strands are locally as combed as
the flat disk, so coherence alone does not see them. The arm contrast is the
coefficient of variation of the luminance over the disk footprint (the disk mask
grown by ARM_WINDOW pixels, so the dark lanes between the arms are inside it):
low for an evenly lit disk, high when arms and lanes alternate.

Gate (measured on 320x180 llvmpipe frames: arm contrast 0.46 for the flat disk,
0.60 for the swirl reference; 0.52 for the earlier, flatter swirl, which this
gate rejects):

  * baseline (--disk-swirl=0): coherence at least BASE_MIN (0.75): the disk shows
    the combed texture, so the comparison means something
  * swirl (--disk-swirl=1):    coherence at least COH_DROP (0.03) below the baseline,
    or arm contrast at least ARM_RISE (0.10) above the baseline

The frame size does not matter. The azimuthal luminance CV of the first version
is still printed with --cv for reference, but it is not a gate.

Usage:
    python3 tools/bh-swirl-metric.py --baseline BASE.png --swirl SWIRL.png
    python3 tools/bh-swirl-metric.py --show IMAGE.png [--cv]

Exit status: 0 when every gate holds, 1 otherwise.
"""

import argparse
import math
import sys
from pathlib import Path

try:
    import numpy as np
    from PIL import Image
except ImportError as exc:
    raise SystemExit(f"Pillow and numpy are required: {exc}") from exc

#: Rec. 709 luminance weights (the same family the shader uses at the palette mixing sites).
WEIGHTS = (0.2126, 0.7152, 0.0722)
#: Disk mask: luminance floor and blue channel floor (stylized palette).
MASK_LUMA = 0.18
MASK_BLUE = 0.50
#: Gate thresholds (see module docstring and docs/BLACKHOLE-TESTING.md).
BASE_MIN = 0.75
COH_DROP = 0.03
#: Arm contrast: growth of the disk mask (pixels), mask share that counts as footprint, required rise.
ARM_WINDOW = 31
ARM_SHARE = 0.10
ARM_RISE = 0.10
#: Structure tensor window (pixels) and mask erosion (pixels).
WINDOW = 9
ERODE = 7
#: Pixels whose gradient energy is below this carry no texture and are skipped.
MIN_ENERGY = 2e-6


def _box(x, size):
    """Mean over a size x size window (edge replicated)."""
    pad = size // 2
    padded = np.pad(x, pad, mode="edge")
    csum = padded.cumsum(axis=0).cumsum(axis=1)
    csum = np.pad(csum, ((1, 0), (1, 0)))
    h, w = x.shape
    total = csum[size:size + h, size:size + w] - csum[:h, size:size + w] \
        - csum[size:size + h, :w] + csum[:h, :w]
    return total / (size * size)


def load(path):
    with Image.open(path) as image:
        rgb = np.asarray(image.convert("RGB"), dtype=np.float64) / 255.0
    luma = WEIGHTS[0] * rgb[..., 0] + WEIGHTS[1] * rgb[..., 1] + WEIGHTS[2] * rgb[..., 2]
    return rgb, luma


def disk_mask(rgb, luma):
    mask = (luma > MASK_LUMA) & (rgb[..., 2] > MASK_BLUE)
    # erode: a pixel stays only when its whole ERODE x ERODE neighbourhood is disk
    return _box(mask.astype(np.float64), ERODE) > 0.999


def coherence(path):
    """Return (mean coherence inside the disk, number of pixels used)."""
    rgb, luma = load(path)
    smooth = _box(luma, 3)
    gy, gx = np.gradient(smooth)
    jxx, jyy, jxy = _box(gx * gx, WINDOW), _box(gy * gy, WINDOW), _box(gx * gy, WINDOW)
    energy = jxx + jyy
    used = disk_mask(rgb, luma) & (energy > MIN_ENERGY)
    if not used.any():
        return float("nan"), 0
    coh = np.sqrt((jxx - jyy) ** 2 + 4.0 * jxy ** 2) / (energy + 1e-12)
    return float(coh[used].mean()), int(used.sum())


def arm_contrast(path):
    """Return the luminance coefficient of variation over the disk footprint (dark lanes included)."""
    rgb, luma = load(path)
    mask = (luma > MASK_LUMA) & (rgb[..., 2] > MASK_BLUE)
    footprint = _box(mask.astype(np.float64), ARM_WINDOW) > ARM_SHARE
    if not footprint.any():
        return float("nan")
    values = luma[footprint]
    return float(values.std() / max(values.mean(), 1e-9))


def swirl_passes(base, swirl, base_arms, swirl_arms):
    """The swirl gate: less combed than the baseline, or clearly more contrast between arms and lanes."""
    return swirl <= base - COH_DROP or swirl_arms >= base_arms + ARM_RISE


def azimuthal_cv(path, rho=0.5, points=64, shadow_px=42.0, disk_outer=12.0):
    """The first version's measure, for reference only (not a gate)."""
    with Image.open(path) as image:
        image = image.convert("RGB")
    cx, cy = image.width // 2, image.height // 2
    radius = shadow_px + (disk_outer - 3.0) * rho * (shadow_px / 3.0)
    values = []
    for i in range(points):
        a = 2.0 * math.pi * i / points
        x, y = int(round(cx + radius * math.cos(a))), int(round(cy + radius * math.sin(a)))
        if 0 <= x < image.width and 0 <= y < image.height:
            r, g, b = image.getpixel((x, y))
            values.append((WEIGHTS[0] * r + WEIGHTS[1] * g + WEIGHTS[2] * b) / 255.0)
    if not values or sum(values) == 0:
        return float("nan")
    mu = sum(values) / len(values)
    return (sum((v - mu) ** 2 for v in values) / len(values)) ** 0.5 / mu


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--baseline", type=Path, help="rendered frame with --disk-swirl=0")
    parser.add_argument("--swirl", type=Path, help="rendered frame with --disk-swirl=1")
    parser.add_argument("--show", type=Path, help="show the metrics of one frame only")
    parser.add_argument("--cv", action="store_true", help="also print the first version's azimuthal CV (not a gate)")
    args = parser.parse_args()

    if args.show:
        c, n = coherence(args.show)
        print(f"{args.show.name}: coherence={c:.4f} (disk pixels={n})")
        if args.cv:
            print(f"{args.show.name}: azimuthal CV(rho=0.5)={azimuthal_cv(args.show):.4f} (reference only)")
        return 0
    if not args.baseline or not args.swirl:
        parser.error("need --baseline and --swirl (or --show)")

    base, nb = coherence(args.baseline)
    swirl, ns = coherence(args.swirl)
    print(f"baseline coherence={base:.4f} (disk pixels={nb})")
    print(f"swirl    coherence={swirl:.4f} (disk pixels={ns})")
    base_arms, swirl_arms = arm_contrast(args.baseline), arm_contrast(args.swirl)
    print(f"baseline arm contrast={base_arms:.4f}, swirl arm contrast={swirl_arms:.4f}")
    if args.cv:
        print(f"baseline azimuthal CV={azimuthal_cv(args.baseline):.4f}, swirl={azimuthal_cv(args.swirl):.4f} (reference only)")
    print()
    failures = []
    ok_b = nb > 0 and base >= BASE_MIN
    ok_s = ns > 0 and swirl_passes(base, swirl, base_arms, swirl_arms)
    print(f"gate: baseline coherence {base:.4f} >= {BASE_MIN}  -> {'PASS' if ok_b else 'FAIL'}")
    print(f"gate: swirl coherence {swirl:.4f} <= baseline - {COH_DROP} ({base - COH_DROP:.4f}) "
          f"or arm contrast {swirl_arms:.4f} >= baseline + {ARM_RISE} ({base_arms + ARM_RISE:.4f})  -> {'PASS' if ok_s else 'FAIL'}")
    if not ok_b:
        failures.append("baseline disk texture is not combed enough to compare")
    if not ok_s:
        failures.append("swirl is neither less combed nor more contrasted than the baseline")
    if failures:
        print("METRIC FAIL: " + "; ".join(failures))
        return 1
    print("METRIC PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
