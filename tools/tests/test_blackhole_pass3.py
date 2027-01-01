"""Readback gates for production disk noise and jet emissivity."""
import importlib.util
import os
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
def program(gpu,main,shader=None,defines=""):
    path = shader or ROOT/'vendor/blackhole/blackhole.frag'
    first, rest = path.read_text().split("\n", 1)
    src = first + "\n" + defines + rest.replace('void main(){','void sceneMain(){',1)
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

PALETTE_IDS = {"stylized": 0, "kipthorne": 1, "thermal": 2, "faithful": 2,
               "ember": 10, "frost": 11}
DISK_SAMPLE = """
    float a=gl_FragCoord.y/256.*6.2831853;
    float r=3.+gl_FragCoord.x/256.*9.;
    g_photon=vec3(.98,0.,.17);
    vec3 c=disk_color(vec3(r*cos(a),r*sin(a),0.),vec3(0,0,1),0.);
    fragColor=vec4(c/(1.+c),1.);
"""


def disk_pixels(gpu, palette, shader=None, defines=""):
    thermal = int(palette in (2, 10, 11))
    if palette == 10:
        defines += "#define BH_EMBER_TRANSPORT 0.5\n"
    if palette == 11:
        defines += "#define BH_FROST 1\n"
    p = program(gpu, DISK_SAMPLE, shader, f"#define BH_THERMAL {thermal}\n" + defines)
    # A nonconstant LUT exercises the sampler without depending on the display.
    if thermal:
        lut = np.linspace(.15, 1., 1024, dtype=np.float32)
        gpu.texture(np.stack((1.-.5*lut, .5+lut, lut, np.ones_like(lut)), axis=-1)[None], 0)
        gpu.g.glUniform1i(gpu.loc(p, "u_thermal"), 0)
    uniforms(gpu, p, {
        "u_seed": 42, "u_time": 2, "u_rotation": 1, "u_isco": 3,
        "u_temperature": 1, "u_density": 1, "u_disk_emission": 1, "u_pal_a": palette,
        "u_doppler": 1, "u_doppler_shift": 1, "u_disk_detail": 1, "u_turbulence": .3,
        "u_thermal_exposure": .8, "u_hardening": 1, "u_ember_exposure": .8,
        "u_frost_exposure": .8,
    })
    pixels = gpu.draw()
    gpu.g.glDeleteProgram(p)
    assert np.max(pixels[:, :, :3]) > .1
    return pixels.tobytes()


@pytest.mark.parametrize("palette", PALETTE_IDS)
def test_disk_streaks_zero_is_byte_identical(gpu, palette):
    palette_id = PALETTE_IDS[palette]
    default = disk_pixels(gpu, palette_id)
    assert default == disk_pixels(gpu, palette_id, defines="#define BH_DISK_STREAKS 0\n")
    before = os.environ.get("NCZ_BH_BEFORE_SHADER")
    # Palettes 10 (ember) and 11 (frost) do not exist in the before shader,
    # so the parity switch only applies to the looks the base already had.
    # Their zero-streaks self comparison above still runs.
    if before and palette_id not in (10, 11):
        assert default == disk_pixels(gpu, palette_id, shader=Path(before))


def test_frost_disk_streaks_change_texture(gpu):
    frost = "#define BH_FROST 1\n"
    streaks = "#define BH_DISK_STREAKS 1\n#define BH_STREAK_RADIAL 2.\n#define BH_STREAK_AZIMUTH .5\n"
    assert disk_pixels(gpu, 11, defines=frost) != disk_pixels(gpu, 11, defines=frost+streaks)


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
        for time in [0,.1]:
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
        print('palette',palette,'knot displacement in a tenth of a time unit',motion)
        # The near jet's ejections travel 7.4 r_s per time unit (they moved
        # 0.65 before), so 0.74 in the tenth of a unit between these frames.
        assert abs(motion-.74)<.16


@pytest.mark.parametrize('scene', [3, 6])
def test_marched_disk_photon_projection(gpu, scene):
    # R=10, local sin(angle)=0.3. At r=4 the projected photon is
    # opposite the tracing direction. It flips across the disk.
    p = program(gpu, '''
    vec3 cam=vec3(0,-10,0);
    vec3 ray=vec3(.3,sqrt(.91),0.);
    vec3 L=marchImpact(cam,ray);
    float a=marchPhotonTangent(L,vec3(4,0,0)).y;
    float b=marchPhotonTangent(L,vec3(-4,0,0)).y;
    fragColor=vec4(g_observer,length(L),a,b);
    ''', defines=f'#define BH_SCENE {scene}\n')
    try:
        for lens in [0, 1]:
            uniforms(gpu, p, {'u_lensing': lens})
            metric = 1 - lens / 10
            impact = 3 / np.sqrt(metric)
            tangent = impact * np.sqrt(1 - lens / 4) / 4
            np.testing.assert_allclose(gpu.draw()[0, 0], [metric, impact, -tangent, tangent], rtol=1e-5)
    finally:
        gpu.g.glDeleteProgram(p)


def test_straight_jet_beams_toward_observer(gpu):
    # Trace matched points on either pole, then move to the other hemisphere.
    p = program(gpu, """
    float s=gl_FragCoord.x<128.?-1.:1.;
    float z=gl_FragCoord.y<128.?-15.:15.;
    vec3 cam=vec3(20.,0.,z);
    vec3 ray=normalize(vec3(.01,0.,10.*s)-cam);
    fragColor=vec4(jet_lobes(cam,ray,vec3(0.,0.,1.)),1.);
    """)
    uniforms(gpu, p, {"u_jet_color": 3, "u_jet_len": 80, "u_jet_width": 1,
                      "u_jet_opening": 5, "u_jet_beaming": 1})
    frame = gpu.draw()
    gpu.g.glDeleteProgram(p)
    for y, near, far in [(64, 64, 192), (192, 192, 64)]:
        assert frame[y, near, 0] > 1.5 * frame[y, far, 0] > 0
