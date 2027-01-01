/* SPDX-License-Identifier: Apache-2.0 */
/* The engine choice (src/bh_engine.h) under simulated frame times and
 * temperatures: when it leaves the ray marcher, how long it stays away, and
 * that it does not flap. */
#include "bh_engine.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

/* Ray march for seconds at one frame time; returns the time of a switch or -1. */
static double march(BhEngine *e, double *now, double seconds, double frame_ms, int at_floor)
{
    for (double end = *now + seconds; *now < end; *now += frame_ms / 1000.)
        if (bh_engine_frame(e, *now, frame_ms, at_floor, 0)) return *now;
    return -1.;
}

/* Draw cells for seconds, asking once a second; returns the time of a return or -1. */
static double cells(BhEngine *e, double *now, double seconds, BhHeat level, int boundary)
{
    for (double end = *now + seconds; *now < end; *now += 1.)
        if (bh_engine_return(e, *now, level, boundary)) return *now;
    return -1.;
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

/* The engine of the next scene: the state goes through the saved line. */
static BhEngine next_scene(const BhEngine *e, double now, BhEngineMode mode, BhHeat level)
{
    char line[64];
    BhEngine carried, n;
    bh_engine_save(e, now, line, sizeof line);
    if (!bh_engine_load(&carried, line)) { memset(&n, 0, sizeof n); n.voxel = -1; return n; }
    bh_engine_start(&n, mode, &carried, 1., level, 0, 0.);
    n.capable = e->capable;
    return n;
}

/* The engines take turns on a fast system, only between scenes. */
static int test_alternate(void)
{
    static const double held[] = {16.7, 25., 33.4}; /* 60, 40 and a paced 30 frames a second */
    CHECK(bh_engine_mode("alternate") == BHE_ALTERNATE && bh_engine_mode("auto") == BHE_AUTO);
    for (int i = 0; i < 3; i++) {
        BhEngine e;
        double t = 0.;
        bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, t);
        e.capable = 1;
        CHECK(!e.voxel);
        for (int turn = 0; turn < 4; turn++) {
            t = 0.;
            CHECK(march(&e, &t, 20., held[i], 1) < 0. && !e.voxel && bh_engine_fast(&e));
            e = next_scene(&e, t, BHE_AUTO, BHT_NOMINAL);
            CHECK(e.voxel == 1 && e.why == BHE_WHY_TURN);
            t = 0.; /* never inside a scene, whether or not it ends */
            CHECK(cells(&e, &t, 4000., BHT_NOMINAL, 0) < 0. && cells(&e, &t, 4000., BHT_NOMINAL, -1) < 0.);
            e = next_scene(&e, t, BHE_AUTO, BHT_NOMINAL);
            CHECK(!e.voxel);
        }
    }
    BhEngine e, n;
    double t = 0.;
    /* A slow or a low-rated GPU keeps the old order. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, t);
    e.capable = 1;
    march(&e, &t, 20., 45., 0);
    CHECK(!bh_engine_fast(&e) && !next_scene(&e, t, BHE_AUTO, BHT_NOMINAL).voxel);
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, t = 0.);
    march(&e, &t, 20., 16., 0);
    CHECK(!bh_engine_fast(&e) && !next_scene(&e, t, BHE_AUTO, BHT_NOMINAL).voxel);
    /* The setting alternate does not ask for speed. One named engine always wins. */
    CHECK(next_scene(&e, t, BHE_ALTERNATE, BHT_NOMINAL).voxel == 1);
    e.capable = 1;
    CHECK(!next_scene(&e, t, BHE_RAYMARCH, BHT_NOMINAL).voxel);
    n = next_scene(&e, t, BHE_VOXEL, BHT_NOMINAL);
    CHECK(n.voxel == 1 && n.why == BHE_WHY_SETTING);
    CHECK(next_scene(&n, 5., BHE_VOXEL, BHT_NOMINAL).voxel == 1);
    /* One heavy scene does not end the turns of a fast system. */
    n = next_scene(&e, t, BHE_AUTO, BHT_NOMINAL);
    n = next_scene(&n, 300., BHE_AUTO, BHT_NOMINAL);
    n.capable = 1; t = 0.;
    march(&n, &t, 20., 45., 0);
    CHECK(!n.voxel && next_scene(&n, t, BHE_AUTO, BHT_NOMINAL).voxel == 1);
    /* A hot system stays on the cells, and heat ends the turns. */
    n = next_scene(&e, 20., BHE_AUTO, BHT_NOMINAL);
    CHECK(n.voxel == 1 && next_scene(&n, 20., BHE_AUTO, BHT_HOT).voxel == 1);
    CHECK(bh_engine_frame(&n, 30., 0., 0, 1) && n.why == BHE_WHY_HEAT && !bh_engine_fast(&n));
    CHECK(next_scene(&n, 40., BHE_AUTO, BHT_NOMINAL).voxel == 1); /* inside the dwell */
    /* A return after heat ray marches next, without taking a turn. */
    n.voxel = 0; n.why = BHE_WHY_COOL;
    CHECK(!next_scene(&n, 400., BHE_AUTO, BHT_NOMINAL).voxel);
    /* Lines of older versions still load. */
    CHECK(bh_engine_load(&n, "0 0 0 12 0 0") && !n.ray && !n.fast);
    CHECK(!bh_engine_load(&n, "0 0 0 12 0 0 4"));
    return 0;
}

