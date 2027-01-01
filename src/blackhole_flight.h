/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_FLIGHT_H
#define BLACKHOLE_FLIGHT_H
#include <string.h>
#include "blackhole_director.h"
#include "blackhole_flight_plans.h"
/* Fixed-step thrust-controlled camera. Conics guide the vehicle, not the eye
 * directly. These are cinematic powered trajectories, NOT geodesics. */
#define BHF_DT (1.0/60.0)
#define BHF_FLOOR 3.4
#define BHF_RATE .045
#define BHF_ACCEL .012
#define BHF_ROLL_RATE .015
#define BHF_FOV_RATE .5
#define BH_FLIGHT_SHOT_FLYBY 6
static const char *const bhf_shots[]={"dread","edge","wall","look-up","plunge","reveal","flyby"};
typedef struct {
    uint32_t seed; long tick, chapter; int shot, pin, plan_pin, plan;
    double start,duration,near_,far_,override_e,override_rp,incl;
    double r,rv,az,av,el,ev,yaw,yv,pitch,pv,roll,rollv,fov,fovv,exposure;
    double pos[3],vel[3],beta[3];
    BhProbe conic;
} BhFlight;
static double bhf_clamp(double x,double a,double b){return fmax(a,fmin(b,x));}
/* Acceleration-limited critically damped actuator; braking envelope reserves
 * stopping distance before each bound. Trapezoidal position integration. */
static void bhf_servo(double *x,double *v,double goal,double rate,double accel,double lo,double hi){
    double want=bhf_clamp((goal-*x)*.3,-rate,rate);
    want=bhf_clamp(want,-sqrt(fmax(0.,2*accel*(*x-lo)))*.8,sqrt(fmax(0.,2*accel*(hi-*x)))*.8);
    double old=*v;
    *v+=bhf_clamp((want-*v)*2.,-accel,accel)*BHF_DT;
    *x+=(old+*v)*.5*BHF_DT;
}
static double bhf_expose(double current,double target,double dt,double tau){return target+(current-target)*exp(-dt/tau);}
static double bhf_streak(double speed){return .035*bhf_clamp(speed,0.,2.);}
/* Inverse Lorentz aberration: observer sightline -> static-frame sightline.
 * D=1/[gamma(1-beta.dot(n_observer))]. */
