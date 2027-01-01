/* SPDX-License-Identifier: Apache-2.0 */
/* bh_hud_draw.h - draws the selected readout style (bh_hud.h). A private part
 * of gles3_blackhole.c, which includes it after its overlay helpers. */
#ifndef BH_HUD_DRAW_H
#define BH_HUD_DRAW_H

static struct{
 bhh_cfg cfg;int loaded,locale;
 bhh_clock clock;bhh_layout lay;bhh_view view;
 float peak[BHH_MAX_BLOCKS];int peak_on[BHH_MAX_BLOCKS];
 int tick_on;double tick;
 float accent[3];int accent_on;double accent_t;
 bhh_scene sc;
#ifdef BH_TOUCH_VIEW
 char snapshot[8192];
#endif
 int light_halo; /* dark ink on a bright sky */
 GLuint prog,vao,quad,inst;GLint u_size;int failed;
}g_hud;

/* 0 = the classic corners draw the readouts. */
static int bh_hud_style(void){
 return bhh_name(BHH_STYLE_NAMES,ncz_opts_get(&g_o,"hud-style"),BHH_ORBIT);
}
static const bhh_cfg *bh_hud_cfg(void){
 bhh_cfg *c=&g_hud.cfg;
 if(g_hud.loaded)return c;
 g_hud.loaded=1;
 c->style=bh_hud_style();
 c->mask=bhh_mask(c->style,ncz_opts_get(&g_o,"hud-readouts"),ncz_opts_get(&g_o,"hud-hide"));
 c->units=bhh_name("auto,metric,imperial,rs",ncz_opts_get(&g_o,"hud-units"),BHH_U_AUTO);
 if(c->units==BHH_U_AUTO){
  const char*l=getenv("LC_ALL");
  if(!l||!*l)l=getenv("LC_MEASUREMENT");
  if(!l||!*l)l=getenv("LANG");
  c->units=bhh_locale_units(l);
 }
 c->position=bhh_name("auto,corners,left,right,top,bottom",ncz_opts_get(&g_o,"hud-position"),BHH_P_AUTO);
 c->size=(float)ncz_opts_get_float(&g_o,"hud-size");
 c->opacity=(float)ncz_opts_get_float(&g_o,"hud-opacity");
 c->color=bhh_name("palette,amber,ice,white",ncz_opts_get(&g_o,"hud-color"),BHH_C_PALETTE);
 c->short_tags=!strcmp(ncz_opts_get(&g_o,"hud-tags"),"short");
 c->clock_speed=!strcmp(ncz_opts_get(&g_o,"hud-clock"),"gravity-speed");
 const char*w=ncz_opts_get(&g_o,"hud-what-if");
 c->what_if=!strcmp(w,"off")?0.:!strcmp(w,"tour")?-1.:atof(w);
 return c;
}

#include <stdarg.h>
#include "bh_scene_hud.h"

/* The camera, as the frame being drawn has it. */
static void bh_hud_view(State*s,const bho_fields*f){
 bhh_view *v=&g_hud.view;
 int scene=g_b.sc.scene;
 v->f=f;
 bh_scene_hud(&g_hud.sc,s,f);
 v->sc=&g_hud.sc;
 v->camera=(scene==BH_SC_SINGLE||scene==BH_SC_QUASAR||scene==BH_SC_TDE)&&s->observer_R>1.f;
 v->r=s->observer_R;
 v->beta=-1.;
 if(!s->voxel_active&&bh_flight_active()&&s->flight_ready&&strcmp(ncz_opts_get(&g_o,"flight-aberration"),"off")){
  const double*b=s->flight.beta;
  v->beta=sqrt(b[0]*b[0]+b[1]*b[1]+b[2]*b[2]);
 }
 v->kerr=!s->voxel_active&&s->kerr.active;
 v->kerr_lapse=0.;
 if(v->kerr&&v->camera){
  v->kerr_spin=s->kerr.spin;v->kerr_mu=cos(s->kerr.theta);
  v->kerr_lapse=bhh_kerr_lapse(v->r,v->kerr_spin,v->kerr_mu);
  if(v->kerr_lapse<=0.)v->camera=0;
 }
}

