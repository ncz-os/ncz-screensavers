#!/usr/bin/env python3
"""Bake the Black Hole body volumes into src/bh_body_volumes.h.

The tidal-disruption scene draws its large fragments as irregular solid bodies:
the shader sphere-traces a signed-distance volume inside each body's bounding
sphere. This script bakes eight such volumes, 40x40x40, 8 bits each:

  0 lumpy asteroid          1 contact binary (two lobes, a waist)
  2 cratered asteroid       3 ridged, elongated asteroid
  4 angular shard           5 split shard (two pieces, a gap)
  6 slab of broken crust    7 planet (near sphere, shallow canyons)

A volume spans the cube [-1,1]^3. The stored value is 128 + 255*d/(2*RANGE),
clamped, where d is the signed distance to the surface in cube units (negative
inside), so 128 is the surface and the field is linear within RANGE of it.

Each shape is built as an implicit function on a 2x supersampled grid, turned
into a true distance field by a chamfer sweep, then box-filtered down. The
output is deterministic: fixed seed, values rounded to 8 bits. The header holds
the bytes as base64 string literals, which the renderer decodes at load time.

Usage:
    python3 tools/bh-body-volumes.py            # rewrite src/bh_body_volumes.h
    python3 tools/bh-body-volumes.py --check    # exit 1 if the header is stale
    python3 tools/bh-body-volumes.py --sheet volumes.png   # middle slices, to look at
"""
import argparse
import base64
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / 'src/bh_body_volumes.h'
N = 40
SS = 2
RANGE = 0.30
SEED = 20261202
NAMES = ('asteroid-lumpy', 'contact-binary', 'asteroid-cratered', 'asteroid-ridged',
         'shard', 'split-shard', 'crust-slab', 'planet')


def grid(n):
    c = (np.arange(n) + 0.5) / n * 2.0 - 1.0
    return np.meshgrid(c, c, c, indexing='ij')


def noise3(rng, n, slope, lo=1.0, hi=12.0):
    """Fractal noise on the grid from a power-law spectrum (not periodic use: the body sits mid-cube)."""
    f = np.fft.fftfreq(n) * n
    kx, ky, kz = np.meshgrid(f, f, f, indexing='ij')
    k = np.sqrt(kx * kx + ky * ky + kz * kz)
    amp = np.where((k >= lo) & (k <= hi), np.maximum(k, 1e-6) ** -slope, 0.0)
    field = np.real(np.fft.ifftn(amp * np.exp(1j * rng.uniform(0, 2 * np.pi, (n, n, n)))))
    field -= field.mean()
    return field / max(np.abs(field).max(), 1e-12)


def smin(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0.0, 1.0)
    return b + (a - b) * h - k * h * (1.0 - h)


def unit(v):
    v = np.asarray(v, dtype=float)
    return v / np.linalg.norm(v)


def shapes(rng, n):
    x, y, z = grid(n)
    r = np.sqrt(x * x + y * y + z * z)
    out = []
    # 0 lumpy asteroid
    out.append(r - 0.58 - 0.20 * noise3(rng, n, 2.2, 1, 6) - 0.05 * noise3(rng, n, 1.4, 4, 14))
    # 1 contact binary
    a = np.sqrt((x + 0.30) ** 2 + (y * 1.15) ** 2 + (z * 1.1) ** 2) - 0.40
    b = np.sqrt((x - 0.36) ** 2 + (y * 1.05 - 0.06) ** 2 + (z * 1.2) ** 2) - 0.30
    out.append(smin(a, b, 0.14) - 0.09 * noise3(rng, n, 2.0, 1, 8))
    # 2 cratered asteroid
    f = r - 0.62 - 0.08 * noise3(rng, n, 2.0, 1, 6)
    for _ in range(9):
        d = unit(rng.normal(size=3))
        rad = rng.uniform(0.16, 0.34)
        c = d * (0.62 + rad * 0.45)
        pit = rad - np.sqrt((x - c[0]) ** 2 + (y - c[1]) ** 2 + (z - c[2]) ** 2)
        f = -smin(-f, -pit, 0.04)                      # carve: max(f, pit), softened
    out.append(f)
    # 3 ridged, elongated
    e = np.sqrt((x / 0.80) ** 2 + (y / 0.46) ** 2 + (z / 0.40) ** 2) - 1.0
    ridge = 1.0 - np.abs(noise3(rng, n, 1.8, 1, 7))
    out.append(e * 0.42 - 0.13 * (ridge - 0.6) - 0.04 * noise3(rng, n, 1.3, 5, 14))
    # 4 angular shard: a sphere cut by random planes
    f = r - 0.80
    for _ in range(9):
        d = unit(rng.normal(size=3) * np.array([1.0, 1.6, 1.9]))
        f = np.maximum(f, x * d[0] + y * d[1] + z * d[2] - rng.uniform(0.22, 0.50))
    out.append(f - 0.025 * noise3(rng, n, 1.5, 3, 12))
    # 5 split shard: the same idea, cleft by a warped gap
    f = r - 0.78
    for _ in range(8):
        d = unit(rng.normal(size=3) * np.array([1.0, 1.4, 1.4]))
        f = np.maximum(f, x * d[0] + y * d[1] + z * d[2] - rng.uniform(0.26, 0.52))
    gap = 0.075 - np.abs(x * 0.86 + y * 0.42 + 0.22 * noise3(rng, n, 2.0, 1, 5) - 0.05)
    out.append(np.maximum(f, gap) - 0.02 * noise3(rng, n, 1.5, 3, 12))
    # 6 slab of broken crust: a piece of a thick shell with a ragged outline
    big = np.sqrt(x * x + y * y + (z + 1.55) ** 2)
    shell = np.abs(big - 1.55) - 0.13
    outline = np.sqrt(x * x + y * y) - 0.66 - 0.20 * noise3(rng, n, 2.0, 1, 5)
    out.append(np.maximum(shell, outline) - 0.03 * noise3(rng, n, 1.4, 4, 14))
    # 7 planet: near sphere, shallow canyons
    canyon = np.clip(0.10 - np.abs(noise3(rng, n, 1.9, 2, 8)), 0.0, 1.0)
    out.append(r - 0.74 + 0.55 * canyon - 0.012 * noise3(rng, n, 1.2, 6, 16))
    return out


