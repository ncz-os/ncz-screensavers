/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "bh_kerr.h"
#include "bh_trajectory.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)
/* fmax ignores NaN, so every value that feeds a comparison or an aggregate
 * maximum must be checked finite explicitly. */
#define CHECK_FINITE(x) CHECK(isfinite(x))

/* Direct Hamilton equations in (r, p_r, theta, p_theta, phi, -t).
 * The null Hamiltonian multiplied by Sigma generates Mino time. */
typedef struct { double v[6]; } Canonical;

static Canonical reference_rhs(Canonical p, double a, double lambda)
{
    double r=p.v[0], pr=p.v[1], theta=p.v[2], pt=p.v[3];
    double delta=r*r-2*r+a*a, ddelta=2*(r-1);
    double pp=r*r+a*a-a*lambda, sin_t=sin(theta), cos_t=cos(theta);
    double b=lambda/sin_t-a*sin_t;
    return (Canonical){{
        -delta*pr,
        .5*(ddelta*(pr*pr+pp*pp/(delta*delta))-4*r*pp/delta),
        -pt,
        -b*cos_t*(lambda/(sin_t*sin_t)+a),
        -lambda/(sin_t*sin_t)-a*(pp/delta-1),
        (r*r+a*a)*pp/delta+a*(lambda-a*sin_t*sin_t)
    }};
}

static Canonical reference_add(Canonical p, Canonical q, double h)
{
    for (int i=0;i<6;i++) p.v[i]+=h*q.v[i];
    return p;
}

static Canonical reference_step(Canonical p, double a, double l, double h)
{
    Canonical x=reference_rhs(p,a,l), y=reference_rhs(reference_add(p,x,h/2),a,l);
    Canonical z=reference_rhs(reference_add(p,y,h/2),a,l);
    Canonical w=reference_rhs(reference_add(p,z,h),a,l);
    for (int i=0;i<6;i++) p.v[i]+=h/6*(x.v[i]+2*y.v[i]+2*z.v[i]+w.v[i]);
    return p;
}

static double margin_sample(const float *atlas, double alpha, double beta)
{
    double x=.5*(1+asinh(alpha/4)/BHK_GRID)*(BHK_SIZE-1);
    double y=.5*(1+asinh(beta/4)/BHK_GRID)*(BHK_SIZE-1);
    int i=(int)x, j=(int)y;
    double fx=x-i, fy=y-j;
    const float *p=atlas+4*(j*BHK_SIZE+i);
    double a=p[0], b=p[4], c=p[4*BHK_SIZE], d=p[4*(BHK_SIZE+1)];
    return fx+fy<=1 ? a+fx*(b-a)+fy*(c-a) : d+(fx-1)*(d-c)+(fy-1)*(d-b);
}

static void bardeen(double a, double theta, double r, double *alpha, double *beta2)
{
    double lambda=(r*r*(r-3)+a*a*(r+1))/(a*(1-r));
    double eta=r*r*r*(4*a*a-r*(r-3)*(r-3))/(a*a*(r-1)*(r-1));
    *alpha=-lambda/sin(theta);
    *beta2=eta+a*a*cos(theta)*cos(theta)-pow(lambda*cos(theta)/sin(theta),2);
}

