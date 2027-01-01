/* SPDX-License-Identifier: Apache-2.0 */
/* The flight camera's trajectory, stated as its own numbers. Every flight encounter is a Kepler
 * hyperbola (blackhole_director.h, blackhole_flight.h): eccentricity e > 1 and periapsis distance rp, with
 * the hole's Schwarzschild radius Rs as the unit of length. In those units the gravitational parameter is
 * GM = Rs c^2 / 2, so the speeds follow from vis-viva with no other input:
 *     r(v)       = rp (1 + e) / (1 + e cos v)         the path, v = true anomaly
 *     v_peri / c = sqrt((1 + e) / (2 rp / Rs))        speed at the closest point
 *     v_inf  / c = sqrt((e - 1) / (2 rp / Rs))        speed far away
 *     turn       = 2 asin(1 / e)                      how far the path bends (degrees)
 * This is a Newtonian guide conic. The powered camera steers toward it in one shot and lags it, so these are
 * not the camera's measured path or speed. It is not a null geodesic and not a mission
 * ephemeris: the plan names (Deep Dive, ...) only borrow the shape of a real flyby. */
#ifndef NCZ_BLACKHOLE_TRAJ_H
#define NCZ_BLACKHOLE_TRAJ_H
#include <math.h>

typedef struct { double e, rp_rs, vperi_c, vinf_c, turn_deg; } bhkep_orbit;

/* Returns 0 and fills out for a hyperbola (e > 1, rp > 0); returns -1 and zeroes out otherwise. */
static inline int bhkep_hyperbola(double e, double rp_rs, bhkep_orbit *out)
{
    out->e = out->rp_rs = out->vperi_c = out->vinf_c = out->turn_deg = 0.0;
    if (!(e > 1.0) || !(rp_rs > 0.0) || !isfinite(e) || !isfinite(rp_rs)) return -1;
    out->e = e;
    out->rp_rs = rp_rs;
    out->vperi_c = sqrt((1.0 + e) / (2.0 * rp_rs));
    out->vinf_c = sqrt((e - 1.0) / (2.0 * rp_rs));
    out->turn_deg = 2.0 * asin(1.0 / e) * (180.0 / 3.14159265358979323846);
    return 0;
}
#endif
