/* SPDX-License-Identifier: Apache-2.0 */
/* The feeding quasar (src/bh_feeding.h): inflow laws, queue of bodies, scale. */
#include <math.h>
#include <stdio.h>
#include "bh_feeding.h"

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    const double ton = 6.6e10, sun_like = 1.;
    /* Horizon and shadow against Neptune's orbit. */
    CHECK(fabs(bh_mass_solar_systems(ton) - 43.3) < .2, "TON 618 spans %.2f Solar Systems", bh_mass_solar_systems(ton));
    /* A Sun-like star crosses such a horizon whole; only a giant is torn apart outside. */
    CHECK(bhq_tidal_ratio(ton, 1., sun_like) < .02, "tidal ratio %.4f", bhq_tidal_ratio(ton, 1., sun_like));
    CHECK(fabs(bhq_min_giant(ton, 1.) - 139.) < 1., "smallest giant %.1f", bhq_min_giant(ton, 1.));
    CHECK(fabs(bhq_tidal_ratio(ton, bhq_min_giant(ton, 1.), 1.) - 2.) < 1e-9, "giant limit");
    /* Heavier holes feed more slowly. */
    CHECK(bhq_pace(ton) < .6 * bhq_pace(1.7e9), "pace");
    /* Orbits are Keplerian at every radius: angular speed times r^1.5 is constant. */
    double first = 0;
    for (double r = 3; r < 30; r *= 1.3) {
        double dt = 1e-3, r2 = 10. * pow((bhq_fall(r) - dt) / BHQ_FALL, 2. / 3.);
        double k = BHQ_WIND * log(r / r2) / dt * pow(r, 1.5);
        if (first == 0) first = k;
        CHECK(fabs(k / first - 1.) < 1e-3, "rate at %.1f r_s", r);
        CHECK(r2 < r, "gas moves inward");
    }
    /* The HUD's ratio to nature is that same rate over sqrt(GM/r^3). */
    double nature = sqrt(.5) / (2. * bh_mass_tg(ton));
    CHECK(fabs(bhq_compression(ton, 1.) / (first / nature) - 1.) < 2e-3, "compression");

    for (uint32_t seed = 1; seed < 6; seed++) {
        double last[BHQ_VICTIMS] = {0}, lr[BHQ_VICTIMS] = {0}, flare = bhq_flare(seed, 0);
        int whole = 0, quiet = 0;
        for (double t = 0; t < 1800; t += .1) {
            int approaching = 0, torn = 0;
            for (int i = 0; i < BHQ_VICTIMS; i++) {
                BhqVictim v = bhq_victim(seed, i, t);
                CHECK(v.r >= 0 && v.r <= BHQ_START + 1e-6, "radius %.2f", v.r);
                CHECK(v.stretch >= 0 && v.stretch <= 1, "stretch");
                if (last[i] == v.arrival) CHECK(v.r <= lr[i] + 1e-9, "body moved outward");
                if (v.kind == BHQ_SMALL_STAR) { whole++; CHECK(v.stretch == 0, "small stars stay whole"); }
                approaching += v.r > 12;
                torn += v.kind != BHQ_SMALL_STAR && v.stretch > .05 && t - v.arrival < 12;
                last[i] = v.arrival; lr[i] = v.r;
            }
            CHECK(approaching > 0, "nothing on its way in at %.1f", t);
            quiet += !torn;
            double now = bhq_flare(seed, t);
            CHECK(fabs(now - flare) < .06, "flare jumps by %.3f at %.1f", now - flare, t);
            flare = now;
        }
        CHECK(whole > 0, "no small star in half an hour");
        CHECK(quiet < 18000 * .1, "seed %u: %d of 18000 steps without a disruption", seed, quiet);
        /* A slot does not repeat itself. */
        CHECK(bhq_victim(seed, 0, 5).angle != bhq_victim(seed, 0, 5 + BHQ_PERIOD).angle, "loop");
    }
    if (!failures) printf("ok\n");
    return failures != 0;
}
