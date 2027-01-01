/* SPDX-License-Identifier: Apache-2.0 */
/* bh_compact_hud.h - telemetry and the scale reference of the neutron star
 * scenes. A private part of gles3_blackhole.c, which includes it after its
 * overlay helpers. */
#ifndef BH_COMPACT_HUD_H
#define BH_COMPACT_HUD_H

/* The label and its leader: to a body of radius ring at (x, y), or to a bar of
 * half length ring there. Returns 0 when there is no room. */
static int bhc_scale_label(const char*const*lines,int n,float x,float y,float ring,int bar,int w,int h){
 int font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic")?BHO_FONT_CLASSIC:BHO_FONT_HUD;
 int lo=w<h?w:h,fh=bho_font_height(font),fw=bho_font_width(font),sc=bho_glyph_scale(lo,fh,font==BHO_FONT_HUD);
 float px=(float)sc,margin=bho_margin_edge(lo,BHO_LEFT);
 static const float amber[3]={1.f,.78f,.36f},ice[3]={.72f,.95f,1.f},black[3]={0.f,0.f,0.f};
 bho_layout l;memset(&l,0,sizeof l);
 l.font=font;l.n=1;
 bho_block*b=&l.b[0];
 b->q=BHO_Q_TL;b->px=fh*sc;b->max_chars=BHO_MAX_CHARS;
 int longest=0;
 for(int i=0;i<n;i++){
  snprintf(b->lines[i],sizeof b->lines[i],"%s",lines[i]);
  int c=(int)strlen(b->lines[i]);if(c>longest)longest=c;
 }
 b->line_count=n;
 b->w=(float)((longest-1)*(fw+(font==BHO_FONT_CLASSIC?1:2))*sc+fw*sc);
 b->h=(float)((n-1)*(fh+BHO_LINE_GAP)*sc+fh*sc);
 b->x=margin;b->y=roundf(.27f*h);
 if(!bar&&!bh_hud_clear_label(b,h))return 0;
 float box=ring+4.f*px,start=x-box;
 float turn=bar?y:b->y+.5f*fh*sc,end=b->x+b->w+3.f*px;
 if(bar)b->y=y-.5f*b->h;
 if(start<end+2.f*px||y<box||y>h-bho_margin_y(lo)||b->y<bho_margin_y(lo)||x+box>w)return 0;
 if(fabsf(turn-y)<box){turn=y;if(!bar)b->y=roundf(y-.5f*fh*sc);}
 for(int k=0;k<2;k++){ /* dark casing, then the line */
  float t=k?px:3.f*px;const float*c=k?amber:black;float a=k?.9f:.55f;
  if(turn==y)bh_draw_plate(end,y-.5f*t,start-end,t,w,h,c,a);
  else{
   bh_draw_plate(end,turn-.5f*t,x+.5f*t-end,t,w,h,c,a);
   if(y>turn)bh_draw_plate(x-.5f*t,turn,t,y-box-turn,w,h,c,a);
   else bh_draw_plate(x-.5f*t,y+box,t,turn-y-box,w,h,c,a);
  }
  if(bar){
   float e=k?0.f:px,tall=6.f*px;
   bh_draw_plate(x-ring-e,y-.5f*t,2.f*(ring+e),t,w,h,k?ice:black,a);
   for(int i=-1;i<2;i+=2)bh_draw_plate(x+i*ring-.5f*t,y-.5f*tall-e,t,tall+2.f*e,w,h,k?ice:black,a);
  }
 }
 if(!bar){
  float half=ring+4.f*px;
  for(int k=0;k<2;k++){ /* an outline: the surface stays visible inside it */
   float t=k?px*1.2f:px*3.f;
   g_plate_shape[0]=half;g_plate_shape[1]=ring+.5f*t;g_plate_shape[2]=fmaxf(ring-.5f*t,-1.f);
   bh_draw_plate(x-half,y-half,2.f*half,2.f*half,w,h,k?ice:black,k?1.f:.5f);
  }
  g_plate_shape[0]=0.f;
 }
 bh_draw_outlined(&l,w,h,NULL);
 return 1;
}

/* San Francisco against the star when the star is large enough to hold it, one
 * light-year against the nebula when the view holds the nebula. Between the
 * two the picture's scale is compressed and no reference would be true. */
static void bhc_draw_scale(State*s,int w,int h){
 bh_observer_probe(s,1.3f);
 float edge=.5f*h*s->hole_at[2],D=s->hole_at[3],x=.5f*w+.5f*h*s->hole_at[0],y=.5f*h-.5f*h*s->hole_at[1];
 int lo=w<h?w:h;
 if(edge>.016f*lo){
  const BhScaleRef*city=&BH_SCALE_REFS[0];
  static const char*const text[]={"SAN FRANCISCO TO SCALE","7 miles (11 km) across","star drawn 24 km across","bent light shows more than","half of its surface"};
  bhc_scale_label(text,5,x-.38f*edge,y-.30f*edge,edge*(float)(city->km/(2.*BHC_STAR_KM)),0,w,h);
 }else if(g_b.sc.scene==BH_SC_PULSAR&&D>700.f){
  static const char*const text[]={"ONE LIGHT-YEAR TO SCALE","5.9 trillion miles","nebula: 11 light-years","star and inner ring","are not on this scale"};
  float ly=(float)(2.*BHC_NEBULA_C/BHC_NEBULA_LY)/D*s->voxel.points.view_lens*.5f*h;
  bhc_scale_label(text,5,.5f*w-.62f*lo+.5f*ly,.72f*h,.5f*ly,1,w,h);
 }
}

static void bhc_fields(const State*s,bho_fields*f,double bt){
 if(g_b.sc.scene==BH_SC_MAGNETAR){
  BhcFlare fl=bhc_flare(&g_b.sc,bt);
  snprintf(f->phase,sizeof f->phase,"%s",bhc_flare_name(&fl,&f->phase_id));
 }else snprintf(f->phase,sizeof f->phase,"%s",bhc_place(s->voxel.points.view_rs,&f->phase_id));
 f->notes=BHC_NOTES[bhc_index(g_b.sc.scene)];
 f->palette[0]=0; /* the colors do not follow the disk palette */
 f->has_spin=0;f->rs_km=bh_mass_rs(BHC_MSUN);
}
#endif