static void bh_hud_accent(const bhh_cfg*c,const bho_fields*f,double t){
 float want[3]={1.f,.74f,.41f};
 if(c->color==BHH_C_ICE){want[0]=.64f;want[1]=.81f;want[2]=1.f;}
 else if(c->color==BHH_C_WHITE){want[0]=.93f;want[1]=.94f;want[2]=.96f;}
 else if(c->color==BHH_C_PALETTE)bh_palette_accent(f->palette,want);
 bhh_readable(want);
 /* Fade with the palette transition. */
 float k=g_hud.accent_on?(float)(1.-exp(-fmin(1.,fabs(t-g_hud.accent_t)))):1.f;
 for(int i=0;i<3;i++)g_hud.accent[i]+=(want[i]-g_hud.accent[i])*k;
 g_hud.accent_on=1;g_hud.accent_t=t;
}

/* Recompose (the caller does this a few times a second). corners receives the
 * boxes the caption and the fact line keep clear of. */
static void bh_hud_compose(State*s,const bho_fields*f,int w,int h,double treal,bho_layout*corners){
 bhh_cfg cfg=*bh_hud_cfg();
 /* A collapse scene is a cut star filling the middle: on an upright picture
  * only the few lines above it, so that none cross it. */
 int sc=g_b.sc.scene;
 if((sc==BH_SC_COLLAPSE||sc==BH_SC_BIRTH||sc==BH_SC_BIRTH_NS)&&h>w){cfg.style=BHH_MINIMAL;cfg.position=BHH_P_TOP;cfg.mask&=bhh_preset(BHH_MINIMAL);}
 const bhh_cfg*c=&cfg;
 bh_hud_view(s,f);
 bhh_view*v=&g_hud.view;
 v->far_s=g_hud.clock.far_s;v->ship_s=g_hud.clock.ship_s;v->t=treal;
 /* The website line may be the host's to ask for: the apps draw it with the
  * option off. The readouts stay above it either way. */
 int mark=g_bh_host_mark_show?g_bh_host_mark_show:g_b.promo?1:0;
 float lift=g_b.facts?bho_fact_lift(w,h):0.f;
 v->reserve=mark?bho_mark_reserve(w,h,lift,mark):0.f;
 if(!mark&&g_b.facts){
  float anchor=bho_caption_anchor(w,h,0,1);
#ifdef _WIN32
  v->reserve=anchor>0.f?fmaxf(0.f,(float)h-anchor-bho_margin_edge(w<h?w:h,BHO_BOTTOM)):0.f;
#else
  v->reserve=anchor>0.f?fmaxf(0.f,(float)h-anchor-bho_margin_y(w<h?w:h)):0.f;
#endif
 }
 bh_hud_accent(c,f,treal);
 bhh_build(&g_hud.lay,c,v,w,h);
#ifdef BH_NATIVE_HUD
 extern void bh_mobile_localize_hud(bhh_layout*,const bhh_view*);
 bh_mobile_localize_hud(&g_hud.lay,v);
#endif
#ifdef BH_TOUCH_VIEW
 bhh_snapshot(g_hud.snapshot,sizeof g_hud.snapshot,c,v);
#endif
 memset(corners,0,sizeof *corners);
 /* One box per corner, around every block that belongs to it. */
 int at[BHO_QCORNERS]={-1,-1,-1,-1};
 for(int i=0;i<g_hud.lay.nblocks;i++){
  const bhh_block*b=&g_hud.lay.block[i];
  if(b->anchor==BHH_FIXED)continue;
  int bottom=b->anchor==BHH_BL||b->anchor==BHH_BR;
  int left=b->x+.5f*b->w<.5f*w;
  /* a low block that stays out of the middle does not move the caption */
  int middle=b->x<.68f*w&&b->x+b->w>.32f*w;
  int q=bottom?(left?BHO_Q_BL:BHO_Q_BR):(left?BHO_Q_TL:BHO_Q_TR);
  float y=bottom&&!middle?(float)h:b->y,end=bottom&&!middle?(float)h:b->y+b->h;
  if(at[q]<0){
   at[q]=corners->n++;
   bho_block*o=&corners->b[at[q]];
   o->q=q;o->x=b->x;o->w=b->w;o->y=y;o->h=end-y;o->px=bho_font_height(BHO_FONT_HUD);
  }else{
   bho_block*o=&corners->b[at[q]];
   float right=fmaxf(o->x+o->w,b->x+b->w),low=fmaxf(o->y+o->h,end);
   o->x=fminf(o->x,b->x);o->w=right-o->x;o->y=fminf(o->y,y);o->h=low-o->y;
  }
 }
}

