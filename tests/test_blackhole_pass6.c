/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "blackhole_scenes.h"
#include "blackhole_disk.h"
#include "bh_layers.h"
#include "blackhole_galaxy.h"
static void test_disk_tides(void)
{
 BhSceneCfg c={.scene=BH_SC_BINARY,.q=.8,.seed=12345,.sep=16};
 BhSceneFrame f;
 bh_scene_frame(&c,0,&f);
 BhDiskTide flat=bh_disk_tide(&c,&f,0,0,0,.7f);
 assert(flat.core[2]==1 && flat.rim[2]==1);
 assert(hypot(flat.wave[0],flat.wave[1])>0);
 assert(hypot(flat.wave[2],flat.wave[3])>0);
 BhDiskTide wide=bh_disk_tide(&c,&f,0,0,30,.7f);
 assert(fabs(wide.core[2]-cos(M_PI/6))<1.e-5);
 assert(fabs(wide.core[0]*wide.rim[1]-wide.core[1]*wide.rim[0])>.01);
 c.sep=10;
 bh_scene_frame(&c,0,&f);
 BhDiskTide close=bh_disk_tide(&c,&f,0,0,30,.7f);
 assert(close.rim[3]>wide.rim[3] && close.rim[2]>wide.rim[2]);
 bh_scene_frame(&c,4,&f);
 BhDiskTide later=bh_disk_tide(&c,&f,0,4,30,.7f);
 assert(!memcmp(later.core,close.core,sizeof later.core));
 assert(hypot(later.rim[0]-close.rim[0],later.rim[1]-close.rim[1])>.01);
 c.scene=BH_SC_THREE;
 bh_scene_frame(&c,1,&f);
 double period=bh_three_period(&c);
 double turn=bh_disk_triple_phase(&c,0,period);
 assert(fabs(bh_disk_triple_phase(&c,0,period+1)-turn-bh_disk_triple_phase(&c,0,1))<1.e-6);
 BhSceneCfg degenerate=c;
 degenerate.sep=1.e-6f;
 assert(bh_disk_triple_phase(&degenerate,0,1.)==0.);
 degenerate.sep=INFINITY;
 assert(bh_disk_triple_phase(&degenerate,0,1.)==0.);
 BhDiskTide full=bh_disk_tide(&c,&f,0,1,-1,.7f);
 f.holes[11]=0;
 BhDiskTide pair=bh_disk_tide(&c,&f,0,1,-1,.7f);
 assert(pair.rim[3]<full.rim[3]);
 assert(fabs(full.rim[0]*pair.rim[1]-full.rim[1]*pair.rim[0])>.0001);
 bh_scene_frame(&c,8,&f);
 later=bh_disk_tide(&c,&f,0,8,-1,.7f);
 assert(fabs(later.rim[3]-full.rim[3])>.01);
 c.scene=BH_SC_MERGER;c.cycle=75;c.sep=16;
 bh_scene_frame(&c,0,&f);
 wide=bh_disk_tide(&c,&f,0,0,-1,.7f);
 bh_scene_frame(&c,46,&f);
 close=bh_disk_tide(&c,&f,0,46,-1,.7f);
 assert(close.rim[3]>wide.rim[3]);
}

