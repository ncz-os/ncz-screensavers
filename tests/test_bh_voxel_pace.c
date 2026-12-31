/* SPDX-License-Identifier: Apache-2.0 */
/* The controller of the cell renderer against simulated GPUs. */
#include "bh_voxel_pace.h"
#include <math.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

/* A GPU: milliseconds for all the cells, for the full picture, and a fixed
 * part; a 60 Hz display that shows a frame at its next refresh. */
typedef struct { double cells, pixels, fixed; int timer; double least; } Gpu;

static double work(const Gpu *g, const BvPace *p)
{
    double s = bv_pace_scale(p, 1920, 1080);
    return g->fixed + g->cells * bv_pace_cells(p) + g->pixels * s * s;
}
static int run(BvPace *p, const Gpu *g, int frames, int *changes)
{
    int late = 0;
    *changes = 0;
    for (int i = 0; i < frames; ++i) {
        double ms = work(g, p), due = 1000. / bv_pace_fps(p), shown = ceil(ms / (1000. / 60.) - 1e-9) * (1000. / 60.);
        if (shown < due) shown = due;
        if (shown < g->least) shown = g->least;
        late += shown > 1.3 * due;
        *changes += bv_pace_frame(p, shown, g->timer ? ms : -1.);
    }
    return late;
}

int main(void)
{
    BvPace p;
    int changes;

    /* A strong GPU keeps everything and never moves. */
    Gpu strong = {4., 2., .5, 1, 0.};
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 2);
    CHECK(run(&p, &strong, 3000, &changes) == 0 && !changes);
    CHECK(bv_pace_fps(&p) == 60 && bv_pace_cells(&p) == 1.f && bv_pace_scale(&p, 1920, 1080) == 1.f);

    /* One that is a little too slow gives up cells, holds 60 and rests. */
    Gpu middle = {18., 3., 1., 1, 0.};
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 1);
    run(&p, &middle, 3000, &changes);
    CHECK(run(&p, &middle, 6000, &changes) == 0);
    CHECK(changes == 0 && bv_pace_fps(&p) == 60);
    CHECK(bv_pace_cells(&p) > .3f && bv_pace_cells(&p) < 1.f);

    /* A weak one settles at a steady 30 with a better picture than 60 leaves. */
    for (int timer = 0; timer < 2; ++timer) {
        Gpu weak = {60., 9., 2., timer, 0.};
        bv_pace_init(&p, BVQ_AUTO, 0, 0, 0);
        run(&p, &weak, 6000, &changes);
        CHECK(bv_pace_fps(&p) == 30);
        int late = run(&p, &weak, 6000, &changes);
        CHECK(late < 6000 / 50);
        CHECK(work(&weak, &p) <= 1000. / 30.);
        CHECK(bv_pace_cells(&p) > .2f);
        /* asked for 60 it gives what it can and does not swing */
        bv_pace_init(&p, BVQ_AUTO, 60, 0, 0);
        run(&p, &weak, 6000, &changes);
        CHECK(bv_pace_fps(&p) == 60);
        run(&p, &weak, 6000, &changes);
        CHECK(changes <= 40);
    }

    /* Fixed settings stay fixed, whatever the load. */
    Gpu slow = {90., 20., 2., 1, 0.};
    bv_pace_init(&p, BVQ_HIGH, 30, 100, 0);
    run(&p, &slow, 6000, &changes);
    CHECK(!changes && bv_pace_cells(&p) == 1.f && bv_pace_scale(&p, 1920, 1080) == 1.f && bv_pace_fps(&p) == 30);
    bv_pace_init(&p, BVQ_LOW, 60, 0, 2); /* the size still follows the load */
    run(&p, &slow, 6000, &changes);
    CHECK(bv_pace_cells(&p) == .25f && bv_pace_scale(&p, 1920, 1080) < .75f);

    /* A display that shows 30 whatever is drawn must not strip the picture. */
    for (int timer = 0; timer < 2; ++timer) {
        Gpu held = {4., 2., .5, timer, 1000. / 30.};
        bv_pace_init(&p, BVQ_AUTO, 60, 0, 2);
        run(&p, &held, 12000, &changes);
        CHECK(p.level >= .6f);
        bv_pace_init(&p, BVQ_AUTO, 0, 0, 2);
        run(&p, &held, 12000, &changes);
        CHECK(p.level >= .6f);
    }

    /* A driver that voids two GPU times in three still shows the room. */
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 0);
    p.level = .2f;
    for (int i = 0; i < 6000; ++i) {
        double ms = work(&strong, &p);
        bv_pace_frame(&p, 1000. / 60., i % 3 ? -1. : ms);
    }
    CHECK(p.level == 1.f && !p.no_timer);

    /* A host cap is the due time, not a miss. */
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 2);
    p.limit = 15;
    CHECK(bv_pace_fps(&p) == 15);
    CHECK(bv_pace_wanted(&p) == 60); /* or the host could never go back up */
    CHECK(run(&p, &strong, 2000, &changes) == 0 && !changes);

    /* The load rises, as when another program starts, and falls again. */
    Gpu busy = {24., 5., 1., 1, 0.};
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 2);
    run(&p, &busy, 3000, &changes);
    CHECK(p.level < .8f);
    run(&p, &strong, 6000, &changes);
    CHECK(bv_pace_fps(&p) == 60 && p.level == 1.f);

    /* Heat lowers even a chosen tier, and gives it back. */
    bv_pace_init(&p, BVQ_HIGH, 60, 100, 2);
    float last = 2.f;
    for (int heat = 0; heat < 4; ++heat) {
        p.heat = heat;
        CHECK(bv_pace_cells(&p) < last);
        last = bv_pace_cells(&p);
    }
    CHECK(bv_pace_fps(&p) == 15);
    p.heat = 0;
    CHECK(bv_pace_cells(&p) == 1.f && bv_pace_fps(&p) == 60);

    /* Memory: no tier draws more than its bound, at any output size. */
    for (int tier = BVQ_LOW; tier <= BVQ_HIGH; ++tier) {
        bv_pace_init(&p, tier, 0, 100, 2);
        double s = bv_pace_scale(&p, 7680, 4320);
        CHECK(7680. * 4320. * s * s <= bv_tier(tier)->pixels * 1.001);
    }
    /* A long pause says nothing about the load. */
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 2);
    for (int i = 0; i < 100; ++i) CHECK(!bv_pace_frame(&p, 4000., -1.));
    /* The next scene starts where this one was; other settings, or a line that
     * makes no sense, start afresh. */
    BvPace q;
    char line[48];
    bv_pace_init(&p, BVQ_AUTO, 0, 0, 1);
    p.target = 30; p.level = .62f;
    bv_pace_save(&p, line, sizeof line);
    bv_pace_init(&q, BVQ_AUTO, 0, 0, 1);
    bv_pace_restore(&q, line);
    CHECK(q.target == 30 && fabsf(q.level - .62f) < .006f);
    bv_pace_init(&q, BVQ_LOW, 60, 0, 1);
    bv_pace_restore(&q, line);
    CHECK(q.target == 60 && q.level == 1.f);
    bv_pace_init(&q, BVQ_AUTO, 0, 0, 1);
    bv_pace_restore(&q, "3 7 nan 0");
    bv_pace_restore(&q, "junk");
    bv_pace_restore(&q, NULL);
    CHECK(q.target == 60 && q.level == .5f);
    puts("bh-voxel-pace: ok");
    return 0;
}
