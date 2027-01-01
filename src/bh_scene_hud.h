/* SPDX-License-Identifier: Apache-2.0 */
/* bh_scene_hud.h - what the readouts say in the scenes that are not one hole
 * seen by one camera. A private part of gles3_blackhole.c, which includes it
 * from bh_hud_draw.h.
 *
 * Every value is read from the state that draws the frame, or computed with the
 * same functions the picture uses, or copied from the cited data sheets. Tags:
 * VIEW is the drawn camera, MODEL the scene's physics, ILLUSTR. a size or pace
 * chosen for viewing; a data sheet row carries the sheet's own confidence. */
#ifndef BH_SCENE_HUD_H
#define BH_SCENE_HUD_H

#define BSH_AU_KM 149597870.7
#define BSH_SHEET_ROWS 5

static void bsh_row(bhh_scene*o,int id,const char*label,const char*tag,const char*fmt,...){
 if(o->nrows>=BHH_SCENE_ROWS)return;
 bhh_row*r=&o->rows[o->nrows++];
 r->id=id;r->tag=tag;
 snprintf(r->label,sizeof r->label,"%s",label);
 va_list a;va_start(a,fmt);vsnprintf(r->value,sizeof r->value,fmt,a);va_end(a);
}
#define BSH_LIVE(label,tag,...) bsh_row(o,BHH_R_SCENE,label,tag,__VA_ARGS__)
#define BSH_SET(field,...) snprintf(o->field,sizeof o->field,__VA_ARGS__)

static const char*bsh_confidence(const char*c){
 static const char*const in[]={"measured","inferred","artistic","disputed"};
 static const char*const out[]={"MEASURED","INFERRED","ARTISTIC","DISPUTED"};
 for(int i=0;i<4;i++)if(!strcmp(c,in[i]))return out[i];
 return NULL;
}
/* The cited figures. The scenes that stand in for no one system (a pair, a
 * merger, three holes, a galaxy) show only the sheet of the object named. */
static void bsh_sheet(bhh_scene*o,int scene){
 const char*preset=g_b.object?g_b.object->preset:NULL;
 int generic=scene==BH_SC_BINARY||scene==BH_SC_MERGER||scene==BH_SC_THREE||scene==BH_SC_GALAXY;
 if(generic&&!preset)return;
 char label[64],value[96],conf[16];
 int kept=0;
 for(int i=0;kept<BSH_SHEET_ROWS&&bhd_figure(preset,generic?NULL:g_bh_scene_name,i,label,sizeof label,value,sizeof value,conf,sizeof conf);i++){
  if(strlen(label)>=sizeof o->rows[0].label||strlen(value)>=sizeof o->rows[0].value)continue;
  bsh_row(o,BHH_R_RECORD,label,bsh_confidence(conf),"%s",value);
  kept++;
 }
}

/* How far the drawn camera is, in the scene's own units; <= 0 if unknown. */
static double bsh_eye(State*s){
 if(s->voxel_active)return s->voxel.points.eye_units;
 if(s->observer_R>0.f)return s->observer_R;
 return bh_cam_rs(s);
}
static void bsh_distance(bhh_scene*o,const char*label,const char*tag,double v,const char*unit){
 BSH_SET(dist_label,"%s",label);
 o->dist_tag=tag;
 if(!(v>0.)){BSH_SET(dist,"NOT MEASURED");return;}
 char n[24];bhh_fmt_words(n,sizeof n,v);
 if(v<100.)snprintf(n,sizeof n,v<10.?"%.2f":"%.1f",v);
 BSH_SET(dist,"%.12s %s",n,unit);
}
static void bsh_dial(bhh_scene*o,const char*label,double progress,const char*from,const char*to,const char*tag,const char*note_long){
 BSH_SET(clock_label,"%s",label);
 o->progress=(float)fmax(0.,fmin(1.,progress));
 BSH_SET(arc_from,"%s",from);BSH_SET(arc_to,"%s",to);
 o->note_tag=tag;BSH_SET(note_long,"%s",note_long);
}
/* Animation seconds per second on screen, including the mass adjustment. */
static double bsh_speed(void){return g_b.speed>0.?g_b.speed:1.;}
static double bsh_frac(double x){return x-floor(x);}
static double bsh_apart(const float*h,int i,int j){
 double d=0.;
 for(int k=0;k<3;k++){double e=h[4*i+k]-h[4*j+k];d+=e*e;}
 return sqrt(d);
}

