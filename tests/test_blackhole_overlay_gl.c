/* SPDX-License-Identifier: Apache-2.0 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "blackhole_overlay.h"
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
    GLuint fbo,tex;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
    for(int fixture=0;fixture<12;fixture++) {
        int font = fixture / 6, f = fixture % 6;
        int gw=bho_font_width(font), gh=bho_font_height(font), tracking=font?1:2;
        int scale=f==1?2:1;
        int w=1920*scale,h=1080*scale;
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
        CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
        glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
        bho_fields fields={0};fields.font=font;bho_layout layout;
        strcpy(fields.obj_class,"single");fields.seed_set=1;fields.seed=12345;
        fields.has_inclination=1;fields.inclination_deg=60;
        fields.render_w=w;fields.render_h=h;fields.scene_time_s=12;fields.reroll_s=288;
        CHECK(bho_layout_build(&layout,&fields,w,h)==0 && layout.n==4);
        if(f>=2)for(int k=0;k<4;k++){
            bho_block *b=&layout.b[k];int z=f==5?4:f-1;
            b->px=gh*z;b->line_count=2;
            strcpy(b->lines[0],"seed 0xcce45b33");
            strcpy(b->lines[1],"Mali-G720 60 fps");
            if(f==5) {
                for(int line=0;line<2;line++) {
                    for(int j=0;j<16;j++) b->lines[line][j]=(char)(32+((k*32+line*16+j)%96));
                    b->lines[line][16]=0;
                }
            }
            b->w=16*(gw+tracking)*z;b->h=(2*gh+1)*z;
            b->x=(k==1||k==3)?w-32-b->w:32;
            b->y=k>=2?h-32-b->h:32;
        }
        /* A stale scene scissor must not suppress the final pass. */
        glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);
        glEnable(GL_CULL_FACE);
        bho_draw(&layout,w,h);
        CHECK(glIsEnabled(GL_CULL_FACE));
        CHECK(glIsEnabled(GL_SCISSOR_TEST));CHECK(glGetError()==GL_NO_ERROR);
        unsigned char *px=malloc((size_t)w*h*4);CHECK(px);
        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
        int lit[4]={0},outside=0;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(px[4*((h-1-y)*w+x)]>0){
            int inside=0;
            for(int k=0;k<layout.n;k++){
                bho_block *b=&layout.b[k];
                if(x+.5>=b->x&&x+.5<b->x+b->w&&y+.5>=b->y&&y+.5<b->y+b->h){lit[k]++;inside=1;}
            }
            if(!inside){if(outside<5)fprintf(stderr,"outside fixture=%d x=%d y=%d\n",fixture,x,y);outside++;}
        }
        for(int k=0;k<4;k++){printf("%dx%d corner %d lit pixels %d\n",w,h,k,lit[k]);CHECK(lit[k]>(f<2?100*scale*scale:100));}
        CHECK(outside==0);
        /* Every glyph texel, including the unlit holes, must match the table. */
        for(int k=0;k<layout.n;k++){
            bho_block *b=&layout.b[k];int z=b->px/gh;
            for(int line=0;line<b->line_count;line++)for(int j=0;b->lines[line][j];j++)
            for(int yy=0;yy<gh*z;yy++)for(int xx=0;xx<gw*z;xx++){
                int x=(int)(b->x+.5f)+j*(gw+tracking)*z+xx;
                int y=(int)(b->y+.5f)+line*(gh+1)*z+yy;
                int expected=(bho_font_atlas(font)[(b->lines[line][j]-32)*gh+yy/z]>>(28-xx/z))&1;
                CHECK((px[4*((h-1-y)*w+x)]>0)==expected);
            }
        }
        free(px);
    }
    {
        /* bho_set_clip limits the text to its box; the caller's scissor is
         * restored afterwards, and turning the clip off draws everything. */
        int w=1920,h=1080;
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
        glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
        bho_layout l;memset(&l,0,sizeof l);l.font=BHO_FONT_HUD;l.n=1;
        bho_block *b=&l.b[0];b->q=0;b->px=bho_font_height(BHO_FONT_HUD)*2;b->line_count=1;
        strcpy(b->lines[0],"MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM");
        b->max_chars=(int)strlen(b->lines[0]);b->x=40;b->y=500;
        int cut=600;
        glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);
        bho_set_clip(1,0,0,cut,h);
        bho_draw(&l,w,h);
        bho_set_clip(0,0,0,0,0);
        GLint box[4];glGetIntegerv(GL_SCISSOR_BOX,box);
        CHECK(glIsEnabled(GL_SCISSOR_TEST));CHECK(box[0]==0&&box[1]==0&&box[2]==1&&box[3]==1);
        unsigned char *px=malloc((size_t)w*h*4);CHECK(px);
        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
        int left=0,right=0;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(px[4*(y*w+x)]>0){if(x<cut)left++;else right++;}
        printf("clip: lit left %d right %d\n",left,right);
        CHECK(left>100);CHECK(right==0);
        glDisable(GL_SCISSOR_TEST);glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        bho_draw(&l,w,h);
        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
        right=0;
        for(int y=0;y<h;y++)for(int x=cut;x<w;x++)if(px[4*(y*w+x)]>0)right++;
        CHECK(right>100);
        glDisable(GL_SCISSOR_TEST);
        free(px);
    }
    bho_release();glDeleteTextures(1,&tex);glDeleteFramebuffers(1,&fbo);
    eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroySurface(d,surface);eglDestroyContext(d,c);eglTerminate(d);return 0;
}
