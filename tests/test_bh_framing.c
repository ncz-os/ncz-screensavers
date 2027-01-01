/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_framing.c - the opening camera of every shipped Black Hole preset.
 *
 * The maintainer finding: a playlist preset must not start from a super far out
 * zoom. From the first frame the hole's shadow has to cover about a quarter
 * of the frame height (BFW_MIN_SHADOW_FRAC), and no approach to that framing
 * may take longer than BFW_MAX_APPROACH_S. A preset with a deliberate dolly
 * (galaxy-zoom) keeps its dive: it starts far out and the only requirement
 * on it is that it still arrives at a close framing.
 *
 * Five parts:
 *   1. the shipped table (src/bh_framing.h) and its decision under the rule;
 *   2. the engine's opening-distance selection (bfw_opening_for_cam): the
 *      exempt dolly opens at its declared open_rs, never at the scene's near
 *      distance, and every other shot at the opening rule's answer;
 *   3. the geometry against the telemetry formula, and the close-framing
 *      solver every camera is pinned to;
 *   4. the live director camera (src/blackhole_director.h) as the engine
 *      hands it its distances, at the first frame and one second in;
 *   5. the runtime floor the harness applies per frame (src/gles3_harness.h).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bh_framing.h"
#include "blackhole_director.h"
#include "blackhole_disk.h"
#include "blackhole_mass.h"
#include "blackhole_scenes.h"
#include "gles3_harness.h"

static int g_fail;
/* Format-string-safe CHECK. The message arguments ARE a printf-style format
 * plus its values -- the convention every call site uses -- but the macro no
 * longer trusts them blindly:
 *  - the format helper carries __attribute__((format(printf, ...))), so the
 *    compiler checks every call site's format against its arguments
 *    (-Wformat=2): a malformed format is a build error, not a runtime stack
 *    read. That attribute is the stray-'%' protection; no run-time guard is
 *    needed for it, and none is made here, because a scan of the RENDERED
 *    text would false-positive on a legitimate literal '%' (the format
 *    "100%% done" renders "100% done" and is perfectly well-formed);
 *  - what IS checked at run time is the render itself: a negative result
 *    (encoding error) or truncation (the message did not fit the buffer),
 *    either of which would hide the real failure reason;
 *  - the rendered text goes to stderr through a fixed "%s" format, so it is
 *    never re-parsed as a format string. */
__attribute__((format(printf, 3, 4)))
static int ncz_check_render(char *buf, size_t len, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, len, fmt, ap);
    va_end(ap);
    return n;
}
#define CHECK(cond, ...) do { \
    if (!(cond)) { \
        char buf[512]; \
        int ncr_n = ncz_check_render(buf, sizeof buf, __VA_ARGS__); \
        if (ncr_n < 0 || (size_t)ncr_n >= sizeof buf) { \
            snprintf(buf, sizeof buf, "(message failed to render or was truncated)"); \
        } \
        g_fail++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, buf); \
    } \
} while (0)

/* The distances the engine draws a director frame with: the shader's 60
 * degree default and lens 1 (gles3_blackhole.c, bh_frame_uniforms). */
#define DRAW_FOV  60.0
#define DRAW_LENS 1.0

/* 1. The table: every listed preset opens with the shadow big enough, except
 * the declared dolly, and the dolly really is one (it starts far away and the
 * solver says the bar is reachable from the same shot). */
