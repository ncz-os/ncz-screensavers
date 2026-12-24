#!/usr/bin/env python3
"""Galaxy-zoom proof capture: per-type contact sheet + nucleus zoom timeline.

Renders the galaxy-zoom scene headlessly at a fixed seed with the galaxy type
(or nucleus object) pinned, and assembles before/after contact sheets. The PNGs
are proof artifacts written to --out (never committed). The numeric colour and
nucleus-structure checks live in tools/tests/test_blackhole_galaxy_colors.py.

  python3 tools/bh-galaxy-proof.py \
      --before build-before/blackhole_gles3 --after build/blackhole_gles3 \
      --out .scratch/proof

--smoke renders a two-type sheet at low resolution for the meson smoke test.
"""
import argparse
import os
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
TYPES = ['spiral', 'flocculent', 'barred', 'lenticular', 'elliptical',
         'irregular', 'ring', 'edge-on', 'interacting']
SEED = 12345
ZOOM_TIMES = list(range(5, 100, 10))  # 5,15,...,95
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
FONT_B = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'


def headless_env(size):
    env = dict(os.environ)
    env.update({
        'LIBGL_ALWAYS_SOFTWARE': '1', 'NCZ_ALLOW_SOFTWARE': '1',
        'EGL_PLATFORM': 'surfaceless', 'NCZ_HARNESS_HEADLESS': f'{size}x{size}',
        'NCZ_BH_SCENE_MEMORY': 'off', 'NCZ_GPU_CLASS': 'strong',
        # The mandated proof quality: full forces every effect on even when
        # GL_RENDERER is llvmpipe (auto would class the software renderer as
        # lite and drop the disk swirl, TAA and fragment detail).
        'NCZ_BLACKHOLE_QUALITY': 'full',
        # Keep the Mesa program cache: captures repeat the same shaders with
        # different uniforms, so caching compiled programs makes the sheet
        # render in minutes instead of recompiling per frame. Visual proof does
        # not need compile determinism (the numeric tests disable the cache).
        'MESA_SHADER_CACHE_DISABLE': 'false',
    })
    return env


def capture(binary, png, size, steps, samples, t, extra, cwd):
    # Shared capture CLI across the before/after builds: capture-at time,
    # capture-size, capture-supersample (N x N), capture-steps (>= 80).
    cmd = [str(binary), '--scene=galaxy-zoom', f'--seed={SEED}',
           f'--capture-at={t}', '--capture-frames=1',
           f'--capture-size={size}x{size}', f'--capture-supersample={samples}',
           f'--capture-steps={steps}', f'--capture={png}'] + extra
    r = subprocess.run(cmd, cwd=cwd, env=headless_env(size),
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=900)
    if r.returncode != 0 or not Path(png).exists():
        sys.stderr.write(r.stderr.decode('utf8', 'replace')[-2000:] + '\n')
        raise SystemExit(f'capture failed: {binary} t={t} {extra}')
    return Image.open(png).convert('RGB')


def _font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except OSError:
        return ImageFont.load_default()


def sheet(grid, row_labels, col_labels, path, cell=256, title=''):
    """grid[r][c] is a PIL image; assemble a labelled contact sheet."""
    pad, lab_w, head_h = 6, 150, 30
    title_h = 34 if title else 0
    nr, nc = len(grid), len(grid[0])
    W = lab_w + nc * (cell + pad) + pad
    H = title_h + head_h + nr * (cell + pad) + pad
    canvas = Image.new('RGB', (W, H), (12, 12, 16))
    d = ImageDraw.Draw(canvas)
    f = _font(FONT, 15)
    fb = _font(FONT_B, 16)
    ft = _font(FONT_B, 19)
    if title:
        d.text((pad, 6), title, font=ft, fill=(235, 235, 235))
    for c, lab in enumerate(col_labels):
        x = lab_w + c * (cell + pad)
        d.text((x + 4, title_h + 6), lab, font=fb, fill=(200, 210, 255))
    for r, row in enumerate(grid):
        y = title_h + head_h + r * (cell + pad)
        d.text((pad, y + cell // 2 - 8), row_labels[r], font=f, fill=(235, 235, 235))
        for c, im in enumerate(row):
            x = lab_w + c * (cell + pad)
            canvas.paste(im.resize((cell, cell)), (x, y))
    canvas.save(path)
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--before', required=True)
    ap.add_argument('--after', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--size', type=int, default=160)
    ap.add_argument('--steps', type=int, default=90)
    ap.add_argument('--samples', type=int, default=1)
    ap.add_argument('--only', choices=['types', 'zoom', 'all'], default='all')
    ap.add_argument('--smoke', action='store_true')
    ap.add_argument('--before-cwd', default=str(ROOT),
                    help='source tree the before binary reads its runtime shader from')
    ap.add_argument('--after-cwd', default=str(ROOT))
    ap.add_argument('--palette', default='kipthorne',
                    help='colour-preserving palette so the bake colour/structure reads')
    a = ap.parse_args()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    tmp = out / 'frames'
    tmp.mkdir(exist_ok=True)
    size, steps, samples = a.size, a.steps, a.samples
    types = TYPES[:2] if a.smoke else TYPES
    pal = [f'--palette={a.palette}']
    written = []
    bcwd = str((ROOT / a.before_cwd).resolve()) if not Path(a.before_cwd).is_absolute() else a.before_cwd
    acwd = str((ROOT / a.after_cwd).resolve()) if not Path(a.after_cwd).is_absolute() else a.after_cwd
    binaries = (('before', str(Path(a.before).resolve()), bcwd),
                ('after', str(Path(a.after).resolve()), acwd))

    if a.only in ('types', 'all'):
        grid, labels = [], []
        for ty in types:
            row = []
            for tag, binary, cwd in binaries:
                png = tmp / f'type_{ty}_{tag}.png'
                row.append(capture(binary, png, size, steps, samples, 30,
                                   ['--galaxy-object=auto', f'--galaxy-type={ty}'] + pal, cwd))
            grid.append(row)
            labels.append(ty)
        written.append(sheet(grid, labels, ['before', 'after'],
                             out / 'galaxy-types-before-after.png', cell=size,
                             title='Nine galaxy types, seed 12345, t=30'))

    if a.only in ('zoom', 'all') and not a.smoke:
        grid, labels = [], []
        for obj in ('sgra', 'm87'):
            for tag, binary, cwd in binaries:
                row = []
                for t in ZOOM_TIMES:
                    png = tmp / f'zoom_{obj}_{tag}_{t}.png'
                    row.append(capture(binary, png, size, steps, samples, t,
                                       [f'--galaxy-object={obj}'] + pal, cwd))
                grid.append(row)
                labels.append(f'{obj} {tag}')
        written.append(sheet(grid, labels, [f't={t}' for t in ZOOM_TIMES],
                             out / 'galaxy-nucleus-zoom-before-after.png', cell=size,
                             title='Nucleus zoom: Sgr A* (rows 1-2), M87* (rows 3-4), before/after'))

    for w in written:
        print(w)


if __name__ == '__main__':
    main()