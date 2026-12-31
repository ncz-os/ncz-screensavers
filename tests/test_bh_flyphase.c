/* Plunge phase: the camera must already be moving at t = 0. */
#include <math.h>
#include <stdio.h>
#include "bh_flyphase.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* Same distance profile as the plunge branch of the shader. */
static double plunge_r(double dmin, double dmax, double u)
{
    double ff = u - floor(u), c = cos(3.14159265358979 * ff);
    return dmin + (dmax - dmin) * c * c;
}

int main(void)
{
    const double T = 40.0, dmin = 3.8, dmax = 26.0, range = dmax - dmin;

    /* Without the lead (any other type) the phase is plain t / T. */
    BhFlyPhase o = bh_fly_phase(4, 5.0, T);
    CHECK(o.k == 0 && fabs(o.u - 0.125) < 1e-12 && fabs(o.sec - 5.0) < 1e-12);

    /* A plunge starts 20 percent in. */
    BhFlyPhase p0 = bh_fly_phase(BH_FLY_PLUNGE, 0.0, T);
    CHECK(p0.k == 0 && fabs(p0.u - 0.2) < 1e-12 && fabs(p0.sec - 8.0) < 1e-12);

    /* It is moving at once: at least 5 percent of the range in two seconds and
     * at least 40 percent in ten. The old start (u = t / T) gave 2.4 and about 50; the two-second check is the one that guards the regression. */
    double r0 = plunge_r(dmin, dmax, p0.u);
    double r2 = plunge_r(dmin, dmax, bh_fly_phase(BH_FLY_PLUNGE, 2.0, T).u);
    double r10 = plunge_r(dmin, dmax, bh_fly_phase(BH_FLY_PLUNGE, 10.0, T).u);
    CHECK(fabs(r2 - r0) >= 0.05 * range);
    CHECK(fabs(r10 - r0) >= 0.40 * range);

    /* The cycle rolls over at (1 - lead) * T, with the seed index k and the
     * fade clock sec restarting together. */
    const double roll = (1.0 - BH_PLUNGE_LEAD) * T;
    BhFlyPhase a = bh_fly_phase(BH_FLY_PLUNGE, roll - 0.01, T), b = bh_fly_phase(BH_FLY_PLUNGE, roll + 0.01, T);
    CHECK(a.k == 0 && a.sec > T - 0.1);
    CHECK(b.k == 1 && b.sec < 0.1);
    CHECK(a.u - floor(a.u) > 0.99 && b.u - floor(b.u) < 0.01);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("bh_flyphase: all tests pass\n");
    return 0;
}
