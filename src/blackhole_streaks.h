/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_STREAKS_H
#define BLACKHOLE_STREAKS_H

#include <math.h>

/* Artistic radial-to-azimuthal frequency multiplier relative to the base texture. */
static inline double bh_disk_streaks_ratio(double amount) {
    return 1. + 5.*fmin(1., fmax(0., amount));
}

#endif
