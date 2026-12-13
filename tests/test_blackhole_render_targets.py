# SPDX-License-Identifier: Apache-2.0
"""Run production TAA passes on a small EGL surface. Override pkg-config with BH_TEST_GL_FLAGS."""
import os
from pathlib import Path
import shlex
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
SCENE = (ROOT / 'src/gles3_blackhole.c').read_text()


def function(signature):
    start = SCENE.index(signature)
    return SCENE[start:SCENE.index('\n}', start) + 2]


@pytest.fixture(scope='module')
def renderer(tmp_path_factory):
    flags = os.getenv('BH_TEST_GL_FLAGS')
    if not flags:
        try:
            flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'egl', 'glesv2'], text=True)
        except (OSError, subprocess.CalledProcessError):
            pytest.skip('GLES/EGL development files unavailable')
    tmp = tmp_path_factory.mktemp('targets')
    pre = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "bh_taa.h"
#include "bh_flight_film.h"
typedef struct { BhTaa taa; GLuint vbo,film_program,film_tex,film_fbo; int film_w,film_h,film_ready; long cycle_k;float last_fade; } State;
static int g_o;
#define ncz_opts_get_float(o,k) (!strcmp(k,"edge-ca")?.01:0.)
#define bh_flight_active() 1
static int no_half,checks;
static GLenum film_status(GLenum target){
 checks++;GLenum status=glCheckFramebufferStatus(target);
 if(no_half && status==GL_FRAMEBUFFER_COMPLETE){GLint type;
  glGetFramebufferAttachmentParameteriv(target,GL_COLOR_ATTACHMENT0,GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE,&type);
  if(type==GL_FLOAT)return GL_FRAMEBUFFER_UNSUPPORTED;
 }
 return status;
}
#define bh_taa_enabled() 1
static void bh_dump_shader(const char *stage,const char *src){(void)stage;(void)src;} /* comp() may call it */
'''
    comp = next(line for line in SCENE.splitlines() if line.startswith('static GLuint comp(GLenum t,const char*x){'))
    body = (ROOT / 'tests/blackhole_render_targets.inc').read_text()
    src = tmp / 'target.c'
    src.write_text('\n'.join((pre, comp, function('static int bh_taa_begin('), function('static void bh_taa_end('), '#define glCheckFramebufferStatus film_status', function('static int bh_film_begin('), '#undef glCheckFramebufferStatus', function('static void bh_film_end('), body)))
    exe = tmp / 'target'
    subprocess.run(['cc', '-I' + str(ROOT/'src'), str(src), '-o', str(exe), *shlex.split(flags)], check=True)
    return exe


@pytest.mark.parametrize('target', ['byte', 'float', 'msaa'])
def test_taa_history(renderer, target):
    run = subprocess.run([renderer, target])
    if run.returncode == 77:
        pytest.skip('requested GLES configuration unavailable')
    run.check_returncode()


@pytest.mark.parametrize('target', ['film16', 'film8'])
def test_film_target(renderer, target):
    run = subprocess.run([renderer, target])
    if run.returncode == 77:
        pytest.skip('requested GLES configuration unavailable')
    run.check_returncode()


@pytest.mark.skipif(os.name != "posix", reason="uses fork to interleave two cache writers")
def test_overlapping_program_cache_writers(tmp_path):
    """Pause the first saver after its temporary file is open; a second saver publishes."""
    src = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
typedef int GLint,GLsizei;typedef unsigned GLenum,GLuint;
#define GL_PROGRAM_BINARY_LENGTH 0
#define glGetProgramiv(p,q,len) (*(len)=32)
#define glGetProgramBinary(p,l,n,f,buf) (*(n)=l,*(f)=1,memset(buf,p,l))
#define SDL_RenamePath(a,b) (rename(a,b)==0)
#define SDL_RemovePath(a) (unlink(a)==0)
static int ready[2],done[2],first;
static int SDL_SaveFile(const char *path,const void *data,size_t n){
 FILE *f=fopen(path,"wb");assert(f);char c='x';
 if(first){assert(write(ready[1],&c,1)==1);assert(read(done[0],&c,1)==1);}
 assert(fwrite(data,1,n,f)==n);return fclose(f)==0;
}
''' + function('static void bh_cache_store(') + r'''
int main(void){
 assert(!pipe(ready)&&!pipe(done));int pid=fork();assert(pid>=0);
 if(!pid){first=1;bh_cache_store(1,"program.bin");_exit(0);}
 char c;assert(read(ready[0],&c,1)==1);bh_cache_store(2,"program.bin");
 FILE *published=fopen("program.bin","rb");assert(published);
 assert(write(done[1],&c,1)==1);int st;assert(waitpid(pid,&st,0)==pid&&st==0);
 assert(!fseek(published,8,SEEK_SET));for(int i=0;i<32;i++)assert(fgetc(published)==2);
}
'''
    path = tmp_path/'cache.c'
    path.write_text(src)
    exe = tmp_path/'cache'
    subprocess.run(['cc', str(path), '-o', str(exe)], check=True)
    subprocess.run([exe], cwd=tmp_path, check=True)
