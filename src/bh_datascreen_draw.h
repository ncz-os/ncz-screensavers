/* SPDX-License-Identifier: Apache-2.0 */
/* bh_datascreen_draw.h - the data screen in the readouts' own stroke type:
 * the same glyphs, line weights, colors, halo and anti-aliasing as bh_hud.h,
 * laid out on the output's own pixels. A private part of gles3_blackhole.c,
 * which includes it after bh_hud_draw.h. bhd_render (blackhole_datapanel.c)
 * remains for stills from the command line and as the fallback. */
#ifndef BH_DATASCREEN_DRAW_H
#define BH_DATASCREEN_DRAW_H

static bhh_layout g_ds; /* one section at a time: painted, then emptied */

static void bhds_flush(int w,int h){
 if(g_ds.n)bh_hud_paint_layout(&g_ds,w,h,0);
 g_ds.n=g_ds.nblocks=g_ds.ntexts=0;
}
static float bhds_wrap(const char *s,float x,float y,float width,float cap,int col,float a,int dry){
 char line[256];
 while(*s){
  s=bhh_wrap_line(s,line,width,cap);
  if(!dry)bhh_text_at(&g_ds,x,y,line,cap,col,a,0);
  y+=cap*1.6f;
 }
 return y;
}
/* At minimum size use the full width and turn pages. Keep a row together
 * whenever it fits a page, including both the label and its value. */
