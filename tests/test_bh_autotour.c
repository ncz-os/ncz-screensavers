/* SPDX-License-Identifier: Apache-2.0 */
/* The autotour camera: every view and every transition of every scene, both
 * engines, desktop, phone and watch: how large the subject is on screen, that
 * the eye stays outside the holes, above the disk plane and moves smoothly. */
#include <stdio.h>
#include <stdlib.h>
#include "bh_autotour_subject.h"
#include "bh_exotic_binaries.h"
#include "bh_exotic_bursts.h"
#include "bh_compact.h"

static int failures, checks;
#define CHECK(ok, ...) do { checks++; if (!(ok)) { if (failures++ < 30) { printf("FAIL " __VA_ARGS__); printf("\n"); } } } while (0)

/* The scene's own camera, as the engines read it. */
static BhTourPose authored(const BhSceneCfg *c, double t) {
    BhTourPose p = {.az = .35 + .021 * t, .el = .2, .dist = 36.};
    double ts = c->cycle > 0 ? fmod(t, c->cycle) : t;
    long k = c->cycle > 0 ? (long)floor(t / c->cycle) : 0;
    if (c->scene == BH_SC_PULSAR || c->scene == BH_SC_MAGNETAR) {
        BhcCamera v = bhc_camera(c, t);
        p.az = v.azimuth; p.el = 1.5707963 - v.tilt; p.dist = v.distance;
    } else if (bhx_scene(c->scene)) {
        BhxView v;
        bhx_view(c, 0, t, -1.f, &v);
        p.az = v.azimuth; p.el = 1.5707963 - v.tilt; p.dist = v.distance;
    } else if (bhb_voxel(c->scene)) {
        BhbCamera cam;
        if (bhcl_scene(c->scene)) bhcl_camera(c, ts, k, &cam);
        else if (c->scene == BH_SC_REMNANT) bhb_remnant_camera(c->seed, ts, c->cycle, &cam);
        else bhb_ia_camera(c->seed, ts, c->cycle, &cam);
        p.dist = sqrt((double)cam.pos[0] * cam.pos[0] + (double)cam.pos[1] * cam.pos[1] + (double)cam.pos[2] * cam.pos[2]);
        p.az = atan2(cam.pos[1], cam.pos[0]); p.el = asin(cam.pos[2] / p.dist);
    } else if (bh_scene_birth(c->scene)) {
        int n = c->scene == BH_SC_BIRTH_NS;
        p.dist = (n ? 1.5 : 1.05) * bh_birth_camera(n ? BH_BIRTH_NEUTRON : BH_BIRTH_COLLAPSE, ts, c->cycle);
    }
    return p;
}

/* Half the on-screen width of a ring of radius R in the disk plane, as a share
 * of the short half-side: an independent projection, not bha_fraction(). */
static double projected(double R, const BhTourPose *p, double tan_half, double aspect) {
    double eye[3] = {p->dist * cos(p->el) * cos(p->az), p->dist * cos(p->el) * sin(p->az), p->dist * sin(p->el)};
    double f[3] = {-eye[0] / p->dist, -eye[1] / p->dist, -eye[2] / p->dist};
    double r[3] = {-sin(p->az), cos(p->az), 0};
    double wide = 0;
    for (int i = 0; i < 64; i++) {
        double a = i * 6.283185307 / 64, q[3] = {R * cos(a) - eye[0], R * sin(a) - eye[1], -eye[2]};
        double z = q[0] * f[0] + q[1] * f[1] + q[2] * f[2];
        double x = q[0] * r[0] + q[1] * r[1];
        if (z > 1e-6 && fabs(x / z) > wide) wide = fabs(x / z);
    }
    return wide / (tan_half * (aspect < 1 ? aspect : 1));
}