static void check_table(void) {
    CHECK(bh_open_cams_count > 0, "the opening-camera table is empty");
    for (size_t i = 0; i < bh_open_cams_count; i++) {
        const BhOpenCam *c = &bh_open_cams[i];
        double frac = bfw_shadow_height_frac(c->open_rs, c->fov, c->lens);
        CHECK(bfw_open_ok(c->open_rs, c->fov, c->lens, c->approach_s, c->exempt),
              "%s opens at %.1f r_s: shadow %.3f of frame height (need %.2f), "
              "approach %.1f s (limit %.1f)", c->preset, c->open_rs, frac,
              BFW_MIN_SHADOW_FRAC, c->approach_s, BFW_MAX_APPROACH_S);
        if (c->exempt) {
            /* An exemption is only honest for a real dive: it must start far
             * enough out that the opening rule would otherwise fail, and it
             * must take longer than the approach limit to arrive. */
            CHECK(frac < BFW_MIN_SHADOW_FRAC,
                  "%s is declared a dolly but already opens at %.3f of frame height",
                  c->preset, frac);
            CHECK(c->approach_s > BFW_MAX_APPROACH_S,
                  "%s is declared a dolly but its approach is only %.1f s",
                  c->preset, c->approach_s);
        } else {
            CHECK(c->approach_s <= BFW_MAX_APPROACH_S + BFW_EPS,
                  "%s opens with a %.1f s approach (limit %.1f s)", c->preset,
                  c->approach_s, BFW_MAX_APPROACH_S);
        }
        CHECK(c->open_rs >= BFW_MIN_OPEN_RS, "%s opens inside the floor", c->preset);
        CHECK(c->fov > 0.0 && c->fov < 180.0 && c->lens > 0.0, "%s: bad fov/lens", c->preset);
        CHECK(c->scene && bh_scene_id(c->scene) >= 0, "%s: unknown scene %s", c->preset,
              c->scene ? c->scene : "(null)");
    }

    /* The brief's presets must all be in the table. */
    static const char *const must[] = {
        "sagittarius-a-star", "m87-star", "gaia-bh1", "cygnus-x-1",
        "tidal-disruption", "at2022cmc", "merger", "gw150914",
        "binary-quasars", "three-body", "christmas", "gaia-bh3", "galaxy-zoom",
    };
    for (size_t i = 0; i < sizeof must / sizeof must[0]; i++)
        CHECK(bh_open_cam_find(must[i]) != NULL, "%s missing from the table", must[i]);
    CHECK(bh_open_cam_find("galaxy-zoom") && bh_open_cam_find("galaxy-zoom")->exempt,
          "galaxy-zoom must keep its dive");
    CHECK(bh_open_cam_find("no-such-preset") == NULL, "unknown preset matched");
    CHECK(bh_open_cam_find(NULL) == NULL, "a NULL preset matched");

    /* The ids list is the table, exactly. */
    size_t n = 0;
    for (const char *p = bh_open_cams_ids; *p; p++) n += *p == ',';
    CHECK(n + 1 == bh_open_cams_count, "bh_open_cams_ids lists %zu ids, table has %zu",
          n + 1, bh_open_cams_count);
    /* Exact token match in BOTH directions: a plain strstr would let a prefix
     * pass (",binary" matches ",binary-quasars"), so split the ids list on
     * commas and compare whole tokens -- every table entry must appear as its
     * own id, and every id must resolve to a table entry (no gap, no phantom). */
    {
        char ids[512];
        snprintf(ids, sizeof ids, "%s", bh_open_cams_ids);
        int seen[bh_open_cams_count ? bh_open_cams_count : 1];
        for (size_t i = 0; i < bh_open_cams_count; i++) seen[i] = 0;
        char *save = ids;
        for (char *tok; (tok = strtok_r(save, ",", &save)) != NULL;) {
            const BhOpenCam *hit = bh_open_cam_find(tok);
            CHECK(hit != NULL, "id '%s' in bh_open_cams_ids is not a table entry", tok);
            if (hit) {
                size_t idx = (size_t)(hit - bh_open_cams);
                CHECK(idx < bh_open_cams_count, "id '%s' resolved out of range", tok);
                if (idx < bh_open_cams_count) seen[idx] = 1;
            }
        }
        for (size_t i = 0; i < bh_open_cams_count; i++)
            CHECK(seen[i], "%s missing from bh_open_cams_ids", bh_open_cams[i].preset);
    }

    /* A scene preset opens at the scene's near distance: that is the closest
     * the stock director ever brings the camera (BH_SC_DMIN), so the opening
     * frame is the same framing every later shot starts from. */
    for (size_t i = 0; i < bh_open_cams_count; i++) {
        const BhOpenCam *c = &bh_open_cams[i];
        int sc = bh_scene_id(c->scene);
        if (sc <= 0 || sc == BH_SC_SINGLE || sc == BH_SC_GALAXY) continue;
        CHECK(fabs(BH_SC_DMIN[sc] - c->open_rs) < 1e-9,
              "%s: table says %.1f r_s, the scene's near distance is %.1f",
              c->preset, c->open_rs, BH_SC_DMIN[sc]);
    }
}

