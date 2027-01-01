/* SPDX-License-Identifier: Apache-2.0 */
/* The overlay of the true-size galaxy dive (bh_truescale.h), the same over
 * both engines: the step's name, the width of the view in words, the star
 * field, the orbit of S2 and planet orbits for size. A length L at the hole
 * covers L / view of the shorter side of the picture. */
#ifndef BH_TRUESCALE_DRAW_H
#define BH_TRUESCALE_DRAW_H

static State*bhts_state; /* the frame being marked */
/* Where the ray marcher's camera puts the hole, from the picture's center: its
 * framing drifts. The cells keep the hole in the middle. */
static float bhts_ox,bhts_oy;

static void bhts_ring(float x,float y,float outer,float inner,int w,int h,const float rgb[3],float alpha){
 bh_draw_ring(x+bhts_ox,y+bhts_oy,outer,inner,w,h,rgb,alpha);
}

/* Lines of text centered on x, their top at y. */
static void bhts_text(float x,float y,const char*const*line,int n,float scale,int w,int h){
 int font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic")?BHO_FONT_CLASSIC:BHO_FONT_HUD;
 int lo=w<h?w:h,fh=bho_font_height(font),fw=bho_font_width(font),sc=bho_glyph_scale(lo,fh,font==BHO_FONT_HUD);
 sc=(int)fmaxf(1.f,roundf(sc*scale));
 bho_layout l;memset(&l,0,sizeof l);
 l.font=font;l.n=1;
 bho_block*b=&l.b[0];
 b->q=BHO_Q_TL;b->px=fh*sc;b->max_chars=BHO_MAX_CHARS;b->line_count=n;
 int longest=1;
 for(int i=0;i<n;i++){
  snprintf(b->lines[i],sizeof b->lines[i],"%s",line[i]);
  int len=(int)strlen(b->lines[i]);if(len>longest)longest=len;
 }
 b->w=(float)((longest-1)*(fw+(font==BHO_FONT_CLASSIC?1:2))*sc+fw*sc);
 b->h=(float)((n-1)*(fh+BHO_LINE_GAP)*sc+fh*sc);
 b->x=roundf(fmaxf(2.f,fminf((float)w-b->w-2.f,x+bhts_ox-.5f*b->w)));
 b->y=roundf(fmaxf(2.f,fminf((float)h-b->h-2.f,y+bhts_oy)));
 bh_draw_outlined(&l,w,h,NULL);
}

static void bhts_dot(float x,float y,float r,const float rgb[3],float alpha,int w,int h){
 if(x<-r||y<-r||x>w+r||y>h+r||alpha<=.02f)return;
 bh_draw_plate(x+bhts_ox-r,y+bhts_oy-r,2.f*r,2.f*r,w,h,rgb,alpha);
}

/* A planet's orbit around the hole, to scale, with its name above it. */
/* `least`: the smallest radius worth drawing, in shorter sides. */
static void bhts_orbit(double au,const char*name,double ppm,float fade,float least,int w,int h){
 float cx=.5f*w,cy=.5f*h,lo=(float)(w<h?w:h),r=(float)(au*BHTS_AU*ppm);
 static const float ice[3]={.72f,.95f,1.f},black[3]={0.f,0.f,0.f};
 float a=fade*fminf(1.f,fmaxf(0.f,(r-least*lo)/(1.5f*least*lo)))*fminf(1.f,fmaxf(0.f,(.75f*lo-r)/(.2f*lo)));
 if(a<=.02f)return;
 float px=fmaxf(1.f,lo/600.f);
 bhts_ring(cx,cy,r+px,r-2.f*px,w,h,black,.5f*a);
 bhts_ring(cx,cy,r,r-px,w,h,ice,a);
 if(a>.5f){const char*const line[1]={name};bhts_text(cx,cy-r-.045f*lo,line,1,.8f,w,h);}
}

/* The central stars. Their places are illustrative: distances from the hole
 * spread evenly in powers of ten from .002 to 400 parsecs, so every depth of
 * the dive has some rushing past. */
