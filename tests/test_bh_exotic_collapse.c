/* SPDX-License-Identifier: Apache-2.0 */
/* Core collapse and gamma-ray burst: timelines, viewing angle, light limits. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/bh_autotour_subject.h"
#include "../src/bh_exotic_bursts.h"

static BhSceneCfg cfg(int scene, int type, int kind, int view, int event) {
    BhSceneCfg c;
    memset(&c, 0, sizeof c);
    c.scene = scene; c.seed = 12345; c.cycle = BH_SC_CYCLE[scene];
    c.sn_type = type; c.grb_kind = kind; c.grb_view = view; c.grb_event = event;
    c.grb_burst = BH_BIRTH_FLASH_ON;
    return c;
}

static void overlays(const BhSceneCfg *c, double T) {
    for (long k = 0; k < 4; k++)
        for (double t = 0.; t < T; t += .25) {
            char words[64];
            BhbMark m;
            memset(&m, 0, sizeof m);
            double value;
            const char *id = bhb_status(c, t, k, words, sizeof words, &value);
            assert(*id && isfinite(value));
            assert(words[0] && strlen(words) <= 26);
            if (!bhb_mark(c, t, k, 1.f, &m)) continue;
            assert(m.count >= 1 && m.count <= 4 && (m.bare || (m.radius > 0.f && m.radius < 1.f)));
            for (int i = 0; i < m.count; i++) assert(strlen(m.lines[i]) < sizeof m.lines[0] - 1);
            BhbCamera cam;
            bhcl_camera(c, t, k, &cam);
            for (int i = 0; i < 3; i++) assert(isfinite(cam.pos[i]));
        }
}

static void collapse(void) {
    for (int type = BHCL_II; type <= BHCL_IC; type++) {
        BhSceneCfg c = cfg(BH_SC_COLLAPSE, type, 0, 0, 0);
        BhcStar a, b;
        bhcl_star(type, 0., &a);
        for (double t = .02; t < BHCL_CYCLE; t += .02) {
            bhcl_star(type, t, &b);
            /* The core only shrinks, the gas only flies out, nothing jumps. */
            assert(b.core <= a.core + 1e-9 && b.radius >= a.radius - 1e-9);
            assert(fabs(b.star - a.star) < .03 && fabs(b.relic - a.relic) < .03);
            assert(fabs(log(b.distance / a.distance)) < .02);
            assert(t < BHCL_BREAKOUT || b.age_s >= a.age_s);
            /* The shock stalls: no net growth between bounce and revival. */
            if (t > BHCL_BOUNCE + 3. && t < BHCL_REVIVE - .5) assert(b.shock > .07 && b.shock < .11);
            a = b;
        }
        assert(a.radius * bhcl_star_rsun(type) > 8e4 && a.age_s > 50. * 86400. && a.relic > .99);
        overlays(&c, BHCL_CYCLE);
        /* The camera moves smoothly while there is a star; how much of the
         * picture the star takes is checked in test_bh_collapse_framing. */
        bhcl_star(type, 0., &a);
        for (double t = .5; t <= 36.; t += .5) {
            bhcl_star(type, t, &b);
            assert(fabs(b.distance - a.distance) < .07);
            a = b;
        }
        /* The guided tour keeps the cut toward the viewer and keeps out too. */
        BhTour tour;
        bha_init(&tour, 1, 0, 0, 1);
        for (double t = 0.; t < BHCL_BREAKOUT; t += .25) {
            BhTourCamera cam;
            BhTourPose base = {.3, .33, 0.}, pose;
            BhSceneFrame frame;
            memset(&frame, 0, sizeof frame);
            bhcl_star(type, t, &a);
            base.dist = a.distance;
            assert(bha_step(&tour, BH_SC_COLLAPSE, t, t, BHCL_CYCLE, &cam));
            bha_resolve(&cam, &c, &frame, 0., 0., 16. / 9., &base, &pose);
            assert(fabs(remainder(pose.az - base.az, 2. * M_PI)) <= BHA_CUT_SWAY + 1e-9);
            assert(pose.dist >= base.dist - 1e-9);
        }
    }
}

