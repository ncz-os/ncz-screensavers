/* SPDX-License-Identifier: Apache-2.0 */
/* The clock, camera, flare and texts of the pulsar and magnetar scenes. */
#include "../src/bh_compact.h"
#include <stdio.h>

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; fprintf(stderr, "FAIL %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static void check_star(void) {
    /* 12 km at 1.4 solar masses, and light bending widens the image. */
    double rs_km = 2.95325 * BHC_MSUN;
    CHECK(fabs(BHC_STAR_KM / rs_km - BHC_STAR) < .02, "star radius %.3f", BHC_STAR_KM / rs_km);
    CHECK(bhc_star_edge() > BHC_STAR * 1.2 && bhc_star_edge() < BHC_STAR * 1.25, "edge %.3f", bhc_star_edge());
    double last = 1e9;
    for (double D = 4.; D < 2000.; D *= 1.1) {
        double k = bhc_star_tangent(D);
        CHECK(isfinite(k) && k > 0. && k < last, "tangent at %.1f", D);
        last = k;
    }
    CHECK(fabs(bhc_star_tangent(1e6) * 1e6 / bhc_star_edge() - 1.) < 1e-3, "far limit");
}

/* No cut and no jump, across the seam of the cycle too. */
static void check_motion(int scene) {
    BhSceneCfg c = {0};
    c.scene = scene;
    CHECK(bhc_scene(scene) && bh_scene_group(scene) == 0, "scene %d is no hole scene", scene);
    double T = bhc_cycle(&c), dt = .02, near = 1e9, far = 0.;
    CHECK(T > 0., "cycle");
    BhcCamera a = bhc_camera(&c, 0.);
    BhcFlare f = bhc_flare(&c, 0.);
    for (double t = dt; t < 2.2 * T; t += dt) {
        BhcCamera b = bhc_camera(&c, t);
        CHECK(fabs(log(b.distance / a.distance)) < .25 * dt, "distance jumps at %.2f", t);
        CHECK(fabsf(b.tilt - a.tilt) < .1 * dt && fabsf(b.azimuth - a.azimuth) < .1 * dt, "view jumps at %.2f", t);
        CHECK(b.distance > 3.f * BHC_STAR, "camera at %.1f", b.distance);
        near = fmin(near, b.distance); far = fmax(far, b.distance);
        a = b;
        if (scene != BH_SC_MAGNETAR) continue;
        BhcFlare g = bhc_flare(&c, t);
        CHECK(isfinite(g.fire) && isfinite(g.fire_reach) && isfinite(g.crack), "flare at %.2f", t);
        CHECK(g.flash >= 0.f && g.flash <= 1.f && g.fire >= 0.f && g.fire <= 1.f, "range at %.2f", t);
        CHECK(fabsf(g.flash - f.flash) < 3.f * dt && fabsf(g.fire - f.fire) < 1.5f * dt, "flash steps at %.2f", t);
        CHECK(g.fire_reach >= BHC_STAR && g.fire_reach <= 3.01f * BHC_STAR, "fireball reach %.2f", g.fire_reach);
        f = g;
    }
    if (scene == BH_SC_PULSAR && bhv_look(c.seed, BHV_PATH, 3) == 0) {
        CHECK(far > 1.5 * BHC_NEBULA_C, "the dive starts outside: %.0f", far);
        CHECK(near < BHC_WAVE, "and ends at the star: %.1f", near);
    }
}

/* One slow rise per cycle: the burst must not strobe. */
static void check_flare_once(void) {
    BhSceneCfg c = {0};
    c.scene = BH_SC_MAGNETAR;
    int rises = 0, up = 0;
    float last = 0.f;
    for (double t = 0.; t < bhc_cycle(&c); t += .02) {
        float v = bhc_flare(&c, t).flash;
        if (v > last && !up) { up = 1; rises++; }
        if (v < last) up = 0;
        last = v;
    }
    CHECK(rises == 1, "%d rises of the burst", rises);
    CHECK(bhc_flare(&c, 5.).fire == 0.f, "no fireball before the flare");
}

/* Short bursts before the flare: slow rises, all over before the flare. */
static void check_prelude(void) {
    BhSceneCfg c = {0};
    c.scene = BH_SC_MAGNETAR;
    static const char *const events[3] = {"0,0,0", "0,0,1", "0,0,2"};
    static const int want[3] = {0, 1, 3};
    for (int e = 0; e < 3; ++e) {
        setenv("NCZ_BLACKHOLE_LOOK", events[e], 1);
        int rises = 0, up = 0;
        float last = 0.f;
        for (double t = 0.; t < bhc_cycle(&c); t += .02) {
            BhcFlare f = bhc_flare(&c, t);
            CHECK(fabsf(f.pre - last) < 2.f * .02f && f.pre < .9f, "burst steps at %.2f", t);
            CHECK(f.since < 0.f || f.pre < .05f, "burst runs into the flare at %.2f", t);
            if (f.pre > last + 1e-4f && !up) { up = 1; rises++; }
            if (f.pre < last) up = 0;
            last = f.pre;
        }
        CHECK(rises == want[e], "event %d: %d short bursts", e, rises);
    }
    unsetenv("NCZ_BLACKHOLE_LOOK");
}

