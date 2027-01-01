/* SPDX-License-Identifier: Apache-2.0 */
/* Production traceSingle, actual R32F atlases and framebuffer readback.
 * Face-on opaque annulus fixture; shadow-only sky separates capture from
 * foreground emission, which is physically permitted inside b_c. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bh_trajectory.h"
#include "blackhole_thermal.h"
#include "blackhole_delay.h"
#include "blackhole_shear.h"
#define CHECK(c) do{if(!(c)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#c);return 1;}}while(0)
static GLuint shader(GLenum type,const char *src){
 GLuint s=glCreateShader(type);glShaderSource(s,1,&src,NULL);glCompileShader(s);
 GLint ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[65536];glGetShaderInfoLog(s,sizeof log,NULL,log);fprintf(stderr,"COMPILE %d: %s\n",type,log);return 0;}return s;
}
int main(int argc,char **argv){
 CHECK(argc==2);
 EGLDisplay d=eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
 if(!eglInitialize(d,NULL,NULL))return 77;
 EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_NONE};
 EGLConfig cfg;EGLint n;eglBindAPI(EGL_OPENGL_ES_API);
 if(!eglChooseConfig(d,attrs,&cfg,1,&n)||!n)return 77;
 EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
 EGLContext ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ca);
 if(!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,ctx))return 77;
 FILE *f=fopen(argv[1],"rb");CHECK(f);fseek(f,0,SEEK_END);long len=ftell(f);rewind(f);
 char *src=calloc(len+4000,1),*raw=calloc(len+1,1);CHECK(src&&raw);CHECK(fread(raw,1,len,f)==(size_t)len);fclose(f);
 strcpy(src,"#version 300 es\n#define main sceneMain\n");
 strcat(src,strchr(raw,'\n')+1);
 strcat(src,"\n#undef main\nuniform float diagnostic,thermalRatio,testIncl;\nuniform vec3 spectralRatio;\nvoid main(){\n"
 "if(diagnostic>6.5){float phase=shearAngle(.7,4.);\n"
 "fragColor=vec4(float(abs(sin(phase)-thermalRatio)<.00002));return;}\n"
 "if(diagnostic>5.5){vec3 cam=vec3(0,0,30),rt=vec3(1,0,0);\n"
 "vec2 uv=(2.*gl_FragCoord.xy/u_resolution-1.)*.26;vec3 ray=normalize(vec3(uv,-1.));\n"
 "vec3 c,ds,os,dust;float tr,b;bool hit;g_dout=u_disk_out;g_fw=.001;g_hit=-1.;\n"
 "traceSingle(cam,ray,vec3(0,0,1),rt,0.,c,tr,hit,b,ds,os,dust);\n"
 "fragColor=vec4(c*.25,(g_hit+1.)/4.);return;}\n"
 "if(diagnostic>4.5){g_dout=13.;g_fw=.0001;vec3 p=vec3(4,0,0),n=vec3(0,0,1);\n"
 "g_photon=vec3(0,1,0);vec3 shifted=disk_color(p,n,0.);\n"
 "g_observer=1.0;g_photon=vec3(0.,(1.-sqrt(.75*(1.-1./6.)))/sqrt(1./6.),1.);vec3 unit=disk_color(p,n,0.);\n"
 "vec3 ratio=shifted/unit;bool ok=all(lessThan(abs(ratio/spectralRatio-1.),vec3(.008)));\n"
 "fragColor=vec4(float(ok));return;}\n"
 "if(diagnostic>3.5){vec2 a=radioSegment(.1,.2,1.,1.),b=radioSegment(.2,.2,1.,1.);\n"
 "vec2 thick=radioSegment(.2,.2,1.,2000.),shifted=radioSegment(.1,.2,1.5,1.);\n"
 "bool radio=b.x/a.x>3.9 && b.x/a.x<4. && b.y<a.y && thick.y<1e-6 &&\n"
 "abs(thick.x-1.)<1e-5 && abs(shifted.x/a.x-3.375)<1e-5;\n"
 "fragColor=vec4(float(radio));return;}\n"
 "if(diagnostic>2.5){vec3 cam=vec3(0,-20,8),fw=normalize(-cam),rt=vec3(1,0,0),up=cross(rt,fw);\n"
 "vec2 uv=(gl_FragCoord.xy/u_resolution-.5)*1.2;vec3 ray=normalize(fw+rt*uv.x+up*uv.y);\n"
 "vec3 c,ds,os,dust;float tr,b;bool hit;g_dout=13.;g_fw=.001;\n"
 "traceSingle(cam,ray,vec3(0,0,1),rt,0.,c,tr,hit,b,ds,os,dust);fragColor=vec4(c,1);return;}\n"
 "if(diagnostic>1.5){g_dout=13.;g_fw=.0001;vec3 weights=vec3(.2126,.7152,.0722);\n"
 "g_photon=vec3(0,sin(testIncl),cos(testIncl));vec3 a=disk_color(vec3(4,0,0),vec3(0,0,1),0.);\n"
 "g_photon=vec3(0,-sin(testIncl),cos(testIncl));vec3 b=disk_color(vec3(4,0,0),vec3(0,0,1),0.);\n"
 "float beta=sqrt(1./6.)*sin(testIncl);float expected=pow((1.+beta)/(1.-beta),4.);\n"
 "float ratio=dot(a,weights)/dot(b,weights);float pass=u_pal_a==2.?float(abs(ratio/thermalRatio-1.)<.005):float(abs(ratio/expected-1.)<.0001);\n"
 "fragColor=vec4(pass,pass,pass,1.);return;}\n"
 "float b=4.*(gl_FragCoord.x+floor(gl_FragCoord.y)*u_resolution.x)/(u_resolution.x*u_resolution.y);float nt=b*sqrt(.98)/50.;\n"
 "vec3 cam=vec3(0,0,50),ray=vec3(nt,0,-sqrt(1.-nt*nt));\n"
 "g_fw=.0001;g_dout=13.;g_hit=-1.;\n"
 "vec3 c,ds,os,dust;float tr,impact;bool captured;\n"
 "traceSingle(cam,ray,vec3(0,0,1),vec3(1,0,0),0.,c,tr,captured,impact,ds,os,dust);\n"
 "float value=diagnostic<.5?(captured?0.:1.):(g_hit>=1.?min(length(c),1.):0.);\n"
 "fragColor=vec4(vec3(value),1.);}\n");
 GLuint vs=shader(GL_VERTEX_SHADER,"#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0,1);}"),fs=shader(GL_FRAGMENT_SHADER,src);CHECK(vs&&fs);
 GLuint prog=glCreateProgram();glAttachShader(prog,vs);glAttachShader(prog,fs);glLinkProgram(prog);
 GLint linked;glGetProgramiv(prog,GL_LINK_STATUS,&linked);
 if(!linked){char log[65536];glGetProgramInfoLog(prog,sizeof log,NULL,log);fprintf(stderr,"LINK: %s\n",log);}
 CHECK(linked);glUseProgram(prog);
 BhtTable table;CHECK(bht_build(&table));GLuint tx[3];glGenTextures(3,tx);
 const char *names[]={"u_tr_forward","u_tr_inverse","u_tr_ends"};float *data[]={table.forward,table.inverse,table.ends};
 for(int i=0;i<3;i++){
  GLenum target=i==2?GL_TEXTURE_2D:GL_TEXTURE_2D_ARRAY;
  glActiveTexture(GL_TEXTURE2+i);glBindTexture(target,tx[i]);
  if(i==2)glTexImage2D(target,0,GL_RG32F,2048,2,0,GL_RG,GL_FLOAT,data[i]);
  else glTexImage3D(target,0,GL_R32F,512,2048,2,0,GL_RED,GL_FLOAT,data[i]);
  glTexParameteri(target,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glUniform1i(glGetUniformLocation(prog,names[i]),2+i);
 }
 #define U(name,value) glUniform1f(glGetUniformLocation(prog,name),value)
 glUniform1i(glGetUniformLocation(prog,"u_delay"),9);
 GLuint delay;glGenTextures(1,&delay);glActiveTexture(GL_TEXTURE9);
 glBindTexture(GL_TEXTURE_2D_ARRAY,delay);
 for(int j=0;j<2*BHT_NB;j++)
  bh_delay_row(table.forward+j*BHT_NS,table.inverse+j*BHT_NS,bht_impact(j),table.ends[2*j+1]);
 glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_R32F,BHT_NS,BHT_NB,2,0,GL_RED,GL_FLOAT,table.forward);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 float rgb[BH_THERMAL_SIZE][3];bh_thermal_bake(rgb);
 GLuint thermal;glGenTextures(1,&thermal);glActiveTexture(GL_TEXTURE8);glBindTexture(GL_TEXTURE_2D,thermal);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGB16F,BH_THERMAL_SIZE,1,0,GL_RGB,GL_FLOAT,rgb);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glUniform1i(glGetUniformLocation(prog,"u_thermal"),8);U("u_hardening",1);U("u_thermal_exposure",1);
 double beta=sqrt(1./6.),temp=6500*pow(.75,.75)*sqrt(.75*(1-beta*beta)),blue[3],red[3];
 bh_thermal_xyz(temp/(1-beta),blue);bh_thermal_xyz(temp/(1+beta),red);
 U("thermalRatio",blue[1]/red[1]);
 U("u_disk_out",13);U("u_isco",3);U("u_temperature",1);U("u_density",1);U("u_rotation",1);U("u_pal_a",1);
 GLuint fbo,rb;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glGenRenderbuffers(1,&rb);glBindRenderbuffer(GL_RENDERBUFFER,rb);
 double flux[3]={0};
 for(int pass=0;pass<3;pass++){
  int w=4096<<pass;
  int width=2048,height=w/width;
  glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,width,height);glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
  CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);glViewport(0,0,width,height);glUniform2f(glGetUniformLocation(prog,"u_resolution"),width,height);
  unsigned char *pixels=malloc(w*4);CHECK(pixels);
  U("diagnostic",0);U("u_disk_emission",0);glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
  CHECK(glGetError()==GL_NO_ERROR);
  for(int x=0;x<w;x++){double b=4.*(x+.5)/w;if(b<BHT_BC-2e-6)CHECK(pixels[4*x]==0);if(b>BHT_BC+2e-6)CHECK(pixels[4*x]==255);}
  U("diagnostic",1);U("u_disk_emission",1);glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
  unsigned char *budget_pixels=malloc(w*4);CHECK(budget_pixels);
  const int budgets[]={80,139,199,260,4000};
  for(int budget=0;budget<5;budget++){
   U("u_max_steps",budgets[budget]);glDrawArrays(GL_TRIANGLES,0,3);
   glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,budget_pixels);
   CHECK(memcmp(pixels,budget_pixels,w*4)==0);
  }
  U("diagnostic",2);U("u_doppler",1);U("u_doppler_shift",1);U("u_beaming",1);
  const double angles[]={0.,45.,80.};
  for(int i=0;i<3;i++){
   double angle=angles[i]*acos(-1.)/180.,projected=beta*sin(angle);
   U("testIncl",angle);
   bh_thermal_xyz(temp/(1-projected),blue);bh_thermal_xyz(temp/(1+projected),red);
   double ratio=blue[1]/red[1];
   CHECK(i==0?fabs(ratio-1.)<.02:i==1?ratio>1.:ratio>3.);
   U("thermalRatio",ratio);
   if(!pass)printf("inclination %.0f: Planck ratio %.6f, bolometric ratio %.6f\n",
                   angles[i],ratio,pow((1+projected)/(1-projected),4.));
   for(int palette=0;palette<10;palette++){
    U("u_pal_a",palette);glDrawArrays(GL_TRIANGLES,0,3);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,budget_pixels);
    CHECK(budget_pixels[0]==255);
   }
  }
  U("diagnostic",4);glDrawArrays(GL_TRIANGLES,0,3);
  glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,budget_pixels);CHECK(budget_pixels[0]==255);
  U("u_pal_a",1);
  free(budget_pixels);
  int lit=0;
  for(int x=0;x<w;x++){double b=4.*(x+.5)/w;if(pixels[4*x]){CHECK(b>BHT_BC-2e-6);lit++;flux[pass]+=pixels[4*x]/255.*b*4/w;}}
  CHECK(lit>0);CHECK(glGetError()==GL_NO_ERROR);printf("rays %d higher-order luma integral %.9g lit %d\n",w,flux[pass],lit);free(pixels);
 }
 printf("ray-count flux change %.6g\n",fabs(flux[2]/flux[1]-1));CHECK(fabs(flux[2]/flux[1]-1)<.005);
 /* Jet-only integration through actual trajectory tables. Old single-hole
  * code returns black here because it never evaluates the jet. */
 glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,256,256);glViewport(0,0,256,256);
 glUniform2f(glGetUniformLocation(prog,"u_resolution"),256,256);
 U("diagnostic",3);U("u_disk_emission",0);U("u_jet",1);U("u_jet_duty",1);
 U("u_jet_axis",1);U("u_jet_opening",5);U("u_jet_len",26);U("u_pal_a",9);
 unsigned char *jetpixels=malloc(256*256*4);CHECK(jetpixels);
 glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,jetpixels);
 int jetlit=0;for(int i=0;i<256*256;i++)jetlit+=jetpixels[4*i]>0;
 printf("lensed jet-only lit pixels %d\n",jetlit);CHECK(jetlit>100);
 U("u_jet",0);glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,jetpixels);
 for(int i=0;i<256*256;i++)CHECK(jetpixels[4*i]==0);
 free(jetpixels);
 /* Same material sample at observed g and at g=1. The CPU Planck
  * reference is evaluated independently of the shader and its LUT. */
 double emitted=6500.*pow(.75,.75),g=sqrt(.75*(1.-beta*beta))/(1.-beta);
 double xyz[2][3],linear[2][3];
 bh_thermal_xyz(emitted*g,xyz[0]);bh_thermal_xyz(emitted,xyz[1]);
 /* The thermal palette is a color code for temperature drawn at the
  * Planck spectrum's brightness: BH_THERMAL_CODE scaled to luminance Y. */
 for(int i=0;i<2;i++){
  double kelvin=i?emitted:emitted*g;
  double t=4.*fmin(fmax(log(kelvin/1800.)/log(6500./1800.),0.),1.);
  int lo=t<3.?(int)t:3;double code[3],luma;
  for(int k=0;k<3;k++)code[k]=BH_THERMAL_CODE[lo][k]+(t-lo)*(BH_THERMAL_CODE[lo+1][k]-BH_THERMAL_CODE[lo][k]);
  luma=.2126*code[0]+.7152*code[1]+.0722*code[2];
  for(int k=0;k<3;k++)linear[i][k]=code[k]*xyz[i][1]/luma;
 }
 CHECK(fabs(linear[0][0]/linear[1][0]-linear[0][2]/linear[1][2])>.1);
 glUniform3f(glGetUniformLocation(prog,"spectralRatio"),linear[0][0]/linear[1][0],
             linear[0][1]/linear[1][1],linear[0][2]/linear[1][2]);
 U("diagnostic",5);U("u_pal_a",2);U("u_disk_emission",1);
 unsigned char pixel[4];
 for(int hardening=0;hardening<=1;hardening++){
  U("u_hardening",hardening);glDrawArrays(GL_TRIANGLES,0,3);
  glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);CHECK(pixel[0]==255);
 }
 U("diagnostic",7);U("u_time",36000);U("u_shear",.83);U("u_rotation",-8.707);
 float phases[BH_SHEAR_BANDS];bh_shear_phases(phases,36000.,-8.707f,.83f);
 glUniform4fv(glGetUniformLocation(prog,"u_shear_phase[0]"),BH_SHEAR_BANDS/4,phases);
 U("thermalRatio",sin(.7-8*.3/64.*-8.707f*.83f*36000.));
 glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
 CHECK(pixel[0]==255);
 /* Measure the brightest structure residual in each image order. */
 const int size=256;
 unsigned char *flat=malloc(size*size*4),*spots=malloc(size*size*4);
 CHECK(flat&&spots);
 U("diagnostic",6);U("u_time",47);U("u_seed",12345);U("u_rotation",1.);
 U("u_pal_a",1);U("u_shear",0);
 int peak[2][2];
 double angular_shift[2];
 for(int delay_on=0;delay_on<=1;delay_on++){
  U("u_delay_on",delay_on);U("u_structure",0);
  glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,flat);
  U("u_structure",1);
  glDrawArrays(GL_TRIANGLES,0,3);glReadPixels(0,0,size,size,GL_RGBA,GL_UNSIGNED_BYTE,spots);
  for(int order=0;order<2;order++){
   int best=0;
   for(int i=0;i<size*size;i++){
    if(abs((int)spots[4*i+3]-(order+1)*64)>1)continue;
    int residual=spots[4*i]-flat[4*i];
    if(residual>best){best=residual;peak[delay_on][order]=i;}
   }
   CHECK(best>3);
  }
 }
 for(int order=0;order<2;order++){
  int a=peak[0][order],b=peak[1][order];
  printf("order %d hot spot moves from (%d,%d) to (%d,%d)\n",order,a%size,a/size,b%size,b/size);
  CHECK(hypot(a%size-b%size,a/size-b/size)>2.);
  angular_shift[order]=atan2(b/size-127.5,b%size-127.5)-atan2(a/size-127.5,a%size-127.5);
 }
 CHECK(fabs(remainder(angular_shift[1]-angular_shift[0],2.*acos(-1.)))>.1);
 CHECK(glGetError()==GL_NO_ERROR);free(flat);free(spots);
 bht_free(&table);free(src);free(raw);eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroyContext(d,ctx);eglTerminate(d);return 0;
}
