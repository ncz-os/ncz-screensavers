/* SPDX-License-Identifier: Apache-2.0 */
/* The gate for --kerr=auto in a live run (src/bh_kerr_auto.h), and the size of
 * what it gates: how far the spin really moves the shadow. */
#define _GNU_SOURCE /* clock_gettime in bh_kerr.h */
#include <assert.h>
#include <stdio.h>
#include "bh_kerr.h"
#include "bh_kerr_auto.h"

static const double DEG = 3.14159265358979323846 / 180.0;

/* Runs the gate at 60 frames a second; a table arrives half a second after it
 * is first asked for. Returns the number of bakes asked for. */
static int run(BhKerrAuto *k, BhKerrIn *in, double seconds, double frame_ms, double turn_rate, int *have)
{
    static double asked;
    int bakes = 0;
    for (double end = in->now + seconds; in->now < end;) {
        in->now += frame_ms / 1000.0;
        in->theta += turn_rate * DEG * frame_ms / 1000.0;
        in->have_table = *have;
        if (bhka_step(k, in) && asked <= 0.0) { asked = in->now; bakes++; }
        if (asked > 0.0 && in->now - asked > 0.5) { *have = 1; asked = 0.0; }
    }
    return bakes;
}

static BhKerrIn start(void)
{
    BhKerrIn in = {0};
    in.now = 100.0; in.radius = 30.0; in.theta = 75.0 * DEG; in.spin = 0.9;
    in.shadow_px = 200.0; in.target_ms = 1000.0 / 60.0;
    return in;
}

/* Middle of the shadow along alpha in a baked table. */
static double middle(double spin, double theta)
{
    float *data = bhk_bake(spin, cos(theta), 30.0, -1.0, BHK_STEP_SCALE, NULL);
    assert(data);
    double lo = 1e9, hi = -1e9;
    for (int y = 0; y < BHK_SIZE; y++) for (int x = 0; x < BHK_SIZE - 1; x++) {
        const float *p = data + 4 * (y * BHK_SIZE + x), *q = p + 4;
        if (p[1] <= 0 || q[1] <= 0 || (p[0] > 0) == (q[0] > 0)) continue;
        double a = bhk_coordinate(x) + p[0] / (p[0] - q[0]) * (bhk_coordinate(x + 1) - bhk_coordinate(x));
        if (a < lo) lo = a;
        if (a > hi) hi = a;
    }
    free(data);
    return 0.5 * (lo + hi);
}

int main(void)
{
    /* The predicted shift against the baked one, as a share of the diameter. */
    double width = 2.0 * sqrt(27.0), still = middle(0.0, 75.0 * DEG);
    const double spins[] = {0.1, 0.5, 0.9, 0.998};
    for (int i = 0; i < 4; i++) {
        double baked = fabs(middle(spins[i], 75.0 * DEG) - still) / width;
        double said = bhka_shift_px(spins[i], 75.0 * DEG, 1.0);
        printf("spin %.3f: shadow shift %.4f of its width, predicted %.4f\n", spins[i], baked, said);
        assert(baked > 0.75 * said && baked < 1.35 * said);
    }

    /* A still view: nothing for two seconds, one bake, then the table fades in. */
    BhKerrAuto k = {0};
    BhKerrIn in = start();
    int have = 0;
    assert(run(&k, &in, 1.8, 16.0, 0.0, &have) == 0 && k.mix == 0.0);
    assert(run(&k, &in, 3.0, 16.0, 0.0, &have) == 1);
    assert(k.why == BHKA_ON && k.mix == 1.0);

    /* The viewer turns: no bake, and a dissolve that takes under half a second
     * with no step larger than a frame's share. */
    in.turned = 1;
    in.have_table = 0;
    double mix = k.mix;
    for (int i = 0; i < 40; i++) {
        in.now += 0.016; in.theta += 0.5 * DEG;
        assert(!bhka_step(&k, &in));
        assert(mix - k.mix <= 0.016 / BHKA_FADE_OUT + 1e-9);
        mix = k.mix;
    }
    assert(k.mix == 0.0);
    in.turned = 0;

    /* A camera that keeps moving never gets a table. */
    k = (BhKerrAuto){0}; in = start(); have = 0;
    assert(run(&k, &in, 30.0, 16.0, 1.0, &have) == 0 && k.mix == 0.0);

    /* Spin near zero, a pole-on view and a small shadow show nothing. */
    BhKerrIn small[3] = {start(), start(), start()};
    small[0].spin = 0.01; small[1].theta = 0.4 * DEG; small[2].shadow_px = 8.0;
    for (int i = 0; i < 3; i++) {
        k = (BhKerrAuto){0}; have = 0;
        assert(run(&k, &small[i], 10.0, 16.0, 0.0, &have) == 0 && k.why == BHKA_SMALL);
    }

    /* Warm: no bake, and a table on the screen dissolves away. */
    k = (BhKerrAuto){0}; in = start(); in.hot = 1; have = 0;
    assert(run(&k, &in, 10.0, 16.0, 0.0, &have) == 0 && k.why == BHKA_HOT);
    in.hot = 0; run(&k, &in, 5.0, 16.0, 0.0, &have);
    assert(k.mix == 1.0);
    in.hot = 1; run(&k, &in, 1.0, 16.0, 0.0, &have);
    assert(k.mix == 0.0);

    /* Frames over budget: no bake. */
    k = (BhKerrAuto){0}; in = start(); have = 0;
    assert(run(&k, &in, 10.0, 25.0, 0.0, &have) == 0 && k.why == BHKA_SLOW);

    /* Slow only with the table: dropped, not tried for a minute, and after the
     * second time not again. */
    k = (BhKerrAuto){0}; in = start(); have = 0;
    run(&k, &in, 5.0, 16.0, 0.0, &have);
    run(&k, &in, 6.0, 30.0, 0.0, &have);
    assert(k.mix == 0.0 && k.drops == 1 && k.why == BHKA_SLOW);
    run(&k, &in, 30.0, 16.0, 0.0, &have);
    assert(k.mix == 0.0);
    run(&k, &in, 35.0, 16.0, 0.0, &have);
    assert(k.mix == 1.0);
    run(&k, &in, 6.0, 30.0, 0.0, &have);
    run(&k, &in, 120.0, 16.0, 0.0, &have);
    assert(k.why == BHKA_OFF && k.mix == 0.0);

    /* Another engine drew in between: start again without the table. */
    k = (BhKerrAuto){0}; in = start(); have = 0;
    run(&k, &in, 5.0, 16.0, 0.0, &have);
    in.now += 10.0;
    bhka_step(&k, &in);
    assert(k.mix == 0.0);
    puts("kerr auto gate ok");
    return 0;
}
