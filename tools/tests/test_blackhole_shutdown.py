"""Execute production shutdown with a dispatch that dies on calls after loss.

No vendor driver is needed. The simulated exit runs vendor teardown BEFORE
application atexit, reproducing the NVIDIA handler registration order.
"""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]

def function(src, name):
    start = src.index('static void ' + name + '(')
    brace = src.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (src[end] == '{') - (src[end] == '}')
        end += 1
    return src[start:end]

def test_shutdown_dispatch(tmp_path):
    harness = (ROOT/'src/gles3_harness.c').read_text()
    scene = (ROOT/'src/gles3_blackhole.c').read_text()
    fini = function(harness, 'app_fini')
    release = function(scene, 'free_blackhole')
    # Drive the actual success branch; a plain exit invokes vendor loss first.
    completion = re.search(r'if\(\+\+g_cap.i>=g_cap.n\)\{([^}]+)\}', scene)[1]
    fields = sorted(set(re.findall(r'a->(\w+)', fini)) - {'mi', 'configured'})
    wl = sorted(set(re.findall(r'\b(wl_\w+|zwlr_\w+|xdg_\w+)\(', fini)))
    pre = '''#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
typedef unsigned GLuint;
typedef struct {void *data;} ModeInfo;
typedef struct {GLuint program,fbo,current,history;} Taa;
typedef struct {Taa taa;GLuint observer_fbo,observer_tx,trajectory_tx[3],noise_tx,sky_tx,galaxy_tx,galaxy_near_tx,vbo,program;} State;
static struct {int i,n;GLuint fbo,tex;float *acc,*row;} g_cap;
static int current=1, calls=0, terminated=0;
static void dispatch(void){assert(current && !terminated);calls++;}
#define glDeleteProgram(x) dispatch()
#define glDeleteFramebuffers(n,x) dispatch()
#define glDeleteTextures(n,x) dispatch()
#define glDeleteBuffers(n,x) dispatch()
#define bho_release() dispatch()
#define EGL_NO_CONTEXT 0
#define EGL_NO_SURFACE 0
#define EGL_NO_DISPLAY 0
#define eglMakeCurrent(d,s,t,c) (current=!!(c),1)
#define eglDestroyContext(d,c) assert(!current)
#define eglDestroySurface(d,s) assert(!current)
#define eglTerminate(d) (terminated=1)
'''
    pre += '\n'.join('#define '+name+'(x) ((void)0)' for name in wl)
    pre += '\nstruct app {bool configured;ModeInfo mi;'+''.join('void *'+f+';' for f in fields)+'};\n'
    pre += release + '\nstatic struct {void (*free_cb)(ModeInfo*);} table={free_blackhole}, *hack=&table;\n'
    pre += fini
    pre += '''
static struct app a;
static void simulated_exit(int code){
    assert(code==0);current=0;terminated=1;
    app_fini(&a); /* vendor exit handler precedes our registered fallback */
}
#define exit simulated_exit
static void ncz_harness_die(int code){app_fini(&a);simulated_exit(code);}
int main(void){
 a.configured=true;a.egl_context=(void*)1;a.egl_display=(void*)1;
 a.mi.data=calloc(1,sizeof(State));g_cap.n=1;
'''+completion+'''
 assert(calls>0);int before=calls;
 free_blackhole(&a.mi);app_fini(&a);
 assert(calls==before && a.mi.data==NULL && !a.configured);
 return 0;
}
'''
    c = tmp_path/'shutdown.c';c.write_text(pre)
    exe = tmp_path/'shutdown'
    subprocess.run(['cc','-std=c11',str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
