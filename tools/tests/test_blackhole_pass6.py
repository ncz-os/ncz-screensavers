"""PASS 6 production bake and background-deflection regression tests."""
import ast
import hashlib
import importlib.util
import re
import time
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('gpu_eval',ROOT/'tools/bh-parity/gpu_eval.py')
ev=importlib.util.module_from_spec(spec);spec.loader.exec_module(ev)
@pytest.fixture(scope='module')
def gpu():
    try: g=ev.GPU()
    except ev.egl.GlError as error: pytest.skip(str(error))
    yield g
    g.ctx.close()
def shader(path):
    if path.name == "blackhole_galaxy.h":
        source = ROOT / 'tools/bh-parity/galaxy_shader.py'
        spec = importlib.util.spec_from_file_location('galaxy_shader', source)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module.galaxy_shader(ROOT)
    return ''.join(ast.literal_eval(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"',path.read_text()))
def bake_faces(g,p,seed,amount=1,extras=1):
    for name,value in {'seed':seed,'amount':amount,'extras':extras,'palette':0}.items():
        g.g.glUniform1f(g.loc(p,name),value)
    faces=[]
    for face in range(6):
        g.g.glUniform1i(g.loc(p,'face'),face)
        faces.append(np.rint(g.draw()*255).astype(np.uint8))
    return np.array(faces)
def bake(g,seed,amount=1,extras=1):
    p=g.program(shader(ROOT/'src/bh_sky_bake.h'))
    a=bake_faces(g,p,seed,amount,extras)
    g.g.glDeleteProgram(p)
    return a
def test_cube_determinism_and_off(gpu):
    start=time.perf_counter();a=bake(gpu,42);elapsed=time.perf_counter()-start
    b=bake(gpu,42);c=bake(gpu,43)
    # Two INDEPENDENT compiles of bh_sky_bake.h are not byte-identical on
    # Mesa llvmpipe: its JIT may pick a different codegen regime per compile
    # and flip a few boundary pixels by 1 uint8 LSB (measured 2026-11-09,
    # 5 compiles of seed 42: 1-6 px of 1572864 differ, each by 1; the
    # underlying floats straddle x.5/255 rounding boundaries). The
    # achievable cross-compile contract: identical up to 1 LSB on at most
    # 32 boundary pixels; anything wider is a real defect.
    d=a.astype(np.int16)-b.astype(np.int16); np.abs(d,out=d)
    assert d.max()<=1 and (d>0).sum()<=32
    assert not np.array_equal(a,c)
    assert a[:,:,:,:3].max()>0 and a[:,:,:,3].min()<240
    empty=bake(gpu,42,0,0)
    assert empty[:,:,:,:3].max()==0 and empty[:,:,:,3].min()==255
    # Same-program redraws are strictly deterministic (24/24 bit-identical
    # measured 2026-11-09 on llvmpipe): the production same-seed contract.
    p=gpu.program(shader(ROOT/'src/bh_sky_bake.h'))
    r1=bake_faces(gpu,p,42); r2=bake_faces(gpu,p,42)
    gpu.g.glDeleteProgram(p)
    assert np.array_equal(r1,r2)
    print('cube hash',hashlib.sha256(a.tobytes()).hexdigest(),'software bake seconds',elapsed)
    # This is a local relative gate, not certification of the Mali budget.
    assert elapsed<1.0

def test_lens_identity(gpu):
    src=(ROOT/'vendor/blackhole/blackhole.frag').read_text()
    fn=src[src.index('vec3 boostSky'):src.index('vec4 skySample')]
    p=gpu.program('#version 300 es\nprecision highp float;uniform float u_lens_boost;out vec4 color;'+fn+'''
    void main(){vec3 ray=normalize(vec3(gl_FragCoord.xy/256.-.5,1));
    vec3 escaped=normalize(vec3(ray.y,-ray.x,-ray.z));
    color=vec4(boostSky(ray,escaped)-escaped,1);}
    ''')
    gpu.g.glUniform1f(gpu.loc(p,'u_lens_boost'),1.)
    assert np.max(np.abs(gpu.draw()[:,:,:3]))==0

def test_bakes_es_compile(gpu):
    # Compile the exact production ES bake shaders.
    for name in ['bh_sky_bake.h','blackhole_galaxy.h']:
        src=shader(ROOT/'src'/name)
        gpu.program(src)

def test_main_has_no_cloud_noise():
    src=(ROOT/'vendor/blackhole/blackhole.frag').read_text()
    fn=src[src.index('vec4 skySample'):src.index('// B-V proxy')]
    assert fn.count('texture(')==1
    assert not re.search(r'fbm|skyNoise',fn)


def test_desktop_compile(tmp_path):
    import subprocess
    import sys
    script = ROOT/'tools/bh-parity/desktop_compile.py'
    result = subprocess.run([sys.executable, str(script)], capture_output=True, text=True, cwd=ROOT)
    if result.returncode == 77:
        pytest.skip(result.stdout.strip())
    assert result.returncode == 0, result.stdout + result.stderr


def test_galaxy_bake_determinism(gpu):
    g=gpu.g
    p=gpu.program(shader(ROOT/'src/blackhole_galaxy.h'))
    g.glRenderbufferStorage(ev.egl.GL_RENDERBUFFER,0x8058,2048,2048)
    g.glViewport(0,0,2048,2048)
    def draw(seed,kind):
        g.glUniform1f(gpu.loc(p,'seed'),seed)
        g.glUniform1i(gpu.loc(p,'kind'),kind)
        g.glDrawArrays(4,0,3)
        a=np.empty((2048,2048,4),np.uint8)
        g.glReadPixels(0,0,2048,2048,0x1908,0x1401,a.ctypes.data)
        gpu.ctx.check('galaxy bake readback')
        return hashlib.sha256(a.tobytes()).hexdigest()
    try:
        a=draw(42,0)
        assert a==draw(42,0)
        assert a!=draw(43,0)
        assert a!=draw(42,4)
        print('galaxy RGBA8 hash',a)
    finally:
        g.glRenderbufferStorage(ev.egl.GL_RENDERBUFFER,0x8814,256,256)
        g.glViewport(0,0,256,256)


def test_galaxy_parameters_span_32_seeds(gpu,tmp_path):
    # Read back parameters calculated by the production bake, before its
    # colour evaluation; do not substitute a second RNG implementation.
    src=shader(ROOT/'src/blackhole_galaxy.h')
    # Inject before the edge early-return. Placing it after `modelSeed`
    # removes `seed` from every remaining branch and the driver optimizes
    # the uniform away (location -1), so the parameters must be computed
    # directly from `seed` in this live path.
    marker = ' if(edge<=0.){color=vec4(0.);return;}'
    assert src.count(marker) == 1
    src = src.replace(marker, """
    color=vec4(degrees(bhg_pitch(kind,mod(seed,8191.),2.)),
               float(bhg_arms(kind)),bhg_winding(mod(seed,8191.)),rnd(10.));return;
    """ + marker, 1)
    p=gpu.program(src)
    values=[]
    # The host hashes each launch seed with the cycle before sending it to
    # the bake. Exercise that production mapping, not raw tiny GPU seeds.
    import subprocess
    c=tmp_path/'seeds.c';exe=tmp_path/'seeds'
    c.write_text('#include <stdio.h>\n#include "blackhole_scenes.h"\nint main(void){for(unsigned s=1;s<=32;s++)printf("%u\\n",bhs_hash(s,0)%8191u);}\n')
    try:
        subprocess.run(['cc','-O2','-I',str(ROOT/'src'),str(c),'-lm','-o',str(exe)],check=True)
    except FileNotFoundError:
        pytest.skip("no C compiler available")
    seeds=[int(s) for s in subprocess.check_output([str(exe)],text=True).split()]
    # Sample the centre of the 256-pixel readback: the harness surface is
    # 512x512 (viewport 512) and draw() reads the bottom-left quadrant, so
    # [64, 64] has gl_FragCoord.xy = (64.5, 64.5). At refinement = 0 that
    # divides by size 2048 to p ~ (-0.0187, -0.0187), r ~ 0.026, and
    # bhg_edge(r) = 1. The corner pixel [0, 0] sits at r ~ 5.997, outside
    # the edge cutoff added with the spiral arms, and is blackened by the
    # early return; the centre is inside the galaxy where the injected
    # parameters are live. The parameters depend only on the seed, so this
    # is stable.
    for seed in seeds:
        gpu.g.glUniform1f(gpu.loc(p,'seed'),seed)
        values.append(gpu.draw()[64, 64].copy())
    a=np.array(values)
    assert 10 <= a[:, 0].min() < a[:, 0].max() <= 25
    assert np.ptp(a[:, 0]) > 3
    assert set(a[:, 1]) == {2}
    assert set(a[:, 2]) == {-1, 1}
    assert a[:, 3].min() < .2 and a[:, 3].max() > .8
    print('galaxy production parameter minima', a.min(axis=0), 'maxima', a.max(axis=0))