static void run(int scene, int ray, int watch, double aspect, uint32_t seed, int reduced, int flight) {
    BhSceneCfg c = {.scene = scene, .cycle = BH_SC_CYCLE[scene], .seed = seed, .ripples = 1, .grb_burst = BH_BIRTH_FLASH_LOW};
    BhTour t;
    BhTourCamera cam;
    bha_init(&t, 1, watch, reduced, 1);
    if (flight >= 0) { bha_fly_start(&t, seed); bha_fly_choose(&t, flight); }
    double lens = 0;
    if (ray) lens = scene == BH_SC_SINGLE ? 1.3 : BH_SC_ZOOM[scene];
    double least = watch ? BHA_MIN_FILL_WATCH : BHA_MIN_FILL;
    double span = c.cycle > 0 ? 2.2 * c.cycle : 260, dt = 1. / 30;
    double prev[3] = {0}, prev_d = 0, prev_base = 0;
    int have = 0, second = 0;
    double held[3] = {0};
    const char *name = bha_sets[scene].view[0].caption;
    if (flight >= 0) {
        name = bha_flights[scene].tour[flight].view.caption;
        span = 2.5 * bha_flights[scene].tour[flight].dur;
        if (c.cycle > 0 && span < 2.2 * c.cycle) span = 2.2 * c.cycle;
    }
    for (double now = 0; now < span; now += dt) {
        CHECK(bha_step(&t, scene, now, now, c.cycle, &cam), "%s: no camera", name);
        if (watch) CHECK(cam.view->flags & BHA_WATCH, "%s: %s not a watch view", name, cam.view->caption);
        if (scene == BH_SC_WORMHOLE) continue; /* glances only: the passage is the camera */
        BhSceneFrame f;
        bh_scene_frame(&c, now, &f);
        BhTourPose base = authored(&c, now), p;
        if (scene == BH_SC_GALAXY) { base.dist = f.zoom[0]; base.el = .5; }
        bha_resolve(&cam, &c, &f, 0, lens, aspect, &base, &p);
        CHECK(isfinite(p.az) && isfinite(p.el) && isfinite(p.dist) && p.dist > 0, "%s: bad pose t=%.2f", name, now);
        double tan_half = ray ? 1. / lens : BHA_CELLS_TAN, a = ray ? aspect : 1.;
        if (bha_authored(scene)) {
            /* the authored camera frames its subject at BHA_AUTHORED_FILL */
            double frac = BHA_AUTHORED_FILL * base.dist / p.dist;
            if (cam.pass < 1e-9) CHECK(frac >= least - 1e-6, "%s: %s fills %.2f t=%.2f", name, cam.view->caption, frac, now);
            CHECK(p.dist <= base.dist * BHA_AUTHORED_FILL / least * 1.0001 || cam.pass > 0, "%s: too far t=%.2f", name, now);
            CHECK(p.dist >= .55 * base.dist, "%s: %s closer than the scene allows", name, cam.view->caption);
        } else if (scene != BH_SC_GALAXY) {
            double R = bha_subject(&c, &f, 0);
            double frac = projected(R, &p, tan_half, a);
            CHECK(frac >= least, "%s: %s fills %.2f (R %.1f d %.1f) t=%.2f ray=%d watch=%d a=%.2f",
                  name, cam.view->caption, frac, R, p.dist, now, ray, watch, aspect);
            double bare;
            bha_holes_extent(&f, &bare);
            CHECK(p.dist >= 3.4 && p.dist > bare, "%s: eye inside (d %.1f, holes reach %.1f) t=%.2f", name, p.dist, bare, now);
            if (scene == BH_SC_TDE && f.tde[3] > 0) {
                double s[3] = {p.dist * cos(p.el) * cos(p.az) - f.tde[0], p.dist * cos(p.el) * sin(p.az) - f.tde[1], p.dist * sin(p.el)};
                CHECK(sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]) > f.tde[3] + 1., "%s: eye in the star t=%.2f", name, now);
            }
        }
        /* The long burst is watched down its jet (test_bh_exotic_collapse):
         * the tour only rolls the picture about that axis. */
        int down_jet = scene == BH_SC_GRB && c.grb_kind != BHCL_SHORT;
        if (cam.pass < 1e-9 && cam.keep_el < 1e-9 && !down_jet)
            CHECK(p.el >= BHA_ELEV_MIN * BHA_DEG - 1e-6 && p.el <= BHA_ELEV_MAX * BHA_DEG + 1e-6, "%s: elevation %.1f", name, p.el / BHA_DEG);
        /* smooth: relative eye motion per frame, the scene's own camera aside */
        double q[3] = {p.dist * cos(p.el) * cos(p.az), p.dist * cos(p.el) * sin(p.az), p.dist * sin(p.el)};
        double wrapped = c.cycle > 0 ? fmod(now, c.cycle) : 9;
        if (have && !reduced && wrapped > 2 * dt) {
            double m = sqrt((q[0]-prev[0])*(q[0]-prev[0]) + (q[1]-prev[1])*(q[1]-prev[1]) + (q[2]-prev[2])*(q[2]-prev[2])) / fmin(p.dist, prev_d);
            double own = fabs(log(base.dist / prev_base));
            CHECK(m < .06 + 2 * own, "%s: %s jumps %.3f t=%.2f", name, cam.view->caption, m, now);
        }
        if (!reduced && ++second == 30) { /* never static: it moves every second */
            double m = sqrt((q[0]-held[0])*(q[0]-held[0]) + (q[1]-held[1])*(q[1]-held[1]) + (q[2]-held[2])*(q[2]-held[2])) / p.dist;
            CHECK(now < 2 || m > .003 || cam.pass > 0 || down_jet, "%s: %s stands still t=%.2f", name, cam.view->caption, now);
            memcpy(held, q, sizeof q); second = 0;
        }
        memcpy(prev, q, sizeof q); prev_d = p.dist; prev_base = base.dist; have = 1;
    }
}

