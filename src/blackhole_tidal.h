/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_TIDAL_H
#define BLACKHOLE_TIDAL_H
#include <math.h>
#include "bh_infall.h"

enum { BH_TIDAL_CAPTURE = BHI_OFF + 1, BH_TIDAL_DEBRIS_MAX = 48 };

/* Masses in solar masses, stellar radius in solar radii. */
static inline double tidal_radius_ratio(double hole, double mass, double radius)
{
    if (hole <= 0 || mass <= 0 || radius <= 0) return 0;
    return (695700. / 2.953250076) * radius * cbrt(hole / mass) / hole;
}

/* A parabolic orbit whose periapsis is inside the marginally bound orbit plunges
 * instead of coming back: 2 r_s for a hole without spin, not the horizon at r_s. */
#define BH_TIDAL_CAPTURE_RS 2.

/* A Sun-like star reaches that boundary around a hole this heavy before the tide
 * can tear it apart (about 4e7 solar masses with the Newtonian tidal radius; spin
 * and relativistic tides move the real limit): it is swallowed whole. */
static inline int bh_tde_swallows(double hole)
{
    return hole > 0 && tidal_radius_ratio(hole, 1., 1.) <= BH_TIDAL_CAPTURE_RS;
}

/* Size and distance share units. Exaggerate the strain above onset. */
static inline double stretch_factor(double mass_ratio, double size, double distance,
                                    double strength)
{
    if (strength <= 0 || mass_ratio <= 0 || size <= 0) return 1;
    if (distance <= 0) return 12;
    double scale = size / distance;
    double strain = mass_ratio * scale * scale * scale;
    return fmin(12., 1. + strength * fmax(0., strain - 1.));
}

static inline double tidal_transverse(double stretch)
{
    return 1. / sqrt(stretch);
}

static inline int tidal_regime(int profile, double ratio)
{
    if (profile == BHI_OFF) return BHI_OFF;
    return ratio > BH_TIDAL_CAPTURE_RS ? profile : BH_TIDAL_CAPTURE;
}

static inline double tidal_fraction(double beta)
{
    /* A small partial loss at beta=.6, then a steeper climb to unity. */
    if (beta < .6) return .2 * fmax(0., beta) / .6;
    return fmin(1., .2 + 2. * (beta - .6));
}

static inline int debris_count(int regime, double beta, double strength, int cap)
{
    static const int counts[] = {48, 32, 24, 0, 0};
    if (strength <= 0 || cap <= 0 || regime < 0 || regime > BH_TIDAL_CAPTURE)
        return 0;
    return (int)fmin(cap, floor(counts[regime] * tidal_fraction(beta) * strength + .5));
}

static inline int tidal_debris_cap(int tier, int requested)
{
    static const int caps[] = {8, 24, BH_TIDAL_DEBRIS_MAX, BH_TIDAL_DEBRIS_MAX};
    if (tier < 0 || requested <= 0) return 0;
    if (tier > 3) tier = 3;
    return caps[tier] < requested ? caps[tier] : requested;
}

/* Upper bound of the debris-stream stretch. 1/body_scale reaches 3.6 at 1e11 Msun, which
 * would fling streams far outside the scene, so the stretch is capped at 2.5. */
#define BH_TIDAL_STRETCH_MAX 2.5

/* Stream stretch for a body scale (bhi_body_scale). body_scale <= 0 means "no scaling"
 * (scale-bodies=off or an unset config) and gives exactly 1, the legacy value. */
static inline double tidal_stretch(double body_scale)
{
    if (!(body_scale > 0.)) return 1.;
    return fmin(BH_TIDAL_STRETCH_MAX, 1. / body_scale);
}

/* Mass-scaled debris count: heavy holes stay busy with many small fragments,
 * light holes shed fewer, larger clumps. The yield scales with 1.6/body_scale
 * (equal to the tier base at body_scale 1.6, about 5.7x at 0.28) and clamps to cap
 * (the GPU tier or BH_TIDAL_DEBRIS_MAX). body_scale <= 0 (scale-bodies=off or unset)
 * returns the legacy count exactly. */
static inline int debris_count_scaled(int regime, double beta, double strength,
                                      int cap, double body_scale)
{
    if (!(body_scale > 0.) || cap <= 0) return debris_count(regime, beta, strength, cap);
    int base = debris_count(regime, beta, strength, cap);
    if (base <= 0) return 0;
    /* Compare in double before the int cast: a very small positive body_scale
     * must clamp to cap, not overflow the conversion. */
    double want = floor(base * (1.6 / body_scale) + .5);
    if (!(want < (double)cap)) return cap;
    return want > 0. ? (int)want : 0;
}

/* Display radius of the u-th (0..1) debris sprite of the tidal-disruption scene.
 * body_scale <= 0 gives the legacy radius exactly; otherwise the fragments shrink
 * or grow with the hole's mass like the infall bodies do. */
static inline double tidal_sprite_radius(double u, double body_scale)
{
    double r = 1.5 + 2. * (1. - u);
    if (!(body_scale > 0.)) return r;
    return fmin(6., r * body_scale);
}

/* Time in units of the time to peak fallback. */
static inline double flare_envelope(double t)
{
    if (t <= 0.) return 0.;
    return t < 1. ? t * t : pow(t, -5. / 3.);
}
#endif