/* `count` stars, in below 3,000 light-years and thinning from `gone` to `full`. */
static void bhts_stars(double view,double ppm,int count,double gone,double full,int w,int h){
 float weight=(float)((1.-bhts_fade(view,300.*BHTS_LY,3000.*BHTS_LY))*bhts_fade(view,gone,full));
 if(weight<=.02f)return;
 static const float warm[3]={1.f,.80f,.55f},white[3]={.93f,.95f,1.f},blue[3]={.66f,.78f,1.f};
 float px=fmaxf(1.f,(w<h?w:h)/700.f),cx=.5f*w,cy=.5f*h,edge=.5f*(float)hypot(w,h);
 for(int i=0;i<count;i++){
  float ru=bhs_u(0x5a17u,i,1),au=bhs_u(0x5a17u,i,2),size=bhs_u(0x5a17u,i,3),tint=bhs_u(0x5a17u,i,4);
  double pc=.002*pow(400./.002,ru);
  double r=pc*BHTS_PC*ppm;
  if(r<8.f*px||r>1.6f*edge)continue;
  double angle=6.283185307*au;
  float x=cx+(float)(r*cos(angle)),y=cy+(float)(r*sin(angle)*(pc>20.?.55:.85));
  const float*c=tint<.55f?warm:tint<.85f?white:blue;
  bhts_dot(x,y,px*(.6f+1.6f*size*size*size),c,weight*(.35f+.65f*size),w,h);
 }
}

/* The orbit of S2, face on, to scale, the hole at its focus. Its 16 years pass
 * in 8 seconds. */
static void bhts_s2(double view,double ppm,double t,int w,int h){
 float cx=.5f*w,cy=.5f*h,lo=(float)(w<h?w:h),a=(float)(BHTS_S2_A_M*ppm);
 float fade=fminf(1.f,fmaxf(0.f,(a-.04f*lo)/(.06f*lo)))*(float)bhts_fade(view,500.*BHTS_AU,1500.*BHTS_AU);
 if(fade<=.02f)return;
 static const float amber[3]={1.f,.78f,.36f},blue[3]={.75f,.86f,1.f};
 float px=fmaxf(1.f,lo/600.f),b=a*(float)sqrt(1.-BHTS_S2_E*BHTS_S2_E);
 /* the long axis along the longer side of the picture */
 int tall=h>w;
 for(int i=0;i<=160;i++){
  double E=6.283185307*i/160.;
  float u=a*(float)(cos(E)-BHTS_S2_E),v=b*(float)sin(E);
  bhts_dot(cx+(tall?v:-u),cy+(tall?-u:v),px,amber,.75f*fade,w,h);
 }
 double M=6.283185307*fmod(t/8.+.35,1.),E=M+BHTS_S2_E*sin(M);
 for(int k=0;k<12;k++)E-=(E-BHTS_S2_E*sin(E)-M)/(1.-BHTS_S2_E*cos(E));
 float u=a*(float)(cos(E)-BHTS_S2_E),v=b*(float)sin(E);
 float x=cx+(tall?v:-u),y=cy+(tall?-u:v);
 bhts_dot(x,y,3.5f*px,blue,fade,w,h);
 if(fade>.6f){const char*const line[1]={"STAR S2"};bhts_text(x,y-.05f*lo,line,1,.8f,w,h);}
}

/* Screen height of a unit of depth along the tipped plane of the ray marcher's
 * galaxy. The galaxy's center is placed with the same number as its marker. */
static double bhts_tip(const State*s){
 double wide=.63+.21*s->sf.gal2[0],close=s->closing_el>0.f?s->closing_el:.49;
 return sin(wide+(close-wide)*s->sf.zoom[2]);
}

/* A point of the map: a ring and its name, `above` it or below. */
static void bhts_mark(double u,double v,const char*name,int above,float fade,double view,int w,int h){
 /* The galaxy's plane is seen tipped; the point lies where the engine draws it. */
 double k,lean=0.,focal=g_b.sc.gal_focal>0.?g_b.sc.gal_focal:.5;
 State*s=bhts_state;
 if(s->voxel_active){k=s->voxel.points.galaxy_k;lean=s->voxel.points.galaxy_lean;}
 else k=bhts_tip(s);
 double lo=w<h?w:h,near_=view+v*lean/focal;
 if(near_<=.1*view||fade<=.02f)return;
 float x=(float)(.5*w+u*lo/near_),y=(float)(.5*h-v*k*lo/near_),px=(float)fmax(1.,lo/600.);
 if(x<0||y<0||x>w||y>h)return;
 static const float ice[3]={.72f,.95f,1.f},black[3]={0.f,0.f,0.f};
 bhts_ring(x,y,7.f*px,4.f*px,w,h,black,.6f*fade);
 bhts_ring(x,y,6.f*px,4.5f*px,w,h,ice,fade);
 if(fade>.5f){const char*const line[1]={name};bhts_text(x,y+(above?-.052f:.022f)*(float)lo,line,1,.8f,w,h);}
}

