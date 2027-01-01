"""The live ray-step uniform must go through the class cap and the frame-budget clamp."""
import os
from pathlib import Path
import re
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]
SRC = (ROOT / 'src/gles3_blackhole.c').read_text()
LITE_CAP = 120
STEP_FLOOR = 120


def test_the_step_uniform_has_one_site_and_the_clamp_feeds_it():
    sites = [m.start() for m in re.finditer(r'glUniform1f\(s->max_steps', SRC)]
    assert len(sites) == 1, 'the step uniform must be set in exactly one place'
    before = SRC[sites[0] - 4000:sites[0]]  # the victim uniforms are set between the clamp and the step uniform
    assert 'steps=(int)((float)steps*g_bh_step_clamp);' in before
    assert 'if(bh_lite()&&steps>BH_LITE_STEPS)steps=BH_LITE_STEPS;' in before
    assert f'#define BH_LITE_STEPS {LITE_CAP}' in SRC
    assert 'steps=(int)' in before
    assert 'blackhole steps effective=%d' in before
    assert 'if(steps<BH_STEP_FLOOR)steps=BH_STEP_FLOOR;' in before
    assert f'#define BH_STEP_FLOOR {STEP_FLOOR}' in SRC


def test_lite_never_exceeds_its_step_cap(tmp_path):
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    env = {k: v for k, v in os.environ.items() if not k.startswith('NCZ_BLACKHOLE_')}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE='1', GALLIUM_DRIVER='llvmpipe', NCZ_ALLOW_SOFTWARE='1',
               EGL_PLATFORM='surfaceless', NCZ_HARNESS_HEADLESS='160x90', NCZ_BLACKHOLE_QUALITY='lite',
               NCZ_BLACKHOLE_PERF_LOG='1', XDG_RUNTIME_DIR=str(tmp_path),
               NCZ_BLACKHOLE_CONFIG=str(tmp_path / 'absent.conf'))
    proc = subprocess.Popen([binary, '--telemetry=false', '--seed=12345', '--preset=swirl'], cwd=ROOT, env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    try:
        _, err = proc.communicate(timeout=20)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, err = proc.communicate()
    steps = [int(x) for x in re.findall(r'blackhole steps effective=(\d+)', err)]
    if not steps:
        pytest.skip('no frame was drawn: ' + err[-300:])
    assert 'quality=lite' in err
    assert max(steps) <= LITE_CAP, steps
    assert min(steps) >= STEP_FLOOR, steps


@pytest.mark.parametrize('at', (0, 2, 4, 14))
def test_the_step_floor_renders_the_whole_tidal_frame(tmp_path, at):
    """At the floor every region of the frame is drawn: a frame at the floor matches one with ample steps."""
    from PIL import Image, ImageChops
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    if not binary or not Path(binary).is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    env = {k: v for k, v in os.environ.items() if not k.startswith('NCZ_BLACKHOLE_')}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(LIBGL_ALWAYS_SOFTWARE='1', GALLIUM_DRIVER='llvmpipe', NCZ_ALLOW_SOFTWARE='1',
               EGL_PLATFORM='surfaceless', NCZ_HARNESS_HEADLESS='160x90', NCZ_BLACKHOLE_QUALITY='lite',
               XDG_RUNTIME_DIR=str(tmp_path), NCZ_BLACKHOLE_CONFIG=str(tmp_path / 'absent.conf'))
    frames = {}
    for steps in (STEP_FLOOR, 700):
        subprocess.run([binary, f'--capture={tmp_path}/s{steps}-%d.png', '--capture-frames=1', '--capture-size=160x90',
                        '--capture-supersample=1', f'--capture-at={at}', f'--capture-steps={steps}', '--seed=12345',
                        '--telemetry=false', '--infall=off', '--preset=tidal-disruption'],
                       cwd=ROOT, env=env, capture_output=True, text=True, timeout=180)
        frame = tmp_path / f's{steps}-0.png'
        if not frame.exists():
            pytest.skip('no frame was captured')
        frames[steps] = Image.open(frame).convert('RGB')
    delta = ImageChops.difference(frames[STEP_FLOOR], frames[700])
    changed = sum(max(pixel) > 8 for pixel in delta.getdata()) / (160 * 90)
    assert changed < 0.02, f'{changed:.3f} of the frame differs at the step floor'


def test_a_budget_trip_never_removes_the_victim_or_the_disk():
    """Budget trips may thin the small fragments and lower the step count to the floor; nothing else."""
    frag = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    assert 'glUniform1f(s->disk_swirl,bh_lite()?0.f:b->disk_swirl);' in SRC
    assert 'bh_degraded()?0.f' not in SRC
    for guarded in ('if(u_lite<.5)tdeChunkSetup', 'if(u_lite<.5)\n   {vec4 ch=tdeChunks', 'u_lite<.5&&i<TDE_CHUNKS'):
        assert guarded not in frag
    assert 'if(u_lite>.5&&i>=12)break;' in frag


def test_mali_is_classed_by_core_not_by_name():
    body = (ROOT / 'src/bh_gpu_class.h').read_text()
    assert 'immortalis' in body and '"g72"' in body
    assert body.index('strcasestr(r, "mali"))') < body.index('return bh_gpu_named(r, names);')