static void burst(void) {
    for (int kind = BHCL_LONG; kind <= BHCL_SHORT; kind++)
        for (int view = 0; view < 2; view++) {
            BhSceneCfg c = cfg(BH_SC_GRB, 0, kind, view ? BHCL_AIMED : BHCL_RANDOM_VIEW, 0);
            BhcBurst s, before;
            bhcl_burst(&c, 0., 0, &before);
            double was = 0., peak = 0., rose = -1., top = 0.;
            int falling = 0;
            for (double t = .01; t < BHCL_GRB_CYCLE; t += .01) {
                bhcl_burst(&c, t, 0, &s);
                double light = bhcl_glare(&c, &s);
                /* The picture and the words agree: a miss draws no gamma rays. */
                assert(s.view <= BHCL_JET_DEG || light == 0.);
                /* One swell a cycle: up once, down once, never fast. */
                assert(light >= -1e-9 && light <= 1. + 1e-9 && fabs(light - was) < .01 * .5);
                if (light < was - 1e-9) falling = 1;
                if (falling) assert(light <= was + 1e-9);
                if (light > 0. && rose < 0.) rose = t;
                if (light > peak) { peak = light; top = t; }
                assert(fabs(s.glow - before.glow) < .005 && fabs(s.jet - before.jet) < .02);
                assert(fabs(log(s.distance / before.distance)) < .02);
                if (t > s.out) assert(s.age_s >= before.age_s - 1e-9 && s.head >= before.head - 1e-9);
                /* The camera stays outside the star: from inside, its cut face
                 * fills the screen with one flat haze. */
                if (kind == BHCL_LONG && s.star > .5) assert(s.distance > 1.8 * s.swell);
                was = light; before = s;
            }
            if (view) assert(peak > .5 && top - rose > 2.5);
            overlays(&c, BHCL_GRB_CYCLE);
            /* A burst reads as jets at once: never the core collapse scene's
             * shells, and jets within seconds for a long one. */
            for (double t = 0.; t < BHCL_GRB_CYCLE; t += .25) {
                BhbMark m;
                memset(&m, 0, sizeof m);
                if (bhcl_mark(&c, t, 0, &m))
                    for (int i = 0; i < m.count; i++) assert(!strstr(m.lines[i], "per element"));
            }
            if (kind == BHCL_LONG) {
                bhcl_burst(&c, 7., 0, &s);
                assert(s.jet > .9);
            }
            c.grb_burst = BH_BIRTH_FLASH_OFF;
            bhcl_burst(&c, s.out + 5., 0, &s);
            assert(fabs(bhcl_glare(&c, &s)) < 1e-9);
        }
    /* A long burst is seen from far off: the star small and whole, nothing of
     * its inside, which is the birth scene's to show. */
    {
        BhSceneCfg c = cfg(BH_SC_GRB, 0, BHCL_LONG, BHCL_RANDOM_VIEW, 0);
        for (double t = 4.; t <= 24.; t += .1) {
            BhcBurst s;
            bhcl_burst(&c, t, 0, &s);
            assert(s.star > .99 && s.open == 0. && s.core == 0. && s.infall == 0. && s.hole == 0.);
            assert(s.distance > 9.);
        }
    }
    /* The words say which kind of burst this is, and never "collapsar", which
     * reads as the core collapse scene. A long burst's supernova is named when
     * it is at its brightest, about 13 days on; a short one has none. */
    for (int kind = BHCL_LONG; kind <= BHCL_SHORT; kind++) {
        BhSceneCfg c = cfg(BH_SC_GRB, 0, kind, BHCL_AIMED, 0);
        int named = 0;
        for (double t = 0.; t < BHCL_GRB_CYCLE; t += .1) {
            char words[64];
            BhcBurst s;
            BhbMark m;
            memset(&m, 0, sizeof m);
            double value;
            const char *id = bhb_status(&c, t, 0, words, sizeof words, &value);
            assert(*id && isfinite(value));
            bhcl_burst(&c, t, 0, &s);
            assert(!strstr(words, "collapsar"));
            if (t < 2.) assert(strstr(words, kind == BHCL_LONG ? "long burst" : "short burst"));
            if (strstr(words, "supernova")) { named = 1; assert(s.age_s > 4. * 86400. && s.age_s < 30. * 86400.); }
            if (bhcl_mark(&c, t, 0, &m) && !strcmp(m.lines[0], "NOW SEEN FROM THE SIDE")) assert(s.angle - s.view > 24.);
        }
        assert(named == (kind == BHCL_LONG));
    }
    /* Gamma rays 1.7 s after the merger (Abbott et al. 2017). */
    BhSceneCfg real = cfg(BH_SC_GRB, 0, BHCL_SHORT, BHCL_RANDOM_VIEW, BHCL_EVENT_170817A);
    assert(fabs(bhcl_view_angle(&real, 0) - 20.) < 1e-9);
    /* The one off-axis burst that did send us gamma rays keeps a faint signal. */
    double faint = 0.;
    for (double t = .0; t < BHCL_GRB_CYCLE; t += .05) {
        BhcBurst s;
        bhcl_burst(&real, t, 0, &s);
        if (bhcl_glare(&real, &s) > faint) faint = bhcl_glare(&real, &s);
    }
    assert(faint > 0. && faint < .2);
    overlays(&real, BHCL_GRB_CYCLE);
    BhSceneCfg boat = cfg(BH_SC_GRB, 0, BHCL_LONG, BHCL_AIMED, BHCL_EVENT_221009A);
    assert(bhcl_view_angle(&boat, 0) < .8);
    overlays(&boat, BHCL_GRB_CYCLE);
}

