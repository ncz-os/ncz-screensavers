/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <string.h>
#include "bh_trajectory.h"
#define CHECK(c) do { if (!(c)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c);return 1;} } while(0)
static int fate(double b, double h, double coefficient, double *end) {
    BhtPoint p; int n;
    return bht_trace(b,h,coefficient,NULL,100000,&n,end,&p);
}
static double winding(double phase) {
    double lo=BHT_BC*(1+1e-10), hi=3.;
    for(int i=0;i<50;i++) {
        double b=(lo+hi)/2, e;
        fate(b,.0005,1.5,&e);
        if(2*e>phase)lo=b;else hi=b;
    }
    return (lo+hi)/2-BHT_BC;
}
static double sample(const float *atlas,double x,double row) {
    x=fmax(0,fmin(1,x))*511;
    int i=(int)x,j=(int)row,j1=j+1;
    if(j1==2048||j1==4096)j1=j;
    int i1=i<511?i+1:i;
    double a=atlas[j*512+i]+(x-i)*(atlas[j*512+i1]-atlas[j*512+i]);
    double b=atlas[j1*512+i]+(x-i)*(atlas[j1*512+i1]-atlas[j1*512+i]);
    return a+(row-j)*(b-a);
}
int main(void) {
    double e, e2, pi=acos(-1.);
    CHECK(fate(BHT_BC*(1-1e-5),.001,1.5,&e)==1);
    CHECK(fate(BHT_BC*(1+1e-5),.001,1.5,&e)==2);
    double lo=2.,hi=3.;
    for(int i=0;i<35;i++) { double b=(lo+hi)/2;
        if(fate(b,.001,1.5,&e)==1)lo=b;else hi=b; }
    printf("critical impact %.12g relative error %.3g\n",(hi+lo)/2,fabs((hi+lo)/2/BHT_BC-1));
    CHECK(fabs((hi+lo)/2/BHT_BC-1)<1e-6);
    CHECK(fate(BHT_BC*(1-1e-5),.001,1.4,&e)!=1); /* wrong ODE rejected */
    for(double b=10;b<=1000;b*=10) {
        CHECK(fate(b,.001,1.5,&e)==2);
        CHECK(fate(b,.0005,1.5,&e2)==2);
        printf("b %.0f deflection %.12g convergence %.3g\n",b,2*e-pi,2*fabs(e-e2));
        CHECK(2*fabs(e-e2)<1e-8);
        if(b==1000)CHECK(fabs((2*e-pi)/(2/b)-1)<.002);
    }
    double ratio=winding(7*pi)/winding(6*pi);
    printf("successive asymptotic half-orbit widths %.9g expected %.9g\n",ratio,exp(-pi));
    CHECK(fabs(ratio/exp(-pi)-1)<.02);
    BhtPoint orbit=bht_step((BhtPoint){2./3,0},.1,1.5);
    CHECK(fabs(orbit.u-2./3)<1e-14 && fabs(orbit.v)<1e-14);
    double beta=sqrt(.5/(3-1)),g=sqrt(1-1./3)*sqrt(1-beta*beta);
    CHECK(fabs(g*g*g*g-.25)<1e-14);
    CHECK(fabs(g/(1-beta)-sqrt(2.))<1e-14);
    CHECK(fabs(g/(1+beta)-sqrt(2.)/3)<1e-14);
    BhtTable t;
    CHECK(bht_build(&t));
    for(int row=0;row<2*BHT_NB;row++) {
        CHECK(t.ends[2*row]>0 && isfinite(t.ends[2*row+1]));
        CHECK(2*t.ends[2*row+1]<12*pi); /* crossing cap covers every stored trajectory */
        for(int x=1;x<BHT_NS;x++) {
            CHECK(t.forward[row*BHT_NS+x]>=t.forward[row*BHT_NS+x-1]);
            CHECK(t.inverse[row*BHT_NS+x]>=t.inverse[row*BHT_NS+x-1]);
        }
    }
    double max_phase=0,max_radius=0;
    BhtPoint *dense=malloc(100000*sizeof(*dense));CHECK(dense);
    double invariant_error=0,nearcritical_error=0;
    for(int sign=-1;sign<=1;sign+=2){
        double b=BHT_BC*(1+sign*2e-7),end,half_end;
        int n;BhtPoint last;
        CHECK(bht_trace(b,.001,1.5,dense,100000,&n,&end,&last));
        CHECK(fate(b,.0005,1.5,&half_end));
        nearcritical_error=fmax(nearcritical_error,fabs(end-half_end));
        for(int j=0;j<=n;j++){
            double u=dense[j].u,v=dense[j].v;
            invariant_error=fmax(invariant_error,fabs((v*v+u*u-u*u*u)*b*b-1));
        }
    }
    printf("near-critical step-halving endpoint change %.9g rad; relative invariant error %.9g\n",nearcritical_error,invariant_error);
    CHECK(invariant_error<1e-10 && nearcritical_error<1e-6);
    for(int branch=0;branch<2;branch++)for(int i=0;i<100;i++){
        double fraction=(i+.37)/100, row=branch*2048+fraction*2047;
        double delta=exp(-16+fraction*((branch?BHT_LOG_MAX:-.000001)+16));
        double b=BHT_BC*(1+(branch?delta:-delta)),end;
        int n; BhtPoint last;
        CHECK(bht_trace(b,.0005,1.5,dense,100000,&n,&end,&last));
        int j=(int)row,j1=j+1;double w=row-j;
        double um=t.ends[2*j]*(1-w)+t.ends[2*j1]*w;
        double pe=t.ends[2*j+1]*(1-w)+t.ends[2*j1+1]*w;
        for(int k=1;k<=20;k++){
            double u=fmin(last.u*.99,1./3)*k/21;
            int low=0,high=n;
            while(high-low>1){int m=(low+high)/2;if(dense[m].u>u)high=m;else low=m;}
            double phase=fmin(.0005,.002*b)*(low+(u-dense[low].u)/(dense[high].u-dense[low].u));
            double approx=sample(t.forward,1-sqrt(fmax(1-u/um,0)),row);
            double ui=sample(t.inverse,phase/pe,row);
            max_phase=fmax(max_phase,fabs(approx-phase));
            max_radius=fmax(max_radius,fabs(u/ui-1));
        }
    }
    free(dense);
    printf("4000 off-grid disk samples: max phase error %.9g rad, max relative radius error %.9g\n",max_phase,max_radius);
    CHECK(max_phase<5e-5 && max_radius<2e-4);
    /* Threads share the table by rows: any split gives the same bytes. */
    BhtTable split;
    CHECK(bht_alloc(&split));
    for(int i=2;i>=0;i--)CHECK(bht_rows(&split,i,3));
    size_t bytes=(size_t)2*BHT_NB*BHT_NS*sizeof(float);
    CHECK(!memcmp(t.forward,split.forward,bytes));
    CHECK(!memcmp(t.inverse,split.inverse,bytes));
    CHECK(!memcmp(t.ends,split.ends,4*BHT_NB*sizeof(float)));
    bht_free(&split);
    bht_free(&t);
    puts("trajectory gates pass");return 0;
}
