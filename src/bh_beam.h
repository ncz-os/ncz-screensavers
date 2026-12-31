/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_BEAM_H
#define BH_BEAM_H
#include "blackhole_mass.h"

#define BH_BEAM_RADIUS 100
/* The telescope beam the `eht-look` toggle asks for, in microarcseconds. */
#define BH_BEAM_LOOK_FWHM 20.0

/* Effective telescope beam FWHM in microarcseconds (0 = sharp image).
 * Precedence: an explicit `eht-beam` > 0 (command line, preset, environment,
 * saved config or advanced override) always wins; otherwise the 20 uas EHT
 * look when the `eht-look` toggle is on; otherwise 0 (off by default). */
static inline double bh_beam_effective(double eht_beam, int eht_look)
{
    if (eht_beam > 0) return eht_beam;
    return eht_look ? BH_BEAM_LOOK_FWHM : 0;
}

static inline double bh_beam_shadow_uas(double mass, double mpc)
{
    return 2.0 * 2.598076211353316 * bh_mass_rs(mass) /
           (mpc * 3.0856775814913673e19) * 206264806247.09636;
}

static inline double bh_beam_sigma(double fwhm, double shadow_px, double shadow_uas)
{
    return shadow_uas > 0 ? (fwhm / 2.354820045) * shadow_px / shadow_uas : 0;
}

static inline int bh_beam_kernel(double sigma, float weights[BH_BEAM_RADIUS + 1])
{
    weights[0] = 1;
    if (!isfinite(sigma) || sigma < 0.15) return 0;
    int radius = (int)fmin(BH_BEAM_RADIUS, ceil(4 * sigma));
    double sum = 1;
    for (int i = 1; i <= radius; i++) {
        double x = i / sigma;
        weights[i] = exp(-0.5 * x * x);
        sum += 2 * weights[i];
    }
    for (int i = 0; i <= radius; i++) weights[i] /= sum;
    return radius;
}

/* Pixel-edge reflection makes the finite image operator flux preserving. */
static inline int bh_beam_reflect(int i, int n)
{
    i %= 2 * n;
    if (i < 0) i += 2 * n;
    return i < n ? i : 2 * n - 1 - i;
}
#endif
