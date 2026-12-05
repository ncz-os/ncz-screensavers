/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_trajectory.h"
#include "bh_infall.h"

#include <stdio.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static const double pi=3.14159265358979323846;

static double mix(double a,double b,double f) { return a+(b-a)*f; }

static double row_for(double b)
{
    double d=b/BHT_BC-1;
    double t=(log(fmax(fabs(d),exp(-16)))+16)/(d>0?23.6246189861594:15.999999);
    return (d>0?BHT_NB:0)+fmax(0,fmin(1,t))*(BHT_NB-1);
}

static double sample(const float *data,double row,double x)
{
    int a=(int)row,b=(a+1)%BHT_NB?a+1:a;
    x=(BHT_NS-1)*fmax(0,fmin(1,x));
    int i=(int)x,j=i+1<BHT_NS?i+1:i;
    const float *lo=data+a*BHT_NS,*hi=data+b*BHT_NS;
    return mix(mix(lo[i],lo[j],x-i),mix(hi[i],hi[j],x-i),row-a);
}

static double phase_at(const BhtTable *table, double row, double r)
{
    int a=(int)row,b=(a+1)%BHT_NB?a+1:a;
    double uy=mix(table->ends[2*a],table->ends[2*b],row-a);
    double x=1-sqrt(fmax(0,1-1/(r*uy)));
    return sample(table->forward,row,x);
}

static double angle_at(const BhtTable *table,double impact,double R,double r,int turn)
{
    double row=row_for(impact);
    int a=(int)row,b=(a+1)%BHT_NB?a+1:a;
    double p=phase_at(table,row,R),q=phase_at(table,row,r);
    double end=mix(table->ends[2*a+1],table->ends[2*b+1],row-a);
    return turn?2*end-p-q:fabs(p-q);
}

static double solve(const BhtTable *table,double R,double r,double angle,int *turn)
{
    double outer=fmin(R,r);
    double hi=outer<=1.5?BHT_BC*(1-2e-7):outer/sqrt(1-1/outer);
    *turn=outer>1.5&&angle>angle_at(table,hi,R,r,0);
    double lo=*turn?BHT_BC*(1+2e-7):.00001;
    if (angle>angle_at(table,*turn?lo:hi,R,r,*turn)+.0005) return 0;
    for (int i=0;i<28;i++) {
        double mid=(lo+hi)*.5;
        if ((angle_at(table,mid,R,r,*turn)<angle)!=*turn) lo=mid;
        else hi=mid;
    }
    return (lo+hi)*.5;
}

/* Trace the local launch ray directly from the observer tetrad to the
 * emitter's polar angle instead of sampling a ray traced from infinity. */
static double direct_radius(double b,double R,double angle,int inward)
{
    double nt=b/R*sqrt(1-1/R);
    BhtPoint state={1/R,(inward?1:-1)*sqrt(1-nt*nt)/b};
    int count=(int)ceil(angle/.0001);
    for (int j=0;j<count;j++) state=bht_step(state,angle/count,1.5);
    return state.u>0?1/state.u:INFINITY;
}

static void check_images(const BhtTable *atlas)
{
    double R=18,r=8,angle=2.54;
    double worst=0;
    for (int i=0;i<2;i++) {
        double target=i?2*pi-angle:angle;
        int turn;
        double impact=solve(atlas,R,r,target,&turn);
        REQUIRE(impact>0 && turn);
        double lo=BHT_BC*1.00001,hi=r/sqrt(1-1/r);
        /* The radius at fixed angular travel grows with b on this branch. */
        for (int j=0;j<35;j++) {
            double mid=(lo+hi)*.5;
            double rr=direct_radius(mid,R,target,1);
            if (rr<r) lo=mid; else hi=mid;
        }
        double px=540*2.5;
        double atlas_px=px*tan(asin(impact/R*sqrt(1-1/R)));
        double direct_px=px*tan(asin((lo+hi)*.5/R*sqrt(1-1/R)));
        double error=fabs(atlas_px-direct_px);
        worst=fmax(worst,error);
        REQUIRE(error<.5);
    }
    printf("primary/secondary atlas error at 1080p: %.4f px max\n",worst);
}