/* An event view has arrived when its phase does. */
static void arrivals(void) {
    for (int sc = 0; sc < BH_SC_COUNT; sc++) {
        const BhTourSet *set = &bha_sets[sc];
        double cycle = BH_SC_CYCLE[sc];
        if (set->view[0].phase < 0 || cycle <= 0) continue;
        for (int watch = 0; watch < 2; watch++)
            for (int reduced = 0; reduced < 2; reduced++)
                for (int i = 1; i < set->count; i++) {
                    if (watch && !(set->view[i].flags & BHA_WATCH)) continue;
                    BhTour t;
                    BhTourCamera c;
                    bha_init(&t, 1, watch, reduced, 1);
                    double at = set->view[i].phase * cycle + 1e-3;
                    bha_step(&t, sc, at, at, cycle, &c);
                    CHECK(c.index == i && c.blend > .999, "%s not reached on its phase (index %d blend %.2f)", set->view[i].caption, c.index, c.blend);
                }
    }
}

static void user(void) {
    BhTour t;
    BhTourCamera a, b;
    bha_init(&t, 1, 0, 0, 1);
    bha_step(&t, BH_SC_SINGLE, 30, 30, 0, &a);
    bha_user_input(&t, 30, 40, 200, .1);
    CHECK(bha_step(&t, BH_SC_SINGLE, 31, 31, 0, &b) && !bha_touring(&t), "user has the camera");
    CHECK(fabs(remainder(b.az - a.az, 6.283185307) - 40 * BHA_DEG) < 1e-9, "drag turns the camera");
    CHECK(b.el <= BHA_ELEV_MAX * BHA_DEG + 1e-9 && b.fill >= BHA_MIN_FILL, "drag stays in range: el %.1f fill %.2f", b.el / BHA_DEG, b.fill);
    CHECK(b.caption_alpha == 0, "no caption while dragging");
    bha_step(&t, BH_SC_SINGLE, 60, 60, 0, &a);
    CHECK(fabs(a.az - b.az) < 1e-12, "the user's camera holds still");
    bha_step(&t, BH_SC_SINGLE, 30 + BHA_IDLE_RESUME_S + .01, 0, 0, &a);
    CHECK(bha_touring(&t), "idle resumes");
    double az = a.az, el = a.el;
    bha_step(&t, BH_SC_SINGLE, 30 + BHA_IDLE_RESUME_S + .05, 0, 0, &a);
    CHECK(fabs(remainder(a.az - az, 6.283185307)) < .05 && fabs(a.el - el) < .05, "resume eases, no jump");
    bha_user_input(&t, 100, 0, 0, 1);
    bha_resume(&t, 101);
    CHECK(bha_touring(&t), "the button resumes");
    bha_init(&t, 0, 0, 0, 1);
    CHECK(!bha_step(&t, BH_SC_SINGLE, 1, 1, 0, &a) && a.index < 0, "off is off");
}

/* A circling pair never seems to stop or turn back: at every frame it gains on
 * the eye, in every view and every change of view. */