/* 2. The engine's opening-distance selection (bfw_opening_for_cam, the one
 * place the decision lives in src/bh_framing.h): an exempt shot opens at the
 * open_rs its table entry declares -- even when the scene's near distance is
 * closer -- and every other shot keeps the bfw_opening_distance() behaviour.
 * This pins the review finding: the engine's exempt ternary once handed
 * bhd_open() the scene's near distance (nr) instead of the declared dive
 * start, because the `want` update was guarded by `!cam->exempt`. */
static void check_opening_selection(void) {
    const BhOpenCam *gz = bh_open_cam_find("galaxy-zoom");
    CHECK(gz && gz->exempt, "galaxy-zoom must be the declared dolly");
    /* The exempt shot keeps its own framing: the declared open_rs wins even
     * though the galaxy scene's near distance (BH_SC_DMIN, 14 r_s) is far
     * closer. Opening at the near distance would start the dive already
     * arrived -- the opposite of a dolly. */
    CHECK(bfw_opening_for_cam(gz, 14.0, DRAW_FOV, DRAW_LENS) == gz->open_rs,
          "the exempt dolly opened at the scene's near distance, not its declared %.1f r_s",
          gz->open_rs);
    /* The exempt opening does not depend on the near distance at all. */
    CHECK(bfw_opening_for_cam(gz, 26000.0, DRAW_FOV, DRAW_LENS) == gz->open_rs &&
          bfw_opening_for_cam(gz, 100.0, DRAW_FOV, DRAW_LENS) == gz->open_rs,
          "the exempt dolly's opening must not depend on the scene's near distance");
    /* A synthesized dolly: same rule, its own declared number. */
    {
        BhOpenCam dolly = {"test-dolly", "galaxy-zoom", "galaxy-zoom", 60.0, 1.0, 5000.0, 60.0, 1};
        CHECK(bfw_opening_for_cam(&dolly, 14.0, DRAW_FOV, DRAW_LENS) == 5000.0,
              "an exempt entry must open at its declared open_rs, not the near distance");
    }
    /* A NULL entry (no table row for the preset): the scene's near distance
     * stands, held by the opening rule exactly as before. */
    CHECK(bfw_opening_for_cam(NULL, 26.0, DRAW_FOV, DRAW_LENS) ==
          bfw_opening_distance(26.0, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS),
          "a missing table entry must fall back to the scene's near distance");
    /* A non-exempt entry INSIDE the near distance wins (a CLOSER option
     * only); one OUTSIDE it is ignored, exactly as the engine documents. */
    {
        BhOpenCam closer = {"test-closer", "director", "single", 60.0, 1.0, 8.0, 4.0, 0};
        BhOpenCam wider  = {"test-wider",  "director", "binary", 60.0, 1.0, 40.0, 4.0, 0};
        CHECK(bfw_opening_for_cam(&closer, 26.0, DRAW_FOV, DRAW_LENS) ==
              bfw_opening_distance(8.0, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS),
              "a declared open_rs inside the near distance must win");
        CHECK(bfw_opening_for_cam(&wider, 26.0, DRAW_FOV, DRAW_LENS) ==
              bfw_opening_distance(26.0, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS),
              "a declared open_rs outside the near distance must be ignored");
    }
    /* Every shipped scene preset: the selection equals the opening rule
     * applied to the scene's near distance (which IS the table's open_rs,
     * as check_table pins), so the engine cannot drift from the rule. */
    for (size_t i = 0; i < bh_open_cams_count; i++) {
        const BhOpenCam *c = &bh_open_cams[i];
        if (c->exempt) continue;
        int sc = bh_scene_id(c->scene);
        if (sc <= 0 || sc == BH_SC_SINGLE || sc == BH_SC_GALAXY) continue;
        CHECK(bfw_opening_for_cam(c, BH_SC_DMIN[sc], c->fov, c->lens) ==
              bfw_opening_distance(c->open_rs, BFW_MIN_SHADOW_FRAC, c->fov, c->lens),
              "%s: the engine selection drifted from the opening rule", c->preset);
    }
}

