/* SPDX-License-Identifier: Apache-2.0 */
/* The true-scale galaxy dive (src/bh_truescale.h). */
#include <stdio.h>
#include <string.h>
#include "../src/bh_truescale.h"

static BhtsTarget sgra;

static int bad;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); bad++; } } while (0)

int main(void) {
    CHECK(fabs(BHTS_HORIZON_M / BHTS_AU - .1697) < .001, "Sgr A* horizon width in AU");
    /* EHT 2022: ring 51.8 microarcsec at 8277 pc is close to the 5.2 r_s shadow. */
    double ring = 51.8e-6 * BHTS_SGRA_PC * BHTS_AU;
    CHECK(fabs(ring / (5.196 * BHTS_SGRA_RS_M) - 1.) < .05, "EHT ring against the shadow");
    CHECK(fabs(BHTS_S2_A_M / BHTS_AU - 1035.) < 1., "S2 semimajor axis");
    bhts_build(&sgra, NULL);
    CHECK(bhts_view(&sgra, 0.) / bhts_view(&sgra, 1. / BHTS_CYCLE) > 1.08, "moves in the first second");
    double last = bhts_view(&sgra, 0.);
    CHECK(last == sgra.step[0].view_m, "opens on the whole galaxy");
    for (int i = 1; i <= 20000; i++) {
        double v = bhts_view(&sgra, i / 20000.);
        CHECK(v <= last * (1. + 1e-12), "the dive never backs out");
        CHECK(v > last * .9, "no jump");
        last = v;
    }
    CHECK(last == sgra.step[sgra.n - 1].view_m, "ends at the hole");
    int seen = 0;
    for (int i = 0; i <= 20000; i++) seen |= 1 << bhts_step(&sgra, bhts_view(&sgra, i / 20000.));
    CHECK(seen == (1 << sgra.n) - 1, "every step is shown");
    char w[48];
    bhts_words(&sgra, w, sizeof w, sgra.step[0].view_m);
    CHECK(!strcmp(w, "130,000 LIGHT-YEARS"), w);
    bhts_words(&sgra, w, sizeof w, sgra.step[4].view_m);
    CHECK(!strcmp(w, "20 LIGHT-DAYS"), w);
    bhts_words(&sgra, w, sizeof w, sgra.step[5].view_m);
    CHECK(!strcmp(w, "100 X EARTH-SUN"), w);
    bhts_words(&sgra, w, sizeof w, sgra.step[6].view_m);
    CHECK(!strcmp(w, "8.0 HORIZON WIDTHS"), w);
    for (int i = 0; i < sgra.n; i++) {
        CHECK(strlen(sgra.step[i].title) <= 26, sgra.step[i].title);
        CHECK(strlen(sgra.step[i].note) <= 26, sgra.step[i].note);
    }
    for (int i = 0; i <= 1000; i++) {
        char num[48], line[64];
        bhts_words(&sgra, num, sizeof num, bhts_view(&sgra, i / 1000.));
        snprintf(line, sizeof line, "VIEW %s", num);
        CHECK(strlen(line) <= 26, line);
    }
    /* the drawn galaxy at its own distance subtends what the real one does */
    double V = sgra.step[0].view_m, F = .5, model = 30000.;
    CHECK(fabs(bhts_galaxy_distance(&sgra, V, F, model) / model - V * F / BHTS_DISK_M) < 1e-9, "similar triangles");
    CHECK(bhts_fade(100. * BHTS_LY, 250. * BHTS_LY, 2000. * BHTS_LY) == 0., "galaxy gone close in");
    CHECK(bhts_fade(5000. * BHTS_LY, 250. * BHTS_LY, 2000. * BHTS_LY) == 1., "galaxy full far out");
    for (int i = 0; i <= 1000; i++) { /* distance and lens together keep the view */
        double v = bhts_view(&sgra, i / 1000.), d = bhts_hole_distance(&sgra, v, .5);
        if (d < BHTS_HOLE_FAR)
            CHECK(fabs(d / (.5 * bhts_tele(&sgra, v, .5)) * BHTS_SGRA_RS_M / v - 1.) < 1e-9, "true view width");
        CHECK(d >= BHTS_HOLE_NEAR, "camera stays outside the hot flow");
    }
    /* the template: every row of data/blackhole-dive.tsv */
    for (int r = 0; r < BHTS_ROW_COUNT; r++) {
        const BhtsRow *row = &BHTS_ROWS[r];
        BhtsTarget d;
        bhts_build(&d, row);
        CHECK(d.n >= 3 && d.n <= BHTS_STEP_MAX, row->id);
        CHECK(bhts_row(row->id) == row && bhts_row(row->catalog_id) == row, row->id);
        double prev = bhts_view(&d, 0.);
        int shown = 0;
        CHECK(prev / bhts_view(&d, 1. / BHTS_CYCLE) > 1.08, row->id);
        for (int i = 0; i <= 20000; i++) {
            double v = bhts_view(&d, i / 20000.);
            CHECK(isfinite(v) && v > 0. && v <= prev * (1. + 1e-12) && v > prev * .9, row->id);
            shown |= 1 << bhts_step(&d, v);
            prev = v;
        }
        CHECK(shown == (1 << d.n) - 1, row->id);
        CHECK(fabs(prev / (16. * d.rs_m) - 1.) < 1e-9, "ends eight horizon widths across");
        bhts_words(&d, w, sizeof w, prev);
        CHECK(!strcmp(w, "8.0 HORIZON WIDTHS"), w);
        for (int i = 0; i < d.n; i++) {
            CHECK(strlen(d.step[i].title) <= 35, d.step[i].title);
            CHECK(strlen(d.step[i].note) <= 30, d.step[i].note);
        }
    }
    /* positions against the published galactic coordinates of both objects */
    const double deg = 180. / 3.14159265358979323846;
    double l, b;
    bhts_galactic(299.590295, 35.201579, &l, &b);
    CHECK(fabs(l * deg - 71.33) < .02 && fabs(b * deg - 3.07) < .02, "Cygnus X-1 galactic position");
    bhts_galactic(262.171208, -0.581092, &l, &b);
    CHECK(fabs(l * deg - 22.63) < .03 && fabs(b * deg - 18.05) < .03, "Gaia BH1 galactic position");
    BhtsTarget t;
    bhts_build(&t, bhts_row("gaia-bh1"));
    CHECK(fabs(t.orbit_m / BHTS_AU - 1.354) < .005, "Gaia BH1 orbit from Kepler's law");
    CHECK(!t.disk, "a dormant hole has no disk");
    bhts_build(&t, bhts_row("cygnus-x-1"));
    CHECK(fabs(t.orbit_m / BHTS_AU - .244) < 1e-9, "the published orbit of Cygnus X-1");
    CHECK(fabs(hypot(t.center_u - t.sun_u, t.center_v - t.sun_v) / (BHTS_SGRA_PC * BHTS_PC) - 1.) < 1e-9,
          "the Sun is as far from the center as measured");
    /* an orbit nobody measured is left out, not invented */
    BhtsRow blank = *bhts_row("cygnus-x-1");
    blank.period_days = blank.semimajor_au = 0.;
    int full = t.n;
    bhts_build(&t, &blank);
    CHECK(t.n == full - 1 && t.orbit_m == 0., "unmeasured orbit skipped");
    if (!bad) puts("test_bh_truescale: ok");
    return bad ? 1 : 0;
}
