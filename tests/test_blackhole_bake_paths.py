# SPDX-License-Identifier: Apache-2.0
"""Exercise the engine's bake/probe functions independently of the window harness."""
import os
import re
import shlex
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SCENE = (ROOT / 'src/gles3_blackhole.c').read_text()


def function(signature):
    start = SCENE.index(signature)
    return SCENE[start:SCENE.index('\n}', start) + 2]


def test_kerr_probe_cadence(tmp_path):
    source = r'''
#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#define BH_KERR_MAX_FAILURES 2
#define glUniform1i(...) ((void)0)
#define glUniform2f(...) ((void)0)
#define glActiveTexture(...) ((void)0)
#define glBindTexture(...) ((void)0)
#define pthread_create(...) (1)
typedef struct { struct { atomic_int running,done;int failures,capture_probed,active;
 double next_bake,capture_time,pending_radius,pending_theta,radius,theta; } kerr;
 float observer_R,observer_inc; } State;
static int probes;
static double clock_t0;
static double now(void){return clock_t0;}
static void bh_observer_probe(State*s,float mode){assert(mode==3);probes++;}
static void bh_kerr_upload(State*s,double t){}
static void bh_kerr_bake_failed(State*s,double t){s->kerr.failures++;s->kerr.next_bake=t+8.;}
''' + function('static int bh_kerr_match(') + function('static void bh_kerr_frame(') + r'''
int main(void){
 for(int matched=0;matched<=1;matched++){
  State s={0};s.kerr.radius=32.;s.observer_R=matched?16:0;probes=0;
  for(int i=0;i<240;i++){clock_t0=i/60.;bh_kerr_frame(&s,0,clock_t0);}
  assert(probes==2 && s.kerr.active==matched);
  s.observer_R=20;clock_t0=4.;bh_kerr_frame(&s,0,4.);
  assert(s.kerr.failures==1 && s.kerr.next_bake==12.);
 }
 State s={0};probes=0;
 for(int i=0;i<3;i++)for(int j=0;j<4;j++)bh_kerr_frame(&s,1,i*.01);
 assert(probes==3);
}
'''
    path = tmp_path / 'cadence.c'
    path.write_text(source)
    exe = tmp_path / 'cadence'
    subprocess.run(['cc', str(path), '-o', str(exe), '-lm'], check=True)
    subprocess.run([exe], check=True)


