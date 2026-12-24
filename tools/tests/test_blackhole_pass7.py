"""GPU projection, clipmap continuity and finite ballistic ejecta regressions."""
import ctypes as C
import importlib.util
from pathlib import Path
import subprocess
import numpy as np
import pytest
ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('pass6',ROOT/'tools/tests/test_blackhole_pass6.py')
p6=importlib.util.module_from_spec(spec);spec.loader.exec_module(p6)
gpu=p6.gpu

def test_projected_nucleus_whole_path(gpu,tmp_path):
    # Obtain exact host frames, then execute the production camera/projection
    # through its final aim clamp on the GPU, not a CPU copy of the projection.
    c=tmp_path/'path.c';exe=tmp_path/'path'
    c.write_text('''#include <stdio.h>
#include "blackhole_scenes.h"
int main(void){BhSceneCfg c={0};c.scene=BH_SC_GALAXY;c.seed=42;c.gal_near=5.4;c.cycle=80;
for(int i=0;i<4800;i++){BhSceneFrame f;bh_scene_frame(&c,i/60.,&f);printf("%.9g",i/60.);
for(int j=0;j<4;j++)printf(" %.9g",f.zoom[j]);
for(int j=0;j<4;j++)printf(" %.9g",f.gal[j]);
for(int j=0;j<4;j++)printf(" %.9g",f.gal2[j]);puts("");}}''')
    subprocess.run(['cc','-I',str(ROOT/'src'),str(c),'-lm','-o',str(exe)],check=True)
    frames=np.array([[float(x) for x in row.split()] for row in subprocess.check_output([str(exe)],text=True).splitlines()])
    src=(ROOT/'vendor/blackhole/blackhole.frag').read_text().replace('#version 300 es','#version 300 es\n#define BH_SCENE 4',1)
    marker=' if(u_observer_probe>.5)'
    diagnostic='''
 vec3 n=-cam;float nd=dot(n,-vx.los);
 vec2 nucleus=vec2(dot(n,vx.right),dot(n,vx.up))/nd;
 vec3 h=u_holes[0].xyz-cam;float hd=dot(h,-vx.los);
 vec2 hole=vec2(dot(h,vx.right),dot(h,vx.up))/hd;
 fragColor=vec4((nucleus-aim)*u_radius*.5,(hole-nucleus)*u_radius*.5);return;
'''
    src=src.replace(marker,diagnostic+marker,1)
    p=gpu.program(src);g=gpu.g
    g.glRenderbufferStorage(p6.ev.egl.GL_RENDERBUFFER,0x8814,1,1);g.glViewport(0,0,1,1)
    def uf(n,x):g.glUniform1f(gpu.loc(p,n),x)
    def u4(n,v):g.glUniform4f(gpu.loc(p,n),*v)
    g.glUniform2f(gpu.loc(p,'u_resolution'),1920,1080)
    uf('u_radius',1.5);uf('u_seed',42);uf('u_dmin',5.4);uf('u_dmax',42)
    u4('u_disk_axis',[0,0,1,0]);u4('u_spin_axis',[0,0,1,0]);u4('u_holes[0]',[0,0,0,0])
    a=np.empty(4,np.float32);errors=[];offsets=[]
    try:
        for kind in (0,2,4,7):
            uf('u_galaxy_kind',kind)
            for f in frames:
                uf('u_time',f[0]);u4('u_zoom',f[1:5]);u4('u_gal',f[5:9]);u4('u_gal2',f[9:13])
                g.glDrawArrays(4,0,3);g.glReadPixels(0,0,1,1,0x1908,0x1406,a.ctypes.data)
                assert np.isfinite(a).all()
                errors.append(float(np.max(np.abs(a[2:])))*1080)
                offsets.append(float(np.max(np.abs(a[:2]))))
        assert max(errors)<.25
        assert max(offsets)<.04
        # Negative control: move the hole away from the shared nucleus.
        u4('u_holes[0]',[2,1,0,0]);g.glDrawArrays(4,0,3)
        g.glReadPixels(0,0,1,1,0x1908,0x1406,a.ctypes.data)
        assert np.max(np.abs(a[2:]))*1080>.25
        print('GPU path samples',len(errors),'max separation px',max(errors),'max frame-height offset',max(offsets))
    finally:
        g.glRenderbufferStorage(p6.ev.egl.GL_RENDERBUFFER,0x8814,256,256);g.glViewport(0,0,256,256)