static void bsh_holes(bhh_scene*o,State*s,int scene,double bt){
 const float*h=s->sf.holes;
 /* The camera in horizon radii of the largest hole drawn. */
 double big=fmax(h[3],fmax(h[7],h[11]));
 double eye=bsh_eye(s);
 bsh_distance(o,"CAMERA DISTANCE","VIEW",s->voxel_active&&big>0.?eye/big:eye,"RS");
 BSH_SET(dist_sub,"OF THE LARGEST HOLE DRAWN");
 if(scene==BH_SC_BINARY){
  double a=bsh_apart(h,0,1)/(big>0.?big:1.),scene_a=bsh_apart(h,0,1),period=30.*pow(scene_a/15.,1.5),turns=period>0.?bt/period:0.;
  bsh_dial(o,"ORBIT",bsh_frac(turns),"START","ONE ORBIT","ILLUSTR.","PACED FOR VIEWING");
  BSH_SET(clock,"%.0f%%",100.*bsh_frac(turns));
  BSH_SET(clock_sub,"%.1f S ON SCREEN",period/bsh_speed());
  BSH_SET(clock_gap,"ORBIT %.0f",floor(turns)+1.);
  if(a>0.)BSH_LIVE("SEPARATION","ILLUSTR.","%.1f RS",a);
  if(h[3]>0.f&&h[7]>0.f)BSH_LIVE("MASS RATIO","ILLUSTR.","%.2f",h[7]/h[3]);
 }else if(scene==BH_SC_MERGER){
  double ts=s->sf.gw2[0],tm=s->sf.gw2[1],tc=s->sf.gw[2],T=g_b.sc.cycle;
  int before=ts<tm;
  bsh_dial(o,before?"TO MERGER":"SINCE MERGER",T>0.?ts/T:0.,"INSPIRAL","REMNANT","MODEL","SLOWED FOR VIEWING");
  BSH_SET(clock,"%.1f S",fabs(tm-ts)/bsh_speed());
  BSH_SET(clock_sub,"ON SCREEN");
  if(before&&tc>0.&&ts<tc){
   double omega=s->sf.gw[1]*pow(1.-ts/tc,-.375);
   BSH_LIVE("SEPARATION","MODEL","%.1f RS",bsh_apart(h,0,1)/(big>0.?big:1.));
   if(h[3]>0.f)BSH_LIVE("MASS RATIO","MODEL","%.2f",h[7]/h[3]);
   if(omega>0.)BSH_LIVE("ORBIT ON SCREEN","ILLUSTR.","%.1f S",2.*M_PI/omega/bsh_speed());
  }else if(s->sf.fx[3]>0.f){
   BSH_LIVE("MERGED HOLE SIZE","MODEL","%.2f X THE FIRST",s->sf.fx[3]);
  }
  /* A vacuum merger gives no light of its own: what it bends is put there. */
  if(g_b.sc.scene==BH_SC_MERGER&&g_b.disk_emission<.05f)BSH_LIVE("BACKGROUND GALAXY","ILLUSTR.","ADDED");
  if(g_b.sc.scene==BH_SC_MERGER&&g_b.disk_emission<.05f&&s->voxel_active&&g_b.sc.ripples>0.f)BSH_LIVE("SHADOW WOBBLE","ILLUSTR.","ENLARGED");
 }else{
  double P=bh_three_period(&g_b.sc),turns=bt/P;
  double unit=big>0.?big:1.;
  double a=bsh_apart(h,0,1)/unit,b=bsh_apart(h,1,2)/unit,c=bsh_apart(h,2,0)/unit;
  bsh_dial(o,"FIGURE EIGHT",bsh_frac(turns),"START","ONE LAP","MODEL","THREE EQUAL MASSES");
  BSH_SET(clock,"%.0f%%",100.*bsh_frac(turns));
  BSH_SET(clock_sub,"%.1f S ON SCREEN",P/bsh_speed());
  BSH_SET(clock_gap,"LAP %.0f",floor(turns)+1.);
  BSH_LIVE("CLOSEST PAIR","ILLUSTR.","%.1f RS",fmin(a,fmin(b,c)));
  BSH_LIVE("WIDEST PAIR","ILLUSTR.","%.1f RS",fmax(a,fmax(b,c)));
 }
}