static void circling(int scene, int reduced, int flight) {
    BhSceneCfg c = {.scene = scene, .cycle = BH_SC_CYCLE[scene], .seed = 977, .ripples = 1};
    BhTour t;
    BhTourCamera cam;
    bha_init(&t, 1, 0, reduced, 1);
    if (flight >= -1) { bha_fly_start(&t, 977); bha_fly_choose(&t, flight); }
    double dt = 1. / 30, angle = 0, az = 0, span = c.cycle > 0 ? 2.2 * c.cycle : 600, least = 1e9;
    double lens = scene == BH_SC_BINARY || scene == BH_SC_MERGER ? BH_SC_ZOOM[scene] : 0;
    int have = 0;
    for (double now = 0; now < span; now += dt) {
        BhSceneFrame f;
        bh_scene_frame(&c, now, &f);
        bha_step(&t, scene, now, now, c.cycle, &cam);
        BhTourPose base = authored(&c, now), p;
        bha_resolve(&cam, &c, &f, 0, lens, 16. / 9, &base, &p);
        double a;
        if (bhx_scene(scene)) {
            BhxView v;
            bhx_view(&c, 0, now, -1.f, &v);
            a = v.phase;
        } else {
            a = atan2(f.holes[5] - f.holes[1], f.holes[4] - f.holes[0]);
        }
        int paired = scene != BH_SC_MERGER || fmod(now, c.cycle) < .65 * c.cycle;
        double wrapped = c.cycle > 0 ? fmod(now, c.cycle) : 9;
        if (have && paired && wrapped > 2 * dt) {
            /* the jets camera also sways a little on its own; the eye's turn
             * is measured whole */
            double seen = (remainder(a - angle, 6.283185307) - remainder(p.az - az, 6.283185307)) / dt / BHA_DEG;
            if (seen < least) least = seen;
        }
        angle = a; az = p.az; have = 1;
    }
    CHECK(least > 2, "%s flight %d: the pair stalls, slowest %.2f deg/s", bha_sets[scene].view[0].caption, flight, least);
}

/* Every scene's tour can be stopped and started again, and goes round. */
static void stops(void) {
    for (int s = 0; s < BH_SC_COUNT; s++) {
        double cycle = BH_SC_CYCLE[s], now = 0;
        BhTour t;
        BhTourCamera c;
        bha_init(&t, 1, 0, 0, 1);
        for (; now < (cycle > 0 ? 2.2 * cycle : 260); now += .1) bha_step(&t, s, now, now, cycle, &c);
        CHECK(t.rounds >= 1, "scene %d does not come round", s);
        t.enabled = 0;
        CHECK(!bha_step(&t, s, now, now, cycle, &c) && c.index < 0, "scene %d does not stop", s);
        t.enabled = 1;
        CHECK(bha_step(&t, s, now + 1, now + 1, cycle, &c) && c.index >= 0, "scene %d does not start again", s);
    }
}

/* The deal: every tour of a scene comes up, one after another without a jump,
 * and the cut star of a dying star stays seen from the scene's own side. */
static void flights(void) {
    for (int s = 1; s < BH_SC_COUNT; s++) {
        double cycle = BH_SC_CYCLE[s];
        unsigned seen = 0, all = (1u << bha_flights[s].count) - 1;
        for (uint32_t seed = 1; seed <= 4; seed++) {
            BhTour t;
            BhTourCamera c, p;
            bha_init(&t, 1, 0, 0, 1);
            bha_fly_start(&t, seed * 2654435761u);
            int have = 0;
            for (double now = 0; now < 900; now += 1. / 30) {
                bha_step(&t, s, now, now, cycle, &c);
                seen |= 1u << c.index;
                double ts = cycle > 0 ? fmod(now, cycle) : now, cut = bha_scene_cut(s);
                if (cut > 0 && ts < cut)
                    CHECK(fabs(c.off) <= .25 && c.fill <= .8 + 1e-9 && c.keep_el > .999, "scene %d: cut lost at %.1f off %.2f fill %.2f", s, ts, c.off, c.fill);
                int cut_scene = cut > 0 && ts < .1;
                if (have && !cut_scene)
                    CHECK(fabs(remainder(c.az - p.az, 6.283185307)) < .03 && fabs(c.el - p.el) < .03 && fabs(c.fill - p.fill) < .03,
                          "scene %d: jump at %.2f (flight %d)", s, now, c.index);
                p = c; have = 1;
            }
            CHECK(t.rounds >= 5, "scene %d: %ld flights in 900 s", s, t.rounds);
        }
        CHECK(seen == all, "scene %d: dealt %x of %x", s, seen, all);
    }
}