static int disk_blocks(const BhtTable *atlas,double R,double impact,
                       double polar,double disk_normal,double disk_tangent)
{
    double crossing=fmod(atan2(-disk_normal,disk_tangent)+pi,pi);
    if (crossing<1e-6) crossing+=pi;
    double row=row_for(impact);
    int a=(int)row,b=(a+1)%BHT_NB?a+1:a;
    double end=mix(atlas->ends[2*a+1],atlas->ends[2*b+1],row-a);
    double start=phase_at(atlas,row,R);
    for (;crossing<polar;crossing+=pi) {
        double phase=start+crossing;
        double fold=impact>BHT_BC?fmin(phase,2*end-phase):phase;
        double radius=1/fmax(1e-10,sample(atlas->inverse,row,fold/end));
        if (radius>=3&&radius<=12) return 1;
    }
    return 0;
}

static int count_images(const BhtTable *atlas,const BhiBody *b,double R,
                        const double basis[3][3],double *x,double *y)
{
    if (!b->active) return 0;
    double angle=b->phi,position[3];
    for (int i=0;i<3;i++)
        position[i]=cos(angle)*b->plane[0][i]+sin(angle)*b->plane[1][i];
    double local[3]={0};
    for (int i=0;i<3;i++) for (int j=0;j<3;j++) local[i]+=basis[i][j]*position[j];
    double alignment=hypot(local[0],local[1]);
    double polar=atan2(alignment,local[2]);
    int n=0;
    for (int i=0;i<2;i++) {
        int turn;
        double target=i?2*pi-polar:polar;
        double impact=solve(atlas,R,b->r,target,&turn);
        if (impact<=0 || (!turn&&b->r>R) || alignment<=1e-8) continue;
        double disk_tangent=(i?-1:1)*(basis[0][2]*local[0]+basis[1][2]*local[1])/alignment;
        if (disk_blocks(atlas,R,impact,target,basis[2][2],disk_tangent)) continue;
        double nt=impact/R*sqrt(1-1/R);
        if (nt>=1) continue;
        double radius=2.5*nt/sqrt(1-nt*nt);
        double nx=(i?-1:1)*radius*local[0]/alignment*9/16,ny=(i?-1:1)*radius*local[1]/alignment;
        if (fabs(nx)>1 || fabs(ny)>1) continue;
        if (n==0) {*x=nx;*y=ny;}
        n++;
    }
    return n;
}

static void project_population(const BhtTable *atlas)
{
    BhiPopulation pop;
    bhi_init(&pop,12345^0xa5f39591u,BHI_SUPERMASSIVE,39,bhi_class_mask("all"),1,NULL,-1.);
    /* Fixed orbiting observer. The framebuffer test also includes finite
     * sprite sizes, camera framing, emission and the opaque disk. */
    unsigned long long cells=0,eligible=0;
    int seen=0;
    for (int j=0;j<8;j++) for (int i=0;i<8;i++) {
        double x=(i+.5)/4-1,y=(j+.5)/4-1;
        if (hypot(x*16/9,y)>.69) eligible|=1ull<<(j*8+i);
    }
    for (int i=0;i<=120;i++) {
        double t=12+.5*i;
        double a=2.382+.091*t,b=.283+.25*sin(.17*t);
        double axes[3][3]={
            {-sin(a),cos(a),0},
            {-cos(a)*sin(b),-sin(a)*sin(b),cos(b)},
            {cos(a)*cos(b),sin(a)*cos(b),sin(b)}
        };
        bhi_update(&pop,t);
        for (int j=0;j<pop.cap;j++) {
            double x,y;
            if (!count_images(atlas,&pop.bodies[j],14.,axes,&x,&y)) continue;
            seen++;
            int col=(int)fmin(7,(x+1)*4),row=(int)fmin(7,(y+1)*4);
            cells|=1ull<<(row*8+col);
        }
    }
    int hit=0,total=0;
    for (int i=0;i<64;i++) {
        total+=(eligible>>i)&1;
        hit+=((eligible&cells)>>i)&1;
    }
    printf("CPU projection: %.2f unique bodies on screen, %d/%d outer cells\n",
           seen/121.,hit,total);
    REQUIRE(seen>=12*121 && hit*100>=total*95);
}

int main(void)
{
    BhtTable atlas;
    REQUIRE(bht_build(&atlas));
    check_images(&atlas);
    project_population(&atlas);
    bht_free(&atlas);
    return 0;
}