static int check_shadow(double a, double theta, double tolerance)
{
    const double pi=acos(-1.);
    double start=bhk_time();
    /* Tests bake to completion: no wall-clock budget (see bhk_bake). */
    float *atlas=bhk_bake(a,cos(theta),10000.,-1.,BHK_STEP_SCALE,NULL);
    CHECK(atlas);
    CHECK(margin_sample(atlas,0,0)>0);
    CHECK(margin_sample(atlas,8,0)<0);
    double max_error=0, left=INFINITY, right=-INFINITY, top=0;
    if (a==0) {
        for (int i=0;i<360;i++) {
            double t=i*pi/180., x=3*sqrt(3.)*cos(t), y=3*sqrt(3.)*sin(t);
            CHECK(margin_sample(atlas,x*(1-tolerance),y*(1-tolerance))>0);
            CHECK(margin_sample(atlas,x*(1+tolerance),y*(1+tolerance))<0);
            double lo=1-tolerance, hi=1+tolerance;
            for(int j=0;j<10;j++){
                double m=(lo+hi)/2;
                if(margin_sample(atlas,x*m,y*m)>0)lo=m;
                else hi=m;
            }
            CHECK_FINITE((lo+hi)/2);
            max_error=fmax(max_error,fabs((lo+hi)/2-1));
        }
        left=-3*sqrt(3.); right=-left; top=right;
    } else {
        int count=0;
        for (int i=0;i<=50000;i++) {
            double r=1+sqrt(1-a*a)+i*3./50000., x, y2;
            bardeen(a,theta,r,&x,&y2);
            if(y2<0)continue;
            double y=sqrt(y2);
            left=fmin(left,x); right=fmax(right,x);top=fmax(top,y);
            for(int sign=-1;sign<=1;sign+=2) {
                CHECK(margin_sample(atlas,x*(1-tolerance),sign*y*(1-tolerance))>0);
                CHECK(margin_sample(atlas,x*(1+tolerance),sign*y*(1+tolerance))<0);
                double lo=1-tolerance, hi=1+tolerance;
                for(int j=0;j<10;j++){
                    double m=(lo+hi)/2;
                    if(margin_sample(atlas,x*m,sign*y*m)>0)lo=m;
                    else hi=m;
                }
                CHECK_FINITE((lo+hi)/2);
                max_error=fmax(max_error,fabs((lo+hi)/2-1)*hypot(x,y)/(3*sqrt(3.)));
            }
            count++;
        }
        CHECK(count>100);
    }
    CHECK_FINITE(max_error);
    CHECK(max_error<tolerance);
    double shape[2];
    bhk_shadow_shape(atlas,a,10000.,theta,shape);
    CHECK_FINITE(shape[0]); CHECK_FINITE(shape[1]);
    CHECK(fabs(shape[0]*10000/(right-left)-1)<.01);
    CHECK(fabs(shape[1]*10000/(2*top)-1)<.01);
    printf("a %.3f i %.0f outline error %.5f, width/height %.5f, midpoint %.5f, %.3f s\n",
           a,theta*180/pi,max_error,(right-left)/(2*top),(right+left)/2,bhk_time()-start);
    if(a>.99&&fabs(theta-pi/2)<1e-10){
        double lo=0, hi=8;
        for(int j=0;j<40;j++){
            double m=(lo+hi)/2;
            if(margin_sample(atlas,m,0)>0)lo=m;else hi=m;
        }
        double max=(lo+hi)/2;
        lo=-8; hi=0;
        for(int j=0;j<40;j++){
            double m=(lo+hi)/2;
            if(margin_sample(atlas,m,0)>0)hi=m;else lo=m;
        }
        double min=(lo+hi)/2, beta=0;
        for(int j=0;j<BHK_SIZE;j++) for(int i=0;i<BHK_SIZE;i++)
            if(atlas[4*(j*BHK_SIZE+i)]>0)
                beta=fmax(beta,bhk_coordinate(j));
        CHECK(fabs(.5*(max+min)-2.442889238)<.025);
        CHECK((max-min)/(2*beta)<.88);
    }
    free(atlas);
    return 0;
}