/* Auto on a GPU that always gets the cells: no turns, no return, no switch. */
static int test_cells_gpu(void)
{
    CHECK(bh_engine_mode_for(BHE_AUTO, 0) == BHE_AUTO_CELLS);
    CHECK(bh_engine_mode_for(BHE_AUTO, 1) == BHE_RAYMARCH);
    for (int i = 0; i < 4; i++) { /* a named engine wins over both */
        CHECK(bh_engine_mode_for(BHE_RAYMARCH, i & 1) == BHE_RAYMARCH);
        CHECK(bh_engine_mode_for(BHE_ALTERNATE, i & 1) == BHE_ALTERNATE);
        CHECK(bh_engine_mode_for(BHE_VOXEL, i & 1) == BHE_VOXEL);
    }
    CHECK(!strcmp(bh_engine_mode_name(BHE_AUTO_CELLS), "auto") && !strcmp(bh_engine_why(BHE_WHY_GPU), "default"));
    BhEngine e, n;
    double t = 0.;
    bh_engine_start(&e, BHE_AUTO_CELLS, NULL, 0., BHT_NOMINAL, 0, t);
    e.capable = 1;
    for (int scene = 0; scene < 4; scene++) {
        CHECK(e.voxel == 1 && e.why == BHE_WHY_GPU);
        t = 0.;
        CHECK(cells(&e, &t, 4000., BHT_NOMINAL, 0) < 0. && cells(&e, &t, 4000., BHT_NOMINAL, 1) < 0. &&
              cells(&e, &t, 4000., BHT_NOMINAL, -1) < 0.);
        CHECK(!bh_engine_frame(&e, t, 100., 1, 0) && !bh_engine_frame(&e, t, 0., 0, 1) && !bh_engine_cells(&e, t, 100.));
        e = next_scene(&e, t, BHE_AUTO_CELLS, BHT_NOMINAL);
    }
    /* A state left by a turn or a ray-marched scene does not matter. */
    bh_engine_start(&n, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, t = 0.);
    n.capable = 1;
    march(&n, &t, 20., 16., 0);
    CHECK(next_scene(&n, t, BHE_AUTO_CELLS, BHT_NOMINAL).why == BHE_WHY_GPU);
    /* The engine is named, or another GPU takes over: nothing is carried. */
    CHECK(!next_scene(&e, 5., BHE_RAYMARCH, BHT_HOT).voxel);
    CHECK(!next_scene(&e, 5., BHE_ALTERNATE, BHT_NOMINAL).voxel);
    CHECK(!next_scene(&e, 5., BHE_AUTO, BHT_NOMINAL).voxel);
    CHECK(next_scene(&e, 5., BHE_VOXEL, BHT_NOMINAL).why == BHE_WHY_SETTING);
    return 0;
}

