/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "blackhole_flight.h"
static void angular(const BhFlight *f,double w[3]){
 w[0]=f->pv*sin(f->yaw)-f->rollv*cos(f->pitch)*cos(f->yaw);
 w[1]=-f->pv*cos(f->yaw)-f->rollv*cos(f->pitch)*sin(f->yaw);
 w[2]=f->yv-f->rollv*sin(f->pitch);
}
static double norm(const double a[3]){return sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);}
int main(int argc,char **argv){
    int csv=argc>1,shot=argc>2?atoi(argv[2]):-1,plan=argc>3?atoi(argv[3]):-1;
    unsigned seed=argc>4?(unsigned)atoi(argv[4]):42;
    double seconds=csv?atof(argv[1]):21600.;
    double maxspeed=0,maxacc=0,maxang=0,maxroll=0,maxfov=0,maxc1=0;
    if(csv)puts("time,x,y,z,speed,acceleration,angular_rate,roll,roll_rate,fov,fov_rate,exposure,shot,plan");
    for(int run=0;run<(csv?1:20);run++){
        BhFlight f,g;bhf_init(&f,seed+run,run>=13?run-13:shot,run>=3&&run<13?run-3:plan,0,0,0,0,-1);g=f;
        double duration=csv?seconds:run<3?seconds:run<13?1800.:200.;
        unsigned seen=0;
        for(long k=0;k<(long)(duration/BHF_DT);k++){
            BhFlight old=f;bhf_step(&f);bhf_step(&g);seen|=1u<<f.shot;
            assert(!memcmp(&f,&g,sizeof f));
            assert(isfinite(norm(f.pos))&&isfinite(norm(f.vel))&&isfinite(f.exposure));
            assert(f.r>=BHF_FLOOR-1e-8&&f.r<=48.+1e-8);
            assert(norm(f.beta)<1.);
            double dv[3],err[3];for(int i=0;i<3;i++){
                dv[i]=(f.vel[i]-old.vel[i])/BHF_DT;
                err[i]=(f.pos[i]-old.pos[i])/BHF_DT-(f.vel[i]+old.vel[i])*.5;
            }
            double w[3],wo[3],wa[3];angular(&f,w);angular(&old,wo);
            for(int i=0;i<3;i++)wa[i]=(w[i]-wo[i])/BHF_DT;
            double speed=norm(f.vel),acc=norm(dv),ang=norm(w);
            assert(ang<.067&&norm(wa)<.03);
            if(f.chapter!=old.chapter&&f.pin<0)assert(f.shot!=old.shot);
            assert(fabs(f.yv)<=BHF_RATE+1e-9&&fabs(f.pv)<=.025+1e-9);
            assert(fabs((f.yv-old.yv)/BHF_DT)<=BHF_ACCEL+1e-9);
            assert(fabs((f.pv-old.pv)/BHF_DT)<=.006+1e-9);
            assert(fabs(f.rollv)<=BHF_ROLL_RATE+1e-9);
            assert(fabs(f.fovv)<=BHF_FOV_RATE+1e-9);
            assert(f.fov>=25.&&f.fov<=100.&&fabs(f.roll)<=.22);
            assert(norm(err)<1e-4); /* independent finite-difference C1 check */
            assert(acc<.3);
            maxspeed=fmax(maxspeed,speed);maxacc=fmax(maxacc,acc);maxang=fmax(maxang,ang);
            maxroll=fmax(maxroll,fabs(f.rollv));maxfov=fmax(maxfov,fabs(f.fovv));maxc1=fmax(maxc1,norm(err));
            if(csv&&k%6==0)printf("%.3f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%s,%s\n",f.tick*BHF_DT,f.pos[0],f.pos[1],f.pos[2],speed,acc,ang,f.roll,f.rollv,f.fov,f.fovv,f.exposure,bhf_shots[f.shot],bhf_plans[f.plan].id);
        }
        if(!csv&&run<3)assert(seen==127);
    }
    double n[3]={0,1,0},b[3]={.6,0,0},out[3],D;
    bhf_aberrate(n,b,out,&D);assert(fabs(out[0]+.6)<1e-12&&fabs(out[1]-.8)<1e-12&&fabs(D-.8)<1e-12);
    b[0]=0;bhf_aberrate(n,b,out,&D);assert(out[0]==0&&out[1]==1&&D==1);
    assert(bhf_streak(0)==0&&bhf_streak(1)==2*bhf_streak(.5));
    assert(fabs(bhf_expose(1,0,7,7)-exp(-1.))<1e-14);
    fprintf(stderr,"PASS deterministic, finite, C1 residual %.9g; max speed %.6f rs/s acceleration %.6f rs/s^2 angular %.6f rad/s roll %.6f rad/s FOV %.6f deg/s\n",maxc1,maxspeed,maxacc,maxang,maxroll,maxfov);
    return 0;
}
