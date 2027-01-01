/* SPDX-License-Identifier: Apache-2.0 */
/* bh_geodesic.h - Schwarzschild timelike geodesics and probe paths.
 *
 * The core is platform free: no I/O, no locale, and no libm beyond sqrt, so
 * the same launch gives the same bits on every target. One planned path may
 * use a bounded heap record while resampling.
 *
 * Units: G = c = M = 1. Horizon r = 2 (one rs), photon sphere r = 3
 * (1.5 rs), innermost stable circular orbit r = 6 (3 rs). Callers convert
 * radii to rs (r / 2) where the user sees them.
 *
 * The state is (tau, t, r, phi, pr): proper time, far clock, radius,
 * azimuth in the orbital plane and the radial momentum dr/dtau. The
 * constants of motion are the energy E = (1 - 2/r) dt/dtau and the
 * angular momentum L = r^2 dphi/dtau.
 */
#ifndef BH_GEODESIC_H
#define BH_GEODESIC_H

#include <stdint.h>

#include "bh_code.h"

typedef struct {
    double tau; /* proper time of the particle */
    double t;   /* far clock (Schwarzschild coordinate time) */
    double r;   /* radius, in units of M */
    double phi; /* azimuth in the orbital plane */
    double pr;  /* dr/dtau */
} BhGeoState;

typedef enum {
    BH_GEO_RUNNING, /* still integrating */
    BH_GEO_PLUNGE,  /* reached the exterior cutoff (r <= 2.001) */
    BH_GEO_ESCAPE,  /* back out past the launch radius, outward */
    BH_GEO_BOUND    /* step cap reached without either */
} BhGeoFate;

/* The fate of a state right now, given the radius r_start the particle was
 * launched from: PLUNGE once r <= 2.001, ESCAPE once the particle is back
 * out at or beyond r_start with pr > 0 (its periapsis is behind it), and
 * BOUND once the step budget is spent without either. Otherwise RUNNING. */
BhGeoFate bh_geo_fate(const BhGeoState *s, double r_start);

/* Step size in proper time for a state at radius r: 0.02 r^1.5, clamped
 * to [1e-4, 2.0]. r^1.5 is computed as r*sqrt(r), one of the few libm
 * calls allowed to be deterministic. */
double bh_geo_step_size(double r);

/* One classical RK4 step of bh_geo_step_size(s->r) for the geodesic with
 * energy E and angular momentum L. A step that would cross the horizon is
 * shortened to land on the exterior cutoff r = 2.001 instead: coordinate
 * time diverges at r = 2, so no stage and no endpoint ever sits at or
 * inside the horizon. A state already at or inside the cutoff is terminal
 * and is left untouched. */
void bh_geo_step(double E, double L, BhGeoState *s);

/* The critical angular momentum for energy E: the unstable circular orbit
 * at the peak of V(r) = (1 - 2/r)(1 + L^2/r^2) = E^2. L_crit = 4 for
 * E = 1, where the peak sits at r = 4. A particle launched from far away
 * with L below it plunges, above it escapes. */
double bh_geo_capture_L(double E);

/* The periapsis of the critical orbit (the radius of the potential peak
 * in bh_geo_capture_L). r = 4 for E = 1. */
double bh_geo_capture_r(double E);

/* ---------------------------------------------------------------------- */
/* Probe launch to sampled path                                             */
/* ---------------------------------------------------------------------- */

/* The launch dials in physical units: aim on the launch ring in degrees,
 * closest pass in rs (r / 2), and the speed dial as the velocity at
 * infinity v in (0, 0.9]. */
typedef struct {
    double aim_deg;
    double pass_rs;
    double v_inf;
} BhProbeLaunch;

/* The launch for a probe moment, mapping the quantized code steps:
 *   aim   -> step * 360 / 64          (degrees)
 *   pass  -> 1.0 + step * 39 / 127    (rs)
 *   speed -> 0.01 + step * 0.89 / 63  (v at infinity)
 */
BhProbeLaunch bh_probe_from_moment(const BhMoment *m);

/* Upper bound on the samples in one planned path, and the largest path
 * position (9 bits, 0..511). */
enum { BH_PROBE_MAX_SAMPLES = 4096, BH_PROBE_POS_MAX = 511 };

/* One sample of the planned path: x and y in rs in the plane of the
 * orbit, rotated by the aim, plus the probe's proper time and the far
 * clock at that point. */
typedef struct {
    float x, y;
    float tau, t;
} BhProbeSample;

/* The planned path: samples in tau order, the fate, the index of the
 * first sample at or inside each feature radius (-1 if the path does not
 * reach it) and the closest approach in rs. The horizon marker is the
 * plunge's terminal sample on the exterior cutoff r = 2.001: samples never
 * reach the physical horizon r = 2, and coordinate time is reported only
 * up to the cutoff. */
typedef struct {
    BhProbeSample s[BH_PROBE_MAX_SAMPLES];
    int n;
    BhGeoFate fate;
    int idx_isco;
    int idx_photon;
    int idx_horizon;
    double r_min_rs;
} BhProbePath;

/* Integrates the launch and resamples the path uniformly in tau to at
 * most BH_PROBE_MAX_SAMPLES samples. Deterministic: the same launch gives
 * the same bytes on every target. */
void bh_probe_plan(const BhProbeLaunch *l, BhProbePath *out);

/* Maps a 9 bit path position (0..511, clamped to the ends) to a sample
 * index: pos * (n - 1) / 511. */
int bh_probe_index(const BhProbePath *p, uint16_t pos);

#endif /* BH_GEODESIC_H */