static int bhds_pages(const bhd_view *v,float x,float top,float bottom,float width,int w,int h,int show){
 float cap=9.f,pitch=cap*1.6f;
 int room=(int)((bottom-top)/pitch),used=0,page=0;
 if(room<1)return 1;
 for(int i=0;i<v->nrows+v->nblocks;i++){
  int row=i<v->nrows,j=i-v->nrows;
  const char *parts[]={row?v->rows[i].label:v->blocks[j].head,row?v->rows[i].value:v->blocks[j].text};
  int count=0;
  char line[256];
  for(int k=0;k<2;k++)
   for(const char *s=parts[k];*s;s=bhh_wrap_line(s,line,width,cap))count++;
  if(used&&used+count>room){page++;used=0;}
  for(int k=0;k<2;k++){
   const char *s=parts[k];
   while(*s){
    s=bhh_wrap_line(s,line,width,cap);
    if(used==room){page++;used=0;}
    if(page==show)bhh_text_at(&g_ds,x,top+used*pitch,line,cap,k&&row?BHH_ACCENT:BHH_WHITE,k?.95f:.65f,0);
    used++;
   }
  }
  if(show>=0)bhds_flush(w,h);
 }
 return page+1;
}
static float bhds_rows(const bhd_view *v,int group,float x,float y,float width,float k,int detail,int w,int h,int dry){
 float u=g_ds.u,lab=roundf(fmaxf(13.f*u*k,7.f)),val=roundf(fmaxf(22.f*u*k,9.f)),col=0.f;
 for(int i=0;i<v->nrows;i++)
  if(v->rows[i].group==group)col=fmaxf(col,bhh_text_width(v->rows[i].label,lab));
 col=fminf(col+2.f*lab,.43f*width);
 for(int i=0;i<v->nrows;i++){
  const bhd_row *r=&v->rows[i];
  if(r->group!=group)continue;
  char text[400];
  snprintf(text,sizeof text,"%s%s%s",r->value,detail&&r->detail[0]?" - ":"",detail?r->detail:"");
  float end=bhds_wrap(r->label,x,y+.5f*(val-lab),col-lab,lab,BHH_WHITE,.65f,dry);
  y=fmaxf(end,bhds_wrap(text,x+col,y,width-col,val,BHH_ACCENT,.95f,dry))+.35f*val;
  if(!dry)bhds_flush(w,h);
 }
 return y;
}
static float bhds_blocks(const bhd_view *v,float x,float y,float width,float k,int w,int h,int dry){
 float u=g_ds.u,lab=roundf(fmaxf(13.f*u*k,7.f)),body=roundf(fmaxf(16.f*u*k,9.f));
 for(int i=0;i<v->nblocks;i++){
  if(!dry)bhh_text_at(&g_ds,x,y,v->blocks[i].head,lab,BHH_WHITE,.65f,0);
  y=bhds_wrap(v->blocks[i].text,x,y+1.9f*lab,width,body,BHH_WHITE,.92f,dry)+.8f*body;
  if(!dry)bhds_flush(w,h);
 }
 return y;
}
static void bhds_ellipse(float cx,float cy,float rx,float ry,float wt,int col,float a){
 for(int i=0;i<72;i++){
  float p=(float)i*(float)(2.*BHH_PI/72.),q=(float)(i+1)*(float)(2.*BHH_PI/72.);
  bhh_line(&g_ds,cx+rx*cosf(p),cy+ry*sinf(p),cx+rx*cosf(q),cy+ry*sinf(q),wt,col,a);
 }
}
/* Returns 0 when the readout shader is not available. */
static int bhds_draw(const bhd_view *v,const char *palette,double t,int w,int h){
 if(!bh_hud_gl())return 0;
 bho_fields f;memset(&f,0,sizeof f);
 snprintf(f.palette,sizeof f.palette,"%s",palette);
 bh_hud_accent(bh_hud_cfg(),&f,t);

 glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);
 glClearColor(4.f/255.f,5.f/255.f,10.f/255.f,1.f);glClear(GL_COLOR_BUFFER_BIT);

 int tall=h>w,lo=w<h?w:h;
 memset(&g_ds,0,offsetof(bhh_layout,seg));
 /* The readouts' own unit, so both screens size by their height alike. */
 float size=bh_hud_cfg()->size>0.f?bh_hud_cfg()->size:1.f;
 float u=g_ds.u=(tall?(float)w/874.f:fminf((float)h/1080.f,(float)w/1600.f))*size;
 float mx=fmaxf(bho_margin_x(lo),roundf(.042f*lo)),my=fmaxf(bho_margin_y(lo),roundf(.056f*lo));
 /* Burn-in drift: a slow path a few units wide, as in bhd_render. */
 float ox=(float)(4.*u*sin(2.*BHH_PI*t/89.)),oy=(float)(4.*u*sin(2.*BHH_PI*t/127.+1.1));
 float left=mx+ox,right=(float)w-mx+ox,y=my+oy,width=right-left;
 float rule=fmaxf(1.f,1.5f*u),cap=bhh_px(&g_ds,13,7);

 const char *heading="NCZ BLACK HOLE   DATA SCREEN";
 if(bhh_text_width(heading,cap)+bhh_text_width(v->link,cap)+cap>width)heading="DATA SCREEN";
 bhh_text_at(&g_ds,left,y,heading,cap,BHH_WHITE,.65f,0);
 bhh_text_at(&g_ds,right,y,v->link,cap,BHH_WHITE,.65f,1);
 y+=cap*2.f;
 bhh_line(&g_ds,left,y,right,y,rule,BHH_ACCENT,.4f);
 y+=cap*1.4f;
 bhds_flush(w,h);

 float ticker=bhh_px(&g_ds,26,10),band=(float)h-my-ticker+oy;
 float floor_y=band-2.f*cap;
 int compact=floor_y-y<12.f*cap;
 int schematic=!compact&&!tall&&(v->has_view||v->accretion[0]);
 float rad=110.f*u,head_w=schematic?width-2.5f*rad:width;
 if(schematic){
  float cx=right-rad,cy=y+.75f*rad;
  float squash=v->has_view?fmaxf(.06f,(float)sin(fabs(v->view_deg)*BHH_PI/180.)):.3f;
  if(v->accretion[0]&&strcmp(v->accretion,"none"))
   for(int i=0;i<2;i++){
    float r=rad*(i?.66f:1.f);
    bhds_ellipse(cx,cy,r,r*squash,rule,BHH_ACCENT,i?.55f:.9f);
   }
  bhds_ellipse(cx,cy,.28f*rad,.28f*rad,2.f*rule,BHH_WHITE,.8f);
  if(v->jet>0)
   for(int side=-1;side<=1;side+=2)
    bhh_line(&g_ds,cx,cy+side*.3f*rad,cx,cy+side*.8f*rad,1.5f*rule,BHH_VIOLET,.9f);
  bhds_flush(w,h);
 }
 float title=compact?cap:bhh_px(&g_ds,56,18);
 while(title>cap&&bhh_text_width(v->title,title)>head_w)title-=2.f;
 float tw=bhh_text_width(v->title,title);
 if(tw>head_w&&tw>0.f)title*=head_w/tw;
 bhh_text_at(&g_ds,left,y,v->title,title,BHH_ACCENT,.98f,0);
 y+=title*1.45f;
 float sub=bhh_px(&g_ds,18,9);
 float header_end=bhds_wrap(v->type,left,y,head_w,sub,BHH_WHITE,.92f,1);
 header_end=bhds_wrap(v->host,left,header_end,head_w,sub,BHH_WHITE,.65f,1);
 if(!compact&&header_end+7.f*cap<=floor_y){
  y=bhds_wrap(v->type,left,y,head_w,sub,BHH_WHITE,.92f,0);
  y=bhds_wrap(v->host,left,y,head_w,sub,BHH_WHITE,.65f,0);
 }
 if(!compact&&v->badge[0]){bhh_tag_at(&g_ds,left,y+.5f*cap,v->badge,cap*.85f,BHH_ACCENT,0);y+=cap*2.2f;}
 bhds_flush(w,h);
 if(schematic)y=fmaxf(y,my+cap*3.4f+1.8f*rad);
 y+=cap;

 float gap=60.f*u,colw=tall?width:.5f*(width-gap);
 /* The largest type that fits: first with each row's method, then without,
  * then smaller. */
 static const float scales[]={1.3f,1.18f,1.08f,1.f,.92f,.84f,.76f,.68f,.6f};
 float k=0.f;int detail=0;
 for(int i=0;i<18;i++){
  float kk=scales[i/2];int d=!(i&1);
  float a=bhds_rows(v,BHD_GROUP_OBJECT,left,y,colw,kk,d,w,h,1);
  float b=bhds_rows(v,BHD_GROUP_LIVE,left,tall?a:y,colw,kk,d,w,h,1);
  float c=tall?bhds_blocks(v,left,b,colw,kk,w,h,1):fmaxf(a,bhds_blocks(v,left,b,colw,kk,w,h,1));
  if(c<=floor_y){k=kk;detail=d;break;}
 }
 if(k>0.f){
  float a=bhds_rows(v,BHD_GROUP_OBJECT,left,y,colw,k,detail,w,h,0);
  float rx=tall?left:left+colw+gap;
  float b=bhds_rows(v,BHD_GROUP_LIVE,rx,tall?a:y,colw,k,detail,w,h,0);
  if(bhds_blocks(v,rx,b,colw,k,w,h,1)<=floor_y)bhds_blocks(v,rx,b,colw,k,w,h,0);
 }else{
  int pages=bhds_pages(v,left,y,floor_y,width,w,h,-1);
  bhds_pages(v,left,y,floor_y,width,w,h,(int)fmod(fmax(0.,t)/8.,pages));
 }

 bhh_line(&g_ds,left,band-cap,right,band-cap,rule,BHH_ACCENT,.4f);
 bhds_flush(w,h);
 if(v->marquee&&*v->marquee){
  /* Right to left at about nine characters a second, clipped to the margins. */
  float cycle=bhh_text_width(v->marquee,ticker)+width;
  float x=right-(float)fmod(t*9.*ticker*.93,(double)cycle),cx=x,unit=ticker/6.f;
  glEnable(GL_SCISSOR_TEST);
  glScissor((int)left,0,(int)width,h);
  /* only the letters in sight become segments */
  char one[2]={0,0};
  for(const char *s=v->marquee;*s&&cx<right;s++){
   float adv=bhh_advance((unsigned char)*s)*unit;
   if(cx+adv>left){one[0]=*s;bhh_text_at(&g_ds,cx,band,one,ticker,BHH_ACCENT,.95f,0);}
   cx+=adv;
  }
  if(g_ds.n)bh_hud_paint_layout(&g_ds,w,h,1);
  g_ds.n=g_ds.nblocks=g_ds.ntexts=0;
  glDisable(GL_SCISSOR_TEST);
 }
 return 1;
}
#endif
