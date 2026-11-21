/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_DELAY_H
#define BLACKHOLE_DELAY_H
#include "bh_trajectory.h"

/* Subtract radial tortoise time before integrating dt/dphi. The residual
 * b/(1+|b du/dphi|) is finite at infinity, the horizon and the turn. */
static inline void bh_delay_row(float *out,const float *u,double b,double phase) {
    double sum=0, prev=b/2;
    out[0]=0;
    for(int i=1;i<BHT_NS;i++){
        double x=u[i];
        double rate=b/(1+sqrt(fmax(0,1-b*b*x*x*(1-x))));
        sum+=(prev+rate)*.5*phase/(BHT_NS-1);
        out[i]=(float)sum;
        prev=rate;
    }
}
#endif
