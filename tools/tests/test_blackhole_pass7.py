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