/* The cells have to be faster than the ray marcher they replaced. */
static int test_gain(void)
{
    BhEngine e;
    double t = 0.;
    /* Scene 3: 60 ms ray marched at the floor, then 58 ms on the cells. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, t);
    e.scene = 3;
    int switched = 0;
    for (; t < 30. && !switched; t += .06) switched = bh_engine_frame(&e, t, 60., 1, 0);
    CHECK(switched && e.voxel && e.why == BHE_WHY_SLOW && e.ray_ms > 55.);
    CHECK(!bh_engine_return(&e, t, BHT_NOMINAL, 0));
    int judged = 0;
    double at = t;
    for (; t < at + 40. && !judged; t += .058) judged = bh_engine_cells(&e, t, 58.);
    CHECK(judged && t - at >= BHE_GAIN_AFTER && t - at < BHE_GAIN_AFTER + 1.);
    CHECK(!bh_engine_gains(&e) && e.no_gain == 1u << 3);
    CHECK(bh_engine_return(&e, t, BHT_HOT, 0)); /* back at once, dwell or not */
    /* The next process, same scene: slow again, but no switch. */
    char line[64];
    bh_engine_save(&e, t, line, sizeof line);
    BhEngine carried, n;
    CHECK(bh_engine_load(&carried, line) && carried.no_gain == 1u << 3);
    carried.voxel = 0;
    bh_engine_start(&n, BHE_AUTO, &carried, 0., BHT_NOMINAL, 0, 0.);
    n.scene = 3;
    for (t = 0.; t < 60.; t += .06) CHECK(!bh_engine_frame(&n, t, 60., 1, 0));
    /* Another scene still may switch, and cells at 16 ms keep it. */
    bh_engine_start(&n, BHE_AUTO, &carried, 0., BHT_NOMINAL, 0, 0.);
    n.scene = 5;
    switched = 0;
    for (t = 0.; t < 30. && !switched; t += .06) switched = bh_engine_frame(&n, t, 60., 1, 0);
    CHECK(switched);
    for (at = t; t < at + 60.; t += .016) CHECK(!bh_engine_cells(&n, t, 16.));
    CHECK(bh_engine_gains(&n) && n.no_gain == 1u << 3);
    /* A heat switch is never judged by frame time. */
    bh_engine_start(&n, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, 0.);
    CHECK(bh_engine_frame(&n, 1., 0., 0, 1));
    for (t = 1.; t < 60.; t += .1) CHECK(!bh_engine_cells(&n, t, 100.));
    /* The line older builds wrote (four fields) still loads. */
    CHECK(bh_engine_load(&carried, "1 3 2 40") && carried.voxel && carried.strikes == 2 && !carried.no_gain);
    return 0;
}

