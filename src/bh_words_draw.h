/* SPDX-License-Identifier: Apache-2.0 */
/* bh_words_draw.h - captions, scale labels and the web address in the readouts'
 * stroke type. The overlay still lays them out in bho_block cells; only the ink
 * differs. telemetry-font=classic keeps the bitmap font. A private part of
 * gles3_blackhole.c, which includes it after bh_datascreen_draw.h. */
#ifndef BH_WORDS_DRAW_H
#define BH_WORDS_DRAW_H

/* A readout line is the name alone, or the name and then its mass. */
static int bh_line_names(const char*line,const char*name){
 size_t n=strlen(name);
 return !strncasecmp(line,name,n)&&(!line[n]||(line[n]==' '&&line[n+1]==' '));
}
/* Do the readouts already show name on a line of its own, or with its mass?
 * Any such line counts: the viewer has read the name. */
static int bh_title_shows(const char*name){
 int style=bh_hud_style();
 if(!name||!*name||!g_b.telemetry||style==BHH_OFF)return 0;
 if(style==BHH_CLASSIC){
  for(int i=0;i<g_bho_lay.n;i++)
   for(int j=0;j<g_bho_lay.b[i].line_count;j++)
    if(bh_line_names(g_bho_lay.b[i].lines[j],name))return 1;
  return 0;
 }
 for(int i=0;i<g_hud.lay.ntexts;i++)
  if(bh_line_names(g_hud.lay.text[i].s,name))return 1;
 return 0;
}

/* Returns 0 when the readout shader is not available. */
static int bh_words_draw(const bho_layout*l,int w,int h,const int dark[BHO_QINKS],int run){
 if(!bh_hud_gl())return 0;
 float keep[3];memcpy(keep,g_hud.accent,sizeof keep);
 int fh=bho_font_height(BHO_FONT_HUD);
 for(int i=0;i<l->n;i++){
  const bho_block*b=&l->b[i];
  int inv=dark&&b->q>=0&&b->q<BHO_QINKS&&dark[b->q];
  g_hud.accent[0]=inv?BHO_DARK_R:BHO_COLOR_R;
  g_hud.accent[1]=inv?BHO_DARK_G:BHO_COLOR_G;
  g_hud.accent[2]=inv?BHO_DARK_B:BHO_COLOR_B;
  g_hud.light_halo=inv;
  int sc=b->px/fh>0?b->px/fh:1;
  /* the pitch the block was laid out and measured with */
  float pitch=b->pitch>0?(float)b->pitch:(float)((fh+BHO_LINE_GAP)*sc);
  /* One size for the whole block, small enough that its widest line stays
   * inside the laid-out box. A marquee run keeps the cell advance instead. */
  float cap=roundf(.85f*(float)b->px),widest=0.f;
  for(int j=0;j<b->line_count;j++)widest=fmaxf(widest,bhh_text_width(b->lines[j],cap));
  if(!run&&widest>b->w&&b->w>0.f)cap*=b->w/widest;
  float mid=b->x+.5f*b->w;
  int align=run?0:fabsf(mid-.5f*(float)w)<4.f?2:mid>.5f*(float)w?1:0;
  float x=align==2?mid:align==1?b->x+b->w:b->x;
  g_ds.n=g_ds.nblocks=g_ds.ntexts=0;
  g_ds.u=cap/18.f; /* the halo, as light as under the title */
  for(int j=0;j<b->line_count;j++){
   float y=b->y+(float)j*pitch+.5f*((float)b->px-cap);
   if(run){
    float cell=(float)((bho_font_width(BHO_FONT_HUD)+2)*sc);
    bhh_marquee_line(&g_ds,x,y,b->lines[j],cap,cell);
   }else bhh_text_at(&g_ds,x,y,b->lines[j],cap,BHH_ACCENT,.92f,align);
   bh_hud_paint_layout(&g_ds,w,h,run);
   g_ds.n=g_ds.ntexts=0;
  }
 }
 g_hud.light_halo=0;
 memcpy(g_hud.accent,keep,sizeof keep);
 return 1;
}
/* The scrolling record, clipped to its band: the same full-height column that
 * bho_clip sets for the bitmap font. */
static int bh_words_marquee(const bho_layout*l,int w,int h,const int dark[BHO_QINKS]){
 GLboolean on=glIsEnabled(GL_SCISSOR_TEST);GLint box[4];glGetIntegerv(GL_SCISSOR_BOX,box);
 glEnable(GL_SCISSOR_TEST);
 glScissor((GLint)g_marq_x0,0,(GLsizei)fmaxf(0.f,g_marq_x1-g_marq_x0),h);
 int ok=bh_words_draw(l,w,h,dark,1);
 glScissor(box[0],box[1],box[2],box[3]);
 if(!on)glDisable(GL_SCISSOR_TEST);
 return ok;
}
#endif