static void bhf_aberrate(const double n[3],const double b[3],double out[3],double *D){
    double b2=0.,dot=0.;for(int i=0;i<3;i++){b2+=b[i]*b[i];dot+=b[i]*n[i];}
    double g=1./sqrt(1.-b2);*D=1./(g*(1.-dot));
    for(int i=0;i<3;i++)out[i]=(n[i]+((g-1.)*dot/fmax(b2,1e-30)-g)*b[i])/(g*(1.-dot));
}
static void bhf_chapter(BhFlight *f){
    int old=f->shot;
    int choice=(int)(bhs_u(f->seed,f->chapter,901)*9);
    f->shot=f->pin>=0?f->pin:(choice>6?choice-6:choice);
    if(f->pin<0&&f->shot==old)f->shot=(old+1)%7;
    f->plan=f->plan_pin>=0?f->plan_pin:(int)(bhs_u(f->seed,f->chapter,902)*BH_FLIGHT_PLAN_COUNT);
    const BhFlightPlan *p=&bhf_plans[f->plan];
    f->duration=f->shot==0?100.:f->shot==5?85.:65.;
    if(f->shot==6)f->duration/=sqrt(p->speed);
    memset(&f->conic,0,sizeof f->conic);
    BhProbe *c=&f->conic;
    c->e=f->override_e>0?f->override_e:p->e;
    c->rp=bhf_clamp(f->override_rp>0?f->override_rp:p->rp,f->near_,f->far_-1.);
    c->inc=f->incl>=0?f->incl:p->inc;
    c->node=f->az;c->argp=0.;c->T=f->duration;
    if(c->e>1.){
        c->a=c->rp/(c->e-1.);c->r_far=f->far_;
        c->H_max=acosh((c->r_far/c->a+1.)/c->e);
        c->M_max=c->e*sinh(c->H_max)-c->H_max;
    }
}
static void bhf_init(BhFlight *f,uint32_t seed,int shot,int plan,double near_,double far_,double e,double rp,double incl){
    memset(f,0,sizeof *f);f->seed=seed;f->pin=shot;f->plan_pin=plan;
    f->near_=fmax(BHF_FLOOR,near_);f->far_=fmax(f->near_+1.,far_>0?far_:48.);
    f->override_e=e;f->override_rp=rp;f->incl=incl;
    f->shot=-1;f->az=6.283185307*bhs_u(seed,0,903);f->el=.12;
    bhf_chapter(f);
    f->r=bhf_clamp(f->shot==0?36.:f->shot==5?20.:f->shot==4?18.:f->shot==6?f->far_:6.,f->near_,f->far_);
    if(f->shot==6&&f->conic.e>1.){double q[3];bhp_orbit_point(&f->conic,0,q);f->az=atan2(q[1],q[0]);{double qn=sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]);f->el=qn>0.?asin(bhf_clamp(q[2]/qn,-1.,1.)):f->el;}}
    f->yaw=f->az;f->pitch=f->el;f->fov=f->shot==0?30.:65.;f->exposure=1.;
    for(int i=0;i<3;i++)f->pos[i]=f->r*(i==0?cos(f->el)*cos(f->az):i==1?cos(f->el)*sin(f->az):sin(f->el));
}
static void bhf_step(BhFlight *f){
    double t=f->tick*BHF_DT;
    if(t-f->start>=f->duration){f->start+=f->duration;f->chapter++;bhf_chapter(f);}
    double u=bhf_clamp((t-f->start)/f->duration,0.,1.);
    double targetR=8.,targetEl=.12,lens=75.,conicAz=f->az;
    switch(f->shot){
    case 0: targetR=36.-30.*bhd_ease(u);lens=30.;break;
    case 1: targetR=4.2;targetEl=.07;lens=80.;break;
    case 2: targetR=5.;targetEl=.035;lens=95.;break;
    case 3: targetR=5.5;targetEl=-.18;lens=85.;break;
    case 4: targetR=18.-14.6*bhd_ease(u);targetEl=.10;lens=95.;break;
    case 5: targetR=20.+16.*bhd_ease(u);targetEl=.4;lens=38.;break;
    case 6:
        if(f->conic.e>1.){double q[3];bhp_orbit_point(&f->conic,u*f->duration,q);targetR=sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]);targetEl=asin(q[2]/targetR);conicAz=atan2(q[1],q[0]);}
        else { /* reuse bound family radial conic and seeded precession */
            targetR=f->conic.rp*(1.+f->conic.e)/fmax(1e-6,1.+f->conic.e*cos(6.283185307*u));targetEl=.3;conicAz=f->conic.node+6.283185307*u*(1.15+1.65*bhs_u(f->seed,f->chapter,904));
        }
        lens=70.;break;
    }
    targetR=bhf_clamp(targetR,f->near_,f->far_);
    bhf_servo(&f->r,&f->rv,targetR,.65,.10,f->near_,f->far_);
    /* Kepler angular momentum scaling; thrusters cap close-pass rates. */
    double omega=f->shot==4?0.:fmin(.026,sqrt(.5*f->conic.rp*(1.+f->conic.e))/(f->r*f->r))*.6*bhf_plans[f->plan].speed;
    double goalAz=f->az+omega/.3;
    if(f->shot==6)goalAz=f->az+remainder(conicAz-f->az,2.*M_PI);
    bhf_servo(&f->az,&f->av,goalAz,.028,.004,-1e12,1e12);
    bhf_servo(&f->el,&f->ev,targetEl,.012,.003,-1.35,1.35);
    double off=(f->shot==1||f->shot==4)?0.:.10*sin(t*.011+f->seed%31);
    bhf_servo(&f->yaw,&f->yv,f->az+off+f->av*1.5,BHF_RATE,BHF_ACCEL,-1e12,1e12);
    bhf_servo(&f->pitch,&f->pv,f->el+(f->shot==3?-.09:.025*sin(t*.017)),.025,.006,-1.45,1.45);
    bhf_servo(&f->roll,&f->rollv,-f->av*5.+.025*sin(t*.013+f->seed%17),BHF_ROLL_RATE,.006,-.22,.22);
    bhf_servo(&f->fov,&f->fovv,lens,BHF_FOV_RATE,.12,25.,100.);
    double targetExpo=bhf_clamp(pow(f->r/18.,.8),.24,1.15);
    f->exposure=bhf_expose(f->exposure,targetExpo,BHF_DT,targetExpo<f->exposure?1.5:7.);
    double ce=cos(f->el),se=sin(f->el),ca=cos(f->az),sa=sin(f->az);
    f->pos[0]=f->r*ce*ca;f->pos[1]=f->r*ce*sa;f->pos[2]=f->r*se;
    f->vel[0]=f->rv*ce*ca-f->r*se*f->ev*ca-f->r*ce*sa*f->av;
    f->vel[1]=f->rv*ce*sa-f->r*se*f->ev*sa+f->r*ce*ca*f->av;
    f->vel[2]=f->rv*se+f->r*ce*f->ev;
    /* c=4 rs/s is a presentation clock conversion, not a mass estimate. */
    for(int i=0;i<3;i++)f->beta[i]=f->vel[i]/4.;
    f->tick++;
}
static void bhf_camera(BhFlight *f,double time){
    long until=(long)floor(fmax(0.,time)/BHF_DT+1e-7);
    while(f->tick<until)bhf_step(f);
}
#endif
