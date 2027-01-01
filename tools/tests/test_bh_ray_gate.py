"""The ray marcher is never compiled by the process that draws.

Every path that can ask for it starts with an empty cache: the voxel engine must
draw, the program must be left to the builder, and nothing may be compiled here.
The builder is told the machine is busy, so it compiles nothing either.
"""
import os
from pathlib import Path
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]
HERE = 'blackhole compiling the ray marcher in this process'


def environment(tmp_path, **more):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(('NCZ_BLACKHOLE_', 'NCZ_BH_')) and k != 'NCZ_GPU_CLASS'}
    env.update({'NCZ_BH_BUILD_BUSY': '1', 'LIBGL_ALWAYS_SOFTWARE': '1',
                'force_gl_renderer': 'Mesa Intel(R) Arc(tm) A770 Graphics (DG2)', 'GALLIUM_DRIVER': 'llvmpipe',
                'NCZ_ALLOW_SOFTWARE': '1', 'EGL_PLATFORM': 'surfaceless', 'NCZ_HARNESS_HEADLESS': '160x90',
                'XDG_RUNTIME_DIR': str(tmp_path), 'XDG_CONFIG_HOME': str(tmp_path / 'config'),
                'XDG_CACHE_HOME': str(tmp_path / 'cache')})
    env.update(more)
    return env


def run(tmp_path, *args, seconds=10, **env):
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    proc = subprocess.Popen([binary, '--seed=12345', *args], cwd=ROOT, env=environment(tmp_path, **env),
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    try:
        _, err = proc.communicate(timeout=seconds)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, err = proc.communicate()
    return err


def queued(tmp_path):
    return list((tmp_path / 'cache' / 'ncz-os' / 'blackhole').glob('*.bin.job'))


def built(tmp_path):
    return list((tmp_path / 'cache' / 'ncz-os' / 'blackhole').glob('prog-*.bin'))


PATHS = {
    'first-run': ['--scene=single'],
    'saved-raymarch': ['--scene=single', '--render=raymarch'],
    'alternate': ['--scene=single', '--render=alternate'],
    'kerr': ['--scene=single', '--kerr=on'],
    'preset': ['--preset=ton-618', '--render=raymarch'],
    'galaxy': ['--scene=galaxy-zoom', '--render=raymarch'],
    'infall': ['--scene=single', '--render=raymarch', '--infall=on'],
    'tidal-lensed': ['--scene=tidal-disruption', '--render=voxel-lensed'],
    'wormhole': ['--scene=wormhole'],
}


@pytest.mark.parametrize('args', PATHS.values(), ids=PATHS.keys())
def test_an_empty_cache_draws_cells_and_compiles_nothing_here(tmp_path, args):
    err = run(tmp_path, *args)
    assert HERE not in err, err[-2000:]
    assert 'blackhole render=voxel' in err, err[-2000:]
    assert queued(tmp_path), err[-2000:]
    assert not built(tmp_path)


def test_a_still_on_an_empty_cache_draws_cells(tmp_path):
    picture = tmp_path / 'still.png'
    err = run(tmp_path, '--scene=single', f'--capture={picture}', '--capture-size=160x90',
              '--capture-frames=1', seconds=60)
    assert HERE not in err, err[-2000:]
    assert 'blackhole render=voxel' in err, err[-2000:]


def test_the_wormhole_is_not_shown_before_it_is_built(tmp_path):
    err = run(tmp_path, '--scene=wormhole')
    assert 'showing the single black hole' in err, err[-2000:]
    for seed in range(12):
        err = run(tmp_path, '--scene=random', f'--seed={seed}', seconds=4)
        assert 'scene=wormhole' not in err, err[-2000:]
        assert HERE not in err


def test_an_unusable_cached_program_is_dropped_and_not_compiled_here(tmp_path):
    run(tmp_path, '--scene=single')
    jobs = queued(tmp_path)
    assert jobs
    program = jobs[0].with_suffix('')
    program.write_bytes(b'not a program binary')
    err = run(tmp_path, '--scene=single', '--render=raymarch')
    assert HERE not in err, err[-2000:]
    assert 'blackhole render=voxel' in err, err[-2000:]
    assert not program.exists()


def test_a_built_program_is_used_at_the_next_start(tmp_path):
    args = ['--scene=single', '--render=raymarch', '--thermal-control=false']
    run(tmp_path, *args)
    assert queued(tmp_path)
    # the builder's own run, on a machine that now reads quiet
    run(tmp_path, *args, seconds=180, NCZ_BH_BUILD_BUSY='0', NCZ_BH_BUILDER='1')
    if not built(tmp_path):
        pytest.skip('this driver keeps no program binaries')
    err = run(tmp_path, *args)
    assert HERE not in err, err[-2000:]
    assert 'program cache hit' in err, err[-2000:]
    assert 'render=voxel' not in err, err[-2000:]