def test_ballistic_deceleration_and_support():
    # Constant-acceleration segment is monotone until fade-out; support is
    # narrower than half the minimum event spacing, so nearest-event switching
    # happens in zero-emission space.
    age=np.linspace(0,96,1000)
    height=1.5+.8*age-.5*.003*age**2
    speed=.8-.003*age
    assert np.all(np.diff(height)>0) and np.all(np.diff(speed)<0)
    assert speed[-1]*8>2*1.1
    inv=(.8-np.sqrt(.8**2-2*.003*(height-1.5)))/.003
    assert np.max(abs(inv-age))<1e-10

def test_refinement_bake_determinism(gpu):
    src=p6.shader(ROOT/'src/blackhole_galaxy.h')
    p=gpu.program(src);g=gpu.g
    g.glUniform1f(gpu.loc(p,'seed'),42);g.glUniform1i(gpu.loc(p,'kind'),2)
    g.glUniform1f(gpu.loc(p,'refinement'),1)
    a=gpu.draw();b=gpu.draw()
    assert np.array_equal(a,b)
    g.glUniform1f(gpu.loc(p,'refinement'),0)
    assert not np.array_equal(a,gpu.draw())

def test_zoom_star_populations(gpu):
    program = gpu.program(p6.shader(ROOT/'src/blackhole_galaxy.h'))
    try:
        for name, value in [('seed', 42.), ('refinement', -1.), ('zoomPlate', 1.)]:
            gpu.g.glUniform1f(gpu.loc(program, name), value)
        image = gpu.draw()
        total, blue = image[:, :, 0], image[:, :, 1]
        # Blue is a contribution to total flux. Mip filtering must never
        # produce a negative old-star population.
        assert np.all((blue >= 0.) & (blue <= total))
        assert 0 < blue.sum() < total.sum() / 2
        assert 0 < np.count_nonzero(total > .08) < total.size / 16
        assert np.count_nonzero(total > .5) < np.count_nonzero(total > .08)
    finally:
        gpu.g.glDeleteProgram(program)

def test_gpu_ballistic_clump_trajectory(gpu):
    src=(ROOT/'vendor/blackhole/blackhole.frag').read_text()
    src=src.replace('void main(){','void production_main(){',1)
    marker=' return base+JET_EMISSIVITY*ejectTint*clump'
    assert marker in src
    src=src.replace(marker,' return vec3(height,speed,clump);\n'+marker,1)
    src+='''
void main(){
 float h=1.5+(gl_FragCoord.x-.5)*.25;
 float random=skyHash(vec3(7.,42.,3.));
 float phase=h*.45-u_time*.18+mod(u_seed,1021.)*.01;
 vec2 q=vec2(random-.5,fract(random*17.)-.5)*1.4+
        JET_HELIX_AMPLITUDE*vec2(cos(phase),sin(phase));
 vec3 p=vec3(-q*jet_width(h),h);
 fragColor=vec4(jet_emission(p,vec3(0,0,1),vec3(0,0,1)),1);
}'''
    p=gpu.program(src);g=gpu.g
    for name,value in {'u_ejecta':1,'u_ejecta_rate':1,'u_jet_len':80,'u_jet_opening':5,'u_seed':42}.items():
        g.glUniform1f(gpu.loc(p,name),value)
    measured=[]
    for age in [20.,40.,60.]:
        g.glUniform1f(gpu.loc(p,'u_time'),56+age)
        a=gpu.draw()[0]
        want=1.5+.8*age-.0015*age*age
        index=round((want-1.5)/.25)
        assert a[index,2]>.25
        assert abs(a[index,0]-want)<2e-4
        assert abs(a[index,1]-(.8-.003*age))<2e-5
        measured.append(a[index,:2].copy())
    assert measured[2][0]>measured[1][0]>measured[0][0]
    assert measured[2][1]<measured[1][1]<measured[0][1]
    print('GPU clump height/speed',measured)