int main(void) {
    {
        static const BhFlightTour kind[] = {BHA_FLYBY("", ""), BHA_GRAND("", ""), BHA_APPROACH("", ""),
                                            BHA_POLAR("", ""), BHA_SKIM("", ""), BHA_JETRUN("", ""), BHA_HOLD("", "")};
        static const char *const what[] = {"flyby", "orbit", "approach", "over", "skim", "axis run", "watch"};
        for (int s = 0; s < BH_SC_COUNT; s++) {
            if (s == BH_SC_SINGLE || s == BH_SC_REMNANT || s == BH_SC_WORMHOLE) continue;
            /* The merger's views are short, so each inspiral is seen from several
             * heights: they are told apart by their names. */
            static const char *const briefs[] = {"Flyby", "Orbit", "Approach", "Over", "Skim", "Axis run", "Watch"};
            if (s == BH_SC_MERGER) {
                for (int k = 0; k < 7; k++) {
                    int found = 0;
                    for (int i = 0; i < bha_flights[s].count; i++)
                        found += !strcmp(bha_flights[s].tour[i].view.brief, briefs[k]) && bha_flights[s].tour[i].dur == BHA_MERGER_S;
                    CHECK(found == 1, "merger: %d flights called %s", found, briefs[k]);
                }
                continue;
            }
            for (int k = 0; k < 7; k++) {
                int found = 0;
                for (int i = 0; i < bha_flights[s].count; i++) {
                    const BhFlightTour *t = &bha_flights[s].tour[i];
                    found += t->dur == kind[k].dur && t->turns == kind[k].turns &&
                             !memcmp(t->elev, kind[k].elev, sizeof t->elev) && !memcmp(t->fill, kind[k].fill, sizeof t->fill);
                }
                CHECK(found == 1, "scene %d: %d flights of kind %s", s, found, what[k]);
            }
        }
    }
    CHECK(BHA_SET_COUNT == BH_SC_COUNT, "a view set per scene: %d of %d", BHA_SET_COUNT, BH_SC_COUNT);
    for (int s = 0; s < BHA_SET_COUNT; s++) {
        const BhTourSet *set = &bha_sets[s];
        int watch = 0;
        double last = -1;
        CHECK(set->count >= 3, "scene %d: %d views", s, set->count);
        for (int i = 0; i < set->count; i++) {
            const BhTourView *v = &set->view[i];
            CHECK(strlen(v->brief) <= 14, "brief too long: %s", v->brief);
            CHECK(v->fill >= BHA_MIN_FILL && v->fill_watch >= BHA_MIN_FILL_WATCH, "fill below the floor: %s", v->caption);
            CHECK((v->phase < 0) == (set->view[0].phase < 0), "mixed timing: %s", v->caption);
            if (v->phase >= 0) { CHECK(v->phase > last && v->phase < 1, "phase order: %s", v->caption); last = v->phase; }
            watch += (v->flags & BHA_WATCH) != 0;
        }
        CHECK(watch >= 3, "scene %d: %d watch views", s, watch);
    }
    static const struct { int watch; double aspect; } screen[] = {{0, 16. / 9}, {0, 4. / 3}, {0, 9. / 19.5}, {0, 32. / 9}, {1, .82}, {1, 1.}};
    for (int s = 0; s < BH_SC_COUNT; s++)
        for (int ray = 0; ray < 2; ray++) {
            if (!(bh_scene_engines(s) & (ray ? BH_ENGINE_RAY : BH_ENGINE_CELLS))) continue;
            for (unsigned i = 0; i < sizeof screen / sizeof *screen; i++)
                for (uint32_t seed = 1; seed <= 3; seed++)
                    run(s, ray, screen[i].watch, screen[i].aspect, seed * 977u, 0, -1);
            run(s, ray, 0, 16. / 9, 5, 1, -1);
            CHECK(s == BH_SC_SINGLE ? !bha_flights[s].count : bha_flights[s].count >= 3, "scene %d: %d flights", s, bha_flights[s].count);
            for (int f = 0; f < bha_flights[s].count; f++)
                for (unsigned i = 0; i < 4; i++) /* the large screens; a watch keeps its views */
                    for (uint32_t seed = 1; seed <= 6; seed++)
                        run(s, ray, 0, screen[i].aspect, seed * 7919u, 0, f);
        }
    arrivals();
    user();
    static const int pairs[] = {BH_SC_BINARY, BH_SC_MERGER, BH_SC_JETS, BH_SC_WINDS};
    for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; i++)
        {
            for (int reduced = 0; reduced < 2; reduced++) circling(pairs[i], reduced, -2);
            for (int f = -1; f < bha_flights[pairs[i]].count; f++) circling(pairs[i], 0, f);
        }
    flights();
    stops();
    printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "ok", checks, failures);
    return failures != 0;
}