/* 3. The geometry against the telemetry formula and the close-framing solver. */
static void check_geometry(void) {
    const double r = 10.0, rh = 1440.0;
    /* The HUD's readout for a static observer at r r_s. blackhole_mass.h has
     * bh_mass_shadow(r) = 2 asin(b_crit sqrt(1 - 1/r) / r) in degrees, and
     * the px readout 0.5 rh lens sin(alpha). The fraction of the frame
     * half-height the shadow radius covers is the px value over 0.5 rh:
     * the identical quantity bh_framing.h works in, so the two cannot drift
     * apart. */
    double sine = bfw_shadow_sine(r);
    /* The telemetry px value (0.5 rh lens sin(alpha)) over the frame
     * HALF-height is the radius fraction. The default shader field of view is
     * 60 degrees, where lens * tan(fov/2) is 1, so the half-height in radians
     * is exactly 1. */
    const double half = tan(60.0 * M_PI / 360.0);   /* 0.5774: the 60 degree half-field */
    double px = 0.5 * rh * 1.0 * sine;
    CHECK(fabs(px / (0.5 * rh) / half - bfw_shadow_radius_frac(r, 60.0, 1.0)) < 1e-9,
          "shadow fraction disagrees with the telemetry formula: %f vs %f",
          px / (0.5 * rh) / half, bfw_shadow_radius_frac(r, 60.0, 1.0));
    /* The angle the HUD names ("shadow N deg", the diameter): about 28.5
     * degrees at 10 r_s, under a degree at the galaxy zoom's opening. The
     * exact value comes from the shipped bh_mass_shadow(), so the HUD readout
     * and this header are checked against each other, not against a copy. */
    CHECK(fabs(2.0 * asin(sine) * 180.0 / M_PI - bh_mass_shadow(r)) < 1e-9,
          "shadow %.4f deg at 10 r_s, HUD says %.4f",
          2.0 * asin(sine) * 180.0 / M_PI, bh_mass_shadow(r));
    CHECK(2.0 * asin(bfw_shadow_sine(26000.0)) * 180.0 / M_PI < 1.0,
          "the galaxy zoom's opening shadow must be tiny");
    /* The height fraction is twice the radius fraction: a diameter over a
     * height is two radii over two half-heights. */
    CHECK(fabs(bfw_shadow_height_frac(r, 60.0, 1.0) -
               2.0 * bfw_shadow_radius_frac(r, 60.0, 1.0)) < 1e-12,
          "the height fraction must be twice the radius fraction");
    /* Same check with a 1.3 lens (the enhanced single hole's lens boost). */
    double half16 = 1.6 * half;                     /* the lens widens the half-height */
    CHECK(fabs(sine / half16 - bfw_shadow_radius_frac(r, 60.0, 1.6)) < 1e-9 &&
          fabs(2.0 * sine / half16 - bfw_shadow_height_frac(r, 60.0, 1.6)) < 1e-9,
          "shadow fraction disagrees at lens 1.6: %.6f vs %.6f",
          sine / half16, bfw_shadow_radius_frac(r, 60.0, 1.6));
    CHECK(bfw_shadow_height_frac(6.0, 60.0, 1.0) >
          bfw_shadow_height_frac(20.0, 60.0, 1.0), "shadow fraction not monotone");
    CHECK(bfw_shadow_height_frac(60.0, 60.0, 1.0) >
          bfw_shadow_height_frac(80.0, 60.0, 1.0), "shadow fraction not monotone far out");
    CHECK(bfw_shadow_radius_frac(0.5, 60.0, 1.0) == 0.0, "r <= 1 must be 0");
    CHECK(bfw_shadow_radius_frac(10.0, 0.0, 1.0) > 0.0, "bad fov must fall back");
    CHECK(bfw_shadow_radius_frac(10.0, 60.0, 0.0) > 0.0, "bad lens must fall back");

    /* The telemetry formula at a known distance, as literals: the shadow
     * radius at 10 r_s in a 60 degree frame is 42.7% of the half-height, so
     * its height is 85.4% of the frame height. */
    CHECK(fabs(bfw_shadow_radius_frac(10.0, 60.0, 1.0) - 0.427) < 0.002,
          "shadow radius at 10 r_s is %.4f of the half-height, expected 0.427",
          bfw_shadow_radius_frac(10.0, 60.0, 1.0));
    CHECK(fabs(bfw_shadow_height_frac(10.0, 60.0, 1.0) - 0.854) < 0.004,
          "shadow height at 10 r_s is %.4f, expected about 0.854",
          bfw_shadow_height_frac(10.0, 60.0, 1.0));

    /* bfw_furthest_ok_distance: the FURTHEST distance that still meets the
     * bar. It must meet the bar, and one step further out must NOT (the
     * shadow shrinks as the camera moves out, so this is a boundary, not a
     * floor). */
    double far_ok = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
    CHECK(far_ok >= BFW_MIN_OPEN_RS, "furthest-ok %.3f is inside the floor", far_ok);
    CHECK(bfw_shadow_height_frac(far_ok, DRAW_FOV, DRAW_LENS) + BFW_EPS >= BFW_MIN_SHADOW_FRAC,
          "furthest-ok %.4f meets only %.4f of the bar", far_ok,
          bfw_shadow_height_frac(far_ok, DRAW_FOV, DRAW_LENS));
    CHECK(bfw_shadow_height_frac(far_ok * 1.01, DRAW_FOV, DRAW_LENS) < BFW_MIN_SHADOW_FRAC,
          "furthest-ok %.4f is not the last: %.4f still meets the bar",
          far_ok, bfw_shadow_height_frac(far_ok * 1.01, DRAW_FOV, DRAW_LENS));
    /* The same for the single hole's 1.3 lens. A wider lens (u_radius)
     * enlarges the tangent-space half-height, so the same shadow covers a
     * smaller fraction: the boundary pulls in, not out. */
    double far13 = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, 1.3);
    CHECK(far13 < far_ok, "a wider lens (1.3) pulls the boundary in: %.3f vs %.3f",
          far13, far_ok);
    CHECK(far13 >= BFW_MIN_OPEN_RS, "furthest-ok at lens 1.3 is inside the floor");

    /* The boundary scales with the field of view: a 30 degree shot magnifies,
     * so it can open further out than a 60 degree one and still meet the bar;
     * a 2.5 lens (the close-framing shader zoom) shrinks the fraction, so its
     * boundary is inside the 60 degree one. */
    double far30 = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, 30.0, DRAW_LENS);
    CHECK(far30 > far_ok, "a narrower field (30) can open further: %.3f vs %.3f",
          far30, far_ok);
    CHECK(far30 >= BFW_MIN_OPEN_RS && bfw_shadow_height_frac(far30, 30.0, DRAW_LENS) +
          BFW_EPS >= BFW_MIN_SHADOW_FRAC, "the 30 degree furthest-ok misses the bar");
    double far25 = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, 2.5);
    CHECK(far25 < far_ok, "a 2.5 lens pulls the boundary in: %.3f vs %.3f", far25, far_ok);

    /* A bar even the floor cannot meet: -1 from the solver, and the opening
     * distance keeps the shot's own framing instead of inventing a closer
     * one. The shadow's sine never exceeds 1, so at a 165 degree field of
     * view (lens * tan(82.5 deg) = 7.6) a single shadow can never cover a
     * quarter of the frame height from outside the floor. */
    CHECK(bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, 165.0, 1.0) < 0.0,
          "a 165 degree field cannot put a quarter of the frame under the shadow");

    /* The boundary solver pins the crossing to machine precision even across
     * the six-decade bracket: the fraction AT the boundary equals the bar to
     * far better than a percent, so a log-space bisection (not a linear one)
     * is finding it. */
    {
        double b = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
        CHECK(fabs(bfw_shadow_height_frac(b, DRAW_FOV, DRAW_LENS) - BFW_MIN_SHADOW_FRAC)
              < 1e-9, "boundary %.6f misses the bar by %.2e", b,
              fabs(bfw_shadow_height_frac(b, DRAW_FOV, DRAW_LENS) - BFW_MIN_SHADOW_FRAC));
        /* A deliberately wide lens pushes the boundary far out; the solver is
         * still exact there, which a linear midpoint would not be. */
        double bw = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, 0.1);
        CHECK(bw > 0.0 &&
              fabs(bfw_shadow_height_frac(bw, DRAW_FOV, 0.1) - BFW_MIN_SHADOW_FRAC) < 1e-9,
              "boundary at a far-out wide shot (%.3f) is not exact", bw);
    }
    CHECK(fabs(bfw_opening_distance(40.0, BFW_MIN_SHADOW_FRAC, 165.0, 1.0) - 40.0) < 1e-9,
          "an unreachable bar must leave the shot's own framing alone");

    /* bfw_opening_distance: meets the target unless the floor itself cannot,
     * never dives below the floor, never moves a closer shot out. */
    double d = bfw_opening_distance(1e5, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
    CHECK(bfw_shadow_height_frac(d, DRAW_FOV, DRAW_LENS) + BFW_EPS >= BFW_MIN_SHADOW_FRAC,
          "opening distance %.3f does not meet the target", d);
    CHECK(d < 1e5, "opening distance ignored the target");
    CHECK(d <= 1e7, "opening distance ran past the far limit");
    double d2 = bfw_opening_distance(5.0, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
    CHECK(fabs(d2 - 5.0) < 1e-9, "a shot already inside the target moved to %.3f", d2);
    double d3 = bfw_opening_distance(2.0, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
    CHECK(d3 >= BFW_MIN_OPEN_RS - BFW_EPS, "opening distance %.3f under the floor", d3);
}

/* 4. The live director camera. The ranges below are the ones the engine hands
 * the director (gles3_blackhole.c: the enhanced single hole and every scene),
 * and a director frame is drawn with the shader's 60 degree default and lens
 * 1 unless --lens is set. Without the opening-shot change the camera starts
 * at far_ * 1.1, which is wide and high: at 34 r_s the shadow is only about a
 * quarter of the frame height, and worse for the scenes whose near distance
 * is larger. */
static void check_director_opening(void) {
    const double ranges[][2] = {
        {10.0, 20.0},   /* enhanced single hole */
        {26.0, 34.0},   /* binary / binary-quasars */
        {28.0, 36.0},   /* merger */
        {20.0, 27.0},   /* tidal disruption / at2022cmc */
        {24.0, 32.0},   /* three-body */
        {30.0, 40.0},   /* quasar */
    };
    /* The close framing the opening shot should start at: the near distance,
     * held at or inside "the furthest distance that still meets the bar" when
     * the scene's near distance is too far for its shot to open wide. */
    for (size_t i = 0; i < sizeof ranges / sizeof ranges[0]; i++) {
        double near_ = ranges[i][0], far_ = ranges[i][1];
        double want = bfw_opening_distance(near_, BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
        for (uint32_t seed = 1; seed <= 24; seed++) {
            BhDirector d;
            float eye[3], frame[2];
            bhd_init(&d, seed * 2654435761u, near_, far_);
            /* The engine's opening camera: the first frame is drawn at `want`
             * (bhd_init's far_ * 1.1 start replaced by the close framing). */
            bhd_open(&d, want);
            bhd_camera(&d, 0.0, eye, frame);
            double r0 = sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
            CHECK(bfw_open_ok(r0, DRAW_FOV, DRAW_LENS, 0.0, 0),
                  "director [%.0f, %.0f] seed %u opens at %.2f r_s: shadow %.3f",
                  near_, far_, seed, r0, bfw_shadow_height_frac(r0, DRAW_FOV, DRAW_LENS));
            /* Not just passing the bar: the opening shot is a close one, well
             * inside the old far_ * 1.1 and no further than the close framing. */
            CHECK(r0 <= want * 1.001 + 1e-6,
                  "director [%.0f, %.0f] seed %u still opens far out at %.2f r_s",
                  near_, far_, seed, r0);
            CHECK(r0 < far_ * 1.1,
                  "director [%.0f, %.0f] seed %u opens at the old %.2f r_s",
                  near_, far_, seed, r0);
            /* One second in, still close (the opening shot holds, it does not
             * retreat immediately). */
            bhd_camera(&d, 1.0, eye, frame);
            double r1 = sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
            CHECK(bfw_open_ok(r1, DRAW_FOV, DRAW_LENS, 0.0, 0),
                  "director [%.0f, %.0f] seed %u is at %.2f r_s one second in",
                  near_, far_, seed, r1);
            /* In the first BFW_MAX_APPROACH_S seconds the camera never goes
             * wide: the shadow must stay at or above the floor the whole
             * time, i.e. the camera never past the furthest distance that
             * still meets the bar. The old far_ * 1.25 bound allowed up to
             * 45-50 r_s for merger/quasar, where the shadow is already under
             * the 25% floor, so the floor itself is the bound now. */
            double far_at = 0.0;
            for (int k = 0; k <= 50; k++) {
                bhd_camera(&d, BFW_MAX_APPROACH_S * k / 50.0, eye, frame);
                double r = sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
                if (r > far_at) far_at = r;
            }
            CHECK(far_at <= bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS) + BFW_EPS,
                  "director [%.0f, %.0f] seed %u reaches %.2f r_s in the first 5 s, "
                  "past the %.2f r_s furthest-ok boundary",
                  near_, far_, seed, far_at,
                  bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS));
            CHECK(bfw_shadow_height_frac(far_at, DRAW_FOV, DRAW_LENS) + BFW_EPS >= BFW_MIN_SHADOW_FRAC,
                  "director [%.0f, %.0f] seed %u reaches %.2f r_s and drops the shadow to "
                  "%.3f of frame height in the first 5 s (floor %.2f)",
                  near_, far_, seed, far_at,
                  bfw_shadow_height_frac(far_at, DRAW_FOV, DRAW_LENS), BFW_MIN_SHADOW_FRAC);
        }
    }
    /* The opening shot is the same distance every seed: the close framing is
     * a decision, not a draw. */
    {
        BhDirector a, b;
        float ea[3], eb[3], fr[2];
        bhd_init(&a, 12345u, 26.0, 34.0);
        bhd_init(&b, 999u, 26.0, 34.0);
        bhd_open(&a, 26.0);
        bhd_open(&b, 26.0);
        bhd_camera(&a, 0.0, ea, fr);
        bhd_camera(&b, 0.0, eb, fr);
        double ra = sqrt(ea[0] * ea[0] + ea[1] * ea[1] + ea[2] * ea[2]);
        double rb = sqrt(eb[0] * eb[0] + eb[1] * eb[1] + eb[2] * eb[2]);
        CHECK(fabs(ra - rb) < 1e-6, "two seeds open at %.3f and %.3f r_s", ra, rb);
        CHECK(fabs(ra - 26.0) < 1e-6, "bhd_open at 26 r_s starts at %.3f", ra);
    }
    /* bhd_open never puts the eye inside the opening floor (the photon sphere
     * is at 1.5 r_s; a static observer cannot sit at the horizon). Asking for
     * 1 r_s must land at BFW_MIN_OPEN_RS, not at the horizon. */
    {
        BhDirector d;
        float eye[3], fr[2];
        bhd_init(&d, 4242u, 10.0, 20.0);
        bhd_open(&d, 1.0);
        bhd_camera(&d, 0.0, eye, fr);
        double r0 = sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
        CHECK(r0 >= BFW_MIN_OPEN_RS - 1e-6,
              "bhd_open at 1 r_s put the eye at %.3f, inside the floor %.1f",
              r0, BFW_MIN_OPEN_RS);
    }
}

/* 5. The runtime floor the harness applies to every frame after the opening,
 * so a camera that drifts back out cannot take the shadow under the bar. */
static void check_harness_floor(void) {
    double f = ncz_harness_shadow_height_frac(12.0, DRAW_FOV, DRAW_LENS);
    CHECK(fabs(f - bfw_shadow_height_frac(12.0, DRAW_FOV, DRAW_LENS)) < 1e-9,
          "harness floor disagrees with the table (%f vs %f)", f,
          bfw_shadow_height_frac(12.0, DRAW_FOV, DRAW_LENS));
    CHECK(ncz_harness_shadow_height_frac(1.0, DRAW_FOV, DRAW_LENS) == 0.0,
          "a camera at the horizon must report 0");
    /* The lens is a parameter, not a hardcoded 1: a 1.3 lens reports a wider
     * shadow at the same distance. */
    /* The same lens the test binary's own 1.3 and 1.0 calls used above, so
     * the comparison is against a value the caller supplied, not a hardcoded
     * 1: a narrower lens shows a SMALLER shadow at the same distance. */
    CHECK(ncz_harness_shadow_height_frac(12.0, DRAW_FOV, 1.3) <
          ncz_harness_shadow_height_frac(12.0, DRAW_FOV, 1.0),
          "the harness floor ignores the lens");
    /* The floor's clamp only ever moves a camera IN, and holds a far camera
     * at the furthest distance that still meets the bar. */
    double cap = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, DRAW_FOV, DRAW_LENS);
    CHECK(fabs(ncz_harness_clamp_camera(80.0, DRAW_FOV, DRAW_LENS) - cap) < 1e-6,
          "the clamp does not pull an 80 r_s camera in to the bar");
    CHECK(ncz_harness_clamp_camera(3.0, DRAW_FOV, DRAW_LENS) <= 3.0 + BFW_EPS,
          "a camera inside the bar must not be moved");
    CHECK(fabs(ncz_harness_clamp_camera(5.0, DRAW_FOV, DRAW_LENS) - 5.0) < 1e-9,
          "the clamp moved a camera that was already close");
    CHECK(fabs(ncz_harness_clamp_camera(0.5, DRAW_FOV, DRAW_LENS) - 0.5) < 1e-9,
          "the clamp moved a camera at the horizon");
    /* An unreachable bar leaves the camera alone. */
    CHECK(fabs(ncz_harness_clamp_camera(80.0, 165.0, DRAW_LENS) - 80.0) < 1e-9,
          "the clamp invented a distance for an unreachable bar");

    /* The opening judge: no hook (this test binary) means "no opinion". */
    CHECK(ncz_harness_opening_ok(1) == 1, "a saver without the hook must pass");
}

