"""On weak integrated graphics the engine setting auto draws the cells and never builds the ray marcher."""
import os
from pathlib import Path
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]
NAMES = ('Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)',
         'ANGLE (Intel, Intel(R) Iris(R) Xe Graphics (0x000046A8) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.101.7085)',
         'Mesa Intel(R) UHD Graphics 630 (CFL GT2)',
         'AMD Radeon Graphics (radeonsi, renoir, ACO, DRM 3.64, 7.3.10)',
         'ANGLE (Apple, ANGLE Metal Renderer: Apple A18 Pro, Unspecified Version)')


def start(tmp_path, renderer, *args, warm=False):
    """Start the saver under another renderer name; return its log and its largest shader."""
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(('NCZ_BLACKHOLE_', 'NCZ_BH_')) and k != 'NCZ_GPU_CLASS'}
    env.update({'NCZ_BLACKHOLE_BACKGROUND': 'off',  # ray march in this process
                'force_gl_renderer': renderer, 'LIBGL_ALWAYS_SOFTWARE': '1', 'GALLIUM_DRIVER': 'llvmpipe',
                'NCZ_ALLOW_SOFTWARE': '1', 'EGL_PLATFORM': 'surfaceless', 'NCZ_HARNESS_HEADLESS': '160x90',
                'NCZ_BH_DUMP_SHADERS': str(tmp_path / 'shaders'), 'XDG_RUNTIME_DIR': str(tmp_path),
                'XDG_CONFIG_HOME': str(tmp_path / 'config'), 'XDG_CACHE_HOME': str(tmp_path / 'cache')})
    if warm:
        env['NCZ_BLACKHOLE_WARM'] = '1'
    proc = subprocess.Popen([binary, '--telemetry=false', '--seed=12345', '--scene=single', *args], cwd=ROOT, env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    try:
        _, err = proc.communicate(timeout=60 if warm else 8)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, err = proc.communicate()
        assert not warm, 'the shader warm-up did not end: ' + err[-300:]
    if renderer not in err:
        pytest.skip('the driver cannot report another renderer name: ' + err[-300:])
    sizes = [f.stat().st_size for f in (tmp_path / 'shaders').glob('*.glsl')]
    return err, max(sizes, default=0)


@pytest.mark.parametrize('renderer', NAMES)
def test_auto_draws_the_cells_and_builds_no_ray_marcher(tmp_path, renderer):
    err, largest = start(tmp_path, renderer)
    # On Windows (Direct3D) a small Intel chip has no ray marcher at all, so the
    # cells are the setting there rather than the default's choice.
    why = 'setting setting=voxel' if 'Direct3D' in renderer else 'default setting=auto'
    assert 'engine=voxel reason=' + why in err
    assert 'render=voxel' in err
    assert largest < 20000, 'the ray marcher was built'


def test_the_warm_up_ends_without_the_ray_marcher(tmp_path):
    err, largest = start(tmp_path, NAMES[0], warm=True)
    assert 'render=voxel' in err
    assert largest < 20000, 'the ray marcher was built'


@pytest.mark.parametrize('args', (['--render=raymarch'], ['--render=alternate'], ['--kerr=on']))
def test_a_named_choice_still_wins(tmp_path, args):
    err, largest = start(tmp_path, NAMES[0], *args)
    assert 'render=voxel' not in err
    assert largest > 100000


@pytest.mark.parametrize('renderer', ('Mesa Intel(R) Arc(tm) A770 Graphics (DG2)',
                                      'ANGLE (Apple, ANGLE Metal Renderer: Apple M1 Max, Unspecified Version)'))
def test_another_gpu_starts_on_the_cells_too(tmp_path, renderer):
    err, largest = start(tmp_path, renderer)
    assert 'render=voxel' in err
    assert largest < 20000, 'the ray marcher was built'