/* The launch seed reaches every choice on every axis. */
static void check_looks(void) {
    static const int n[4] = {3, 4, 3, 3};
    for (int axis = 0; axis < 4; ++axis) {
        unsigned seen = 0;
        for (uint32_t seed = 1; seed < 200; ++seed) seen |= 1u << bhv_look(seed, axis, n[axis]);
        CHECK(seen == (1u << n[axis]) - 1u, "axis %d reaches %x", axis, seen);
    }
}

static void check_texts(int scene) {
    const bh_object *o = bhc_object(scene);
    CHECK(o && o->name[0] && o->caption[0] && bhc_about(scene), "texts of scene %d", scene);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 4; ++i) {
            const char *s = BHC_NOTES[bhc_index(scene)][side][i];
            if (!s) continue;
            CHECK(strlen(s) <= 26, "corner line too long: %s", s);
            for (const char *p = s; *p; ++p) CHECK(*p >= 32 && *p < 127, "not ASCII: %s", s);
        }
    for (int i = -BHC_FACTS; i < 2 * BHC_FACTS; ++i) CHECK(bhc_fact(scene, i) && bhc_fact(scene, i)[0], "fact %d", i);
}

static void check_cubes(int scene) {
    BhSceneCfg c = {0};
    c.scene = scene; c.seed = 7;
    for (int i = 0; i < 2000; ++i) {
        float v[7];
        bhc_cube(&c, i, v);
        for (int k = 0; k < 7; ++k) CHECK(isfinite(v[k]) && fabsf(v[k]) < 2.f, "cube %d", i);
    }
}

/* No visit may paint these stars green: blue synchrotron light and the white
 * of hot plasma keep their own color whatever the seed. */
static void check_colors(void) {
    static const float light[2][3] = {{.42f, .55f, 1.f}, {1.f, .93f, .86f}};
    for (int scene = BH_SC_PULSAR; scene <= BH_SC_MAGNETAR; ++scene)
        for (uint32_t seed = 0; seed < 300; ++seed) {
            BhSceneCfg c = {.scene = scene, .seed = seed};
            const float *m = bhc_tint(&c);
            for (int i = 0; i < 2; ++i) {
                float out[3];
                for (int k = 0; k < 3; ++k)
                    out[k] = m[k] * light[i][0] + m[3 + k] * light[i][1] + m[6 + k] * light[i][2];
                if (fabsf(out[0] - light[i][0]) > 1e-5f || fabsf(out[1] - light[i][1]) > 1e-5f ||
                    fabsf(out[2] - light[i][2]) > 1e-5f) {
                    CHECK(0, "scene %d seed %u turns (%.2f %.2f %.2f) into (%.2f %.2f %.2f)", scene, seed,
                          light[i][0], light[i][1], light[i][2], out[0], out[1], out[2]);
                    return;
                }
            }
        }
}

int main(void) {
    check_colors();
    check_star();
    BhSceneCfg flare = {.scene = BH_SC_MAGNETAR, .cycle = 2. * BHC_STORY};
    CHECK(fabs(bhc_screen_turn(BH_SC_PULSAR, 1.4) * 1.4 - BHC_PULSAR_TURN) < 1e-9, "pulsar speed");
    CHECK(bhc_screen_turn(BH_SC_MAGNETAR, 2.) == BHC_MAGNETAR_TURN / 2., "magnetar speed");
    CHECK(fabs(bhc_tail_rate(&flare, 2.) * BHC_TAIL - 380.) < 1e-9, "tail stretch");
    check_looks();
    for (int s = BH_SC_PULSAR; s <= BH_SC_MAGNETAR; ++s) {
        static const char *const looks[3] = {"0,0,0,0", "1,1,1,1", "2,2,2,2"};
        for (int i = 0; i < 3; ++i) { setenv("NCZ_BLACKHOLE_LOOK", looks[i], 1); check_motion(s); }
        unsetenv("NCZ_BLACKHOLE_LOOK");
        check_texts(s); check_cubes(s);
    }
    check_prelude();
    check_flare_once();
    CHECK(!bhc_scene(BH_SC_SINGLE) && !bhc_object(BH_SC_QUASAR) && !bhc_fact(BH_SC_TDE, 0), "other scenes");
    if (g_fail) { fprintf(stderr, "test_bh_compact: %d failure(s)\n", g_fail); return 1; }
    puts("test_bh_compact: ok");
    return 0;
}
