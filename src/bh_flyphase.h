/* bh_flyphase.h - phase of a fixed flyby cycle at scene time t.
 *
 * The plunge path (type 5) dives from its far point to the horizon and back
 * with a distance profile dmin + (dmax-dmin) * cos^2(pi * u). That profile has
 * zero speed at the far point, so starting a run at u = 0 left the camera
 * almost still for the first ten seconds. A plunge now starts BH_PLUNGE_LEAD
 * of the way into its cycle, already moving. The cycle boundary, the
 * fade-in and the per-cycle seed all follow the shifted phase, so the path
 * and its fade stay continuous.
 */
#ifndef BH_FLYPHASE_H
#define BH_FLYPHASE_H
#include <math.h>

#define BH_FLY_PLUNGE 5
#define BH_PLUNGE_LEAD 0.2

typedef struct { long k; double sec, u; } BhFlyPhase;

static inline BhFlyPhase bh_fly_phase(int fixed_type, double t, double T)
{
    BhFlyPhase p;
    double te = t + (fixed_type == BH_FLY_PLUNGE ? BH_PLUNGE_LEAD * T : 0.0);
    p.k = (long)floor(te / T);
    p.sec = te - (double)p.k * T;
    p.u = te / T;
    return p;
}
#endif