static void test_galaxy_population(void)
{
 const int arms[] = {2, 0, 2, 0, 0, 0, 0, 2, 2};
 const int segments[] = {0, 7, 0, 0, 0, 0, 0, 0, 0};
 float youngOutside=0, youngInside=0, hiiOutside=0, hiiInside=0;
 float dustOutside=0, dustInside=0;
 for(unsigned launch=1;launch<=16;launch++){
  float seed=(float)(bhs_hash(launch,0)%8191u);
  float early=bhg_pitch(2,seed,2.), late=bhg_pitch(1,seed,2.);
  assert(early<late);
  assert(bhg_angle(2,seed,bhg_start(2),0)==0);
  assert(fabs(bhg_angle(2,seed,bhg_start(2),1)-M_PI)<1e-6);
  for(int kind=0;kind<9;kind++){
   assert(bhg_arms(kind)==arms[kind] && bhg_segments(kind)==segments[kind]);
   for(int ir=0;ir<=64;ir++){
    float r=ir*.095f;
    float angle=bhg_angle(kind,seed,r,0);
    if((arms[kind]||segments[kind])&&r>bhg_start(kind)&&r<5.8){
     float pitch=bhg_pitch(kind,seed,r)*180/M_PI;
     assert(pitch>=10 && pitch<=25);
     // The derivative of the actual ridge is the local pitch.
     float dangle=bhg_angle(kind,seed,r+.001f,0)-bhg_angle(kind,seed,r-.001f,0);
     assert(fabs(atan(.002/(r*fabs(dangle)))*180/M_PI-pitch)<.10);
    }
    for(int j=0;j<72;j++){
     float a=2*M_PI*j/72;
     BhGalaxyPopulation p=bhg_population(kind,seed,r,a);
     BhGalaxyPopulation again=bhg_population(kind,seed,r,a);
     assert(p.oldDisk==again.oldDisk && p.young==again.young &&
            p.hii==again.hii && p.dust==again.dust);
     assert(isfinite(p.oldDisk)&&isfinite(p.young)&&isfinite(p.hii)&&isfinite(p.dust));
     assert(p.oldDisk>=0&&p.young>=0&&p.hii>=0&&p.dust>=0);
     assert(isfinite(bhg_red(p,.2))&&isfinite(bhg_green(p,.2))&&isfinite(bhg_blue(p,.2)));
     if(kind!=4&&r<5.8)assert(p.oldDisk>0);
     if(r>=5.8)assert(p.oldDisk==0&&p.young==0&&p.hii==0&&p.dust==0);
    }
    if(arms[kind]&&r>1.3&&r<3.5){
     BhGalaxyPopulation primary=bhg_population(kind,seed,r,angle);
     BhGalaxyPopulation secondary=bhg_population(kind,seed,r,bhg_angle(kind,seed,r,1));
     BhGalaxyPopulation between=bhg_population(kind,seed,r,angle+M_PI*.5);
     assert(primary.oldDisk>secondary.oldDisk);
     assert(primary.oldDisk/between.oldDisk>=1.3&&primary.oldDisk/between.oldDisk<=2.);
     assert(secondary.oldDisk/between.oldDisk>=1.3&&secondary.oldDisk/between.oldDisk<=2.);
     // Positive distance is radially outward across either winding.
     float width=.075+.035*r;
     float conversion=-bhg_winding(seed)/(r*sin(bhg_pitch(kind,seed,r)));
     BhGalaxyPopulation outer=bhg_population(kind,seed,r,angle+.64*width*conversion);
     BhGalaxyPopulation inner=bhg_population(kind,seed,r,angle-.49*width*conversion);
     youngOutside+=outer.young; youngInside+=inner.young;
     hiiOutside+=outer.hii; hiiInside+=inner.hii;
     dustOutside+=outer.dust; dustInside+=inner.dust;
    }
   }
   if(segments[kind]){
    float lo=1., hi=0.;
    for(int j=0;j<720;j++){
     float density=bhg_population(kind,seed,2.24f,2*M_PI*j/720).oldDisk;
     lo=fminf(lo,density); hi=fmaxf(hi,density);
    }
    assert(lo>0 && hi/lo>=1.3 && hi/lo<=2.);
   }
   BhGalaxyPopulation edge=bhg_population(kind,seed,5.799f,.71);
   assert(edge.oldDisk+edge.young+edge.hii+edge.dust<1e-6);
  }
 }
 assert(youngOutside>2*youngInside && hiiOutside>2*hiiInside && dustInside>4*dustOutside);
 assert(bhg_angle(0,123.f,2.f,0)!=bhg_angle(0,124.f,2.f,0));
 assert(fabs(bhg_knot_radius(0)-.13)<1e-6 && fabs(bhg_knot_radius(1)-.31)<1e-6);
 assert(bhg_knot_radius(.5)<.18);
 float previous=1.;
 for(int i=0;i<=90;i++){
  float cosine=cos(i*M_PI/180);
  float red=bhg_extinction(.34,cosine,.70),blue=bhg_extinction(.34,cosine,1.48);
  float ratio=blue/red;
  assert(ratio<previous && isfinite(ratio));
  previous=ratio;
 }
 BhGalaxyPopulation old={.oldDisk=1}, young={.young=1}, hii={.hii=1};
 assert(bhg_red(old,0)>bhg_green(old,0)&&bhg_green(old,0)>bhg_blue(old,0));
 assert(bhg_blue(young,0)>bhg_green(young,0)&&bhg_green(young,0)>bhg_red(young,0));
 assert(bhg_red(hii,0)>bhg_blue(hii,0)&&bhg_blue(hii,0)>bhg_green(hii,0));
}
static void test_disk_scaling(void)
{
 const double stellar=10., giant=1.e9;
 assert(fabs(bh_disk_temperature_ratio(giant,1.)-.01)<1.e-12);
 assert(bh_disk_temperature_ratio(stellar,1.)==1.);
 assert(bh_disk_color_scale(stellar,1.,1)>bh_disk_color_scale(giant,1.,1));
 assert(bh_disk_color_scale(giant,2.,1)>bh_disk_color_scale(giant,1.,1));
 assert(bh_disk_color_scale(giant,1.,0)>bh_disk_color_scale(giant,1.,1));
 assert(fabs(bh_disk_exposure(stellar)/bh_disk_exposure(giant)/1.e8-1.)<1.e-6);
 assert(bh_disk_exposure(0.)==0 && bh_disk_clock(0.,1.)==1);
 assert(bh_disk_clock(stellar,1.)>bh_disk_clock(1.e5,1.));
 assert(bh_disk_clock(1.e5,1.)>bh_disk_clock(giant,1.));

 BhSceneCfg cfg={.scene=BH_SC_BINARY,.q=.25f,.seed=12};
 BhSceneFrame frame;
 bh_scene_frame(&cfg,16.,&frame);
 double m1=bh_disk_mass_fraction(cfg.scene,&frame,0);
 double m2=bh_disk_mass_fraction(cfg.scene,&frame,1);
 assert(fabs(m1-.8)<1.e-6 && fabs(m2-.2)<1.e-6);
 assert(bh_disk_clock(giant,m2)>2*bh_disk_clock(giant,m1));
 assert(bh_disk_color_scale(giant*m2,1.,1)>bh_disk_color_scale(giant*m1,1.,1));
 assert(bh_disk_mass_fraction(cfg.scene,&frame,2)==1.);
 cfg.scene=BH_SC_THREE;
 bh_scene_frame(&cfg,16.,&frame);
 for(int i=0;i<3;i++){
  assert(fabs(bh_disk_mass_fraction(cfg.scene,&frame,i)-1./3.)<1.e-6);
  assert(bh_disk_spin(cfg.scene,12,i,.3f,1)==.3f);
 }
 assert(bh_disk_spin(cfg.scene,12,1,.3f,0)!=bh_disk_spin(cfg.scene,12,2,.3f,0));

 // GW150914 catalog convention. The published spin belongs to the remnant.
 cfg=(BhSceneCfg){.scene=BH_SC_MERGER,.cycle=75.,.q=30.6f/35.6f,.remnant_fraction=63.1f/66.2f};
 bh_scene_frame(&cfg,16.,&frame);
 assert(fabs(63.1*bh_disk_mass_fraction(cfg.scene,&frame,0)-35.6)<1.e-4);
 assert(fabs(63.1*bh_disk_mass_fraction(cfg.scene,&frame,1)-30.6)<1.e-4);
 // Before the merger the pair outweighs the remnant by the radiated mass.
 assert(fabs(bh_scene_total_mass(cfg.scene,&frame,63.1)-66.2)<1.e-4);
 assert(bh_disk_spin(cfg.scene,12,0,.69f,0)!=.69f);
 assert(bh_disk_spin(cfg.scene,12,2,.69f,0)==.69f);
 bh_scene_frame(&cfg,66.,&frame);
 assert(bh_disk_mass_fraction(cfg.scene,&frame,2)==1.);
 assert(fabs(bh_scene_total_mass(cfg.scene,&frame,63.1)-63.1)<1.e-4);
 assert(bh_disk_edge(.69,1)<3. && bh_disk_edge(.69,-1)>3.);
}

