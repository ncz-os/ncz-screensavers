/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_SHEAR_H
#define BLACKHOLE_SHEAR_H
#include <math.h>

/* Keep coarse angular phases in [-pi, pi] before conversion to float.
 * The shader applies the smaller residual for the exact radius. */
#define BH_SHEAR_BANDS 64
static inline void bh_shear_phases(float phases[BH_SHEAR_BANDS],double time,
                                   double rotation,double shear) {
    const double turn=6.2831853071795864769;
    double step=.3/BH_SHEAR_BANDS*rotation*shear*time;
    for(int i=0;i<BH_SHEAR_BANDS;i++)phases[i]=(float)remainder(i*step,turn);
}
#endif
