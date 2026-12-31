/* SPDX-License-Identifier: Apache-2.0 */
/* The data panel's GL presenter: draw a CPU-rendered panel into an off-screen
 * framebuffer at twice its size and check every pixel against the CPU image
 * (nearest upscale, row 0 = top). Skipped (77) where no GLES3 context exists. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "blackhole_datapanel.h"
#include "blackhole_objects.h"
#define CHECK(c) do {if(!(c)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c);return 1;}}while(0)
int main(void) {
#if defined(__APPLE__) || defined(_WIN32)
    EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
#else
    EGLDisplay d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,NULL,NULL);
#endif
    if(!eglInitialize(d,NULL,NULL))return 77;
    EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
    EGLConfig cfg; EGLint n; eglBindAPI(EGL_OPENGL_ES_API);
    if(!eglChooseConfig(d,attrs,&cfg,1,&n)||!n)return 77;
    EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    EGLContext c=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ca);
    EGLint sa[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
    EGLSurface surface=eglCreatePbufferSurface(d,cfg,sa);
    if(surface==EGL_NO_SURFACE || !eglMakeCurrent(d,surface,surface,c))return 77;

    int lw=480,lh=270,k=2,w=lw*k,h=lh*k;
    bhd_state st; bhd_state_init(&st); st.valid=1;
    snprintf(st.preset,sizeof st.preset,"m87-star"); snprintf(st.scene,sizeof st.scene,"single");
    st.mass_msun=6.5e9; st.has_view=1; st.view_deg=73; st.jet=1; st.sim_s=1; st.time_rate=1;
    snprintf(st.accretion,sizeof st.accretion,"riaf");
    bhd_view v; bhd_compose(&st,0.5,10,3,&v);
    unsigned char *cpu=malloc((size_t)lw*lh*4),*px=malloc((size_t)w*h*4);
    CHECK(cpu&&px&&bhd_render(&v,lw,lh,3,cpu)==0);

    GLuint fbo,tex;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glClearColor(1,0,1,1);glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);   /* a stale scissor must not clip the panel */
    glEnable(GL_BLEND);
    bhdg_present(cpu,lw,lh,w,h,1);
    CHECK(glGetError()==GL_NO_ERROR);
    bhdg_present(cpu,lw,lh,w,h,0);   /* a second frame without a re-upload draws the same picture */
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
    CHECK(glGetError()==GL_NO_ERROR);
    long bad=0,magenta=0;
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        const unsigned char*g=px+4*((size_t)(h-1-y)*w+x),*e=cpu+4*((size_t)(y/k)*lw+(x/k));
        if(g[0]==255&&g[1]==0&&g[2]==255)magenta++;
        if(g[0]!=e[0]||g[1]!=e[1]||g[2]!=e[2])bad++;
    }
    fprintf(stderr,"mismatch %ld magenta %ld\n",bad,magenta);
    CHECK(magenta==0);
    CHECK(bad==0);
    bhdg_release();
    free(cpu);free(px);
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(d,surface);eglDestroyContext(d,c);eglTerminate(d);return 0;
}
