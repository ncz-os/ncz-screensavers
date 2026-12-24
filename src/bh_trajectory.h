/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_TRAJECTORY_H
#define BH_TRAJECTORY_H
#include <math.h>
#include <stdlib.h>

/* Dimensionless rs=1 Schwarzschild trajectories, built once in double.
 * Rows 0..2047 capture, 2048..4095 scatter. Log distance from the critical
 * impact resolves winding rays. Columns parameterize phase (inverse) or
 * regularized radius u/um=2*x-x*x (forward). No total-deflection shortcut.
 * The excluded |b/bc-1|<exp(-16) strip has an explicit unresolved outcome.
 */
#define BHT_NB 2048
#define BHT_NS 512
#define BHT_BC 2.5980762113533159403
#define BHT_LOG_MIN (-16.0)
#define BHT_LOG_MAX 7.6246189861593985 /* log(2048) */
typedef struct { double u, v; } BhtPoint;
typedef struct { float *forward, *inverse, *ends; } BhtTable;
static BhtPoint bht_step(BhtPoint p, double h, double coefficient) {
    double a = -p.u + coefficient*p.u*p.u;
    double u2 = p.u + h*p.v/2, v2 = p.v + h*a/2;
    double a2 = -u2 + coefficient*u2*u2;
    double u3 = p.u + h*v2/2, v3 = p.v + h*a2/2;
    double a3 = -u3 + coefficient*u3*u3;
    double u4 = p.u + h*v3, v4 = p.v + h*a3;
    double a4 = -u4 + coefficient*u4*u4;
    return (BhtPoint){p.u+h*(p.v+2*v2+2*v3+v4)/6,
                      p.v+h*(a+2*a2+2*a3+a4)/6};
}
/* Reference terminates at a turning point or the horizon, never at budget
 * exhaustion. Returning 0 means unresolved and must not light the sky. */
static int bht_trace(double b, double h, double coefficient,
                     BhtPoint *points, int capacity, int *count,
                     double *end, BhtPoint *last) {
    BhtPoint p = {0, 1/b};
    int n = 0;
    if (points) points[0] = p;
    h = fmin(h, .002*b);
    while (n+2 < capacity) {
        BhtPoint q = bht_step(p, h, coefficient);
        if (q.v <= 0 || q.u >= 1) {
            int scatter = q.v <= 0;
            double lo = 0, hi = h;
            for (int k=0; k<45; k++) {
                double m = (lo+hi)/2;
                BhtPoint r = bht_step(p,m,coefficient);
                if (scatter ? r.v <= 0 : r.u >= 1) hi=m; else lo=m;
            }
            *end = n*h+(lo+hi)/2;
            *last = bht_step(p,(lo+hi)/2,coefficient);
            *count = n;
            return scatter ? 2 : 1;
        }
        p=q; n++;
        if (points) points[n]=p;
    }
    return 0;
}
static double bht_impact(int row) {
    int branch = row/BHT_NB, i = row%BHT_NB;
    double t = (double)i/(BHT_NB-1);
    double d = exp(BHT_LOG_MIN+t*((branch?BHT_LOG_MAX:-.000001)-BHT_LOG_MIN));
    return BHT_BC*(1+(branch?d:-d));
}
static void bht_free(BhtTable *t) {
    free(t->forward); free(t->inverse); free(t->ends);
    *t=(BhtTable){0};
}
static int bht_alloc(BhtTable *t) {
    size_t size=(size_t)2*BHT_NB*BHT_NS;
    *t=(BhtTable){calloc(size,sizeof(float)),calloc(size,sizeof(float)),
                  calloc(4*BHT_NB,sizeof(float))};
    if (t->forward && t->inverse && t->ends) return 1;
    bht_free(t);
    return 0;
}
/* Fill rows first, first+stride, ... of an allocated table. Rows do not depend
 * on each other, so threads with different `first` can share one table. */
static int bht_rows(const BhtTable *t, int first, int stride) {
    const int cap=40000;
    const double step=.001;
    BhtPoint *p=malloc(cap*sizeof(*p));
    if (!p) return 0;
    for (int row=first; row<2*BHT_NB; row+=stride) {
        double b=bht_impact(row), h=fmin(step,.002*b), end;
        BhtPoint last; int n;
        int fate=bht_trace(b,step,1.5,p,cap,&n,&end,&last);
        if (!fate) {free(p);return 0;}
        t->ends[2*row]=(float)last.u;
        t->ends[2*row+1]=(float)end;
        int j=0;
        for (int x=0; x<BHT_NS; x++) {
            double s=(double)x/(BHT_NS-1), phi=s*end;
            int k=(int)(phi/h); if(k>n)k=n;
            double next_phi=k==n?end:(k+1)*h;
            double next_u=k==n?last.u:p[k+1].u;
            double w=next_phi>k*h?(phi-k*h)/(next_phi-k*h):0;
            t->inverse[row*BHT_NS+x]=(float)(p[k].u+w*(next_u-p[k].u));
            double u=last.u*(2*s-s*s);
            while(j<n && p[j+1].u<u)j++;
            next_phi=j==n?end:(j+1)*h;
            next_u=j==n?last.u:p[j+1].u;
            w=next_u>p[j].u?(u-p[j].u)/(next_u-p[j].u):0;
            t->forward[row*BHT_NS+x]=(float)(j*h+w*(next_phi-j*h));
        }
        t->forward[row*BHT_NS+BHT_NS-1]=(float)end;
        t->inverse[row*BHT_NS+BHT_NS-1]=(float)last.u;
    }
    free(p); return 1;
}
static inline int bht_build(BhtTable *t) {
    if (!bht_alloc(t)) return 0;
    if (bht_rows(t,0,1)) return 1;
    bht_free(t);
    return 0;
}
#endif
