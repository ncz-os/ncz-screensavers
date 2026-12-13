/* SPDX-License-Identifier: Apache-2.0 */
int main(int argc,char **argv){
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(!eglInitialize(d,NULL,NULL))return 77;
 EGLConfig cfg;EGLint n;const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
 if(!eglChooseConfig(d,attrs,&cfg,1,&n)||!n)return 77;
 EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE},sa[]={EGL_WIDTH,8,EGL_HEIGHT,8,EGL_NONE};
 EGLContext c=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ca);EGLSurface surf=eglCreatePbufferSurface(d,cfg,sa);
 if(!eglMakeCurrent(d,surf,surf,c))return 77;
 State s={0};s.last_fade=1;
 const float quad[]={-1,-1,1,-1,-1,1,-1,1,1,-1,1,1};glGenBuffers(1,&s.vbo);glBindBuffer(GL_ARRAY_BUFFER,s.vbo);
 glBufferData(GL_ARRAY_BUFFER,sizeof quad,quad,GL_STATIC_DRAW);
 int msaa=!strcmp(argv[1],"msaa"),fp=!strcmp(argv[1],"float");
 GLuint rb,out;glGenRenderbuffers(1,&rb);glBindRenderbuffer(GL_RENDERBUFFER,rb);
 glRenderbufferStorageMultisample(GL_RENDERBUFFER,msaa?4:0,fp?GL_RGBA16F:GL_RGBA8,8,8);
 glGenFramebuffers(1,&out);glBindFramebuffer(GL_FRAMEBUFFER,out);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE||glGetError())return 77;
 if(!strncmp(argv[1],"film",4)){
  no_half=!strcmp(argv[1],"film8");
  if(!no_half&&!strstr((const char*)glGetString(GL_EXTENSIONS),"color_buffer_float")&&
     !strstr((const char*)glGetString(GL_EXTENSIONS),"color_buffer_half_float"))return 77;
  for(int i=0;i<3;i++){
   int size=i==2?4:8;glViewport(0,0,size,size);int before=checks;
   assert(bh_film_begin(&s,size,size));if(i==1)assert(before==checks);
   glClearColor(.125f,.5f,.875f,1);glClear(GL_COLOR_BUFFER_BIT);bh_film_end(&s,out);
   unsigned char px[4];glReadPixels(1,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,px);
   assert(abs(px[0]-32)<=1&&abs(px[1]-128)<=1&&abs(px[2]-223)<=1&&glGetError()==GL_NO_ERROR);
  }
  return 0;
 }
 for(int i=0;i<3;i++){
  int size=i==2?4:8;glViewport(0,0,size,size);assert(bh_taa_begin(&s,size,size,0));
  glClearColor(.125f,.5f,.875f,1);glClear(GL_COLOR_BUFFER_BIT);
  bh_taa_end(&s,out,i*.016,0,0);GLenum err=glGetError();if(err){fprintf(stderr,"TAA GL error %#x\n",err);return 1;}
  GLint bound;glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&bound);assert((GLuint)bound==out);
  // Inspect the stored history independently of the presentation target.
  GLuint verify;glGenFramebuffers(1,&verify);glBindFramebuffer(GL_FRAMEBUFFER,verify);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s.taa.history,0);
  unsigned char pixel[4];glReadPixels(1,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
  assert(abs(pixel[0]-32)<=1 && abs(pixel[1]-128)<=1 && abs(pixel[2]-223)<=1);
  // Convert/resolve to a matching single-sample attachment before checking the destination.
  GLuint dst;glGenRenderbuffers(1,&dst);glBindRenderbuffer(GL_RENDERBUFFER,dst);
  glRenderbufferStorage(GL_RENDERBUFFER,fp?GL_RGBA16F:GL_RGBA8,8,8);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,dst);
  glBindFramebuffer(GL_READ_FRAMEBUFFER,out);glBlitFramebuffer(0,0,size,size,0,0,size,size,GL_COLOR_BUFFER_BIT,GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER,verify);
  if(fp){float v[4];glReadPixels(1,1,1,1,GL_RGBA,GL_FLOAT,v);assert(v[0]>.12&&v[0]<.13&&v[1]>.49&&v[1]<.51&&v[2]>.86&&v[2]<.89);}
  else{glReadPixels(1,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);assert(abs(pixel[0]-32)<=1&&abs(pixel[1]-128)<=1&&abs(pixel[2]-223)<=1);}
  assert(glGetError()==GL_NO_ERROR);glDeleteRenderbuffers(1,&dst);glDeleteFramebuffers(1,&verify);
 }
}
