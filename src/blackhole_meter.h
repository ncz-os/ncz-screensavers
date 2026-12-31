/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_METER_H
#define BLACKHOLE_METER_H
#include <math.h>
static inline float bh_meter_step(float gain,float mean,double dt) {
    double target=fmin(4,fmax(.25,gain*.18/fmax(mean,.001)));
    return gain+(target-gain)*(-expm1(-dt/2.));
}
#endif