static int check_crossings(void)
{
    double a=.998, theta=acos(0.)*.72, radius=32., mu=cos(theta);
    float *atlas=bhk_bake(a,mu,radius,-1.,BHK_STEP_SCALE,NULL);
    CHECK(atlas);
    /* Escape directions are finite, converged and respond to spin. */
    BhkRay fast=bhk_trace(a,mu,radius,5.,4.,.05);
    BhkRay fine=bhk_trace(a,mu,radius,5.,4.,.005);
    BhkRay spherical=bhk_trace(0.,mu,radius,5.,4.,.005);
    CHECK(fast.margin<0 && fine.margin<0 && spherical.margin<0);
    CHECK(fast.closest>0 && fine.closest>0 && spherical.closest>0);
    CHECK(fabs(fast.sky_mu-fine.sky_mu)<1e-5);
    CHECK(fabs(remainder(fast.sky_phi-fine.sky_phi,2*acos(-1.)))<1e-5);
    CHECK(fabs(fast.sky_mu-spherical.sky_mu)>.01);
    int checked[3]={0};
    double max_r=0,max_phi=0,max_t=0,max_eta=0,max_radial=0,max_lambda=0;
    size_t plane=(size_t)BHK_SIZE*BHK_SIZE*4;
    /* Sample windows derived from the atlas size (per-mille fractions and
     * strides); at BHK_SIZE 352 they select y 133..217/7, x 135..235/5. */
    const int y0=BHK_SIZE*378/1000, y1=BHK_SIZE*631/1000, sy=BHK_SIZE*20/1000;
    const int x0=BHK_SIZE*384/1000, x1=BHK_SIZE*677/1000, sx=BHK_SIZE*15/1000;
    for(int y=y0;y<y1;y+=sy) for(int x=x0;x<x1;x+=sx) {
        size_t i=4*(y*BHK_SIZE+x);
        if(atlas[i+1]<=0||fabs(atlas[i])<.001)continue;
        double alpha=bhk_coordinate(x), beta=bhk_coordinate(y);
        double lambda=-alpha*sin(theta);
        double eta=beta*beta+(alpha*alpha-a*a)*mu*mu;
        double delta=radius*radius-2*radius+a*a;
        double P=radius*radius+a*a-a*lambda;
        Canonical p={{radius,sqrt(P*P-delta*(eta+pow(lambda-a,2)))/delta,
                       theta,beta,0,0}};
        int count=0;
        double mino=0;
        for(int step=0;step<480000;step++){
            double h=.0000125;
            Canonical q=reference_step(p,a,lambda,h);
            for(int k=0;k<6;k++)CHECK_FINITE(q.v[k]);
            if(q.v[0]<1.26 || q.v[0]>150 || count==3)break;
            double u=1/q.v[0], z=cos(q.v[2]), s=sin(q.v[2]);
            double recurrent=q.v[3]*q.v[3]+z*z*(pow(lambda/s,2)-a*a);
            CHECK_FINITE(recurrent);
            max_eta=fmax(max_eta,fabs(recurrent-eta));
            if(step%64==0){
                double r=q.v[0], sigma=r*r+a*a*z*z;
                double gtt=2*r/sigma-1, gtp=-2*a*r*s*s/sigma;
                double gpp=s*s*(r*r+a*a+2*a*a*r*s*s/sigma);
                Canonical rates=reference_rhs(q,a,lambda);
                double energy=-(gtt*rates.v[5]-gtp*rates.v[4])/sigma;
                double axial=(gtp*rates.v[5]-gpp*rates.v[4])/sigma;
                CHECK_FINITE(energy);
                CHECK_FINITE(axial/energy);
                max_lambda=fmax(max_lambda,fabs(axial/energy-lambda));
            }
            BhkConstants c=bhk_constants(a,mu,alpha,beta);
            double radial=q.v[1]*(1-2*u+a*a*u*u);
            CHECK_FINITE(radial);
            max_radial=fmax(max_radial,fabs(radial*radial-bhk_radial(&c,u)));
            if((p.v[2]-acos(0.))*(q.v[2]-acos(0.))<0 && count<3){
                double fraction=(acos(0.)-p.v[2])/(q.v[2]-p.v[2]);
                Canonical hit=reference_step(p,a,lambda,h*fraction);
                const float *v=atlas+(count+1)*plane+i;
                /* Compare crossings in the supported emitting volume. */
                if(hit.v[0]>1.3 && hit.v[0]<50. && fabs(lambda)>.15){
                    CHECK_FINITE(v[0]);CHECK_FINITE(v[1]);
                    CHECK_FINITE(v[2]);CHECK_FINITE(v[3]);
                    CHECK(v[0]>0. && v[2]>0. && v[3]>0.);
                    CHECK_FINITE(hit.v[0]);CHECK_FINITE(hit.v[4]);CHECK_FINITE(hit.v[5]);
                    double err_r=v[0]/hit.v[0]-1;
                    double err_phi=remainder(v[1]-hit.v[4],2*acos(-1.));
                    double err_t=v[2]/hit.v[5]-1;
                    CHECK_FINITE(err_r);CHECK_FINITE(err_phi);CHECK_FINITE(err_t);
                    max_r=fmax(max_r,fabs(err_r));
                    max_phi=fmax(max_phi,fabs(err_phi));
                    max_t=fmax(max_t,fabs(err_t));
                    CHECK(fabs(v[3]/(mino+h*fraction)-1)<.005);
                    checked[count]++;
                }
                count++;
            }
            mino+=h;
            p=q;
        }
    }
    free(atlas);
    printf("crossings %d/%d/%d, radius %.6g, azimuth %.6g rad, delay %.6g, lambda %.6g, eta %.6g, radial %.6g\n",
           checked[0],checked[1],checked[2],max_r,max_phi,max_t,max_lambda,max_eta,max_radial);
    CHECK(checked[0]>10 && checked[1]>5 && checked[2]>0);
    CHECK(max_r<.005 && max_phi<.005 && max_t<.01);
    CHECK(max_lambda<1e-8 && max_eta<1e-8 && max_radial<1e-8);
    return 0;
}

/* Compare corresponding intersections in the spherical limit. The runtime
 * uses the legacy forward/inverse atlas byte for byte for all zero-spin rays. */
