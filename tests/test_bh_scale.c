/* SPDX-License-Identifier: Apache-2.0 */
/* The scale reference stays truthful and visible at every mass. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/blackhole_scale.h"
static int failures;
static void ok(int c, const char *what) { if (!c) { failures++; printf("FAIL %s\n", what); } }
static int is(double m, const char *title) {
    const BhScaleRef *r = bh_scale_ref(m);
    return r && !strncmp(r->title, title, strlen(title));
}
int main(void) {
    ok(!bh_scale_ref(0.), "no mass, no reference");
    ok(!bh_scale_ref(1.), "a horizon smaller than the smallest entry has none");
    ok(is(5., "SAN FRANCISCO"), "5 Msun");
    ok(is(62., "SAN FRANCISCO"), "62 Msun");
    ok(is(1e3, "THE MOON"), "1e3 Msun");
    ok(is(1e5, "THE EARTH"), "1e5 Msun");
    ok(is(4.3e6, "THE SUN"), "Sagittarius A*");
    ok(is(1e8, "MERCURY"), "1e8 Msun");
    ok(is(6.5e9, "NEPTUNE'S ORBIT"), "M87*");
    ok(is(6.6e10, "NEPTUNE'S ORBIT"), "TON 618");
    ok(fabs(bh_scale_count(bh_scale_ref(6.6e10), 6.6e10) - 43.3) < .2, "43 Solar Systems across TON 618");
    ok(fabs(bh_scale_count(bh_scale_ref(4.3e6), 4.3e6) - 18.25) < .1, "18 Suns across Sagittarius A*");
    for (size_t i = 1; i < BH_SCALE_REF_COUNT; i++) {
        ok(BH_SCALE_REFS[i].km > BH_SCALE_REFS[i - 1].km, "ladder ascends");
        ok(BH_SCALE_REFS[i].km < 120. * BH_SCALE_REFS[i - 1].km, "no step so wide that the reference vanishes");
    }
    for (double m = 3.; m < 1e11; m *= 1.1) {
        const BhScaleRef *r = bh_scale_ref(m);
        ok(r && bh_scale_count(r, m) >= 1. && bh_scale_count(r, m) < 120., "fits, and is not lost, at every mass");
    }
    /* Ladder sizes: twice the published radii and semi-major axes (NASA fact
     * sheets: Sun 695,700 km, Earth 6,371 km, Moon 1,737.4 km, Mercury
     * 57.909e6 km; Neptune 30.069 au; Ceres 939.4 km mean diameter). */
    static const double published[] = {11.3, 939.4, 2 * 1737.4, 2 * 6371., 2 * 695700., 2 * 57.909e6,
                                       2 * 30.069 * 149597870.7};
    for (size_t i = 0; i < BH_SCALE_REF_COUNT; i++)
        ok(fabs(BH_SCALE_REFS[i].km / published[i] - 1.) < .002, "ladder entry matches its published size");
    /* The dark disk is the shadow, 3 sqrt(3) / 2 horizon widths across. */
    ok(fabs(BH_SCALE_SHADOW_PER_HORIZON - 1.5 * sqrt(3.)) < 1e-12, "shadow width in horizon widths");
    {
        /* A Kerr extent equal to the shadow without spin gives the same ratio;
         * a smaller drawn shadow gives a smaller one; bad input falls back. */
        double cam = 10., sine = BH_SCALE_SHADOW_PER_HORIZON * sqrt(1. - 1. / cam) / cam;
        double full = 2. * sine / sqrt(1. - sine * sine);
        ok(fabs(bh_scale_kerr_shadow(full, full, cam) - BH_SCALE_SHADOW_PER_HORIZON) < 1e-9, "no spin: same ratio");
        ok(fabs(bh_scale_kerr_shadow(.9 * full, full, cam) - .95 * BH_SCALE_SHADOW_PER_HORIZON) < 1e-9, "a narrower Kerr shadow");
        ok(bh_scale_kerr_shadow(0., full, cam) == BH_SCALE_SHADOW_PER_HORIZON, "no baked shape");
        ok(bh_scale_kerr_shadow(full, full, 1.) == BH_SCALE_SHADOW_PER_HORIZON, "no camera distance");
    }
    {
        char l[BH_SCALE_LABEL_LINES][BH_SCALE_LABEL_CHARS + 1];
        int n = bh_scale_label(bh_scale_ref(6.6e10), 6.6e10, 1, 0, 0., l);
        ok(n == 6 && !strcmp(l[0], "NEPTUNE'S ORBIT TO SCALE") && !strcmp(l[1], "9.0 billion km") && !strcmp(l[2], "5.6 billion mi") && !strcmp(l[3], "43 fit across the horizon"), "TON 618 label");
        ok(n == 6 && !strcmp(l[4], "shadow is 2.6x the horizon"), "the label says the dark disk is the wider shadow");
        ok(n == 6 && !strcmp(l[5], "ring size is not lensed"), "the label says the ring is not a lensed image");
        n = bh_scale_label(bh_scale_ref(4.297e6), 4.297e6, 1, 0, 2.41, l);
        ok(n == 6 && !strcmp(l[3], "18 fit across the horizon") && !strcmp(l[4], "shadow is 2.4x the horizon"), "a Kerr shadow is named at its own width");
        n = bh_scale_label(bh_scale_ref(2e6), 2e6, 2, 0, 0., l);
        ok(n == 7 && !strcmp(l[4], "of the heavier black hole") && !strcmp(l[5], "shadow is 2.6x the horizon"), "two unequal holes");
        n = bh_scale_label(bh_scale_ref(2e6), 2e6, 3, 1, 0., l);
        ok(n == 7 && !strcmp(l[4], "of the marked black hole"), "equal holes");
        /* No count rounds up into a line that is too long. */
        for (double m = 3.; m < 1e11; m *= 1.003) {
            const BhScaleRef *r = bh_scale_ref(m);
            n = bh_scale_label(r, m, 2, 0, 0., l);
            for (int i = 0; i < n; i++) ok(strlen(l[i]) <= BH_SCALE_LABEL_CHARS && l[i][0], "label line fits");
            double fit; int used = 0;
            ok(sscanf(l[n-4], "%lf fit across the horizon%n", &fit, &used) == 1 && !l[n-4][used] &&
               fabs(fit - bh_scale_count(r, m)) <= (fit >= 10. ? .5 : .05) + 1e-9, "printed count is the count");
        }
    }
    for (size_t i = 0; i < BH_SCALE_REF_COUNT; i++) { /* the printed kilometers and miles are the size drawn */
        double v[2] = {0, 0};
        const char *p = BH_SCALE_REFS[i].what;
        for (int k = 0; k < 2; k++) {
            for (; *p && *p != ' '; p++) {
                static int decimals;
                if (*p >= '0' && *p <= '9') { v[k] = v[k] * 10. + (*p - '0'); if (decimals) decimals *= 10; }
                else if (*p == '.') decimals = 1;
                if (p[1] == ' ' || !p[1]) { if (decimals) v[k] /= decimals; decimals = 0; }
            }
            if (!strncmp(p, " million", 8)) { v[k] *= 1e6; p += 8; }
            if (!strncmp(p, " billion", 8)) { v[k] *= 1e9; p += 8; }
            if (!k) { ok(!strncmp(p, " km / ", 6), "kilometers, then miles"); p += 6; }
            else ok(!strncmp(p, " mi", 3), "miles");
        }
        ok(fabs(v[0] / BH_SCALE_REFS[i].km - 1.) < .03, "kilometers of the label");
        ok(fabs(v[1] * 1.609344 / BH_SCALE_REFS[i].km - 1.) < .03, "miles of the label");
    }
    if (!failures) printf("ok\n");
    return failures != 0;
}
