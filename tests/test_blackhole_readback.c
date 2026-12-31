/* SPDX-License-Identifier: Apache-2.0 */
#undef NDEBUG
#include <assert.h>
#include <string.h>
typedef int GLenum;
typedef int GLint;
enum {GL_NO_ERROR,GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,GL_PACK_SKIP_PIXELS,
      GL_PACK_SKIP_ROWS,GL_READ_FRAMEBUFFER_BINDING,GL_DRAW_FRAMEBUFFER_BINDING,
      GL_PIXEL_PACK_BUFFER_BINDING,GL_READ_FRAMEBUFFER,GL_PIXEL_PACK_BUFFER,GL_RGBA};
static int state[]={0,8,31,5,7,19,23,29},lost,calls,reads;
static int glGetError(void){calls++;return lost;}
static void glGetIntegerv(int key,int *v){*v=state[key];}
static void glBindFramebuffer(int key,int v){assert(key==GL_READ_FRAMEBUFFER);state[GL_READ_FRAMEBUFFER_BINDING]=v;}
static void glBindBuffer(int key,int v){assert(key==GL_PIXEL_PACK_BUFFER);state[GL_PIXEL_PACK_BUFFER_BINDING]=v;}
static void glPixelStorei(int key,int v){state[key]=v;}
static void glReadPixels(int x,int y,int w,int h,int fmt,int type,void *dst){
    assert(x==2 && y==3 && w==1 && h==1 && fmt==GL_RGBA && type==99 && dst);
    assert(state[1]==1 && !state[2] && !state[3] && !state[4] && state[5]==state[6] && !state[7]);
    reads++;
}
#include "blackhole_readback.h"
int main(void){
    int saved[8],pixel;
    memcpy(saved,state,sizeof state);
    assert(bh_read_draw_pixels(2,3,1,1,99,&pixel));
    assert(reads==1 && !memcmp(state,saved,sizeof state));
    assert(!bh_read_draw_pixels(2,3,0,1,99,&pixel));
    assert(!bh_read_draw_pixels(2,3,1,1,99,NULL));
    assert(reads==1 && !memcmp(state,saved,sizeof state));
    calls=0;lost=1;
    assert(!bh_read_draw_pixels(2,3,1,1,99,&pixel));
    assert(calls==BH_READ_ERROR_LIMIT && reads==1 && !memcmp(state,saved,sizeof state));
    return 0;
}
