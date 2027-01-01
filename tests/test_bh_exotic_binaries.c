/* SPDX-License-Identifier: Apache-2.0 */
/* The exotic binary scenes without a GPU: orbits, camera, catalog, status. */
#include "../src/bh_exotic_binaries.h"
#include "../src/blackhole_objects.h"
#include <stdlib.h>

static int failed;
static void ok(int good, const char *what)
{
    if (!good) { fprintf(stderr, "FAIL %s\n", what); failed = 1; }
}

int main(void)
{
    static const struct { const char *name; int id; } scenes[] = {
        {"xray-binary", BH_SC_XRAY}, {"precessing-jets", BH_SC_JETS}, {"colliding-winds", BH_SC_WINDS}};
    for (int i = 0; i < 3; ++i) {
        ok(bh_scene_id(scenes[i].name) == scenes[i].id && bhx_scene(scenes[i].id), "scene id");
        const bh_object *o = bh_object_for_scene(scenes[i].name, 7);
        ok(o && !strcmp(o->scene, scenes[i].name), "an object for each scene");
    }
    ok(!bhx_scene(BH_SC_SINGLE) && !bhx_scene(BH_SC_QUASAR), "other scenes keep their engine");

    for (size_t i = 0; i < BH_OBJECTS_BINARIES_COUNT; ++i) {
        const bh_object *o = &bh_objects_binaries[i];
        ok(bh_object_find(o->preset) == o, "preset names are not taken by another object");
        ok(bh_object_about(o) != NULL, "a description for each object");
    }
    ok(!strcmp(bh_object_find("cygnus-x-1")->scene, "single"), "the older presets stay as they were");
    ok(!strcmp(bh_object_find("ss-433")->scene, "single"), "the older presets stay as they were");

    /* Kepler: the anomaly solves M = E - e sin E, also at high eccentricity. */
    for (int k = 0; k <= 400; ++k) {
        double u = k / 400. - .5, e = BHX_WR140_ECC, f = bhx_true_anomaly(u, e);
        double E = 2. * atan2(sqrt(1. - e) * sin(.5 * f), sqrt(1. + e) * cos(.5 * f));
        double m = (E - e * sin(E)) / (2. * M_PI), off = m - u;
        ok(fabs(off - round(off)) < 1e-6, "Kepler's equation");
        ok(fabs(remainder(bhx_true_anomaly(u, 0.) - 2. * M_PI * u, 2. * M_PI)) < 1e-6, "circular orbit");
    }

    char text[128];
    for (int path = 0; path < 3; ++path) /* every camera path */
    for (int i = 0; i < 3; ++i)
        for (int variant = 0; variant < 2; ++variant) {
            BhSceneCfg c;
            memset(&c, 0, sizeof c);
            c.scene = scenes[i].id;
            c.seed = 11;
            char look[2] = {(char)('0' + path), 0};
            setenv("NCZ_BLACKHOLE_LOOK", look, 1);
            BhxView v, last;
            for (double t = 0.; t < 400.; t += 1. / 30.) {
                bhx_view(&c, variant, t, -1.f, &v);
                ok(isfinite(v.distance) && v.distance > 10.f && v.distance < 200.f, "camera distance");
                ok(v.tilt > .05f && v.tilt < 3.09f, "camera tilt");
                if (t > 0.) ok(fabsf(v.distance / last.distance - 1.f) < .02f && fabsf(v.tilt - last.tilt) < .02f, "no camera jumps");
                if (c.scene == BH_SC_XRAY) {
                    float p[3] = {v.target[0] + v.distance * sinf(v.tilt) * cosf(v.azimuth),
                                  v.target[1] + v.distance * sinf(v.tilt) * sinf(v.azimuth), v.distance * cosf(v.tilt)};
                    ok(sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) > BHX_XRAY_DISK, "camera stays off the disk");
                    float d[2] = {p[0] - v.star[0], p[1] - v.star[1]};
                    ok(sqrtf(d[0] * d[0] + d[1] * d[1] + p[2] * p[2]) > 1.5f * BHX_XRAY_STAR, "camera stays off the star");
                }
                last = v;
                double day, period;
                const char *id = bhx_status(c.scene, variant, t, text, sizeof text, &day, &period);
                ok(!strcmp(id, c.scene == BH_SC_XRAY ? "orbit-day" : c.scene == BH_SC_JETS ? "jet-day" :
                           variant ? "wind-year" : "wind-day") && day >= 0. && day <= period, "live phase");
                ok(strlen(text) <= 25, "status line fits");
            }
        }

    /* One turn is speed times period, and the drawn star is the measured one. */
    ok(fabs(bhx_turn_km(BH_SC_JETS, 0) / (.26 * 299792.458 * 162.4 * 86400.) - 1.) < .01, "jet turn");
    ok(fabs(bhx_turn_km(BH_SC_WINDS, 0) / (1220. * 241.5 * 86400.) - 1.) < .01, "WR 104 turn");
    ok(fabs(bhx_turn_km(BH_SC_WINDS, 1) / (2600. * 7.93 * 365.25 * 86400.) - 1.) < .01, "WR 140 turn");
    ok(fabs(BHX_XRAY_STAR / BHX_XRAY_SEPARATION - 22.3 * 695700. / (.244 * 1.495979e8)) < .005, "supergiant size");
    ok(fabs(BHX_XRAY_STAR_MASS - 40.6 / (40.6 + 21.2)) < .001, "mass ratio");
    if (!failed) puts("ok");
    return failed;
}