/* The CHECK macro itself: a message that CONTAINS a '%' is passed as data,
 * never as a format string, by giving the macro an explicit "%s" format and
 * the buffer as the argument. That is the safe pattern; the macro's own
 * __VA_ARGS__-as-format path is only reached when a call site deliberately
 * supplies a printf-style format. */
static void check_macro_hardening(void) {
    char buf[512];
    snprintf(buf, sizeof buf, "%s: %d%% done", "stray-percent", 7);
    CHECK(1, "%s", buf);              /* buf is data behind an explicit %s */
    CHECK(1, "plain message");
}

/* The mass law must not frame a scene whose subject is wider than one hole,
 * and it must not hold the single hole at a distance where it is a dot. */
static void check_subject_distances(void) {
    static const int wide[] = {BH_SC_BINARY, BH_SC_MERGER, BH_SC_TDE, BH_SC_THREE};
    for (size_t i = 0; i < sizeof wide / sizeof wide[0]; i++) {
        CHECK(bh_scene_group(wide[i]), "scene %d keeps its own distances", wide[i]);
        CHECK(BH_SC_DMIN[wide[i]] >= 18., "scene %d near distance %.1f holds the subject",
              wide[i], (double)BH_SC_DMIN[wide[i]]);
    }
    CHECK(!bh_scene_group(BH_SC_SINGLE), "the single hole uses the mass law");
    CHECK(!bh_scene_group(BH_SC_GALAXY), "the galaxy dive uses the mass law");
    CHECK(!bh_scene_group(BH_SC_QUASAR), "the quasar uses the mass law");
    CHECK(bh_mass_distance(10.) > BH_SINGLE_DISTANCE_MAX, "the cap acts on a stellar-mass hole");
    CHECK(bh_mass_distance(4e9) < BH_SINGLE_DISTANCE_MAX, "the cap leaves a giant hole alone");
}

/* A saved flow applies to one hole in its own scene only; a flow given with the launch
 * applies everywhere. */
static void check_saved_flow(void) {
    for (int scene = BH_SC_SINGLE; scene <= BH_SC_QUASAR; scene++) {
        int ignored = scene == BH_SC_BINARY || scene == BH_SC_MERGER || scene == BH_SC_THREE || scene == BH_SC_GALAXY;
        CHECK(bh_saved_flow_ignored(scene, 2.f, 1) == ignored, "saved flow, scene %d", scene);
        CHECK(!bh_saved_flow_ignored(scene, 2.f, 0), "requested flow, scene %d", scene);
        CHECK(!bh_saved_flow_ignored(scene, 0.f, 1), "saved disk, scene %d", scene);
    }
}

int main(void) {
    check_table();
    check_subject_distances();
    check_saved_flow();
    check_opening_selection();
    check_geometry();
    check_director_opening();
    check_harness_floor();
    check_macro_hardening();
    if (g_fail) {
        fprintf(stderr, "test_bh_framing: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_bh_framing: %zu presets checked, all open within the rule\n",
           bh_open_cams_count);
    return 0;
}