@pytest.mark.parametrize("case", ["off", "sky", "noise", "observer", "contrast", "async"])
def test_bakes_and_observer_on_gles(tmp_path, case):
    """Set BH_TEST_GL_FLAGS for non-pkg-config GLES/EGL installations."""
    flags = os.getenv('BH_TEST_GL_FLAGS')
    if not flags:
        try:
            flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'egl', 'glesv2'], text=True)
        except (OSError, subprocess.CalledProcessError):
            pytest.skip('GLES/EGL development files unavailable')
    pre = r'''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <GLES3/gl3.h>
#include <EGL/egl.h>
#include "blackhole_readback.h"
#include "bh_sky_bake.h"
#include "bh_noise_bake.h"
#include "blackhole_overlay.h"
#include "bh_voxel_points.h"
#include <math.h>
static float g_sample_peak;
static struct {int on;} g_cap;
typedef struct {GLuint sky_tx,noise_tx,observer_vao,observer_fbo,observer_tx,program,vbo;
 GLint observer_probe; int sky_attempted,noise_ready,nucleus;float v[1],observer_R,observer_lens,observer_inc;
 int voxel_active,hole_frame;float hole_at[4];GLuint hole_pbo[3];struct {BhVoxelPoints points;} voxel;} State;
static struct {float nebula;struct {int scene;} sc;} g_b;
static int g_o;
static const char *extras="on";
static const char *ncz_opts_get(int *o,const char *key){return !strcmp(key,"sky-extras")?extras:"on";}
static double now(void){return 0.;}
static void bh_dump_shader(const char *stage,const char *src){(void)stage;(void)src;} /* comp() may call it */
'''
    comp = SCENE.split('static GLuint comp(GLenum t,const char*x){', 1)[1].split('\n', 1)[0]
    source = pre + 'static GLuint comp(GLenum t,const char*x){' + comp + '\n'
    source += next(line for line in SCENE.splitlines() if line.startswith("static uint64_t bh_fnv64(")) + "\n"
    source += next(line for line in SCENE.splitlines() if line.startswith("typedef struct{GLuint pbo;")) + "\n"
    for sig in ('static float bh_sample_async(', 'static void bh_sky_upload(', 'static void bh_noise_upload(', 'static void bh_observer_probe(', 'static float bh_telemetry_sample_corner('):
        source += function(sig) + '\n'
    source += r'''
int main(int argc,char **argv){
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(!eglInitialize(d,NULL,NULL))return 77;
 EGLConfig cfg;EGLint n;const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
 if(!eglChooseConfig(d,attrs,&cfg,1,&n)||!n)return 77;
 EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE},sa[]={EGL_WIDTH,4,EGL_HEIGHT,4,EGL_NONE};
 EGLContext c=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ca);EGLSurface surf=eglCreatePbufferSurface(d,cfg,sa);
 if(!eglMakeCurrent(d,surf,surf,c))return 77;
 State s={0};
 if(!strcmp(argv[1],"off")){extras="off";bh_sky_upload(&s);assert(s.sky_attempted && !s.sky_tx);}
 if(!strcmp(argv[1],"sky")){
  GLuint fb,pbo;glGenFramebuffers(1,&fb);glBindFramebuffer(GL_READ_FRAMEBUFFER,fb);
  glGenBuffers(1,&pbo);glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);
  glPixelStorei(GL_PACK_SKIP_PIXELS,5);bh_sky_upload(&s);
  GLint read;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);assert(read==(GLint)fb);
  assert(s.sky_tx && glGetError()==GL_NO_ERROR);
  glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
  uint64_t hash=UINT64_C(14695981039346656037);unsigned char px[256*256*4];
  for(int face=0;face<6;face++){
   glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,s.sky_tx,0);
   glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,px);assert(glGetError()==GL_NO_ERROR);
   hash=bh_fnv64(hash,px,sizeof px);
  }
  printf("%016llx\n",(unsigned long long)hash);
 }
 if(!strcmp(argv[1],"noise")){
  GLuint buf;glGenBuffers(1,&buf);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,buf);
  glPixelStorei(GL_UNPACK_ROW_LENGTH,900);glPixelStorei(GL_UNPACK_ALIGNMENT,8);
  bh_noise_upload(&s);assert(s.noise_ready && s.noise_tx && glGetError()==GL_NO_ERROR);
  GLint value;glGetIntegerv(GL_UNPACK_ALIGNMENT,&value);assert(value==8);
  glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&value);assert(value==(GLint)buf);
  glGetIntegerv(GL_UNPACK_ROW_LENGTH,&value);assert(value==900);
 }
 if(!strcmp(argv[1],"contrast")){
  float scene[16*16*3]={0};bho_block block={.x=-2,.y=0,.w=11,.h=8};glViewport(1,0,15,16);
  for(int y=8;y<16;y++)for(int x=1;x<9;x++)for(int c=0;c<3;c++)scene[3*(y*16+x)+c]=1.f;
  assert(bh_telemetry_sample_corner(&block,16,16,scene,NULL)>.999f && g_sample_peak>.999f);
  block.y=8;assert(bh_telemetry_sample_corner(&block,16,16,scene,NULL)==0 && g_sample_peak==0);
 }
 if(!strcmp(argv[1],"async")){
  /* A live frame gets the answer on the next call, never by waiting; a
   * capture gets it at once. Pack state is left as it was. */
  BhSample q={0};bho_block block={.x=0,.y=0,.w=4,.h=4};glViewport(0,0,4,4);
  GLuint mine;glGenBuffers(1,&mine);glBindBuffer(GL_PIXEL_PACK_BUFFER,mine);
  glClearColor(1,1,1,1);glClear(GL_COLOR_BUFFER_BIT);
  assert(bh_telemetry_sample_corner(&block,4,4,NULL,&q)==-1.f && q.fence);
  GLint bound;glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&bound);assert(bound==(GLint)mine);
  glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);glFinish();
  assert(bh_telemetry_sample_corner(&block,4,4,NULL,&q)>.999f && g_sample_peak>.999f);
  glFinish();assert(bh_telemetry_sample_corner(&block,4,4,NULL,&q)==0.f);
  g_cap.on=1;glClearColor(1,1,1,1);glClear(GL_COLOR_BUFFER_BIT);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
  assert(bh_telemetry_sample_corner(&block,4,4,NULL,&q)>.999f);
  assert(glGetError()==GL_NO_ERROR);
 }
 if(!strcmp(argv[1],"observer")){
  GLuint v=comp(GL_VERTEX_SHADER,"#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}"),
   f=comp(GL_FRAGMENT_SHADER,"#version 300 es\nprecision highp float;uniform float probe;out vec4 color;void main(){color=vec4(12.,2.,probe,1.);}");
  s.program=glCreateProgram();glAttachShader(s.program,v);glAttachShader(s.program,f);glLinkProgram(s.program);
  s.observer_probe=glGetUniformLocation(s.program,"probe");
  float verts[]={-1,-1,1,-1,-1,1,-1,1,1,-1,1,1};glGenBuffers(1,&s.vbo);glBindBuffer(GL_ARRAY_BUFFER,s.vbo);glBufferData(GL_ARRAY_BUFFER,sizeof verts,verts,GL_STATIC_DRAW);
  glEnable(GL_SCISSOR_TEST);glScissor(2,2,2,2);glEnable(GL_BLEND);glBlendFunc(GL_ZERO,GL_ZERO);
  GLuint buf;glGenBuffers(1,&buf);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,buf);
  glColorMask(GL_FALSE,GL_TRUE,GL_TRUE,GL_FALSE);
  bh_observer_probe(&s,3.f);assert(s.observer_R==12 && s.observer_lens==2 && s.observer_inc==3);
  GLboolean mask[4];glGetBooleanv(GL_COLOR_WRITEMASK,mask);assert(!mask[0] && mask[1] && mask[2] && !mask[3]);
  assert(glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND));
 }
}
'''
    path = tmp_path / 'bakes.c'
    path.write_text(source)
    exe = tmp_path / 'bakes'
    subprocess.run(['cc', '-Isrc', str(path), 'src/bh_noise_bake.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c', '-lm', '-o', str(exe), *shlex.split(flags)], cwd=ROOT, check=True)
    env = dict(os.environ)
    env.pop('NCZ_BH_SKY_HASH', None)
    if case == 'sky':
        env['NCZ_BH_SKY_HASH'] = '1'
    proc = subprocess.run([exe, case], env=env, capture_output=True, text=True)
    if proc.returncode == 77:
        pytest.skip('No GLES3 pbuffer context')
    assert proc.returncode == 0, (case, proc.stderr)
    if case == "sky":
        assert re.search(r"sky hash=([0-9a-f]{16})", proc.stderr)[1] == proc.stdout.strip()