static int test_pacing_and_heat(void)
{
    BhEngine e, carried;
    char line[64];
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, 0.);
    for (int i = 0; i < 300; ++i)
        CHECK(!bh_engine_paced_frame(&e, i / 20., 50., 1, 0, 0));
    CHECK(!bh_engine_paced_frame(&e, 15., 100., 1, 66666667, 1));
    CHECK(!bh_engine_paced_frame(&e, 16., 100., 1, 66666667, 0));
    CHECK(bh_engine_paced_frame(&e, 24., 100., 1, 66666667, 0));
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, 0.);
    for (int i = 0; i < 300; ++i)
        CHECK(!bh_engine_paced_frame(&e, i / 15., 66.67, 1, 66666667, 0));
    CHECK(!bh_engine_paced_frame(&e, 20., 66.67, 1, 33333333, 1));
    CHECK(!bh_engine_paced_frame(&e, 21., 80., 1, 33333333, 0));
    CHECK(!bh_engine_paced_frame(&e, 28., 80., 1, 33333333, 0));
    CHECK(bh_engine_paced_frame(&e, 29., 80., 1, 33333333, 0));
    CHECK(e.why == BHE_WHY_SLOW);
    CHECK(bh_engine_frame(&e, 45., 0., 0, 1));
    CHECK(!bh_engine_frame(&e, 46., 0., 0, 1) && e.since == 45.);
    CHECK(!bh_engine_cells(&e, 60., 100.) && !e.no_gain);
    CHECK(!bh_engine_return(&e, 200., BHT_HOT, 1));
    CHECK(!bh_engine_return(&e, 300., BHT_UNKNOWN, 1));
    CHECK(!bh_engine_return(&e, 301., BHT_NOMINAL, 1));
    bh_engine_save(&e, 321., line, sizeof line);
    CHECK(bh_engine_load(&carried, line));
    bh_engine_start(&e, BHE_AUTO, &carried, 100., BHT_NOMINAL, 0, 0.);
    CHECK(e.voxel && e.why == BHE_WHY_HEAT);
    CHECK(!bh_engine_return(&e, 39., BHT_NOMINAL, 1));
    CHECK(bh_engine_return(&e, 40., BHT_NOMINAL, 1));
    /* A model known to run hot keeps the cells, carried state or not. */
    bh_engine_start(&e, BHE_AUTO, &carried, 100., BHT_NOMINAL, 1, 0.);
    CHECK(e.voxel && !bh_engine_return(&e, 1000., BHT_NOMINAL, 1));
    CHECK(!bh_engine_return(&e, 2000., BHT_NOMINAL, -1));
    bh_engine_start(&e, BHE_AUTO, &carried, 0., BHT_UNKNOWN, 0, 0.);
    CHECK(e.voxel && !bh_engine_return(&e, 90., BHT_UNKNOWN, 1));
    CHECK(!bh_engine_return(&e, 91., BHT_NOMINAL, 1));
    CHECK(!bh_engine_return(&e, 150., BHT_NOMINAL, 1));
    CHECK(bh_engine_return(&e, 151., BHT_NOMINAL, 1));
    CHECK(bh_engine_load(&carried, "0 5 1 0 8 60"));
    bh_engine_start(&e, BHE_AUTO, &carried, 0., BHT_NOMINAL, 1, 0.);
    CHECK(e.voxel && e.why == BHE_WHY_HEAT && e.no_gain == 8);
    bh_engine_start(&e, BHE_AUTO, &carried, 0., BHT_NOMINAL, 0, 0.);
    CHECK(!e.voxel && e.no_gain == 8);
    CHECK(!bh_engine_load(&carried, "nonsense"));
    CHECK(!bh_engine_load(&carried, "1 2 0 inf"));
    CHECK(!bh_engine_load(&carried, "1 2 0 5 0 61"));
    return 0;
}

/* The ray marcher is being built beside the saver: cells now, no return in
 * this process, and the next process decides afresh. */
static void test_waiting_for_the_build(void)
{
    BhEngine e, loaded, next;
    char line[64];
    bh_engine_start(&e, BHE_RAYMARCH, NULL, 0., BHT_NOMINAL, 0, 100.);
    bh_engine_wait_ray(&e, 101.);
    assert(e.voxel && e.why == BHE_WHY_WAIT && bh_engine_has_no_ray(&e));
    assert(!bh_engine_return(&e, 10000., BHT_NOMINAL, 1));
    assert(!bh_engine_frame(&e, 10000., 16., 0, 1));
    bh_engine_save(&e, 102., line, sizeof line);
    assert(bh_engine_load(&loaded, line));
    bh_engine_start(&next, BHE_RAYMARCH, &loaded, 1., BHT_NOMINAL, 0, 200.);
    assert(!next.voxel);
    bh_engine_start(&next, BHE_AUTO, &loaded, 1., BHT_NOMINAL, 0, 200.);
    assert(!next.voxel);
}

