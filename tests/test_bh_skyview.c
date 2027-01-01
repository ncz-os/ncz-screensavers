/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_skyview.c - the sky and globe numbers against hand-checked references. */
#include <stdio.h>
#include "bh_skyview.h"

static int bad;
#define NEAR(got, want, tol) do { double g_ = (got), w_ = (want); \
    if (!(fabs(g_ / w_ - 1.0) <= (tol))) { printf("FAIL %s = %g, want %g\n", #got, g_, w_); bad++; } } while (0)
#define OK(c) do { if (!(c)) { printf("FAIL %s\n", #c); bad++; } } while (0)

int main(void)
{
    const double M = 6.6e10, L = 1.4e14;
    NEAR(sv_shadow_arcmin(M, 200), 1.84, 0.005);
    NEAR(sv_ring_arcmin(M, 200), 98.7, 0.005);
    NEAR(sv_ly_for_suns(L, 1.0), 187.0, 0.005);
    NEAR(sv_orbit_kms(M, 200), 2150, 0.005);
    NEAR(sv_orbit_years(M, 200), 175000, 0.005);
    NEAR(sv_hill_au(M, 200), 2170, 0.005);
    /* in Alpha Centauri's place */
    NEAR(sv_shadow_arcmin(M, 4.3) / 60, 1.423, 0.005);
    NEAR(sv_suns(L, 4.3), 1893, 0.005);
    NEAR(sv_orbit_years(M, 4.3), 552, 0.005);
    NEAR(sv_hill_au(M, 4.3), 46.7, 0.005);
    OK(isnan(sv_suns(NAN, 200)));

    /* distance stages for TON 618 */
    NEAR(sv_suns(L, 2000), 0.00875, 0.01);
    NEAR(sv_ly_for_suns(L, SV_RUNAWAY_SUNS), 586, 0.005);
    NEAR(sv_airless_k(182.4, 0.1), SV_ROCK_SOLIDUS_K, 0.002);
    NEAR(sv_ly_for_suns(L, 182.4), 13.85, 0.005);

    /* below the limit the ocean stays for ever; above it, energy sets the time */
    OK(sv_globe_state(SV_EARTH, sv_suns(L, 600), 1e7).ocean == 1.0f);
    NEAR(sv_globe_state(SV_EARTH, sv_suns(L, 190), 100).boil_years, 1019, 0.01);
    OK(sv_globe_state(SV_EARTH, sv_suns(L, 4.3), 1).ocean == 0.0f);
    for (int b = 0; b < SV_NBODY; b++) {
        sv_globe a = sv_globe_state(b, 0.0, 1e7);
        OK(b == SV_NEPTUNE || (a.ice == 1.0f && a.bare == 0.0f && isinf(a.boil_years)));
        /* every point of both sliders gives finite values in range and a sentence */
        for (double ly = 1; ly < 3e4; ly *= 1.13)
            for (double y = 0; y < 2e7; y = y * 3 + 0.1) {
                sv_globe g = sv_globe_state(b, sv_suns(L, ly), y);
                const float *v = &g.ocean;
                for (int i = 0; i < 6; i++) OK(v[i] >= 0.0f && v[i] <= 1.0f);
                OK(g.stage && g.stage[0] && isfinite(g.facing_k));
            }
    }
    /* more time never brings water or ice back */
    for (double ly = 3; ly < 900; ly *= 1.3) {
        float o = 1, i = 1;
        for (double y = 0; y < 1e7; y = y * 2 + 0.05) {
            sv_globe g = sv_globe_state(SV_EARTH, sv_suns(L, ly), y);
            OK(g.ocean <= o && g.ice <= i); o = g.ocean; i = g.ice;
        }
    }
    puts(bad ? "FAILED" : "bh_skyview: ok");
    return bad != 0;
}