int main(void){
 /* A merger draws no disk, as its pages say; the other scenes keep theirs. */
 assert(bh_scene_disk_emission(BH_SC_MERGER,1.f)==0.f);
 assert(bh_scene_disk_emission(BH_SC_BINARY,.7f)==.7f&&bh_scene_disk_emission(BH_SC_SINGLE,1.f)==1.f);
 assert(bh_effect_layers(NULL)==bh_effect_layers("auto"));
 assert(bh_effect_layers("")==bh_effect_layers("auto"));
 test_disk_scaling();
 test_disk_tides();
 assert(strstr(bh_galaxy_fs,"#version 300 es") == bh_galaxy_fs);
 assert(strstr(bh_galaxy_fs,"uniform int kind;"));
 test_galaxy_population();
 /* GW190814 has an unusually small radiated fraction. */
 BhSceneCfg merger={.scene=BH_SC_MERGER,.cycle=75.,.q=2.59f/23.2f,.remnant_fraction=25.6f/(23.2f+2.59f)};
 BhSceneFrame end;
 bh_scene_frame(&merger,60.,&end);
 assert(fabs(end.holes[3]*23.2-25.6)<1e-5 && end.holes[7]==0.f);
 merger.remnant_fraction=0.f;
 bh_scene_frame(&merger,60.,&end);
 assert(fabs(end.holes[3]-.95*(1.+merger.q))<1e-6);
 double last=0.;
 for(int i=0;i<=1000;i++){
  double m=5.*exp(log(2e9)*i/1000.);
  double r=bh_mass_distance(m),a=bh_mass_shadow(r);
  assert(r>=5.4-1e-10 && r<=42.+1e-10);
  assert(a>=last);last=a;
  assert(bh_mass_speed(m)>=.3-1e-10 && bh_mass_speed(m)<=1.4);
 }
 assert(fabs(bh_mass_tg(1)-4.925490947e-6)<1e-15);
 assert(fabs(bh_mass_rs(1)-2.953250076)<1e-9);
 assert(bhg_pin("auto")==-1);
 assert(bhg_arms(BHG_MULTI)==4 && bhg_arms(BHG_WEAK)==2 && bhg_arms(BHG_RINGED)==2);
 assert(bhg_start(BHG_WEAK)<bhg_start(BHG_BARRED));
 for(int arm=0;arm<4;arm++){
  float a=bhg_angle(BHG_MULTI,42,2,arm);
  float next=bhg_angle(BHG_MULTI,42,2,(arm+1)%4);
  assert(fabs(bhg_wrap(next-a)-M_PI/2)<.21);
  assert(bhg_population(BHG_MULTI,42,2,a).oldDisk>bhg_old_disk(2,.5));
 }
 assert(bhg_host(NULL).kind==-1);
 /* The end of the zoom follows the record of the object: jets only where it
  * has them, the quasar look only for a quasar. */
 static const struct{const char*preset;int jets,quasar;}ends[]={
  {"sagittarius-a-star",0,0},{"m31-star",0,0},{"m104",0,0},{"ngc-4889",0,0},{"m87-star",1,0},{"centaurus-a",1,0},
  {"cygnus-a",1,0},{"3c-273",1,1},{"ton-618",1,1},{"s5-0014-81",1,1},{"h1821-643",1,1},{"j0529-4351",0,1},
  {"smss-j2157",0,1},{"ulas-j1120",0,1},{"apm-08279",0,1},{"cid-947",0,1},{"poniuaena",0,1}};
 for(size_t i=0;i<sizeof ends/sizeof*ends;i++){
  const bh_object*o=bh_object_find(ends[i].preset);
  assert(o&&!strcmp(o->preset,ends[i].preset));
  assert((bhg_jets(o,bhg_host(o).counter)>0.f)==ends[i].jets&&bhg_quasar(o)==ends[i].quasar);
  assert(bhg_radio_quiet_quasar(o)==(ends[i].quasar&&!ends[i].jets));
  if(bhg_radio_quiet_quasar(o))assert(bhg_jets(o,.45f)==0.f);
 }
 assert(bhg_jets(NULL,0.f)==0.f);
 assert(bhg_host(bh_galaxy_nucleus("sgra")).kind==BHG_BARRED);
 assert(bhg_host(bh_galaxy_nucleus("m87")).counter<.1f);
 assert(bhg_host(bh_galaxy_nucleus("cygnus-a")).counter>.5f);
 assert(bhg_host(bh_galaxy_nucleus("3c-273")).pa==222.f);
 assert(bhg_host(bh_galaxy_nucleus("centaurus-a")).kind==BHG_ELLIPTICAL);
 assert(bhg_host(bh_galaxy_nucleus("ton-618")).counter>0);
 assert(bhg_nucleus(NULL)==0);
 assert(bhg_nucleus(bhg_host(bh_galaxy_nucleus("cygnus-a")).id)==-5);
 assert(bhg_nucleus(bhg_host(bh_galaxy_nucleus("ton-618")).id)==-4);
 assert(bhg_nucleus(bhg_host(bh_galaxy_nucleus("3c-273")).id)==-3);
 assert(bhg_nucleus(bhg_host(bh_galaxy_nucleus("centaurus-a")).id)==-2);
 assert(bhg_nucleus(bhg_host(bh_galaxy_nucleus("m87")).id)==-1);
 /* Fit both ends of the edge-on section even as the hold ends.
  * Include a two percent radial epicycle and the full horizontal drift. */
 for(int i=0;i<3;i++){
  float aspect=i==0?.75f:i==1?1.6f:16.f/9.f;
  float edge=5.78f*bhg_extent(BHG_EDGE,aspect,0,0)/(.98f*24000.f);
  assert((edge+.075f)/aspect<.98f);
 }
 /* Both terminal lobes, including their transverse width, must fit
  * the opening even at an oblique catalog position angle. */
 for(int i=0;i<2;i++){
  BhGalaxyHost h=bhg_host(bh_galaxy_nucleus(i?"3c-273":"cygnus-a"));
  float pa=h.pa*M_PI/180.,x=fabsf(sinf(pa)),y=fabsf(cosf(pa));
  for(int j=0;j<2;j++){
   float aspect=j?1.6f:.75f;
   float scale=bhg_extent(h.kind,aspect,pa,1)/26000.f;
   float w=scale*(10*x+1.8f*y)/aspect,ht=scale*(10*y+1.8f*x);
   assert(w<.9f && ht<.9f && fmaxf(w,ht)>.8f);
  }
 }
 assert(bhg_host(bh_object_find("ngc-1277")).kind==BHG_S0);
 assert(bhg_host(bh_object_find("ngc-6240")).kind==BHG_PAIR);
 for(size_t i=0;i<BH_OBJECTS_GEN_COUNT;i++){
  const bh_object *o=&bh_objects_gen[i];
  if(!bh_object_nuclear_mass(o))continue;
  BhGalaxyHost h=bhg_host(o);
  assert(h.kind>=0 && h.kind<BHG_COUNT);
  if(o->jet)assert(bhg_jets(o,h.counter)>0.f);
 }
 unsigned types=0;
 for(unsigned seed=1;seed<=32;seed++){
  int t=bh_galaxy_type(seed,0,-1);types|=1u<<t;
  assert(t==bh_galaxy_type(seed,0,-1));
  assert(t!=bh_galaxy_type(seed,1,-1));
  unsigned cycleTypes=0;
  for(int pin=0;pin<BHG_COUNT;pin++){
   assert(bhg_pin(bhg_type_names[pin])==pin);
   assert(bh_galaxy_type(seed,7,pin)==pin);
   cycleTypes|=1u<<bh_galaxy_type(seed,pin,-1);
  }
  assert(cycleTypes==(1u<<BHG_COUNT)-1u);
  assert(t==bh_galaxy_type(seed,BHG_COUNT,-1));
 }
 int count=0;for(int i=0;i<BHG_COUNT;i++)count+=(types>>i)&1;
 assert(count>=8);
 BhSceneCfg cfg={0};cfg.scene=BH_SC_GALAXY;cfg.seed=42;cfg.gal_near=5.4;cfg.cycle=80;
 BhSceneFrame shot;
 bh_scene_frame(&cfg,0.,&shot);
 assert(shot.fade==1.f && shot.zoom[0]==26000.f);
 /* Time to first motion: the dive and the turn are both under way in the first
  * frame, and plain to see after one second. In every cycle, on every path. */
 for(int own=0;own<2;own++)for(int k=0;k<3;k++){
  BhSceneCfg c=cfg;BhSceneFrame a,b;
  if(own)c.gal_hold=14.;
  bh_scene_frame(&c,k*80.,&a);
  bh_scene_frame(&c,k*80.+1./60.,&b);
  assert(log(a.zoom[0]/b.zoom[0])>.0015);
  bh_scene_frame(&c,k*80.+.5,&b);
  assert(log(a.zoom[0]/b.zoom[0])>.05);
  bh_scene_frame(&c,k*80.+1.,&b);
  assert(log(a.zoom[0]/b.zoom[0])>.10);
 }
 assert(bhs_galaxy_turn(0.)==0.);
 assert(bhs_galaxy_turn(1.)*.5*180./M_PI>3.5); /* degrees of azimuth */
 /* The whole galaxy stays in view for the first seconds. */
 bh_scene_frame(&cfg,4.,&shot);
 assert(shot.zoom[0]>12000.f);
 bh_scene_frame(&cfg,24.,&shot);
 assert(shot.zoom[0]>20.f && shot.zoom[0]<30.f && shot.zoom[2]==1.f);
 bh_scene_frame(&cfg,28.,&shot);
 assert(shot.zoom[0]>5.5f && shot.zoom[0]<8.f);
 /* The three parts of the path join, and it ends at rest at the dock. */
 assert(fabs(bhs_galaxy_dive(0.))<1e-12 && fabs(bhs_galaxy_dive(BHS_DIVE_DOCK)-1.)<1e-12);
 assert(bhs_galaxy_dive(1.)==1.);
 cfg.gal_near=42.;
 bh_scene_frame(&cfg,42.,&shot);
 assert(shot.zoom[0]>=8.f && shot.zoom[0]<10.f);
 cfg.gal_near=5.4;
 double prev=0;
 for(int i=0;i<4800;i++){
  BhSceneFrame f;bh_scene_frame(&cfg,i/60.,&f);
  assert(f.zoom[0]>=5.4-1e-5);
  for(int j=0;j<3;j++)assert(f.holes[j]==0); /* nucleus is the origin */
  if(i>0){
   if(i<=1824)assert(f.zoom[0]<=prev); /* no recoil during braking */
   assert(fabs(log(f.zoom[0]/prev))<.0062);
  }
  prev=f.zoom[0];
 }
 printf("mass: monotone shadow and safety; galaxy: %d/%d types, deterministic, continuous distance\n",count,BHG_COUNT);
 return 0;
}