/* Move the words of a scale reference below any readout they would cross.
 * 0 = there is no room left for them in this frame. */
static int bh_hud_clear_label(bho_block*b,int h){
 int style=bh_hud_style();
 if(!g_b.telemetry||style==BHH_OFF||style==BHH_CLASSIC)return 1;
 float pad=(float)b->px*.4f;
 /* Below whatever the platform has laid over the top of the picture. */
 b->y=fmaxf(b->y,g_hud.lay.mt);
 b->y=roundf(bhh_clear_y(&g_hud.lay,b->x,b->y,b->w,b->h,pad));
 /* Above whatever covers the foot of the picture, or left out. */
 return b->y+b->h<=fminf(.96f*(float)h,(float)h-g_hud.lay.mb);
}

/* Whether a box at x, y of w x h lies across a readout block. */
static int bh_hud_crosses(float x,float y,float w,float h){
 int style=bh_hud_style();
 if(!g_b.telemetry||style==BHH_OFF||style==BHH_CLASSIC)return 0;
 bhh_block box={0};box.x=x;box.y=y;box.w=w;box.h=h;
 return bhh_hits(&g_hud.lay,&box);
}

static int bh_hud_gl(void){
 if(g_hud.prog||g_hud.failed)return g_hud.prog!=0;
 static const char*vs="#version 300 es\n"
  "layout(location=0) in vec2 q;layout(location=1) in vec4 ab;layout(location=2) in vec3 shape;layout(location=3) in vec4 col;\n"
  "uniform vec2 size;out vec2 p;flat out vec4 seg;flat out vec3 sh;flat out vec4 c;\n"
  "void main(){seg=ab;sh=shape;c=col;float e=shape.x+shape.y+1.;vec2 lo=min(ab.xy,ab.zw)-e,hi=max(ab.xy,ab.zw)+e;\n"
  "p=mix(lo,hi,q);gl_Position=vec4(p.x/size.x*2.-1.,1.-p.y/size.y*2.,0.,1.);}\n";
 static const char*fs="#version 300 es\nprecision highp float;\n"
  "in vec2 p;flat in vec4 seg;flat in vec3 sh;flat in vec4 c;out vec4 o;\n"
  "void main(){float d;\n"
  "if(sh.z>.5){vec2 h=.5*abs(seg.zw-seg.xy),q=abs(p-.5*(seg.xy+seg.zw))-h;d=length(max(q,0.))+min(max(q.x,q.y),0.);}\n"
  "else{vec2 a=p-seg.xy,b=seg.zw-seg.xy;float t=clamp(dot(a,b)/max(dot(b,b),1e-6),0.,1.);d=length(a-b*t)-sh.x;}\n"
  "float lo=sh.z>.5?-sh.y:-.6,hi=sh.z>.5?sh.y:.6+sh.y;float k=c.a*(1.-smoothstep(lo,hi,d));o=vec4(c.rgb*k,k);}\n";
 GLuint a=comp(GL_VERTEX_SHADER,vs),b=comp(GL_FRAGMENT_SHADER,fs);
 if(a&&b){
  g_hud.prog=glCreateProgram();glAttachShader(g_hud.prog,a);glAttachShader(g_hud.prog,b);glLinkProgram(g_hud.prog);
  GLint ok=0;glGetProgramiv(g_hud.prog,GL_LINK_STATUS,&ok);
  if(!ok){glDeleteProgram(g_hud.prog);g_hud.prog=0;}
 }
 if(a)glDeleteShader(a);
 if(b)glDeleteShader(b);
 if(!g_hud.prog){g_hud.failed=1;fprintf(stderr,"blackhole: readout shader failed\n");return 0;}
 g_hud.u_size=glGetUniformLocation(g_hud.prog,"size");
 static const float quad[8]={0,0,1,0,0,1,1,1};
 GLint vao,vbo;glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&vbo);
 glGenVertexArrays(1,&g_hud.vao);glBindVertexArray(g_hud.vao);
 glGenBuffers(1,&g_hud.quad);glGenBuffers(1,&g_hud.inst);
 glBindBuffer(GL_ARRAY_BUFFER,g_hud.quad);glBufferData(GL_ARRAY_BUFFER,sizeof quad,quad,GL_STATIC_DRAW);
 glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 glBindBuffer(GL_ARRAY_BUFFER,g_hud.inst);
 static const int n[3]={4,3,4},off[3]={0,4,7};
 for(int i=0;i<3;i++){
  glEnableVertexAttribArray((GLuint)i+1);
  glVertexAttribPointer((GLuint)i+1,n[i],GL_FLOAT,GL_FALSE,11*sizeof(float),(const void*)(off[i]*sizeof(float)));
  glVertexAttribDivisor((GLuint)i+1,1);
 }
 glBindVertexArray((GLuint)vao);glBindBuffer(GL_ARRAY_BUFFER,(GLuint)vbo);
 return 1;
}
static void bh_hud_inst(float*o,const bhh_seg*s,float grow,float feather,int plate,const float rgb[3],float a){
 o[0]=s->x0;o[1]=s->y0;o[2]=s->x1;o[3]=s->y1;
 o[4]=plate?0.f:.5f*s->w+grow;o[5]=feather;o[6]=plate?1.f:0.f;
 o[7]=rgb[0];o[8]=rgb[1];o[9]=rgb[2];o[10]=a;
}
/* Backing plates, then a dark halo under every line, then the ink. */
static void bh_hud_paint_layout(const bhh_layout*l,int w,int h,int clipped){
 const bhh_cfg*c=bh_hud_cfg();
 if(!l->n||!bh_hud_gl())return;
 static float buf[(2*BHH_MAX_SEGS+BHH_MAX_BLOCKS)*11];
 static const float black[3]={0,0,0},white[3]={.93f,.94f,.96f},violet[3]={.77f,.59f,1.f};
 float op=c->opacity>0.f?c->opacity:.85f,ink=bho_rel_luminance(g_hud.accent[0],g_hud.accent[1],g_hud.accent[2]);
 size_t n=0;
 if(g_b.telemetry_contrast)
  for(int i=0;i<l->nblocks;i++){
   const bhh_block*b=&l->block[i];
   float a=b->anchor!=BHH_FIXED&&g_hud.peak_on[i]?bhh_plate_alpha(ink,g_hud.peak[i]):0.f;
   if(a<=0.f)continue;
   float pad=18.f*l->u;
   bhh_seg r={b->x-pad,b->y-pad,b->x+b->w+pad,b->y+b->h+pad,0,0,0};
   bh_hud_inst(buf+11*n++,&r,0.f,36.f*l->u,1,black,a);
  }
 for(int i=0;i<l->n;i++)
  bh_hud_inst(buf+11*n++,&l->seg[i],fmaxf(1.f,1.6f*l->u),fmaxf(1.f,3.f*l->u),0,g_hud.light_halo?white:black,.42f*l->seg[i].a);
 for(int i=0;i<l->n;i++){
  const bhh_seg*s=&l->seg[i];
  const float*rgb=s->col==BHH_WHITE?white:s->col==BHH_VIOLET?violet:g_hud.accent;
  /* the default, .85, draws each segment at its own strength */
  bh_hud_inst(buf+11*n++,s,0.f,0.f,0,rgb,s->a*fminf(1.f,op/.85f));
 }
 GLint prog,vao,vbo,sr,dr,sa,da;
 glGetIntegerv(GL_CURRENT_PROGRAM,&prog);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&vbo);
 glGetIntegerv(GL_BLEND_SRC_RGB,&sr);glGetIntegerv(GL_BLEND_DST_RGB,&dr);
 glGetIntegerv(GL_BLEND_SRC_ALPHA,&sa);glGetIntegerv(GL_BLEND_DST_ALPHA,&da);
 GLboolean blend=glIsEnabled(GL_BLEND),depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),scissor=glIsEnabled(GL_SCISSOR_TEST);
 glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
 if(!clipped)glDisable(GL_SCISSOR_TEST);
 glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
 glUseProgram(g_hud.prog);glUniform2f(g_hud.u_size,(float)w,(float)h);
 glBindVertexArray(g_hud.vao);
 glBindBuffer(GL_ARRAY_BUFFER,g_hud.inst);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(n*11*sizeof(float)),buf,GL_STREAM_DRAW);
 glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,(GLsizei)n);
 glBindVertexArray((GLuint)vao);glBindBuffer(GL_ARRAY_BUFFER,(GLuint)vbo);glUseProgram((GLuint)prog);
 glBlendFuncSeparate((GLenum)sr,(GLenum)dr,(GLenum)sa,(GLenum)da);
 if(!blend)glDisable(GL_BLEND);
 if(depth)glEnable(GL_DEPTH_TEST);
 if(cull)glEnable(GL_CULL_FACE);
 if(scissor)glEnable(GL_SCISSOR_TEST);
}
static void bh_hud_paint(int w,int h){bh_hud_paint_layout(&g_hud.lay,w,h,0);}
/* What is behind each block, smoothed about a second. */
static void bh_hud_sample(int w,int h,double bt,const float*scene){
 float dt=BHO_CONTRAST_DT;
 if(!g_b.telemetry_contrast||!bho_contrast_tick(&g_hud.tick_on,&g_hud.tick,bt,&dt))return;
 for(int i=0;i<g_hud.lay.nblocks;i++){
  const bhh_block*b=&g_hud.lay.block[i];
  if(b->anchor==BHH_FIXED)continue;
  bho_block o;memset(&o,0,sizeof o);o.x=b->x;o.y=b->y;o.w=b->w;o.h=b->h;
  if(bh_telemetry_sample_corner(&o,w,h,scene,&g_hud_sample_at[i])<0.f||g_sample_peak<0.f)continue;
  float k=g_hud.peak_on[i]?1.f-expf(-dt/BHO_CONTRAST_TAU):1.f;
  g_hud.peak[i]+=(g_sample_peak-g_hud.peak[i])*k;g_hud.peak_on[i]=1;
 }
}
/* Every frame: the clocks run whether or not the text is recomposed. cycle_k
 * moves when the scene is redrawn from a new seed, which starts them again. */
static void bh_hud_clock(State*s,const bho_fields*f,double treal){
 const bhh_cfg*c=bh_hud_cfg();
 bh_hud_view(s,f);
 static double t0=-1.;
 if(t0<0.){const char*e=getenv("NCZ_BLACKHOLE_HUD_T0");t0=e?fmax(0.,atof(e)):0.;} /* test hook for stills */
 unsigned long long key=((unsigned long long)s->launch_seed<<32)^((unsigned long long)(unsigned)g_b.sc.scene<<24)
  ^((unsigned long long)(uintptr_t)g_b.object>>4)^(unsigned long long)(s->cycle_k+1);
 bhh_clock_step(&g_hud.clock,key,treal,bhh_ship_rate(c,&g_hud.view),t0);
}
static void bh_hud_release(void){
 if(g_hud.prog)glDeleteProgram(g_hud.prog);
 if(g_hud.vao)glDeleteVertexArrays(1,&g_hud.vao);
 if(g_hud.quad)glDeleteBuffers(1,&g_hud.quad);
 if(g_hud.inst)glDeleteBuffers(1,&g_hud.inst);
 memset(&g_hud,0,sizeof g_hud);
}
#endif