/* Directions spread evenly over the sky: P(angle < a) = 1 - cos a for either
 * of two opposite jets. */
static void directions(void) {
    enum { N = 200000 };
    long under10 = 0, under30 = 0, under60 = 0, hit = 0;
    BhSceneCfg c = cfg(BH_SC_GRB, 0, BHCL_SHORT, BHCL_RANDOM_VIEW, 0);
    for (long k = 0; k < N; k++) {
        double a = bhcl_view_angle(&c, k);
        assert(a >= 0. && a <= 90.);
        under10 += a < 10.; under30 += a < 30.; under60 += a < 60.; hit += a < BHCL_JET_DEG;
    }
    assert(fabs((double)under10 / N - .01519) < .0015);
    assert(fabs((double)under30 / N - .13397) < .004);
    assert(fabs((double)under60 / N - .5) < .006);
    assert(fabs((double)hit / N - .00548) < .001);
    assert(bhcl_view_angle(&c, 7) == bhcl_view_angle(&c, 7));
    /* Farther off the axis is always fainter. */
    double last = bhcl_dimming(0.);
    for (double a = 1.; a <= 90.; a += 1.) { double d = bhcl_dimming(a); assert(d <= last + 1e-9); last = d; }
}

/* All kinds appear, and the choice holds for a seed. */
static void picks(void) {
    int type[4] = {0}, kind[3] = {0};
    for (uint32_t s = 1; s < 400; s++) {
        int a = bhcl_pick_type(BHCL_AUTO, s), b = bhcl_pick_kind(BHCL_AUTO, s);
        assert(a >= BHCL_II && a <= BHCL_IC && b == BHCL_LONG);
        assert(a == bhcl_pick_type(BHCL_AUTO, s));
        type[a]++; kind[b]++;
    }
    assert(type[1] > 40 && type[2] > 40 && type[3] > 40 && kind[BHCL_LONG] == 399);
    assert(bhcl_pick_kind(BHCL_SHORT, 7) == BHCL_SHORT);
}

/* A long burst has one flash, a fast rise and only a fall after its peak; a
 * short one (the neutron stars' merger) has none; reduced flashing keeps it low
 * and slow. */
/* The long burst is watched from inside its jet, all the way through: the
 * camera and the angle the readout gives, whatever the view option. */