static void bsh_galaxy(bhh_scene*o,State*s){
 double ts=s->sf.gw2[0],T=g_b.sc.cycle,u=T>0.?ts/T:0.;
 if(g_b.sc.gal_true){
  double V=bhts_view_at(g_b.sc.dive,ts,T);
  char words[48];bhts_words(g_b.sc.dive,words,sizeof words,V);
  BSH_SET(dist_label,"VIEW ACROSS");o->dist_tag="COMPUTED";
  BSH_SET(dist,"%s",words);
  BSH_SET(dist_sub,"TRUE SIZE, NOTHING SHRUNK");
  bsh_dial(o,"DIVE",bhts_progress(g_b.sc.dive,V),"GALAXY","BLACK HOLE","COMPUTED","BY POWERS OF TEN");
  BSH_SET(clock,"%.0f%%",100.*bhts_progress(g_b.sc.dive,V));
  BSH_SET(clock_sub,"%.0f S INTO THE DIVE",ts);
  return;
 }
 bsh_distance(o,"CAMERA TO NUCLEUS","ILLUSTR.",s->sf.zoom[0],"RS");
 BSH_SET(dist_sub,"%s",""); /* the dial says the galaxy is shrunk */
 bsh_dial(o,"DIVE",u/BHS_DIVE_DOCK,"FAR OUT","NUCLEUS","ILLUSTR.","GALAXY SHRUNK TO FIT:\nA REAL ONE IS FAR BIGGER");
 BSH_SET(clock,"%.0f%%",100.*fmin(1.,u/BHS_DIVE_DOCK));
 BSH_SET(clock_sub,"%.0f S INTO THE DIVE",ts/bsh_speed());
 BhGalaxyGeometry g=s->voxel_active?s->voxel.points.galaxy:s->galaxy_geometry;
 if(g.scale<=0.f){BSH_SET(dist_sub,"HOST GALAXY OFF");o->note_long[0]=0;return;}
 BSH_LIVE("GALAXY SHAPE","ILLUSTR.","%s",bhg_type_names[g.shape]);
 if(g.arms>0){
  BSH_LIVE("SPIRAL ARMS","ILLUSTR.","%d",g.arms);
  BSH_LIVE("PITCH AT ONE SCALE","ILLUSTR.","%.0f DEG",g.pitch*180./M_PI);
 }
 BSH_LIVE("GALAXY SCALE LENGTH","ILLUSTR.","%.0f RS",g.scale);
}

