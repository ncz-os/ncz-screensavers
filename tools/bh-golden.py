#!/usr/bin/env python3
"""Render and compare Black Hole software-renderer reference images."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

from PIL import Image, ImageChops, ImageStat

ROOT = Path(__file__).resolve().parents[1]
GOLDEN = ROOT / 'tests/golden'
PALETTES = ('stylized', 'kipthorne', 'thermal', 'faithful', 'singularity',
            'slingshot', 'whitehole', 'eht', 'psychedelic', 'synthwave', 'cygnus', 'ember', 'frost')
# Aliases accepted by --palette that resolve to a canonical schema palette.
PALETTE_ALIASES = {'faithful': 'thermal'}
PRESETS = ('m87-star', 'sagittarius-a-star', 'quasar', 'ton-618', 'microquasar',
           'kerr', 'schwarzschild', 'three-body', 'galaxy-zoom', 'merger',
           'tidal-disruption', 'swirl')
# Allow small colour and spatial variation across Mesa versions.
# Each case is (options, seed, mae_limit, fraction_limit). The seed is an
# explicit per-case field (not an appended option) so it is passed as the
# single --seed argument: with option resolution, a later --seed on the line
# silently overrides an earlier one, so appending '--seed=42' to options
# coupled the EHT presets' seed to argument order and made the references
# depend on whatever seed a prior update run happened to use.
DEFAULT_SEED = 12345
EHT_SEED = 42
_CASES = {f'{palette}-{scene}': ([f'--palette={palette}', f'--scene={scene}'],
                                 [DEFAULT_SEED], 0.025, 0.10)
          for palette in PALETTES for scene in ('single', 'binary')}
_CASES.update({f'preset-{preset}': ([f'--preset={preset}'],
                                   [DEFAULT_SEED], 0.025, 0.10)
              for preset in PRESETS})
for preset in ('m87-star', 'sagittarius-a-star'):
    _CASES[f'preset-{preset}'] = ([f'--preset={preset}', '--flyby=legacy'],
                                 [EHT_SEED], 0.025, 0.10)
# The swirl preset flies the camera through the disk at the capture time, which
# shows a wall of gas and no spiral. Its reference is framed from outside so
# the arms, the dark lanes between them and the hot core are in the picture.
_CASES['preset-swirl'] = (['--preset=swirl', '--flightcam=off', '--inclination=30',
                          '--distance-min=34', '--distance-max=34'],
                         [DEFAULT_SEED], 0.025, 0.10)
# At the shared capture time the star of the tidal disruption is still whole.
# A second reference ten seconds later covers the debris stream and fragments.
_CASES['preset-tidal-disruption-debris'] = (['--preset=tidal-disruption', '--capture-at=22'],
                                           [DEFAULT_SEED], 0.025, 0.10)
CASES = {name: (tuple(options), tuple(seeds), mae, frac)
         for name, (options, seeds, mae, frac) in _CASES.items()}

# Markers for EGL/GL initialization failures. They are specific to the
# initialization path (not generic substrings like 'permission denied' or
# 'gl error'), and render() consults them only when a case failed to produce a
# frame -- never on stderr from a successful run.
_RENDER_UNAVAILABLE_MARKERS = ('surfaceless egl unavailable', 'eglinitialize failed',
    'no gles3 egl configs', 'eglcreatecontext failed', 'failed to load driver',
    'unable to open drm', 'failed to open drm', 'no suitable drm device',
    'egl library',
    'libglapi', 'libgallium', 'gallium driver', 'llvmpipe failed',
    'llvmpipe unavailable', 'swrast driver failed', 'softpipe failed',
    'dri driver', 'gbm device', 'gbm surface', 'xdg runtime dir',
    'wl_display', 'cannot open display', 'osmesa')


class RenderUnavailable(RuntimeError):
    pass


def render(directory, binary, only=None):
    directory.mkdir(parents=True, exist_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('NCZ_BLACKHOLE_')}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE='1', GALLIUM_DRIVER='llvmpipe',
               NCZ_ALLOW_SOFTWARE='1', EGL_PLATFORM='surfaceless',
               NCZ_HARNESS_HEADLESS='320x180', NCZ_GPU_CLASS='weak',
               # llvmpipe is in the lite class; the references guard the full look.
               NCZ_BLACKHOLE_QUALITY='full',
               MESA_SHADER_CACHE_DIR=os.environ.get('MESA_SHADER_CACHE_DIR', str(directory.resolve())),
               XDG_RUNTIME_DIR=str(directory.resolve()),
               NCZ_BLACKHOLE_CONFIG=str(directory.resolve() / 'absent.conf'))
    for case_name, (options, seeds, _, _) in CASES.items():
        if only is not None and case_name not in only:
            continue
        name = case_name
        pattern = directory.resolve() / f'{name}-%d.png'
        command = [str(binary.resolve()), f'--capture={pattern}', '--capture-frames=1',
                   '--capture-size=320x180', '--capture-supersample=1', '--capture-at=12',
                   '--capture-steps=80', f'--seed={seeds[0]}', '--telemetry=false', '--infall=off', *options]
        result = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True, timeout=180)
        if any(error in result.stderr for error in ('blackhole compile:', 'shader compilation failed')):
            raise RuntimeError(f'{name}: shader compilation failed: {result.stderr}')
        if result.returncode or not pattern.with_name(f'{name}-0.png').exists():
            # The markers name EGL/GL initialization failures. Consult them only
            # when this case actually failed: a successful run may still emit
            # warnings containing generic substrings (e.g. a shader asset that
            # logs "permission denied" or "egl error"), and those must fail the
            # regression check, not turn it into a skip.
            stderr_lower = result.stderr.lower()
            if any(marker in stderr_lower for marker in _RENDER_UNAVAILABLE_MARKERS):
                raise RenderUnavailable(result.stderr.strip())
            raise RuntimeError(f'{name}: capture failed ({result.returncode}): {result.stderr}')
        if 'blackhole shader=vendor/blackhole/blackhole.frag' not in result.stderr:
            raise RuntimeError(f'{name}: repository shader was not loaded')
        source = pattern.with_name(f'{name}-0.png')
        with Image.open(source) as image:
            image.convert('RGB').save(directory / f'{name}.png')
        source.unlink()
        print(f'rendered {name}', flush=True)


def compare_image(actual, reference, diff, mae_limit, fraction_limit):
    with Image.open(actual) as a, Image.open(reference) as b:
        a, b = a.convert('RGB'), b.convert('RGB')
    if a.size != b.size:
        raise ValueError(f'image size mismatch: actual {a.size} != reference {b.size}')
    delta = ImageChops.difference(a, b)
    mae = sum(ImageStat.Stat(delta).mean) / (3 * 255)
    fraction = sum(max(pixel) > 8 for pixel in delta.getdata()) / (a.width * a.height)
    passed = mae <= mae_limit and fraction <= fraction_limit
    if not passed:
        diff.parent.mkdir(parents=True, exist_ok=True)
        panel = Image.new('RGB', (a.width * 3, a.height))
        for x, image in enumerate((b, a, delta)):
            panel.paste(image, (x * a.width, 0))
        panel.save(diff)
    return passed, mae, fraction


def compare(directory, reference_dir, diff_dir):
    failed = False
    for name, (_, _, mae_limit, fraction_limit) in CASES.items():
        try:
            passed, mae, fraction = compare_image(directory / f'{name}.png',
                reference_dir / f'{name}.png', diff_dir / f'{name}.png', mae_limit, fraction_limit)
            print(f'{name}: {"PASS" if passed else "FAIL"} mae={mae:.6f} fraction={fraction:.6f}')
            failed |= not passed
        except (OSError, ValueError) as exc:
            print(f'{name}: FAIL {exc}')
            failed = True
    return not failed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action', required=True)
    for action in ('render', 'compare', 'update'):
        p = sub.add_parser(action)
        if action != 'update':
            p.add_argument('directory', type=Path)
        if action in ('render', 'update'):
            p.add_argument('--binary', type=Path, default=Path(os.environ.get('NCZ_BH_TEST_BINARY', 'build/blackhole_gles3')))
        if action == 'compare':
            p.add_argument('--diff-dir', type=Path, default=Path('bh-golden-diffs'))
        if action == 'update':
            p.add_argument('--yes', action='store_true')
            p.add_argument('--work-dir', type=Path, default=Path('bh-golden-render'))
    args = parser.parse_args()
    try:
        if args.action == 'update':
            if not args.yes:
                parser.error('update requires --yes')
            render(args.work_dir, args.binary)
            GOLDEN.mkdir(parents=True, exist_ok=True)
            for name in CASES:
                with Image.open(args.work_dir / f'{name}.png') as image:
                    image.convert('RGB').save(GOLDEN / f'{name}.png', optimize=True)
            print(f'references updated; rendered frames kept in {args.work_dir}')
        elif args.action == 'render':
            render(args.directory, args.binary)
        else:
            return 0 if compare(args.directory, GOLDEN, args.diff_dir) else 1
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print(str(exc), file=sys.stderr)
        return 2
    return 0

if __name__ == '__main__':
    sys.exit(main())