def chamfer(inside):
    """Distance in voxels to the nearest voxel of the other kind (26-neighbour chamfer)."""
    big = 1e6
    d = np.where(inside, big, 0.0)
    offsets = [(i, j, k) for i in (-1, 0, 1) for j in (-1, 0, 1) for k in (-1, 0, 1) if (i, j, k) != (0, 0, 0)]
    for _ in range(inside.shape[0]):
        before = d.sum()
        for (i, j, k) in offsets:
            step = (i * i + j * j + k * k) ** 0.5
            shifted = np.roll(d, (i, j, k), axis=(0, 1, 2))
            # rolled-in faces carry no information
            if i:
                shifted[0 if i > 0 else -1, :, :] = big
            if j:
                shifted[:, 0 if j > 0 else -1, :] = big
            if k:
                shifted[:, :, 0 if k > 0 else -1] = big
            d = np.minimum(d, shifted + step)
        if d.sum() == before:
            break
    return d


def bake():
    rng = np.random.default_rng(SEED)
    n = N * SS
    volumes = []
    for f in shapes(rng, n):
        inside = f < 0.0
        # keep the body off the cube faces so the bounding sphere holds it
        x, y, z = grid(n)
        inside &= (x * x + y * y + z * z) < 0.95 ** 2
        signed = (chamfer(~inside) - 0.5) - (chamfer(inside) - 0.5)   # voxels, negative inside
        signed = signed.reshape(N, SS, N, SS, N, SS).mean(axis=(1, 3, 5)) * (2.0 / n)
        volumes.append(np.clip(np.rint(128.0 + 255.0 * signed / (2.0 * RANGE)), 0, 255).astype(np.uint8))
    return volumes


def render_header(volumes):
    lines = [
        '/* Generated by tools/bh-body-volumes.py; do not edit by hand. */',
        '#ifndef BH_BODY_VOLUMES_H',
        '#define BH_BODY_VOLUMES_H',
        '',
        '/* Signed-distance volumes for the solid bodies of the tidal-disruption scene.',
        ' * Each spans [-1,1]^3; value 128 is the surface, linear within BH_BODY_VOLUME_RANGE',
        ' * (cube units) either side, negative distance (below 128) inside. Base64, x fastest. */',
        f'#define BH_BODY_VOLUMES {len(volumes)}',
        f'#define BH_BODY_VOLUME_SIZE {N}',
        f'#define BH_BODY_VOLUME_RANGE {RANGE:.2f}f',
        f'/* shapes: {", ".join(f"{i} {n}" for i, n in enumerate(NAMES))} */',
        'static const char *const bh_body_volumes_b64[BH_BODY_VOLUMES] = {',
    ]
    for v in volumes:
        # store with x fastest, then y, then z (the order glTexImage3D reads)
        text = base64.b64encode(np.transpose(v, (2, 1, 0)).tobytes()).decode('ascii')
        for start in range(0, len(text), 100):
            lines.append(' "' + text[start:start + 100] + '"')
        lines.append(' ,')
    lines += ['};', '', '#endif', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true', help='exit 1 if the committed header differs')
    parser.add_argument('--sheet', type=Path, help='also write the middle slices as a PNG (needs Pillow)')
    args = parser.parse_args()
    volumes = bake()
    text = render_header(volumes)
    if args.sheet:
        from PIL import Image
        row1 = np.hstack([v[:, :, N // 2] for v in volumes])
        row2 = np.hstack([v[:, N // 2, :] for v in volumes])
        Image.fromarray(np.vstack([row1, row2])).resize((N * len(volumes) * 3, N * 6), Image.NEAREST).save(args.sheet)
    if args.check:
        if not HEADER.is_file() or HEADER.read_text() != text:
            print(f'{HEADER} is stale: run tools/bh-body-volumes.py', file=sys.stderr)
            return 1
        return 0
    HEADER.write_text(text)
    print(f'wrote {HEADER} ({len(text)} bytes, {len(volumes)} volumes of {N}^3)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