static int check_spherical_limit(void)
{
    const double pi=acos(-1.), radius=32., mu=.6;
    float *atlas=bhk_bake(0.,mu,radius,-1.,BHK_STEP_SCALE,NULL);
    CHECK(atlas);
    double worst=0;
    size_t plane=(size_t)BHK_SIZE*BHK_SIZE*4;
    /* Per-mille fractions of the atlas edge; at BHK_SIZE 352 they select
     * y 129..159/6, x 150..198/8 exactly as the fixed window did. */
    const int y0=BHK_SIZE*367/1000, y1=BHK_SIZE*455/1000, sy=BHK_SIZE*18/1000;
    const int x0=BHK_SIZE*427/1000, x1=BHK_SIZE*566/1000, sx=BHK_SIZE*23/1000;
    for (int y=y0;y<y1;y+=sy) for (int x=x0;x<x1;x+=sx) {
        double alpha=bhk_coordinate(x), beta=bhk_coordinate(y);
        double b=hypot(alpha,beta), u=2/radius;
        double phase=atan2(-mu,beta*sqrt(1-mu*mu)/b);
        phase=fmod(phase+pi,pi);
        BhtPoint p={u,sqrt(4/(b*b)-u*u*(1-u))};
        size_t i=4*((size_t)y*BHK_SIZE+x);
        CHECK_FINITE(atlas[i+1]);
        CHECK_FINITE(atlas[plane+i]);
        CHECK(atlas[i+1]>0 && atlas[plane+i]>0);
        int n=(int)ceil(phase/.0004);
        for (int j=0;j<n;j++) p=bht_step(p,phase/n,1.5);
        double ref=2/p.u;
        CHECK_FINITE(ref);
        CHECK(ref>0);
        double err=atlas[plane+i]/ref-1;
        CHECK_FINITE(err);
        worst=fmax(worst,fabs(err));
    }
    free(atlas);
    printf("zero-spin intersections versus direct Binet RK4, relative radius %.6g\n",worst);
    CHECK(worst<1e-6);
    return 0;
}

/* The documented failure paths: a zero budget aborts before the first row,
 * a tiny budget expires mid-bake, and a set cancel flag stops at the next
 * row boundary. Each returns NULL so the caller falls back to the
 * Schwarzschild atlas; none may leak the atlas buffer. */
struct cancel_arg { atomic_int *flag; unsigned ms; };
static void *cancel_after(void *arg)
{
    struct cancel_arg *c=arg;
    struct timespec ts={c->ms/1000,(long)(c->ms%1000)*1000000L};
    nanosleep(&ts,NULL);
    atomic_store_explicit(c->flag,1,memory_order_relaxed);
    return NULL;
}
static int check_timeout_and_cancel(void)
{
    CHECK(!bhk_bake(.998,.5,32.,0.,BHK_STEP_SCALE,NULL));
    CHECK(!bhk_bake(.998,.5,32.,1e-9,BHK_STEP_SCALE,NULL));
    atomic_int cancel;
    atomic_init(&cancel,1);
    CHECK(!bhk_bake(.998,.5,32.,-1.,BHK_STEP_SCALE,&cancel));
    /* Cancel mid-bake: the bake must stop well before it would finish. */
    atomic_init(&cancel,0);
    pthread_t thread;
    struct cancel_arg arg={&cancel,20};
    CHECK(pthread_create(&thread,NULL,cancel_after,&arg)==0);
    double start=bhk_time();
    float *atlas=bhk_bake(.998,.5,32.,-1.,BHK_STEP_SCALE,&cancel);
    double elapsed=bhk_time()-start;
    pthread_join(thread,NULL);
    CHECK(!atlas);
    CHECK(elapsed<5.);
    /* An unset flag bakes to completion with no wall-clock budget. */
    atomic_init(&cancel,0);
    atlas=bhk_bake(.998,.5,32.,-1.,BHK_STEP_SCALE,&cancel);
    CHECK(atlas);
    free(atlas);
    /* The interactive path: a positive budget is a floor, calibrated from
     * the first rows and capped at BHK_TIMEOUT_MAX. A real bake (~1 s) is
     * far under the 4 s floor, so it must complete, not abort. */
    atomic_init(&cancel,0);
    atlas=bhk_bake(.998,.5,32.,BHK_TIMEOUT,BHK_STEP_SCALE,&cancel);
    CHECK(atlas);
    free(atlas);
    printf("timeout/cancel fallbacks ok, cancelled bake stopped after %.3f s\n",elapsed);
    return 0;
}

int main(void)
{
    CHECK(!check_timeout_and_cancel());
    const double pi=acos(-1.);
    const int inclinations[]={17,45,60,90};
    for(int i=0;i<4;i++) {
        double theta=inclinations[i]*pi/180.;
        CHECK(!check_shadow(.9,theta,.01));
        CHECK(!check_shadow(.998,theta,.01));
    }
    CHECK(!check_shadow(0.,pi/4,.005));
    CHECK(!check_crossings());
    CHECK(!check_spherical_limit());
    return 0;
}