static void bsh_compact(bhh_scene*o,State*s,int scene,double bt){
 bsh_distance(o,"CAMERA DISTANCE","VIEW",bsh_eye(s),"RS");
 BSH_SET(dist_sub,"1 RS = 4.1 KM, FAR PART COMPRESSED");
 if(scene==BH_SC_PULSAR){
  double turns=bt/BHC_PULSAR_TURN;
  bsh_dial(o,"ONE TURN",bsh_frac(turns),"BEAM","ONE TURN","MODEL","");
  double period=bhc_screen_turn(scene,bsh_speed());
  BSH_SET(note_long,"SHOWN %.1fX SLOWER",period/.03386);
  BSH_SET(clock,"%.0f DEG",360.*bsh_frac(turns));
  BSH_SET(clock_sub,"%.2f S ON SCREEN",period);
  BSH_SET(clock_gap,"REAL 33.86 MS");
  BSH_LIVE("TURNS SEEN","MODEL","%.0f",floor(turns));
 }else{
  BhcFlare fl=bhc_flare(&g_b.sc,bt);
  double T=bhc_cycle(&g_b.sc);
  bsh_dial(o,fl.since<0.f?"BEFORE FLARE":"SINCE FLARE",T>0.?bsh_frac(bt/T):0.,"QUIET","FLARE, TAIL","ILLUSTR.","");
  BSH_SET(note_long,"TAIL: %.2f REAL S PER SCREEN S",bhc_tail_rate(&g_b.sc,bsh_speed()));
  if(fl.since<0.f){BSH_SET(clock,"WAITING");}
  else BSH_SET(clock,"%.0f S",fl.since*380./BHC_TAIL);
  BSH_SET(clock_sub,"SPIN %.2f S ON SCREEN",bhc_screen_turn(scene,bsh_speed()));
  if(fl.since<0.f)BSH_LIVE("FIELD TWIST","ILLUSTR.","%.2f RAD",fl.twist);
  BSH_LIVE("CRUST STRESS","ILLUSTR.","%.0f%%",100.*fmin(1.,fmax(0.,(double)fl.stress)));
 }
}

static void bsh_binaries(bhh_scene*o,State*s,int scene,double bt){
 double eye=bsh_eye(s);
 int variant=bh_binary_variant();
 if(scene==BH_SC_XRAY){
  double u=bsh_frac(bt/BHX_XRAY_PERIOD);
  bsh_distance(o,"CAMERA DISTANCE","VIEW",eye/BHX_XRAY_SEPARATION*.244,"AU");
  BSH_SET(dist_sub,"STARS AND HOLE DRAWN BIG");
  bsh_dial(o,"ORBIT",u,"DAY 0","DAY 5.6","MODEL","PERIOD 5.6 DAYS");
  BSH_SET(clock,"DAY %.1f",5.6*u);
  BSH_LIVE("ORBIT ANGLE","MODEL","%.0f DEG",360.*u);
 }else if(scene==BH_SC_JETS){
  double u=bsh_frac(bt/BHX_JET_PERIOD);
  bsh_distance(o,"CAMERA DISTANCE","VIEW",eye/BHX_JET_PITCH*BHX_JET_PITCH_KM/BSH_AU_KM,"AU");
  BSH_SET(dist_sub,"BY THE SCALE OF THE JETS");
  bsh_dial(o,"PRECESSION",u,"DAY 0","DAY 162","MODEL","ONE TURN OF THE JETS");
  BSH_SET(clock,"DAY %.0f",floor(162.*u));
  BSH_LIVE("JET CONE HALF ANGLE","MODEL","%.0f DEG",BHX_JET_CONE*180./M_PI);
  BSH_LIVE("JET SPEED","MODEL","%.2f C",(double)BHX_JET_BETA);
 }else{
  double u=bsh_frac(bt/BHX_WIND_PERIOD),span=variant?7.93:241.5;
  bsh_distance(o,"CAMERA DISTANCE","VIEW",eye/BHX_WIND_PITCH*(variant?BHX_WR140_PITCH_KM:BHX_WR104_PITCH_KM)/BSH_AU_KM,"AU");
  BSH_SET(dist_sub,"BY THE SCALE OF THE DUST");
  bsh_dial(o,variant?"ORBIT":"SPIRAL TURN",u,variant?"YEAR 0":"DAY 0",variant?"YEAR 7.9":"DAY 241","MODEL",variant?"ORBIT OF THE PAIR":"ONE TURN OF THE DUST");
  if(variant)BSH_SET(clock,"YEAR %.1f",span*u);
  else BSH_SET(clock,"DAY %.0f",floor(span*u));
  BSH_LIVE("ORBIT PHASE","MODEL","%.2f",u);
 }
}