def test_detached_ring_and_spheroid(gpu):
    # Sample a 256-square grid over the full plate. Leave the model's
    # production support, colours and point spread functions intact.
    src = p6.shader(ROOT/'src/blackhole_galaxy.h')
    src = src.replace('gl_FragCoord.xy/size', 'gl_FragCoord.xy/256.')
    program = gpu.program(src)
    y, x = np.mgrid[:256, :256]
    radius = np.hypot(x-127.5, y-127.5)*12/256
    gap = (radius > 1.1) & (radius < 1.6)
    rim = (radius > 2.25) & (radius < 2.6)
    try:
        gpu.g.glUniform1f(gpu.loc(program, 'seed'), 322.)
        gpu.g.glUniform1i(gpu.loc(program, 'kind'), 6)
        ring = gpu.draw()
        assert ring[rim, 2].mean() > 4 * ring[gap, 2].mean()
        assert ring[rim, 2].mean() > ring[rim, 0].mean()
        gpu.g.glUniform1i(gpu.loc(program, 'kind'), 13)
        sphere = gpu.draw()
        assert np.median(sphere[gap, 0]) > np.median(sphere[rim, 0])
        assert np.max(sphere[radius > 5.8, :3]) == 0
        # The zoom encodes the same wide plate with more precision in the
        # wings. Simulate RGBA8 storage before decoding to linear light.
        gpu.g.glUniform1f(gpu.loc(program, 'zoomPlate'), 1.)
        encoded = gpu.draw()
        wings = (radius > 3.8) & (radius < 5.6)
        linear = sphere[wings, 0]
        recovered = (np.rint(255 * encoded[wings, 0]) / 255) ** 2
        direct = np.rint(255 * linear) / 255
        assert np.median(abs(recovered-linear)) < .25 * np.median(abs(direct-linear))
        assert np.median(sphere[radius < .15, 0]) > 8 * np.median(sphere[rim, 0])
        # A stellar spheroid and a barred disk with the same seed should
        # have different inner gas geometry, even at the highest refinement.
        gpu.g.glUniform1f(gpu.loc(program, 'refinement'), 1.)
        elliptical = gpu.draw()
        gpu.g.glUniform1i(gpu.loc(program, 'kind'), 2)
        barred = gpu.draw()
        inner = radius < 2.
        assert np.mean(abs(elliptical[inner, 3]-barred[inner, 3])) > .01
        assert np.max(elliptical[inner, 3]) < .8
    finally:
        gpu.g.glDeleteProgram(program)


def test_apparent_ellipticity(gpu):
    # Recover the sampler coordinates at a common sky offset. Test the
    # projection independently of seeds and the radial light profile.
    src = (ROOT/'vendor/blackhole/blackhole.frag').read_text()
    src = src.replace('#version 300 es', '#version 300 es\n#define BH_SCENE 4', 1)
    src = src.replace('void main(){', 'void production_main(){', 1)
    marker = 'vec3 c=galDisk(mid)*'
    assert src.count(marker) == 1
    src = src.replace(marker, 'return vec3(mid,1.);\n ' + marker, 1)
    program = gpu.program(src + '''
void main(){
 vec3 p=galaxy(vec3(10000.,0.,0.),normalize(vec3(-1.,-.06,.06)));
 fragColor=vec4(p,1.);
}''')
    try:
        gpu.g.glUniform4f(gpu.loc(program, 'u_zoom'), 10000., 1., 0., 1.)
        for subtype in range(8):
            gpu.g.glUniform1f(gpu.loc(program, 'u_galaxy_kind'), 13 + subtype)
            x, y = gpu.draw()[0, 0, :2]
            assert x == pytest.approx(600., abs=.01)
            assert x/y == pytest.approx(1.-.1*subtype, abs=.001)
    finally:
        gpu.g.glDeleteProgram(program)