/* The companion on its orbit around the hole, seen face on, both to scale. One
 * orbit passes in 12 seconds. */
static void bhts_pair(const BhtsTarget*d,double view,double ppm,double t,int w,int h){
 const BhtsRow*r=d->row;
 float cx=.5f*w,cy=.5f*h,lo=(float)(w<h?w:h),a=(float)(d->orbit_m*ppm);
 float fade=fminf(1.f,fmaxf(0.f,(a-.03f*lo)/(.04f*lo)))*(float)bhts_fade(view,.3*d->orbit_m,.8*d->orbit_m);
 if(fade<=.02f)return;
 static const float amber[3]={1.f,.78f,.36f},blue[3]={.70f,.80f,1.f},warm[3]={1.f,.90f,.66f};
 float px=fmaxf(1.f,lo/600.f),e=(float)r->eccentricity,b=a*sqrtf(1.f-e*e);
 int tall=h>w;
 for(int i=0;i<=200;i++){
  double E=6.283185307*i/200.;
  float u=a*(float)(cos(E)-e),v=b*(float)sin(E);
  bhts_dot(cx+(tall?v:-u),cy+(tall?-u:v),px,amber,.75f*fade,w,h);
 }
 double M=6.283185307*fmod(t/12.,1.),E=M+e*sin(M);
 for(int k=0;k<12;k++)E-=(E-e*sin(E)-M)/(1.-e*cos(E));
 float u=a*(float)(cos(E)-e),v=b*(float)sin(E);
 float x=cx+(tall?v:-u),y=cy+(tall?-u:v);
 float size=(float)(r->companion_radius_rsun*BHTS_RSUN*ppm);
 bhts_ring(x,y,fmaxf(3.f*px,size),0.f,w,h,r->companion_teff_k>10000.?blue:warm,fade);
 if(fade>.6f){
  char across[40];const char*line[2]={r->companion[0]?r->companion:"COMPANION STAR",across};
  if(r->companion_radius_rsun>0.){char num[16];bhts_number(num,sizeof num,r->companion_radius_rsun);
   snprintf(across,sizeof across,"%s X THE SUN'S SIZE",num);}
  else snprintf(across,sizeof across,"SIZE NOT MEASURED");
  bhts_text(x,y+fmaxf(3.f*px,size)+.012f*lo,line,2,.8f,w,h);
  const char*const hole[1]={"BLACK HOLE (TOO SMALL TO SEE)"};
  bhts_dot(cx,cy,2.5f*px,amber,fade,w,h);
  bhts_text(cx,cy+.02f*lo,hole,1,.8f,w,h);
 }
}

/* The jet of a galaxy's nucleus, its true length; its direction is not. */
static void bhts_jet(const BhtsTarget*d,double view,double ppm,int w,int h){
 double length=d->row->jet_ly*BHTS_LY;
 float fade=(float)((1.-bhts_fade(view,8.*length,20.*length))*bhts_fade(view,.05*length,.3*length));
 if(fade<=.02f)return;
 static const float blue[3]={.62f,.82f,1.f};
 float lo=(float)(w<h?w:h),px=fmaxf(1.f,lo/600.f),cx=.5f*w,cy=.5f*h;
 for(int i=2;i<=160;i++){
  float q=i/160.f,far_=(float)(q*length*ppm);
  float knot=.45f+.55f*bhs_u(0x6a17u,i/6,1);
  bhts_dot(cx+.87f*far_,cy-.5f*far_,px*(1.f+3.f*q)*knot,blue,fade*(.9f-.5f*q),w,h);
 }
 float end=(float)(length*ppm);
 const char*const line[1]={"JET"};
 if(fade>.6f&&end<.6f*lo)bhts_text(cx+.87f*end,cy-.5f*end-.045f*lo,line,1,.8f,w,h);
}

