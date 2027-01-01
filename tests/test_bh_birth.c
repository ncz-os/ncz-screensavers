/* SPDX-License-Identifier: Apache-2.0 */
/* The timelines of the two Black Hole Birth scenes (src/bh_birth.h): the
 * phases come in order, the flash is slow and has a working off
 * switch, the hole and its disk end at full size, and the scene frame keeps
 * the merger scene's own slots untouched. */
#include <stdio.h>
#include <string.h>
#include "../src/blackhole_scenes.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void timeline(int variant)
{
    int neutron = variant == BH_BIRTH_NEUTRON;
    double cycle = neutron ? BH_BIRTH_NS_CYCLE : BH_BIRTH_CYCLE;
    const double *start = neutron ? BHB_N_START : BHB_C_START;
    int phases = neutron ? BHB_N_PHASES : BHB_C_PHASES;
    for (int i = 1; i < phases; i++) CHECK(start[i] > start[i - 1] && start[i] < cycle);

    BhBirth b, prev;
    int last_phase = 0, pulses = 0, rising = 0;
    double peak = 0., hole_prev = 0., step = 1. / 60., worst = 0.;
    memset(&prev, 0, sizeof prev);
    for (double t = 0.; t < cycle; t += step) {
        bh_birth(variant, t, cycle, BH_BIRTH_FLASH_ON, 0., &b);
        CHECK(b.phase >= last_phase && b.phase < phases);
        last_phase = b.phase;
        CHECK(b.flash >= -1e-9 && b.flash <= 1. + 1e-9 && b.jet >= -1e-9 && b.jet <= 1. + 1e-9);
        CHECK(b.fade >= 0. && b.fade <= 1. + 1e-9 && b.ejecta_bright >= 0. && b.ejecta_bright <= 1. + 1e-9);
        /* The horizon only grows, and never past the final size. */
        CHECK(b.hole >= hole_prev - 1e-9 && b.hole <= 1. + 1e-9);
        hole_prev = b.hole;
        if (t > 0.) {
            double rate = (b.flash - prev.flash) / step;
            if (fabs(rate) > worst) worst = fabs(rate);
            if (rate > 1e-6 && !rising) { rising = 1; pulses++; }
            if (rate < -1e-6) rising = 0;
            /* Nothing jumps: the ejecta and the disk grow smoothly. */
            CHECK(fabs(b.ejecta_bright - prev.ejecta_bright) < .05);
            CHECK(fabs(b.disk_bright - prev.disk_bright) < .05);
            if (!neutron && b.surface > 0.) {
                /* The collapse reads as a process: the star never pops. */
                CHECK(fabs(b.surface - prev.surface) < .01);
                CHECK(fabs(b.collapse - prev.collapse) < .01);
                CHECK(fabs(b.star_r - prev.star_r) < .03);
            }
        }
        if (b.flash > peak) peak = b.flash;
        if (neutron) {
            CHECK(b.stretch >= 1. && b.sep >= 0.);
            /* Nothing is captured before the merged star collapses. */
            CHECK(b.t >= BH_BIRTH_NS_MERGE + 4. || b.hole == 0.);
            if (b.ns_r > 0.) CHECK(b.sep >= 1.9 * b.ns_r); /* the stars never overlap deeply */
        } else {
            /* The shocked star swells by a quarter at most before it comes apart. */
            CHECK(b.star_r <= 1.25 * BH_BIRTH_STAR_R && b.surface >= 0. && b.surface <= 1. + 1e-9);
        }
        prev = b;
    }
    CHECK(last_phase == phases - 1);
    /* One pulse in the collapse, two seconds apart in the neutron star scene
     * (contact, then the jets), each over a second in rising: far below the
     * three flashes a second that photosensitivity rules allow. */
    CHECK(pulses == (neutron ? 2 : 1));
    CHECK(peak > .9);
    CHECK(worst < 1.);

    bh_birth(variant, 1., cycle, BH_BIRTH_FLASH_ON, 0., &b);
    CHECK(b.ejecta == 0. && b.flash == 0. && b.disk_bright == 0. && b.jet == 0.);
    /* The star already bends light as the hole will; two neutron stars do not. */
    if (neutron) CHECK(b.hole == 0. && b.ns_r > 0. && b.tail == 0.);
    else CHECK(b.star_r == BH_BIRTH_STAR_R && b.surface == 1.);
    bh_birth(variant, cycle - 8., cycle, BH_BIRTH_FLASH_ON, 0., &b);
    CHECK(b.hole > .999 && b.disk_bright > .85 && b.disk_outer > 6. && b.flash == 0. && b.jet < .05);
    if (neutron) CHECK(b.ns_r == 0. && b.remnant[0] == 0.);
    else CHECK(b.surface == 0.);

    /* The off switch removes the flash and nothing else; low sits between. */
    double mid = neutron ? BH_BIRTH_NS_MERGE + 6. : 32.;
    BhBirth off, low;
    bh_birth(variant, mid, cycle, BH_BIRTH_FLASH_ON, 0., &b);
    bh_birth(variant, mid, cycle, BH_BIRTH_FLASH_OFF, 0., &off);
    bh_birth(variant, mid, cycle, BH_BIRTH_FLASH_LOW, 0., &low);
    CHECK(b.flash > .3 && off.flash == 0. && low.flash > 0. && low.flash < b.flash);
    CHECK(off.ejecta == b.ejecta && off.jet == b.jet && off.hole == b.hole);

    /* A stretched cycle plays the same story. */
    BhBirth slow;
    bh_birth(variant, 2. * mid, 2. * cycle, BH_BIRTH_FLASH_ON, 0., &slow);
    CHECK(slow.phase == b.phase && fabs(slow.flash - b.flash) < 1e-9);

    for (double t = 0.; t < cycle; t += .5) {
        double d = bh_birth_camera(variant, t, cycle);
        CHECK(d > 8. && d < 60.);
    }
}

