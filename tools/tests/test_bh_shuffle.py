"""Randomize: the engine uses a pick only where the user chose nothing."""
import os
from pathlib import Path
import re
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]


def pick(tmp_path, *args):
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    env = {k: v for k, v in os.environ.items() if not k.startswith(('NCZ_BLACKHOLE_', 'NCZ_BH_'))}
    env.update({'EGL_PLATFORM': 'surfaceless', 'NCZ_HARNESS_HEADLESS': '160x90',
                'XDG_RUNTIME_DIR': str(tmp_path), 'XDG_CONFIG_HOME': str(tmp_path / 'config'),
                'XDG_CACHE_HOME': str(tmp_path / 'cache')})
    out = subprocess.run([binary, '--capture=' + str(tmp_path / 'f'), '--capture-frames=1', *args],
                         cwd=ROOT, env=env, capture_output=True, text=True, timeout=120).stderr
    line = re.search(r'blackhole shuffle=\d+ scene=(\S+) palette=(\S+) inclination=(\d+)', out)
    return line, out


def test_pick_fills_only_what_is_open(tmp_path):
    line, out = pick(tmp_path, '--shuffle=12345')
    assert line, out[-2000:]
    free_palette = line[2]
    line, out = pick(tmp_path, '--shuffle=12345', '--palette=' + ('eht' if free_palette != 'eht' else 'thermal'),
                     '--scene=pulsar')
    assert line[2] == ('eht' if free_palette != 'eht' else 'thermal'), out[-2000:]
    assert 'scene=random picked' not in out


def test_zero_is_off(tmp_path):
    line, _ = pick(tmp_path, '--shuffle=0')
    assert line is None
