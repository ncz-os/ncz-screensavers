/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_whatif.c - one rule set, checked against the published distances. */
#include <stdio.h>
#include "bh_whatif.h"

static int bad;
#define NEAR(got, want, tol) do { double g_ = (got), w_ = (want); \
    if (!(fabs(g_ / w_ - 1.0) <= (tol))) { printf("FAIL %s = %g, want %g\n", #got, g_, w_); bad++; } } while (0)
#define OK(c) do { if (!(c)) { printf("FAIL %s\n", #c); bad++; } } while (0)
static double pc(const char *id, int beam, int which) { return wi_ly_for(wi_harm_j(wi_find(id), beam, which), 1e5) * SV_LY / WI_PC; }

int main(void)
{
    const wi_object *grb = wi_find("grb-long"), *ii = wi_find("core-collapse-ii"), *worm = wi_find("wormhole");
    NEAR(pc("grb-long", 1, 0), 2000, 0.05);          /* Melott and Thomas 2011: about 2 kpc */
    NEAR(pc("grb-short", 1, 0), 91, 0.02);           /* Perkins et al. 2024 */
    NEAR(pc("grb-short", 1, 1), 200, 0.05);          /* harder photons, same papers */
    NEAR(pc("grb-short", 0, 0), 6.6, 0.05);          /* outside the beam */
    NEAR(pc("magnetar", 1, -1), 0.5, 0.05);          /* Melott and Thomas 2011: 0.5 pc or less */
    NEAR(wi_cosmic_ly(ii) * SV_LY / WI_PC, 11, 0.01);
    NEAR(sqrt(1e42 * 0.25 / (4 * SV_PI * 1e5)) / WI_PC, 14, 0.04);     /* Brunton et al. 2023 eq. 4: 1e49 erg of X-rays */
    NEAR(wi_beam_chance(grb), 0.0256, 0.01); NEAR(wi_beam_chance(wi_find("grb-short")), 0.039, 0.02);
    NEAR(wi_ozone(1e5), 0.35, 1e-9); NEAR(wi_uv(0.5), 3.0, 0.01); NEAR(wi_ozone(1e4 * 0.999999), wi_ozone(1e4 * 1.000001), 1e-4);
    NEAR(wi_at(grb, 6500, 5 * SV_YEAR, 0).ozone, 0.10, 0.05);          /* 10% or more for over 5 years */

    /* the two named choices: aimed at us, and random with all directions equally likely */
    { int hit = 0, n = 100000; for (int i = 0; i < n; i++) hit += wi_in_beam(grb, wi_random_angle((i + 0.5) / n)); NEAR((double)hit / n, wi_beam_chance(grb), 0.01); }
    OK(wi_at(grb, 3000, 10, 0).level > wi_at(grb, 3000, 10, 30).level);
    OK(wi_at(grb, 3000, 30 * 86400.0, 0).suns == wi_at(grb, 3000, 30 * 86400.0, 60).suns);

    /* unknown stays unknown; a quasar is judged by its light */
    OK(wi_at(worm, 1, 1, 0).level == WI_L_UNKNOWN && isnan(wi_at(worm, 1, 1, 0).ozone) && !strcmp(worm->basis, "speculative"));
    OK(wi_at(wi_find("ton-618"), 200, 1, 0).level == WI_L_SEVERE && wi_at(wi_find("ton-618"), 4.3, 1, 0).level == WI_L_EXTREME && wi_at(wi_find("ton-618"), 12000, 1, 0).level == WI_L_NONE);

    for (int i = 0; i < WI_COUNT; i++) {
        const wi_object *o = &wi_objects[i];
        OK(wi_find(o->id) == o && o->hazard[0] && o->unknown[0] && (o->sources[0] || o->kind == WI_NONE));
        if (o->kind == WI_NONE) continue;
        OK(!(o->gamma_lo > o->gamma) && !(o->gamma > o->gamma_hi) && !(o->xray_lo > o->xray) && !(o->xray > o->xray_hi));
        if (!isnan(o->real_ly)) OK(wi_at(o, o->real_ly, 1, o->beam_deg + 1).level == WI_L_NONE);     /* where they really are: harmless */
        for (int side = 0; side < 2; side++) {
            int last = WI_L_EXTREME;
            for (double ly = 0.01; ly < 1e6; ly *= 1.4) {
                int level = wi_at(o, ly, 0, side * 89.0).level;
                OK(level <= last); last = level;         /* farther is never worse */
                for (double t = 0; t < 1e13; t = t * 7 + 0.05) {
                    wi_state s = wi_at(o, ly, t, side * 89.0);
                    if (!isnan(s.ozone)) OK(s.ozone >= 0 && s.ozone <= 0.51 && s.uv >= 1 && s.glow >= 0 && s.glow <= 20 && s.brown >= 0 && s.brown <= 0.51f);
                }
            }
        }
    }
    puts(bad ? "FAILED" : "bh_whatif: ok");
    return bad != 0;
}