static void bsh_bursts(bhh_scene*o,State*s,int scene){
 double ts=s->sf.gw2[0],T=g_b.sc.cycle;
 long k=(long)s->sf.scn[0];
 double eye=bsh_eye(s);
 if(scene==BH_SC_REMNANT){
  double grow=bhb_remnant_grow(ts);
  bsh_distance(o,"CAMERA TO CENTER","VIEW",eye*BHB_REMNANT_LY,"LY");
  bsh_dial(o,"AGE",T>0.?ts/T:0.,"350 YR","CYCLE END","MODEL","");
  BSH_SET(note_long,"1 S ON SCREEN = %.2f YR",bsh_speed());
  BSH_SET(clock,"%.0f YR",BHB_REMNANT_AGE+floor(ts));
  BSH_LIVE("SHOCK RADIUS","MODEL","%.2f LY",BHB_REMNANT_LY*grow);
  BSH_LIVE("FREE EXPANSION","MODEL","%.0f KM/S",BHB_REMNANT_LY*BHB_LY_KM/(BHB_REMNANT_AGE*365.25*86400.));
 }else if(scene==BH_SC_TYPE_IA){
  BhbIa ia;bhb_ia(ts,T,&ia);
  bsh_distance(o,"CAMERA TO CENTER","VIEW",ia.distance*BHB_RSUN_KM,"KM");
  BSH_SET(dist_sub,"WHITE DWARF DRAWN BIG");
  int after=ia.since>=0.;
  bsh_dial(o,after?"SINCE DETONATION":"TO DETONATION",T>0.?ts/T:0.,"GAS FALLS","DAY 120","ILLUSTR.",after?"EVER FASTER":"PACED FOR VIEWING");
  if(after)bhh_fmt_dur(o->clock,sizeof o->clock,ia.age_s);
  else BSH_SET(clock,"%.0f S",-ia.since/bsh_speed());
  if(after)BSH_LIVE("EJECTA RADIUS","MODEL","%.1f MILLION KM",ia.radius*BHB_RSUN_KM/1e6);
  else BSH_LIVE("ORBIT ANGLE","MODEL","%.0f DEG",360.*bsh_frac(ia.orbit/(2.*M_PI)));
  BSH_LIVE("PAIR SEPARATION","MODEL","%.0f SOLAR RADII",(double)BHB_IA_SEPARATION);
 }else if(scene==BH_SC_WORMHOLE){
  double l=s->sf.scn[0];
  bsh_distance(o,"DISTANCE TO THROAT","ILLUSTR.",fabs(l)*BHB_WORMHOLE_KM+1e-9,"KM");
  BSH_SET(dist_sub,"HYPOTHETICAL, NEVER SEEN");
  bsh_dial(o,"PASSAGE",T>0.?ts/T:0.,"OUR SIDE","FAR SIDE","MODEL","ELLIS MORRIS-THORNE");
  BSH_SET(clock,"%s",fabs(l)<.3?"THROAT":l>0.?"APPROACH":"BEYOND");
  BSH_LIVE("SIDE","MODEL","%s",l>0.?"OURS":"THE OTHER");
  BSH_LIVE("THROAT RADIUS","ILLUSTR.","%.0f KM",(double)BHB_WORMHOLE_KM);
  BSH_LIVE("VIEW TURNED","VIEW","%.0f DEG",s->sf.scn[1]*180./M_PI);
 }else if(scene==BH_SC_COLLAPSE){
  int type=bhcl_type(&g_b.sc);
  double t=bhcl_clock(&g_b.sc,ts),rsun=bhcl_star_rsun(type);
  BhcStar st;bhcl_star(type,t,&st);
  if(st.relic>.5){
   bsh_distance(o,"CAMERA TO THE RELIC","ILLUSTR.",st.relic_range,"RS");
   BSH_SET(dist_sub,"1 RS = %s KM",type==BHCL_IC?"14.8":"4.1");
  }else{
   bsh_distance(o,"CAMERA TO CENTER","VIEW",st.distance*rsun*BHB_RSUN_KM,"KM");
   o->shells_not_to_scale=1;
   BSH_SET(dist_sub,"MODEL STAR, SHELLS NOT TO SCALE");
  }
  bsh_dial(o,st.age_s>0.?"SINCE BREAKOUT":"COLLAPSE",t/BHCL_CYCLE,"SILICON","RELIC","ILLUSTR.","EVER FASTER");
  if(st.age_s>0.)bhh_fmt_dur(o->clock,sizeof o->clock,st.age_s);
  else BSH_SET(clock,"%s",t<BHCL_FALL?"SILICON":t<BHCL_BOUNCE?"FALLING":t<BHCL_REVIVE?"STALLED":"CLIMBING");
  BSH_SET(clock_sub,"TYPE %s",type==BHCL_II?"II":type==BHCL_IB?"IB":"IC");
  BSH_LIVE("PROGENITOR RADIUS","MODEL","%.0f SOLAR RADII",rsun);
  if(st.shock>0.&&st.radius<=0.)BSH_LIVE("SHOCK AT","ILLUSTR.","%.0f%% OF THE STAR",100.*fmin(1.,st.shock));
  if(st.radius>0.)BSH_LIVE("EJECTA RADIUS","MODEL","%.0f SOLAR RADII",st.radius*rsun);
  BSH_LIVE("FASTEST GAS SHOWN","MODEL","%.0f KM/S",bhcl_speed(type));
 }else if(scene==BH_SC_GRB_FAR){
  double t=bhcl_clock(&g_b.sc,ts),after;
  BhcBurst b;bhcl_far_burst(&g_b.sc,t,k,&b,&after);
  int brief=bhcl_kind(&g_b.sc)==BHCL_SHORT,event=g_b.sc.grb_event;
  bsh_distance(o,"LIGHT TRAVELED",event?"MEASURED":"MODEL",event==BHCL_EVENT_221009A?1.9e9:event==BHCL_EVENT_170817A?1.3e8:0.,"LIGHT-YEARS");
  if(!event){o->dist_tag="MODEL";BSH_SET(dist,"A FAR GALAXY");}
  BSH_SET(dist_sub,event==BHCL_EVENT_170817A?"IN THE GALAXY NGC 4993":"GALAXY DRAWN AS A MODEL");
  bsh_dial(o,after>0.?"SINCE BURST":"TO BURST",t/BHCL_FAR_CYCLE,"BEFORE","AFTERGLOW","ILLUSTR.",after>0.?"EVER FASTER":"PACED FOR VIEWING");
  if(after>0.&&b.age_s>0.)bhh_fmt_dur(o->clock,sizeof o->clock,b.age_s);
  else BSH_SET(clock,"%.0f S",fabs(after));
  BSH_SET(clock_sub,brief?"SHORT BURST":"LONG BURST");
  BSH_LIVE("WE SEE IT AT","MODEL","%.1f DEG OFF THE JET",b.view);
  BSH_LIVE("JETS","ILLUSTR.","%s","FAR TOO LARGE");
  if(after>0.)BSH_LIVE("GLOW IN","ILLUSTR.","%s",b.band<.5?"X-RAYS":b.band<1.5?"VISIBLE LIGHT":"RADIO");
 }else{
  double t=bhcl_clock(&g_b.sc,ts);
  BhcBurst b;bhcl_burst(&g_b.sc,t,k,&b);
  int brief=bhcl_kind(&g_b.sc)==BHCL_SHORT,after=t>=b.out;
  bsh_distance(o,"CAMERA DISTANCE","VIEW",b.distance,"STAR RADII");
  BSH_SET(dist_sub,brief?"IN NEUTRON STAR RADII":"IN RADII OF THE STAR");
  bsh_dial(o,after?"SINCE BURST":"TO BURST",t/BHCL_GRB_CYCLE,brief?"INSPIRAL":"COLLAPSE","AFTERGLOW","ILLUSTR.",after?"EVER FASTER":"PACED FOR VIEWING");
  if(after&&b.age_s>0.)bhh_fmt_dur(o->clock,sizeof o->clock,b.age_s);
  else BSH_SET(clock,"%.0f S",fabs(b.out-t)/bhcl_clock(&g_b.sc,bsh_speed()));
  BSH_SET(clock_sub,brief?"SHORT BURST":"LONG BURST");
  BSH_LIVE("WE SEE IT AT","MODEL","%.1f DEG OFF THE JET",b.view);
  BSH_LIVE("JET HALF ANGLE","MODEL","%.0f DEG",(double)BHCL_JET_DEG);
  BSH_LIVE("JET LORENTZ FACTOR","MODEL","%.0f",(double)BHCL_LORENTZ);
 }
}

