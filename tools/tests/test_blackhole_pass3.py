"""Readback checks for production disk noise and jet emissivity."""
import importlib.util
from pathlib import Path
import numpy as np
import pytest
ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('gpu_eval',ROOT/'tools/bh-parity/gpu_eval.py')
ev=importlib.util.module_from_spec(spec);spec.loader.exec_module(ev)
@pytest.fixture(scope='module')
def gpu():
    try:g=ev.GPU()
    except ev.egl.GlError as e:pytest.skip(str(e))
    yield g
    g.ctx.close()
def program(gpu,main):
    src=(ROOT/'vendor/blackhole/blackhole.frag').read_text()
    src=src.replace('void main(){','void sceneMain(){',1)
    return gpu.program(src+'\nvoid main(){'+main+'}\n')
def uniforms(gpu,p,values):
    for n,v in values.items():gpu.g.glUniform1f(gpu.loc(p,n),v)
def test_disk_seed_seams(gpu):
    p=program(gpu,'''g_dout=13.;g_fw=.00001;g_photon=vec3(0,0,1);
    float pair=floor(gl_FragCoord.x/2.);
    float a=(gl_FragCoord.y-.5)/256.*6.2831853;
    float r=4.+pair/128.*6.+mod(floor(gl_FragCoord.x),2.)*.0001;
    vec3 c=disk_color(vec3(r*cos(a),r*sin(a),0),vec3(0,0,1),0.);
    fragColor=vec4(c,1);''')
    uniforms(gpu,p,{'u_seed':3712981811.,'u_time':20,'u_rotation':1,'u_disk_out':13,'u_isco':3,'u_temperature':1,'u_density':1,'u_disk_emission':1,'u_pal_a':9,'u_turbulence':1})
    # Exercise the actual periodic bake, then the fallback, with same geometry.
    import ctypes as C, subprocess, tempfile
    with tempfile.TemporaryDirectory() as td:
        lib=Path(td)/'noise.so'
        subprocess.run(['cc','-shared','-fPIC',str(ROOT/'src/bh_noise_bake.c'),'-o',str(lib)],check=True)
        bake=C.CDLL(str(lib)).bh_noise_bake
        a=np.zeros((512,512,4),np.uint8)
        bake(a.ctypes.data_as(C.POINTER(C.c_ubyte)),512,64,0x5EED1234)
    gpu.texture(a.astype(np.float32)/255,0)
    gpu.g.glTexParameteri(0x0DE1,0x2802,0x2901);gpu.g.glTexParameteri(0x0DE1,0x2803,0x2901)
    gpu.g.glUniform1i(gpu.loc(p,'u_noise_tex'),0)
    for baked in [1,0]:
        uniforms(gpu,p,{'u_noise_on':baked})
        a=gpu.draw()[:,:,:3]@np.array([.2126,.7152,.0722])
        step=np.abs(a[:,1::2]-a[:,::2])/np.maximum(.1,a[:,::2])
        print('disk baked',baked,'maximum relative luma step over 1e-4 rs',step.max())
        assert step.max()<.005

def test_jet_profile_transport(gpu):
    # Independent axes: x is transverse radius, y is height. Measure local
    # emissivity, not a straight-ray projection passed off as the lensed image.
    p=program(gpu,'''float h=1.+gl_FragCoord.y*.12;
    float x=(gl_FragCoord.x-128.)*.035;
    vec3 c=jet_emission(vec3(x,0,h),vec3(0,0,1),vec3(0,1,0));
    fragColor=vec4(c,1);''')
    uniforms(gpu,p,{'u_jet_opening':5,'u_jet_len':26,'u_seed':42,'u_pal_a':9})
    a=gpu.draw()[:,:,:3]@np.array([.2126,.7152,.0722])
    peak=a.max();cross_step=np.abs(np.diff(a,axis=1)).max()/peak
    base_step=np.abs(np.diff(a[:26],axis=0)).max()/peak
    print('jet transverse/base steps',cross_step,base_step)
    assert peak>0 and cross_step<.10 and base_step<.16
    assert a[:,[0,-1]].max()<peak*.02
    # Time averaging removes advected knots; beyond the launch ramp the
    # spatially integrated local emissivity envelope must fall with height.
    envelope=[]
    for t in np.linspace(0,5/.65,16,endpoint=False):
        uniforms(gpu,p,{'u_time':float(t)})
        envelope.append(gpu.draw()[:,:,:3].mean(axis=2)[:,127:129].mean(axis=1))
    env=np.mean(envelope,axis=0)
    assert env[100:120].mean()<env[40:60].mean()
    assert env[200:220].mean()<env[100:120].mean()
    p=program(gpu,'''vec3 dir=gl_FragCoord.x<128.?vec3(0,0,1):vec3(0,0,-1);
    fragColor=vec4(jet_emission(vec3(0,0,8),vec3(0,0,1),dir),1);''')
    uniforms(gpu,p,{'u_jet_opening':5,'u_jet_len':26,'u_seed':42,'u_pal_a':9})
    a=gpu.draw();ratio=a[0,0,0]/a[0,255,0];expected=((1+.65)/(1-.65))**4
    print('jet approaching/receding',ratio,'expected',expected)
    assert abs(ratio/expected-1)<.0001


def test_jet_knots_advect_outward(gpu):
    p=program(gpu,'''float h=6.+gl_FragCoord.x*.05;
    fragColor=vec4(jet_emission(vec3(0,0,h),vec3(0,0,1),vec3(0,1,0)),1);''')
    uniforms(gpu,p,{'u_jet_opening':5,'u_jet_len':26,'u_seed':42})
    for palette in [0,1,2,9]:
        frames=[]
        for time in [0,1]:
            uniforms(gpu,p,{'u_time':time,'u_pal_a':palette})
            a=gpu.draw()[0,:,:3].mean(axis=1)
            assert a.max()>0
            # Remove the smooth height envelope without removing compact knots.
            smooth=np.convolve(a,np.ones(51)/51,mode='same')
            frames.append(a/np.maximum(smooth,1e-8))
        scores=[]
        for shift in range(-20,21):
            scores.append(np.mean((frames[0][40:210]-frames[1][40+shift:210+shift])**2))
        motion=(int(np.argmin(scores))-20)*.05
        print('palette',palette,'knot displacement in one time unit',motion)
        assert abs(motion-.65)<.16
