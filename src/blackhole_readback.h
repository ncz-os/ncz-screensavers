/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_READBACK_H
#define BLACKHOLE_READBACK_H
#define BH_READ_ERROR_LIMIT 16
/* Read the current read target using tightly packed client memory. */
static int bh_read_pixels_to(int x,int y,int w,int h,GLenum type,unsigned pbo,void *dst) {
    static const GLenum fields[]={GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,
                                  GL_PACK_SKIP_PIXELS,GL_PACK_SKIP_ROWS};
    GLint saved[4],buffer;
    int i;
    if((!pbo&&!dst)||w<=0||h<=0)return 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&buffer);
    for(i=0;i<4;i++)glGetIntegerv(fields[i],&saved[i]);
    if(glGetError()!=GL_NO_ERROR)return 0;
    glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);
    for(i=0;i<4;i++)glPixelStorei(fields[i],i==0?1:0);
    int ok=glGetError()==GL_NO_ERROR;
    if(ok){
        glReadPixels(x,y,w,h,GL_RGBA,type,dst);
        ok=glGetError()==GL_NO_ERROR;
    }
    for(i=0;i<4;i++)glPixelStorei(fields[i],saved[i]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,buffer);
    return ok;
}
static int bh_read_pixels(int x,int y,int w,int h,GLenum type,void *dst) {
    return bh_read_pixels_to(x,y,w,h,type,0,dst);
}
/* Read the draw target and restore the independent read binding. */
static int bh_read_draw_to(int x,int y,int w,int h,GLenum type,unsigned pbo,void *dst) {
    GLint read,draw;
    int i;
    if((!pbo&&!dst)||w<=0||h<=0)return 0;
    for(i=0;i<BH_READ_ERROR_LIMIT;i++)
        if(glGetError()==GL_NO_ERROR)break;
    if(i==BH_READ_ERROR_LIMIT)return 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,draw);
    int ok=glGetError()==GL_NO_ERROR&&bh_read_pixels_to(x,y,w,h,type,pbo,dst);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
    return ok;
}
static int bh_read_draw_pixels(int x,int y,int w,int h,GLenum type,void *dst) {
    return bh_read_draw_to(x,y,w,h,type,0,dst);
}
#endif
