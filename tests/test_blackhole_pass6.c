/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "blackhole_scenes.h"
#include "blackhole_mass.h"
#include "blackhole_galaxy.h"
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
int main(void){
 test_galaxy_population();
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
 unsigned types=0;
 for(unsigned seed=1;seed<=32;seed++){
  int t=bh_galaxy_type(seed,0,-1);types|=1u<<t;
  assert(t==bh_galaxy_type(seed,0,-1));
  assert(t!=bh_galaxy_type(seed,1,-1));
  unsigned cycleTypes=0;
  for(int pin=0;pin<9;pin++){
   assert(bh_galaxy_type(seed,7,pin)==pin);
   cycleTypes|=1u<<bh_galaxy_type(seed,pin,-1);
  }
  assert(cycleTypes==511);
 }
 int count=0;for(int i=0;i<9;i++)count+=(types>>i)&1;
 assert(count>=8);
 BhSceneCfg cfg={0};cfg.scene=BH_SC_GALAXY;cfg.seed=42;cfg.gal_near=5.4;cfg.cycle=80;
 double prev=0;
 for(int i=0;i<4800;i++){
  BhSceneFrame f;bh_scene_frame(&cfg,i/60.,&f);
  assert(f.zoom[0]>=5.4-1e-5);
  for(int j=0;j<3;j++)assert(f.holes[j]==0); /* nucleus is the origin */
  if(i>0)assert(fabs(log(f.zoom[0]/prev))<.01);
  prev=f.zoom[0];
 }
 printf("mass: monotone shadow and safety; galaxy: %d/9 types, deterministic, continuous distance\n",count);
 return 0;
}