static void bh_draw_truescale(State*s,int w,int h){
 if(w<64||h<64)return;
 const BhtsTarget*d=g_b.sc.dive;
 double ts=s->sf.gw2[0],view=bhts_view_at(d,ts,g_b.sc.cycle);
 double ppm=(w<h?w:h)/view;
 bhts_state=s;
 bhts_ox=bhts_oy=0.f;
 if(!s->voxel_active){
  bh_observer_probe(s,1.3f);
  if(s->hole_at[3]>1.6f){bhts_ox=.5f*h*s->hole_at[0];bhts_oy=-.5f*h*s->hole_at[1];}
 }
 if(!d->row){
  bhts_stars(view,ppm,900,2.*BHTS_LIGHT_DAY,60.*BHTS_LIGHT_DAY,w,h);
  bhts_s2(view,ppm,ts,w,h);
 }else if(d->row->stellar){
  bhts_stars(view,ppm,300,.5*BHTS_LY,8.*BHTS_LY,w,h);
  /* while the galaxy shows */
  float map=(float)bhts_fade(view,600.*BHTS_LY,2000.*BHTS_LY);
  bhts_mark(d->center_u,d->center_v,"GALACTIC CENTER",1,map,view,w,h);
  bhts_mark(d->sun_u,d->sun_v,"SUN",0,map,view,w,h);
  bhts_mark(0.,0.,d->row->label,1,(float)bhts_fade(view,200.*BHTS_LY,900.*BHTS_LY),view,w,h);
  if(d->orbit_m>0.)bhts_pair(d,view,ppm,ts,w,h);
 }else{
  bhts_stars(view,ppm,900,2.*BHTS_LIGHT_DAY,60.*BHTS_LIGHT_DAY,w,h);
  if(d->row->jet_ly>0.)bhts_jet(d,view,ppm,w,h);
 }
 double planets_from=d->row&&!d->row->stellar?8000.:1500.;
 float planets=(float)(1.-bhts_fade(view,planets_from*BHTS_AU,2.7*planets_from*BHTS_AU));
 /* a giant hole dwarfs the planets: show Neptune's however small */
 float least=d->row&&!d->row->stellar?.005f:.02f;
 bhts_orbit(BHTS_NEPTUNE_AU,"NEPTUNE'S ORBIT",ppm,planets,least,w,h);
 bhts_orbit(BHTS_EARTH_AU,"EARTH'S ORBIT",ppm,planets,.02f,w,h);
 bhts_orbit(BHTS_MERCURY_AU,"MERCURY'S ORBIT",ppm,planets,.02f,w,h);
 if(d->row&&d->row->stellar)
  bhts_orbit(.5*BHTS_EARTH_WIDTH_M/BHTS_AU,"THE EARTH",ppm,(float)(1.-bhts_fade(view,1e8,4e8)),.02f,w,h);
 if(!d->disk){
  /* A hole with no gas shows only as a gap in the stars: a ring marks the edge
   * of its shadow, 2.6 r_s out for a hole that does not spin. */
  static const float ice[3]={.72f,.95f,1.f};
  float r=(float)(2.6*d->rs_m*ppm),lo=(float)(w<h?w:h),px=fmaxf(1.f,lo/600.f);
  float a=fminf(1.f,fmaxf(0.f,(r-.05f*lo)/(.08f*lo)));
  if(a>.02f){
   for(int i=0;i<90;i+=2){double q=6.283185307*i/90.;bhts_dot(.5f*w+r*(float)cos(q),.5f*h+r*(float)sin(q),px,ice,.6f*a,w,h);}
   const char*const line[1]={"EDGE OF THE SHADOW (RING ADDED)"};
   if(a>.5f)bhts_text(.5f*w,.5f*h-r-.05f*lo,line,1,.8f,w,h);
  }
 }
 const BhtsStep*step=&d->step[bhts_step(d,view)];
 char words[48],across[64];bhts_words(d,words,sizeof words,view);
 snprintf(across,sizeof across,"VIEW %s",words);
 const char*const line[3]={step->title,across,step->note};
 bhts_ox=bhts_oy=0.f; /* the step's name does not move with the camera */
 bhts_text(h>w?.5f*w:.19f*w,(h>w?.15f:d->row?.16f:.12f)*h,line,3,1.f,w,h);
}
#endif
