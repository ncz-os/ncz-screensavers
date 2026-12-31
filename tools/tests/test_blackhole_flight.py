"""Flight catalogue and production Lorentz shader contracts."""
import importlib.util,json,subprocess
from pathlib import Path
import numpy as np
import pytest
ROOT=Path(__file__).resolve().parents[2]
def module(name,path):
    spec=importlib.util.spec_from_file_location(name,path);m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);return m
def test_catalogue_is_generated_and_in_range():
    gen=module('flightplans',ROOT/'tools/bh-flight/plans.py')
    assert gen.generate()==(ROOT/'src/blackhole_flight_plans.h').read_text()
    plans=json.loads((ROOT/'tools/bh-templates/flight-plans.json').read_text())['plans']
    assert len(plans)==10 and len({p['id'] for p in plans})==10
    for p in plans:
        assert 0<p['periapsis_body_radii']<=12
        assert 0<=p['inclination']<=90 and .1<=p['speed']<=4

def test_shader_exact_aberration():
    ev=module('flightgpu',ROOT/'tools/bh-parity/gpu_eval.py')
    try:g=ev.GPU()
    except ev.egl.GlError as e:pytest.skip(str(e))
    try:
        src=(ROOT/'vendor/blackhole/blackhole.frag').read_text().replace('void main(){','void sceneMain(){',1)
        p=g.program(src+'''\nvoid main(){float D; vec3 n=flightAberration(vec3(0,1,0),vec3(.6,0,0),D);fragColor=vec4(n,D);}\n''')
        a=g.draw()[0,0];assert np.allclose(a,[-.6,.8,0,.8],atol=2e-6)
    finally:g.ctx.close()

def test_no_post_black_remains_black():
    ev=module('flightgpu_black',ROOT/'tools/bh-parity/gpu_eval.py')
    try:g=ev.GPU()
    except ev.egl.GlError as e:pytest.skip(str(e))
    try:
        src=(ROOT/'vendor/blackhole/blackhole.frag').read_text()
        # Preserve the production tail, replace only the traced fixture radiance.
        a=src.index(' color*=u_exposure;')
        b=src.index(' // Capture-quality mode averages',a)
        tail=src[a:b]
        fixture=src.replace('void main(){','void sceneMain(){',1)+'\nvoid main(){vec3 color=vec3(0);'+tail+'fragColor=vec4(color,1);}\n'
        p=g.program(fixture);g.g.glUniform1f(g.loc(p,'u_exposure'),1.)
        g.g.glUniform4f(g.loc(p,'u_flight_view'),0,0,0,1)
        g.g.glUniform2f(g.loc(p,'u_flight_film'),.12,.001)
        assert np.max(np.abs(g.draw()[:,:,:3]))==0
    finally:g.ctx.close()


def test_optical_pass_black_and_disabled_identity():
    import re,ast
    ev=module('flightgpu_optics',ROOT/'tools/bh-parity/gpu_eval.py')
    try:g=ev.GPU()
    except ev.egl.GlError as e:pytest.skip(str(e))
    try:
        header=(ROOT/'src/bh_flight_film.h').read_text()
        shader=''.join(ast.literal_eval(x) for x in re.findall(r'"(?:[^"\\]|\\.)*"',header))
        p=g.program(shader)
        a=np.zeros((256,256,4),np.float32);a[:,:,3]=1;a[120:136,120:136,:3]=1
        g.texture(a,0);g.g.glUniform1i(g.loc(p,'source'),0);g.g.glUniform2f(g.loc(p,'size'),256,256)
        g.g.glUniform4f(g.loc(p,'optics'),0,0,0,0)
        off=g.draw();assert np.allclose(off,a,atol=1e-6)
        g.g.glUniform4f(g.loc(p,'optics'),.12,.03,.35,0)
        on=g.draw();assert np.isfinite(on).all();assert on[128,110,:3].max()>0
        a[:,:,:3]=0;g.texture(a,0);assert g.draw()[:,:,:3].max()==0
    finally:g.ctx.close()

def test_headless_flight_sequence(tmp_path):
    import os
    supplied=os.environ.get('NCZ_BH_TEST_BINARY')
    if not supplied:pytest.skip('set NCZ_BH_TEST_BINARY to a fresh production binary')
    binary=Path(supplied)
    assert binary.is_file(), 'explicit production binary does not exist'
    env=dict(os.environ,NCZ_HARNESS_HEADLESS='96x64',NCZ_ALLOW_SOFTWARE='1',EGL_PLATFORM='surfaceless',NCZ_BLACKHOLE_CONFIG='/dev/null')
    p=subprocess.run([str(binary),'--capture='+str(tmp_path/'frame-%d.png'),'--capture-size=96x64','--capture-frames=3','--capture-supersample=1','--flight-shot=wall','--seed=42','--telemetry=false'],cwd=ROOT,env=env,capture_output=True,timeout=120)
    assert p.returncode==0,p.stderr.decode()
    assert b'GL error' not in p.stderr and b'nonfinite radiance' not in p.stderr
    decoder=module('flight_png',ROOT/'tools/bh-evidence/bh-measure.py')
    images=list(tmp_path.glob('frame-*.png'));assert len(images)==3
    for path in images:
        w,h,luma=decoder.read_png(path)
        assert (w,h)==(96,64)
        a=np.asarray(luma);assert a.max()>16 and a.mean()>.02