int main(void)
{
    test_waiting_for_the_build();
    if (test_alternate()) return 1;
    if (test_cells_gpu()) return 1;
    CHECK(test_pacing_and_heat() == 0);
    CHECK(test_gain() == 0);
    BhEngine e;
    double now = 100.;

    assert(bh_engine_mode("auto") == BHE_AUTO && bh_engine_mode("raymarch") == BHE_RAYMARCH);
    assert(bh_engine_mode("voxel") == BHE_VOXEL && bh_engine_mode(NULL) == BHE_AUTO);

    /* The voxel setting is the cells, and nothing moves it. */
    bh_engine_start(&e, BHE_VOXEL, NULL, 0., BHT_NOMINAL, 0, now);
    assert(e.voxel && e.why == BHE_WHY_SETTING);
    assert(cells(&e, &now, 5000., BHT_NOMINAL, 1) < 0.);
    assert(!bh_engine_frame(&e, now, 500., 1, 1));

    /* Auto, a fast machine: 60 and 30 frames a second never switch. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
    assert(!e.voxel);
    assert(march(&e, &now, 600., 16.7, 1) < 0.);
    assert(march(&e, &now, 600., 33.3, 1) < 0.);

    /* Slow, but the quality controller still has room: its job, not ours. */
    assert(march(&e, &now, 120., 90., 0) < 0.);

    /* One stall of a quarter second, then fast again: no switch. */
    assert(!bh_engine_frame(&e, now, 250., 1, 0));
    now += .25;
    assert(march(&e, &now, 30., 16.7, 1) < 0.);
    /* A stall every second on a fast scene: still no switch. */
    for (int i = 0; i < 60; ++i) {
        assert(!bh_engine_frame(&e, now, 250., 1, 0));
        now += .25;
        assert(march(&e, &now, 1., 16.7, 1) < 0.);
    }

    /* 12 frames a second at the floor: a switch after the slow run, not before. */
    double from = now, at = march(&e, &now, 60., 83., 1);
    assert(at > 0. && at - from >= BHE_SLOW_FOR && at - from < BHE_SLOW_FOR + 6.);
    assert(e.voxel && e.why == BHE_WHY_SLOW && e.strikes == 1);
    /* On the cells nothing switches again. */
    assert(!bh_engine_frame(&e, now, 500., 1, 0));

    /* No return inside the dwell, at a scene change or not. */
    from = now;
    assert(cells(&e, &now, BHE_DWELL - 2., BHT_NOMINAL, 1) < 0.);
    /* No return in the middle of a scene that will change. */
    assert(cells(&e, &now, 2000., BHT_NOMINAL, 0) < 0.);
    /* At the scene change, and cool: back. */
    assert(bh_engine_return(&e, now, BHT_NOMINAL, 1));

    /* The next process carries the strike. It fails again: the dwell doubles. */
    char line[64];
    BhEngine carried;
    e.voxel = 0; e.why = BHE_WHY_COOL; e.since = now;
    bh_engine_save(&e, now, line, sizeof line);
    assert(bh_engine_load(&carried, line) && !carried.voxel && carried.strikes == 1);
    bh_engine_start(&e, BHE_AUTO, &carried, 1., BHT_NOMINAL, 0, now);
    assert(!e.voxel && e.strikes == 1);
    assert(march(&e, &now, 60., 100., 1) > 0. && e.strikes == 2);
    assert(bh_engine_dwell(&e) == 2. * BHE_DWELL);
    assert(cells(&e, &now, 2. * BHE_DWELL - 2., BHT_NOMINAL, 1) < 0.);
    assert(bh_engine_return(&e, now + 3., BHT_NOMINAL, 1));
    /* The dwell is bounded however often it fails. */
    e.strikes = 40;
    assert(bh_engine_dwell(&e) == BHE_DWELL_MAX);

    /* A switch saved in mid dwell holds in the next process, then expires. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
    assert(march(&e, &now, 60., 100., 1) > 0.);
    now += 30.;
    bh_engine_save(&e, now, line, sizeof line);
    assert(bh_engine_load(&carried, line) && carried.voxel && carried.since == 30.);
    bh_engine_start(&e, BHE_AUTO, &carried, 10., BHT_NOMINAL, 0, now);
    assert(e.voxel && e.why == BHE_WHY_HELD);
    bh_engine_start(&e, BHE_AUTO, &carried, BHE_DWELL, BHT_NOMINAL, 0, now);
    assert(!e.voxel && e.why == BHE_WHY_COOL && e.strikes == 1);
    /* Ten good minutes forgive the strike. */
    assert(march(&e, &now, BHE_FORGIVE + 5., 16.7, 1) < 0. && e.strikes == 0);

    /* Heat: the thermal control asks, auto switches at once. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
    assert(bh_engine_frame(&e, now, 16.7, 0, 1) && e.voxel && e.why == BHE_WHY_HEAT);
    assert(e.strikes == 0);
    /* Still hot or warm: no return however long, scene change or not. */
    assert(cells(&e, &now, 3000., BHT_HOT, 1) < 0.);
    assert(cells(&e, &now, 3000., BHT_WARM, 1) < 0.);
    /* Cool, but not for long enough yet. */
    from = now;
    at = cells(&e, &now, 600., BHT_NOMINAL, 1);
    assert(at > 0. && at - from >= BHE_COOL_FOR - 1.);
    /* A warm reading in the cool run starts the wait again. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
    assert(bh_engine_frame(&e, now, 16.7, 0, 1));
    now += BHE_DWELL + 1.;
    assert(cells(&e, &now, BHE_COOL_FOR - 5., BHT_NOMINAL, 1) < 0.);
    assert(!bh_engine_return(&e, now, BHT_WARM, 1));
    now += 1.;
    assert(cells(&e, &now, BHE_COOL_FOR - 5., BHT_NOMINAL, 1) < 0.);
    assert(cells(&e, &now, 20., BHT_NOMINAL, 1) > 0.);

    /* A temperature that wanders around the limit: the dwell bounds the
     * switches to one per two minutes at the very most. */
    {
        int switches = 0;
        double start = now;
        bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
        for (; now < start + 3600.; now += 1.) {
            BhHeat level = ((long)now / 20) % 2 ? BHT_HOT : BHT_NOMINAL;
            if (!e.voxel) switches += bh_engine_frame(&e, now, 16.7, 0, level == BHT_HOT);
            else if (bh_engine_return(&e, now, level, 1)) {
                e.voxel = 0; e.why = BHE_WHY_COOL; e.since = now;
            }
        }
        assert(switches == 1); /* never cool for a minute: it stays on the cells */
    }

    /* A scene that never changes waits three dwells, then returns in place. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 0, now);
    assert(bh_engine_frame(&e, now, 16.7, 0, 1));
    from = now;
    at = cells(&e, &now, 5000., BHT_NOMINAL, -1);
    assert(at > 0. && at - from >= BHE_PINNED_FACTOR * BHE_DWELL - 1.);

    /* Raymarch: never for frame rate, still for heat. */
    bh_engine_start(&e, BHE_RAYMARCH, NULL, 0., BHT_NOMINAL, 0, now);
    assert(march(&e, &now, 600., 400., 1) < 0. && !e.voxel);
    assert(bh_engine_frame(&e, now, 400., 1, 1) && e.why == BHE_WHY_HEAT);
    assert(cells(&e, &now, 600., BHT_HOT, 1) < 0.);
    assert(cells(&e, &now, 600., BHT_NOMINAL, 1) > 0.);
    /* Raymarch does not inherit a frame-rate switch, and does inherit heat. */
    assert(bh_engine_load(&carried, "1 3 2 5"));
    bh_engine_start(&e, BHE_RAYMARCH, &carried, 1., BHT_NOMINAL, 0, now);
    assert(!e.voxel);
    assert(bh_engine_load(&carried, "1 2 0 5"));
    bh_engine_start(&e, BHE_RAYMARCH, &carried, 1., BHT_NOMINAL, 0, now);
    assert(e.voxel && e.why == BHE_WHY_HEAT);
    /* Heat carried into a hot machine holds past the dwell; into a cool one it ends. */
    bh_engine_start(&e, BHE_AUTO, &carried, 5000., BHT_HOT, 0, now);
    assert(e.voxel);
    bh_engine_start(&e, BHE_AUTO, &carried, 5000., BHT_NOMINAL, 0, now);
    assert(!e.voxel);

    /* A model known to run hot starts on the cells under auto only. */
    bh_engine_start(&e, BHE_AUTO, NULL, 0., BHT_NOMINAL, 1, now);
    assert(e.voxel && e.why == BHE_WHY_HEAT);
    bh_engine_start(&e, BHE_RAYMARCH, NULL, 0., BHT_NOMINAL, 1, now);
    assert(!e.voxel);

    /* The saved line: an empty one is the old heat mark; nonsense is refused. */
    assert(bh_engine_load(&carried, "") && carried.voxel && carried.why == BHE_WHY_HEAT);
    assert(!bh_engine_load(&carried, NULL));
    assert(!bh_engine_load(&carried, "1 99 0 5") && !bh_engine_load(&carried, "1 2 -1 5"));
    assert(!bh_engine_load(&carried, "1 2") && !bh_engine_load(&carried, "1 2 0 -4"));
    assert(bh_engine_load(&carried, "1 3 99 7") && carried.strikes == BHE_STRIKES_MAX);

    /* No ray marcher in this session: the cells stay, whatever the mode, the
     * heat or the scene, and the setting is kept. */
    static const BhEngineMode modes[] = {BHE_AUTO, BHE_RAYMARCH, BHE_ALTERNATE};
    for (int i = 0; i < 3; ++i) {
        char line[64];
        bh_engine_start(&e, modes[i], NULL, 0., BHT_NOMINAL, 0, now);
        assert(!e.voxel);
        bh_engine_no_ray(&e, now);
        assert(e.voxel && e.mode == modes[i] && e.why == BHE_WHY_BUILD);
        assert(!bh_engine_frame(&e, now + 1., 400., 1, 1) && e.why == BHE_WHY_BUILD);
        for (double t = now; t < now + 10000.; t += 100.)
            assert(!bh_engine_return(&e, t, BHT_NOMINAL, i - 1));
        /* The next scene starts on the cells, without another build. */
        bh_engine_save(&e, now + 50., line, sizeof line);
        assert(bh_engine_load(&carried, line) && carried.voxel && carried.why == BHE_WHY_BUILD);
        bh_engine_start(&e, modes[i], &carried, 10., BHT_NOMINAL, 0, now);
        assert(e.voxel && e.why == BHE_WHY_BUILD && now - e.since > 59. && now - e.since < 61.);
    }
    /* A new session, with nothing carried, tries the ray marcher again. */
    bh_engine_start(&e, BHE_RAYMARCH, NULL, 0., BHT_NOMINAL, 0, now);
    assert(!e.voxel);
    /* A named voxel engine stays named. */
    bh_engine_start(&e, BHE_VOXEL, &carried, 10., BHT_NOMINAL, 0, now);
    assert(e.voxel && e.why == BHE_WHY_SETTING);

    puts("bh-engine: ok");
    return 0;
}
