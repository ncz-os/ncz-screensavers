/* SPDX-License-Identifier: Apache-2.0 */
/* The feeding quasar: a steady inflow with a queue of bodies being torn apart.
 *
 * Gas moves on fixed logarithmic spirals. The time left before it reaches the
 * hole is BHQ_FALL * (r/10)^1.5 seconds of the feeding clock, so the angular
 * speed falls as r^-1.5, as on Keplerian orbits, at every radius. A parcel
 * keeps its two labels (arrival time, spiral) for life. Nothing winds up and
 * nothing repeats. vendor/blackhole/blackhole.frag uses the same laws. */
#ifndef BH_FEEDING_H
#define BH_FEEDING_H
#include <math.h>
#include <stdint.h>
#include "blackhole_mass.h"

#define BHQ_VICTIMS 6
#define BHQ_FALL 12.0        /* seconds from 10 r_s to the hole */
#define BHQ_WIND 3.4         /* radians of orbit per e-fold of radius, inner disk */
#define BHQ_WIND_FAR 1.3     /* the same for a body still on its way in */
#define BHQ_CIRCULAR 9.0     /* r_s where infalling debris joins the disk */
#define BHQ_START 32.0       /* r_s where a body enters */
#define BHQ_PERIOD 90.0      /* seconds between two bodies of one slot */

enum { BHQ_GIANT, BHQ_GAS_CLOUD, BHQ_SMALL_STAR };

typedef struct {
    double arrival;    /* feeding clock at which the body's centre reaches the hole */
    double angle;      /* spiral label, radians */
    double r;          /* current radius of the centre, r_s (0 = arrived) */
    double stretch;    /* 0 whole .. 1 fully drawn out */
    double size;       /* drawn radius, r_s (artistic) */
    double seed;
    int kind;
} BhqVictim;

/* Tidal radius over horizon radius for a star of radius rstar (Rsun) and mass
 * mstar (Msun): R (M/m)^(1/3) / r_s. Below about 1 the star is swallowed whole. */
static inline double bhq_tidal_ratio(double hole, double rstar, double mstar)
{
    return hole > 0 && mstar > 0
        ? rstar * 695700. * cbrt(hole / mstar) / bh_mass_rs(hole) : 0;
}
/* Smallest star (Rsun) that is torn apart at 2 r_s, the closest approach of a
 * parabolic orbit that escapes capture by a non-spinning hole. */
static inline double bhq_min_giant(double hole, double mstar)
{
    double sun = bhq_tidal_ratio(hole, 1., mstar);
    return sun > 0 ? 2. / sun : 0;
}
static inline double bhq_fall(double r) { return BHQ_FALL * pow(fmax(r, 0) / 10., 1.5); }
static inline double bhq_wind(double r)
{
    double q = BHQ_CIRCULAR / fmax(r, 1e-3);
    return BHQ_WIND_FAR * log(fmax(r, 1e-3)) - .5 * (BHQ_WIND - BHQ_WIND_FAR) * log(1. + q * q);
}
/* Feeding seconds per second at the default speed. Heavier holes are slower;
 * the true scaling is linear in mass, which would freeze the largest. */
static inline double bhq_pace(double mass)
{
    return mass > 0 ? fmax(.4, fmin(1.3, pow(1.7e9 / mass, .2))) : 1.;
}
/* Relative fineness of the gas: the largest holes get about twice the strands. */
static inline double bhq_detail(double mass)
{
    return mass > 0 ? fmax(1., fmin(1.9, pow(mass / 1.7e9, .17))) : 1.;
}
static inline double bhq_clock(double scene_time, double mass)
{
    return 2. * scene_time * bhq_pace(mass) / (mass > 0 ? bh_mass_speed(mass) : 1.);
}
/* How much faster than nature the drawn orbits run (the same at every radius). */
static inline double bhq_compression(double mass, double pace)
{
    double drawn = BHQ_WIND / (1.5 * BHQ_FALL) * pow(10., 1.5) * pace;
    return drawn * 2. * bh_mass_tg(mass) * sqrt(2.);
}
static inline double bhq_hash(uint32_t seed, long k, int slot)
{
    uint32_t h = seed ^ (uint32_t)k * 2654435761u ^ (uint32_t)(slot + 1) * 0x9E3779B9u;
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h / 4294967296.;
}
/* Body in slot i at feeding clock t. Slots are spread evenly over one period,
 * so the queue always holds every stage; each pass draws a new body. */
static inline BhqVictim bhq_victim(uint32_t seed, int i, double t)
{
    double offset = t + BHQ_PERIOD * (i + .8 * bhq_hash(seed, i, 90)) / BHQ_VICTIMS;
    long k = (long)floor(offset / BHQ_PERIOD);
    BhqVictim v;
    double age = offset - k * BHQ_PERIOD, kind = bhq_hash(seed, k, 8 * i + 1);
    v.kind = kind < .5 ? BHQ_GIANT : kind < .84 ? BHQ_GAS_CLOUD : BHQ_SMALL_STAR;
    v.arrival = t - age + bhq_fall(BHQ_START);
    v.angle = 6.283185307179586 * bhq_hash(seed, k, 8 * i + 2);
    v.seed = bhq_hash(seed, k, 8 * i + 3);
    v.size = (v.kind == BHQ_GAS_CLOUD ? .9 : v.kind == BHQ_GIANT ? .5 : .14) * (.8 + .5 * v.seed);
    double left = v.arrival - t;
    v.r = left > 0 ? 10. * pow(left / BHQ_FALL, 2. / 3.) : 0;
    double x = fmax(0, fmin(1, (25. - v.r) / 16.));
    v.stretch = v.kind == BHQ_SMALL_STAR ? 0 : x * x * (3 - 2 * x);
    return v;
}
/* Extra light from debris crashing into the inner disk, 0..1.4. The rise and
 * the decay take seconds, so the picture never flashes. */
static inline double bhq_flare(uint32_t seed, double t)
{
    double sum = 0;
    for (int i = 0; i < BHQ_VICTIMS; i++) {
        BhqVictim v = bhq_victim(seed, i, t);
        double d = t - v.arrival + 2.;
        if (v.kind != BHQ_SMALL_STAR) sum += exp(d < 0 ? -d * d / 18. : -d / 6.);
    }
    return fmin(sum, 1.4);
}
#endif
