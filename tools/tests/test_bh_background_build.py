"""With no ray marcher in the program cache the saver draws cells at once and a process of its own builds it.

The driver's compile is replaced by one that blocks and offers no parallel compile to wait on, as seen on
Windows: a saver that waited for it in its render thread would draw nothing until it returned."""
import glob
import os
from pathlib import Path
import shutil
import signal
import subprocess
import time

import pytest

ROOT = Path(__file__).resolve().parents[2]

# glLinkProgram of a large fragment shader blocks SHIM_SECONDS and says who asked.
SHIM = r'''
#define _GNU_SOURCE
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static unsigned char big_shader[65536], big_program[65536];
void glShaderSource(GLuint s, GLsizei n, const GLchar *const *src, const GLint *len) {
    static void (*real)(GLuint, GLsizei, const GLchar *const *, const GLint *);
    if (!real) real = dlsym(RTLD_NEXT, "glShaderSource");
    size_t total = 0;
    for (GLsizei i = 0; i < n; i++) total += len ? (size_t)len[i] : strlen(src[i]);
    big_shader[s & 65535] = total > 60000;
    real(s, n, src, len);
}
void glAttachShader(GLuint p, GLuint s) {
    static void (*real)(GLuint, GLuint);
    if (!real) real = dlsym(RTLD_NEXT, "glAttachShader");
    if (big_shader[s & 65535]) big_program[p & 65535] = 1;
    real(p, s);
}
void glLinkProgram(GLuint p) {
    static void (*real)(GLuint);
    if (!real) real = dlsym(RTLD_NEXT, "glLinkProgram");
    if (big_program[p & 65535]) {
        FILE *f = fopen(getenv("SHIM_LOG"), "a");
        if (f) { fprintf(f, "%d %s\n", (int)getpid(), getenv("NCZ_BH_BUILDER") ? "builder" : "saver"); fclose(f); }
        sleep((unsigned)atoi(getenv("SHIM_SECONDS")));
    }
    real(p);
}
'''


@pytest.fixture
def saver(tmp_path):
    binary = os.environ.get('NCZ_BH_TEST_BINARY')
    cc = shutil.which('cc')
    if not binary or not Path(binary).is_file() or not cc:
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    (tmp_path / 'shim.c').write_text(SHIM)
    subprocess.run([cc, '-shared', '-fPIC', '-o', str(tmp_path / 'shim.so'), str(tmp_path / 'shim.c'), '-ldl'],
                   check=True)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(('NCZ_BLACKHOLE_', 'NCZ_BH_', 'MESA_')) and k != 'NCZ_GPU_CLASS'}
    # The saver refuses a software renderer beside a real GPU, so use what the machine has.
    if not glob.glob('/dev/dri/renderD*'):
        env.update({'LIBGL_ALWAYS_SOFTWARE': '1', 'GALLIUM_DRIVER': 'llvmpipe', 'NCZ_ALLOW_SOFTWARE': '1'})
    env['NCZ_BH_BUILD_BUSY'] = '0'  # a loaded test host must not hold the builder
    env.update({'EGL_PLATFORM': 'surfaceless', 'NCZ_HARNESS_HEADLESS': '160x90', 'LD_PRELOAD': str(tmp_path / 'shim.so'),
                'SHIM_LOG': str(tmp_path / 'links'), 'XDG_RUNTIME_DIR': str(tmp_path),
                'XDG_CONFIG_HOME': str(tmp_path / 'config'), 'XDG_CACHE_HOME': str(tmp_path / 'cache'),
                'MESA_SHADER_CACHE_DIR': str(tmp_path / 'mesa')})

    def start(wait_for, seconds, shim_seconds, scene='single', **extra):
        """Start the saver, wait for a line, then end its whole process group as a launcher does."""
        log = tmp_path / 'saver.log'
        with log.open('w') as out:
            proc = subprocess.Popen([binary, '--telemetry=false', '--seed=12345', f'--scene={scene}', '--render=raymarch'],
                                    cwd=ROOT, env={**env, 'SHIM_SECONDS': str(shim_seconds), **extra},
                                    stdout=subprocess.DEVNULL, stderr=out, start_new_session=True)
            end = time.monotonic() + seconds
            while time.monotonic() < end and wait_for not in log.read_text() and proc.poll() is None:
                time.sleep(.1)
            alive = proc.poll() is None
            if alive:
                os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()
        text = log.read_text()
        assert wait_for in text, text[-1500:]
        return text, alive

    cache = tmp_path / 'cache' / 'ncz-os' / 'blackhole'
    start.files = lambda pattern: glob.glob(str(cache / pattern))
    start.links = lambda: (tmp_path / 'links').read_text().split() if (tmp_path / 'links').exists() else []
    yield start
    # No builder is left behind.
    for line in (tmp_path / 'links').read_text().splitlines() if (tmp_path / 'links').exists() else []:
        pid, role = line.split()
        if role == 'builder':
            try:
                if b'blackhole' in Path(f'/proc/{pid}/cmdline').read_bytes():
                    os.kill(int(pid), signal.SIGKILL)
            except OSError:
                pass