def test_projected_radio_jet(gpu):
    # Probe the production outflow in projected disk scale lengths, with
    # constant turbulence so the terminal caps can be isolated.
    src = (ROOT/'vendor/blackhole/blackhole.frag').read_text()
    start = src.index('vec3 radioOutflow(')
    outflow = src[start:src.index('\n}', start)+2]
    program = gpu.program('''#version 300 es
precision highp float;
out vec4 color;
const float u_jet=1.,u_jet_duty=1.,g_fw=.001;
uniform float u_time,u_galaxy_nucleus;
const vec4 u_gal=vec4(1.,.5,2000.,0.),u_zoom=vec4(1.);
uniform float distanceRs;
float noise(vec2 p){return .5;}
''' + outflow + '''
void main(){
 vec3 cam=vec3(distanceRs,0.,0.);
 float h=(gl_FragCoord.x-.5)*.05;
 float off=(gl_FragCoord.y-.5)*.01;
 vec3 ray=normalize(vec3(-10.,off,h));
 vec3 axis=vec3(0.,0.,1.);
 color=vec4(radioOutflow(cam,ray,axis).rgb,radioOutflow(cam,ray,-axis).b);
}''')
    try:
        distance = gpu.loc(program, 'distanceRs')
        host = gpu.loc(program, 'u_galaxy_nucleus')
        gpu.g.glUniform1f(host, -5.)
        gpu.g.glUniform1f(distance, 20000.)
        image = gpu.draw()
        assert image[0, 0, 2] > 10  # luminous nucleus
        assert image[0, 60, 2] > 10 * image[20, 60, 2]  # narrow spine
        assert image[0, 60, 3] > 0  # counterjet
        # Knots on opposite sides travel independently. Compare the beams
        # over several knots instead of matching their phase at one pixel.
        assert image[:6, 25:95, 2].sum() > image[:6, 25:95, 3].sum()
        assert image[0, 169, 0] > 2  # terminal hot spot
        assert image[50, 150, 2] > .02  # extended lobe
        assert image[110, 130, 2] > .02  # cocoon spans the host
        assert image[0, 240, 2] == 0
        gpu.g.glUniform1f(host, -1.)  # M87
        m87 = gpu.draw()
        assert m87[0, 32, 2] > 10 * m87[0, 32, 3]
        assert 0 < m87[50, 85, 2] < .04
        assert m87[0, 169, 0] < .001
        gpu.g.glUniform1f(host, -3.)  # 3C 273
        quasar = gpu.draw()
        assert quasar[:5, 111:161, 2].sum() > quasar[:5, 30:80, 2].sum()
        assert quasar[0, 110, 3] < .001
        gpu.g.glUniform1f(host, -4.)  # TON 618
        compact = gpu.draw()
        assert compact[0, 24, 2] > .01
        assert compact[:, 90:, :3].max() < .001
        gpu.g.glUniform1f(host, -2.)  # Centaurus A
        cen = gpu.draw()
        assert cen[50, 60, 2] > .005 and cen[0, 169, 0] < .001
        gpu.g.glUniform1f(host, -5.)
        for dist in (2500., 1100., 500., 260., 140.):
            gpu.g.glUniform1f(distance, dist)
            image = gpu.draw()
            assert image[0, 60, 2] > 1.  # spine persists into the handoff
            if dist < 300:
                assert image[0, 0, 2] < .01  # resolved shadow stays clear
        gpu.g.glUniform1f(distance, 4000.)
        assert gpu.draw()[160, 210, 2] < .001  # no enlarged backflow
        # Up close this beam starts at the shadow's edge and gains light over
        # two and a half rs. The jets of a feeding hole take over there.
        for dist in (48., 35., 8.):
            gpu.g.glUniform1f(distance, dist)
            close = gpu.draw()
            height = np.arange(close.shape[1]) * (.005 * dist)
            assert close[0, height < 2.3].max() < .001
            root = close[0, (height > 2.6) & (height < 5.), 2]
            assert 0 < root[0] < root[-1]
        # At eight rs, column 125 is five rs above the disk.
        assert close[0, 125, 2] > close[0, 125, 0] > 1.
        assert close[0, 125, 3] > 1.
        assert close[120, 125, 2] < .05
        gpu.g.glUniform1f(host, -1.)
        close_m87 = gpu.draw()
        assert close_m87[0, :55].max() < .001
        assert close_m87[0, 100, 3] == 0.
    finally:
        gpu.g.glDeleteProgram(program)
