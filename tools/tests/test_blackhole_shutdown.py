"""Execute production shutdown with a dispatch that dies on calls after loss.

No vendor driver is needed. The simulated exit runs vendor teardown BEFORE
application atexit, reproducing the NVIDIA handler registration order.

The bake stub runs until the cancel flag is set: free_blackhole must store
cancel before pthread_join, otherwise dismissal blocks for the whole bake
(the join here would never return).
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
    wl = sorted(set(re.findall(r'\b(wl_\w+|wp_\w+|zwlr_\w+|xdg_\w+)\(', fini)))
    pre = '''#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>
typedef unsigned GLuint;
typedef struct {void *data;} ModeInfo;
typedef struct {GLuint program,fbo,current,history,next;} Taa;
typedef struct {void *v;size_t n,cap;} BhspTable;
typedef struct {BhspTable *vals;char **owned_dyn;int owned_count;} BhspLearner;
static void bhsp_table_free(BhspTable *t){(void)t;}
static void bhsp_learner_free(BhspLearner *l){(void)l;}
static void bhsp_merged_free(char **names,int count){(void)names;(void)count;}
typedef struct {
 void *cluster;Taa taa;
 struct {atomic_int running,cancel;pthread_t worker;GLuint texture;float *data;} kerr;
 BhspLearner spec_learn;BhspTable spec_snap,spec_kick_tab,spec_pre;int spec_pre_live;char **spec_pre_dyn;int spec_pre_n;GLuint spec_program,spec_generic;char *spec_src;
 /* Mirror the production State members that free_blackhole touches (the
 * infall/beam/film groups). The mock only needs the touched members, but it
 * must declare all of them or the extracted production function stops
 * compiling whenever State grows. */
 GLuint infall_program,infall_fbo,infall_bodies,infall_camera;
 GLuint beam_program,film_program,film_fbo,film_tex;GLuint beam_fbo[2],beam_tex[2];
 GLuint observer_vao,observer_fbo,observer_tx,meter_fbo,meter_rb,delay_tx,thermal_tx,trajectory_tx[3],noise_tx,frag_maps_tx,body_vol_tx,sky_tx,galaxy_tx,galaxy_near_tx,galaxy_stars_tx,bb_lut_tx,vbo,program;
} State;
static struct {int i,n;GLuint fbo,tex;float *acc,*row;} g_cap;
static int current=1, calls=0, terminated=0, joined=0;
static void dispatch(void){assert(current && !terminated);calls++;}
static void *bake(void *arg){
 State *s=arg;
 s->kerr.data=malloc(sizeof(float));
 assert(s->kerr.data);
 /* A long-running bake: only the cancel flag may stop it. Without the
  * cancel store in free_blackhole the join below would never return. */
 while(!atomic_load_explicit(&s->kerr.cancel,memory_order_relaxed)){
  struct timespec ts={0,1000000};nanosleep(&ts,NULL);
 }
 return NULL;
}
static int join_bake(pthread_t worker,void **result){
 int status=pthread_join(worker,result);
 assert(status==0);
 joined++;
 return status;
}
#define pthread_join join_bake
#define glDeleteVertexArrays(n,x) dispatch()
#define glDeleteRenderbuffers(n,x) dispatch()
#define glDeleteProgram(x) dispatch()
#define glDeleteFramebuffers(n,x) dispatch()
#define glDeleteTextures(n,x) dispatch()
#define glDeleteBuffers(n,x) dispatch()
#define bho_release() dispatch()
#define WL_SEAT_RELEASE_SINCE_VERSION 0
#define WL_KEYBOARD_RELEASE_SINCE_VERSION 0
#define WL_POINTER_RELEASE_SINCE_VERSION 0
#define ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION 0
#define EGL_NO_CONTEXT 0
#define EGL_NO_SURFACE 0
#define EGL_NO_DISPLAY 0
#define eglMakeCurrent(d,s,t,c) (current=!!(c),1)
#define eglDestroyContext(d,c) assert(!current)
#define eglDestroySurface(d,s) assert(!current)
#define eglTerminate(d) (terminated=1)
'''
    # Version queries return a number; every other protocol call is a no-op.
    pre += '\n'.join('#define '+name+('(x) (0)' if name.endswith('_get_version') else '(x) ((void)0)') for name in wl)
    pre += '\n' + '\n'.join('#define '+n+' 1' for n in sorted(set(re.findall(r'\b([A-Z][A-Z0-9_]*_SINCE_VERSION)\b', fini))))
    pre += '\nstruct app {bool configured;ModeInfo mi;'+''.join('void *'+f+';' for f in fields)+'};\n'
    pre += 'static void drop_pointer(struct app *a){a->pointer=NULL;}\nstatic void drop_keyboard(struct app *a){a->keyboard=NULL;}\n'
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
 State *s=calloc(1,sizeof(State));assert(s);
 a.mi.data=s;g_cap.n=1;
 assert(pthread_create(&s->kerr.worker,NULL,bake,s)==0);
 s->kerr.running=1;
'''+completion+'''
 assert(calls>0 && joined==1);int before=calls;
 free_blackhole(&a.mi);app_fini(&a);
 assert(calls==before && a.mi.data==NULL && !a.configured);
 return 0;
}
'''
    c = tmp_path/'shutdown.c';c.write_text(pre)
    exe = tmp_path/'shutdown'
    subprocess.run(['cc','-std=c11','-pthread',str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