def test_capture_readbacks_are_checked_and_pack_safe():
    longcap = function('static void bh_capture(State*s,int w,int h){')
    still = function('static int bh_capture_still(State*s){')
    assert 'glReadPixels(' not in longcap + still
    assert longcap.count('bh_read_draw_pixels(') == 2
    # Count guarded calls with optional whitespace to be robust against formatting changes
    guarded = len(re.findall(r'if\s*\(\s*!?\s*bh_read_draw_pixels\s*\(', longcap))
    assert guarded == 2
    assert still.count('if(!bh_read_pixels(') == 3


def test_first_draw_readbacks_require_perf_logging():
    draw = function('static void draw_blackhole(ModeInfo*m){')
    assert 'if(!once&&_ft_enabled){' in draw
    assert draw.index('if(!once&&_ft_enabled){') < draw.index('bh_read_draw_pixels(')


def test_shader_dump_creates_every_missing_directory_level(tmp_path):
    """bh_dump_shader must create nested directories, not just the last one.

    NCZ_BH_DUMP_SHADERS may name a path with several missing levels (the
    docs suggest build/shaders-dump). A single mkdir on the final component
    fails when the parent is absent, so the dump silently writes nothing.
    The harness below compiles the engine's own bh_mkdirs/bh_dump_shader
    against a stub scene counter and checks a nested dump lands on disk.
    """
    mkdirs = function('static void bh_mkdirs(const char *path){')
    dump = function('static void bh_dump_shader(const char *stage,const char *src){')
    assert 'bh_mkdirs(path)' in dump, "dump must create the directory tree"
    assert 'mkdir(path,0755);' not in dump, "a single mkdir cannot make nested paths"
    root = tmp_path / "build"
    source = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
struct { struct { int scene; } sc; } g_b;
''' + mkdirs + '\n' + dump + r'''
int main(int argc,char **argv){
 g_b.sc.scene=0;
 setenv("NCZ_BH_DUMP_SHADERS",argv[1],1);
 bh_dump_shader("frag","void main(){}\n");
 struct stat st;
 char probe[4096];
 snprintf(probe,sizeof probe,"%s/frag-0-0.glsl",argv[1]);
 if(stat(probe,&st)!=0)return 1;
 return 0;
}
'''
    exe = tmp_path / "dump_test"
    comp = subprocess.run(
        ['gcc', '-x', 'c', '-', '-o', str(exe), '-D_GNU_SOURCE'],
        input=source, capture_output=True, text=True,
    )
    assert comp.returncode == 0, comp.stderr
    target = tmp_path / "build" / "shaders-dump"
    proc = subprocess.run([str(exe), str(target)], capture_output=True, text=True)
    assert proc.returncode == 0, (proc.stdout, proc.stderr)
    assert target.is_dir()
    assert (target / "frag-0-0.glsl").is_file()