static void check_down_the_jet(void) {
    for (int view = 0; view < 2; ++view)
        for (uint32_t seed = 1; seed < 40; ++seed)
            for (long k = 0; k < 4; ++k)
                for (double t = 0.; t < BH_SC_CYCLE[BH_SC_GRB]; t += .5) {
                    BhSceneCfg c = cfg(BH_SC_GRB, 0, BHCL_LONG, view ? BHCL_AIMED : BHCL_RANDOM_VIEW, 0);
                    c.seed = seed;
                    c.grb_steady = 1; /* beside the birth */
                    BhcBurst s;
                    bhcl_burst(&c, t, k, &s);
                    assert(s.view <= BHCL_JET_DEG && s.angle <= BHCL_JET_DEG && s.inside == 1.);
                }
    /* Alone it is seen from the side first, and from inside the jet when the
     * gamma rays reach us. */
    {
        BhSceneCfg c = cfg(BH_SC_GRB, 0, BHCL_LONG, BHCL_RANDOM_VIEW, 0);
        BhcBurst s;
        bhcl_burst(&c, 0., 0, &s);
        assert(s.angle > 45.);
        bhcl_burst(&c, s.out + 1., 0, &s);
        assert(s.angle <= BHCL_JET_DEG && s.inside == 1.);
    }
    /* A tour leaves the camera there too: within the jet's half angle of its
     * axis, the pole. */
    for (int kind = 0; kind <= BHCL_LONG; ++kind) {
        BhSceneCfg c = cfg(BH_SC_GRB, 0, kind, BHCL_RANDOM_VIEW, 0);
        BhTour tour;
        bha_init(&tour, 1, 0, 0, 1);
        for (double t = 0.; t < 4. * BHCL_GRB_CYCLE; t += .25) {
            BhTourCamera cam;
            BhcBurst s;
            BhSceneFrame frame;
            memset(&frame, 0, sizeof frame);
            bhcl_burst(&c, fmod(t, BHCL_GRB_CYCLE), 0, &s);
            BhTourPose base = {.3, M_PI / 2. - s.angle * M_PI / 180., s.distance}, pose;
            assert(bha_step(&tour, BH_SC_GRB, t, t, BHCL_GRB_CYCLE, &cam));
            /* The same for a view that aims elsewhere, and for a drag. */
            if ((int)(t * 4.) & 1) { cam.keep_el = 0.; cam.el = .1; cam.off = 1.; }
            bha_resolve(&cam, &c, &frame, 0., 0., 16. / 9., &base, &pose);
            if (kind == BHCL_SHORT) continue;
            assert(fabs(pose.el - base.el) < 1e-9);
        }
    }
}

static void check_flashes(void) {
    for (int kind = BHCL_LONG; kind <= BHCL_SHORT; ++kind)
        for (int calm = 0; calm < 2; ++calm) {
            BhSceneCfg c = {.scene = BH_SC_GRB, .grb_kind = kind, .grb_view = BHCL_AIMED,
                            .grb_burst = calm ? BH_BIRTH_FLASH_OFF : BH_BIRTH_FLASH_LOW};
            double peak = 0., last = 0., step = 1. / 60.;
            int falls = 0;
            BhcBurst s;
            for (double t = 0; t < 60.; t += step) {
                bhcl_burst(&c, t, 0, &s);
                s.inside = 1.; /* a viewer in the jet all along */
                double now = bhcl_flash(&c, &s);
                assert(now >= 0. && now <= 1. && now - last < (calm ? .01 : .2));
                if (now < last - 1e-12) falls = 1;
                else if (now > last + 1e-12) assert(!falls); /* one pulse, no second */
                if (now > peak) peak = now;
                last = now;
            }
            if (kind == BHCL_SHORT) { assert(peak == 0.); continue; }
            assert(calm ? peak > .1 && peak < .2 : peak > .9);
            bhcl_burst(&c, 60., 0, &s);
            s.t = s.out + .25;
            s.inside = 1.;
            double aimed = bhcl_flash(&c, &s);
            s.inside = 0.;
            assert(bhcl_flash(&c, &s) < .5 * aimed);
        }
}

int main(void) {
    check_down_the_jet();
    check_flashes();
    collapse(); burst(); directions(); picks();
    puts("ok");
    return 0;
}
