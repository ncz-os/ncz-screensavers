/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "blackhole_scenes.h"
#include "blackhole_mass.h"
#include "blackhole_galaxy.h"
int main(void){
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
  for(int pin=0;pin<9;pin++)assert(bh_galaxy_type(seed,7,pin)==pin);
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
