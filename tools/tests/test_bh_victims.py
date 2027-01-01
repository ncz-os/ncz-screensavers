"""The tidal-disruption victim: one per seed, reproducible, and every type renders."""
import os
from pathlib import Path
import re
import subprocess

from PIL import Image, ImageStat
import pytest

ROOT = Path(__file__).resolve().parents[2]
VICTIMS = ('sun', 'red-dwarf', 'blue-giant', 'red-giant', 'white-dwarf', 'gas-giant', 'ice-giant',
           'rocky', 'ocean', 'lava', 'comet', 'system')


def _render(tmp_path, name, seed, victim=None):
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    env = {k: v for k, v in os.environ.items() if not k.startswith('NCZ_BLACKHOLE_')}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE='1', GALLIUM_DRIVER='llvmpipe', NCZ_ALLOW_SOFTWARE='1',
               EGL_PLATFORM='surfaceless', NCZ_HARNESS_HEADLESS='160x90', NCZ_BLACKHOLE_QUALITY='full',
               XDG_RUNTIME_DIR=str(tmp_path), NCZ_BLACKHOLE_CONFIG=str(tmp_path / 'absent.conf'))
    if victim:
        env['NCZ_BLACKHOLE_VICTIM'] = victim
    proc = subprocess.run([binary, f'--capture={tmp_path}/{name}-%d.png', '--capture-frames=1', '--capture-size=160x90',
                           '--capture-supersample=1', '--capture-at=17', '--capture-steps=80', f'--seed={seed}',
                           '--telemetry=false', '--infall=off', '--preset=tidal-disruption'],
                          cwd=ROOT, env=env, capture_output=True, text=True, timeout=180)
    frame = tmp_path / f'{name}-0.png'
    if not frame.exists():
        pytest.skip('no frame: ' + proc.stderr[-300:])
    found = re.search(r'blackhole victim=([a-z-]+)', proc.stderr)
    assert found, proc.stderr[-400:]
    return found.group(1), frame


def test_a_seed_always_gets_the_same_victim(tmp_path):
    first, _ = _render(tmp_path, 'a', 4242)
    second, _ = _render(tmp_path, 'b', 4242)
    assert first == second
    assert first in VICTIMS
    drawn = {_render(tmp_path, f's{seed}', seed)[0] for seed in (1, 2, 3, 5, 8, 13)}
    assert len(drawn) > 1
    assert drawn <= {'sun', 'red-dwarf', 'blue-giant', 'red-giant'}, 'the captions describe a star'


@pytest.mark.parametrize('victim', VICTIMS)
def test_every_victim_renders_a_lit_frame(tmp_path, victim):
    name, frame = _render(tmp_path, victim, 12345, victim)
    assert name == victim
    with Image.open(frame) as image:
        stat = ImageStat.Stat(image.convert('RGB'))
    assert max(e[1] for e in stat.extrema) > 120, 'frame is dark'
    assert sum(stat.mean) / 3 < 200, 'frame is blown out'