def wait(condition, seconds):
    end = time.monotonic() + seconds
    while not condition() and time.monotonic() < end:
        time.sleep(.2)
    return condition()


def test_cells_at_once_and_the_build_outlives_the_saver(saver):
    begun = time.monotonic()
    text, alive = saver('render=voxel', 40, 20)
    assert alive and time.monotonic() - begun < 15, 'the saver waited for the compile'
    assert 'it is built in the background' in text
    # The saver and its process group are gone; the builder carries on.
    assert wait(lambda: saver.files('prog-*.bin'), 120), saver.files('*')
    assert 'saver' not in saver.links()
    assert wait(lambda: not saver.files('*.job') and not saver.files('*.tries'), 10)
    text, _ = saver('program cache hit', 30, 0)
    assert 'render=voxel' not in text


def test_a_build_that_never_returns_is_ended_and_not_retried_for_ever(saver):
    for attempt in range(1, 4):
        saver('render=voxel', 40, 600, NCZ_BH_BUILD_TIMEOUT='2')
        assert wait(lambda: saver.links().count('builder') == attempt, 60), saver.links()
        time.sleep(3)
    text, alive = saver('failed 3 times', 40, 600, NCZ_BH_BUILD_TIMEOUT='2')
    assert alive and saver.links().count('builder') == 3
    assert not saver.files('prog-*.bin')


def test_one_builder_at_a_time(saver):
    saver('render=voxel', 40, 15)
    assert wait(lambda: saver.links().count('builder') == 1, 60)
    saver('render=voxel', 40, 15)
    time.sleep(3)
    assert saver.links().count('builder') == 1
    assert wait(lambda: saver.files('prog-*.bin'), 120)


def assert_a_normal_single_hole(text):
    after = text.split('showing the single black hole', 1)[1]
    assert 'render=voxel scene=single' in after, after[:1500]
    # The hole that stands in loads its own record and settings, with gas, and nothing of the wormhole's.
    assert 'scene=single mass=' in after and 'accretion=disk' in after, after[:1500]
    assert 'object=wormhole' not in after and 'scene=wormhole' not in after, after[:1500]


def test_the_wormhole_stands_in_as_a_normal_single_hole(saver):
    text, alive = saver('render=voxel scene=single', 60, 20, scene='wormhole')
    assert alive
    assert_a_normal_single_hole(text)
    assert wait(lambda: saver.files('prog-*.bin.scene*') or saver.files('*.scene*'), 120), saver.files('*')
    # The settings program and launcher list the wormhole from here on.
    assert wait(lambda: saver.files('wormhole.ready'), 30), saver.files('*')


def test_a_wormhole_build_that_fails_still_shows_a_single_hole(saver):
    for attempt in range(1, 4):
        saver('render=voxel scene=single', 40, 600, scene='wormhole', NCZ_BH_BUILD_TIMEOUT='2')
        assert wait(lambda: saver.links().count('builder') >= attempt, 60), saver.links()
        time.sleep(6)
    text, alive = saver('render=voxel scene=single', 40, 600, scene='wormhole', NCZ_BH_BUILD_TIMEOUT='2')
    assert alive
    assert_a_normal_single_hole(text)