int main(void)
{
    timeline(BH_BIRTH_COLLAPSE);
    timeline(BH_BIRTH_NEUTRON);

    CHECK(bh_scene_id("birth-collapse") == BH_SC_BIRTH && bh_scene_id("birth-neutron") == BH_SC_BIRTH_NS);
    CHECK(bh_scene_birth(BH_SC_BIRTH) && bh_scene_birth(BH_SC_BIRTH_NS) && !bh_scene_birth(BH_SC_MERGER));
    CHECK(BH_SC_CYCLE[BH_SC_BIRTH] == BH_BIRTH_CYCLE && BH_SC_CYCLE[BH_SC_BIRTH_NS] == BH_BIRTH_NS_CYCLE);

    /* The frame: no hole between two neutron stars, one hole and its disk at the end. */
    BhSceneCfg cfg;
    BhSceneFrame f;
    memset(&cfg, 0, sizeof cfg);
    cfg.seed = 7; cfg.grb_burst = BH_BIRTH_FLASH_LOW;
    for (int scene = BH_SC_BIRTH; scene <= BH_SC_BIRTH_NS; scene++) {
        cfg.scene = scene; cfg.cycle = BH_SC_CYCLE[scene];
        bh_scene_frame(&cfg, 2., &f);
        CHECK(f.tde3[3] == 0.f && f.tde2[1] == 0.f);
        if (scene == BH_SC_BIRTH_NS) CHECK(f.fx[3] == 0.f && f.holes[3] > 0.f && f.holes[7] > 0.f);
        else CHECK(f.tde[0] > 0.f && f.tde[1] == 1.f);
        bh_scene_frame(&cfg, cfg.cycle - 8., &f);
        CHECK(f.fx[3] > .999f && f.tde3[3] > .85f && f.holes[3] == 0.f && f.holes[7] == 0.f);
    }
    cfg.scene = BH_SC_BIRTH_NS;
    cfg.cycle = 2. * BH_BIRTH_NS_CYCLE;
    bh_scene_frame(&cfg, 80., &f);
    BhBirth story;
    bh_birth(BH_BIRTH_NEUTRON, f.gw2[0], BH_BIRTH_NS_CYCLE, cfg.grb_burst, cfg.sep, &story);
    CHECK(story.t == 40. && story.phase >= BHB_N_COLLAPSE);
    return fails ? 1 : 0;
}