static void bsh_birth(bhh_scene*o,State*s,int scene,int no_horizon){
 int neutron=scene==BH_SC_BIRTH_NS;
 double ts=s->sf.gw2[0],T=g_b.sc.cycle;
 BhBirth b;
 double whole=neutron?BH_BIRTH_NS_CYCLE:BH_BIRTH_CYCLE;
 /* gw2 already holds story seconds. Only the countdown needs the cycle stretch. */
 bh_birth(neutron?BH_BIRTH_NEUTRON:BH_BIRTH_COLLAPSE,ts,whole,g_b.sc.grb_burst,g_b.sc.sep,&b);
 bsh_distance(o,"CAMERA DISTANCE","VIEW",bsh_eye(s),"RS");
 BSH_SET(dist_sub,"RS OF THE FINAL HOLE, COMPRESSED");
 int phase=bhb_phase(neutron?BHB_N_START:BHB_C_START,neutron?BHB_N_PHASES:BHB_C_PHASES,b.t);
 int phases=neutron?BHB_N_PHASES:BHB_C_PHASES;
 bsh_dial(o,"STORY",b.t/whole,neutron?"INSPIRAL":"STAR","DISK","ILLUSTR.","TIMES COMPRESSED");
 BSH_SET(clock,"%d / %d",phase+1,phases);
 BSH_SET(clock_sub,"%.0f%% TOLD",100.*fmin(1.,b.t/whole));
 if(neutron&&b.ns_r>0.){
  BSH_LIVE("SEPARATION","ILLUSTR.","%.1f RS",b.sep);
  if(b.t<BH_BIRTH_NS_MERGE)BSH_LIVE("CONTACT IN","ILLUSTR.","%.1f S ON SCREEN",(BH_BIRTH_NS_MERGE-b.t)*(T>0.?T/whole:1.)/bsh_speed());
 }
 if(!neutron&&b.star_r>0.)BSH_LIVE("STAR RADIUS","ILLUSTR.","%.1f RS",b.star_r);
 if(b.hole>0.&&!no_horizon)BSH_LIVE("HORIZON RADIUS","MODEL","%.2f RS",b.hole);
 if(b.ejecta>0.)BSH_LIVE("EJECTA RADIUS","ILLUSTR.","%.0f RS",b.ejecta);
 if(b.disk_outer>0.&&b.disk_bright>0.)BSH_LIVE("DISK OUTER RADIUS","ILLUSTR.","%.1f RS",b.disk_outer);
}

/* Fill o for the frame; o->on = 0 where the camera readouts apply. */
static void bh_scene_hud(bhh_scene*o,State*s,const bho_fields*f){
 int scene=g_b.sc.scene;
 memset(o,0,sizeof *o);
 if(scene==BH_SC_SINGLE||scene==BH_SC_QUASAR||scene==BH_SC_TDE)return;
 o->on=1;o->dist_tag="VIEW";o->note_tag="MODEL";
 double bt=f->scene_time_s;
 if(scene==BH_SC_BINARY||scene==BH_SC_MERGER||scene==BH_SC_THREE)bsh_holes(o,s,scene,bt);
 else if(scene==BH_SC_GALAXY)bsh_galaxy(o,s);
 else if(bhc_scene(scene))bsh_compact(o,s,scene,bt);
 else if(bhx_scene(scene))bsh_binaries(o,s,scene,bt);
 else if(bhb_scene(scene))bsh_bursts(o,s,scene);
 else if(scene==BH_SC_BIRTH||scene==BH_SC_BIRTH_NS)bsh_birth(o,s,scene,f->no_horizon);
 bsh_sheet(o,scene);
}
#undef BSH_LIVE
#undef BSH_SET
#endif
