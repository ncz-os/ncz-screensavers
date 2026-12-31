/* SPDX-License-Identifier: Apache-2.0 */
/* gles3_harness.h - the frame-loop side of the opening-camera rule.
 *
 * src/bh_framing.h owns the rule and the geometry. This is how the shared
 * harness holds a saver to it: the frame the harness numbers 1 is judged --
 * it logs the shadow's angular size and its fraction of the frame height,
 * and a frame 1 under the bar is raised as an error by the harness. The
 * clamp below is the same boundary for a holder of a per-frame camera: it
 * pulls a camera back in whenever the subject would shrink under the bar
 * (the "no long far-out approach" half of the rule). The engine calls it on
 * the cameras it publishes per frame; the director's later chapter shots are
 * the show's deliberate framing, not the opening camera, so the cap does not
 * pull them in.
 *
 * A saver opts in with the weak hook ncz_hack_shadow_height_frac(), which
 * returns the shadow height as a fraction of the frame height for the frame
 * about to be drawn and writes the telemetry angle (degrees) to *deg_out, or
 * returns a negative value when the saver has no shadow to report (most
 * savers). The harness otherwise knows nothing about any saver, and a saver
 * without the hook behaves exactly as before: one weak-call test per frame,
 * no log line. The Black Hole engine implements the hook in
 * src/gles3_blackhole.c.
 *
 * Header-only on purpose: it is included by src/gles3_harness.c (and its SDL
 * sibling) with no new translation unit to link, and by
 * tests/test_bh_framing.c, which compiles it without the weak hook. Every
 * function is `static inline` so the header links from any number of
 * translation units.
 */
#ifndef GLES3_HARNESS_H
#define GLES3_HARNESS_H
#include <math.h>
#include <stdio.h>
#include "bh_framing.h"

/* Shadow height as a fraction of the frame height at distance r_rs (in r_s)
 * with the given vertical field of view and lens. The same number
 * src/bh_framing.h gives the cameras and the docs table. */
static inline double ncz_harness_shadow_height_frac(double r_rs, double fov_deg,
                                                    double lens) {
    if (!(r_rs > 1.0)) return 0.0;
    return bfw_shadow_height_frac(r_rs, fov_deg, lens);
}

/* Distance cap for a camera at r_rs: "where it is" or "the furthest distance
 * at which the shadow still covers BFW_MIN_SHADOW_FRAC", whichever is further
 * in. The shadow shrinks as the camera moves out, so a camera past that
 * boundary shows too small a shadow; this holds it AT the boundary. Never
 * moves a camera in, so a shot already inside the target is bit-for-bit
 * untouched. */
static inline double ncz_harness_clamp_camera(double r_rs, double fov_deg,
                                              double lens) {
    if (!(r_rs > 1.0)) return r_rs;
    double limit = bfw_furthest_ok_distance(BFW_MIN_SHADOW_FRAC, fov_deg, lens);
    if (limit <= 0.0) return r_rs;   /* the bar is unreachable here: leave it */
    return r_rs <= limit ? r_rs : limit;
}

#ifndef NCZ_HOOK_WEAK
#define NCZ_HOOK_WEAK __attribute__((weak))
#endif
/* The saver's own readout, if it opts in. Weak: absent for every other hack. */
extern double ncz_hack_shadow_height_frac(double *deg_out) NCZ_HOOK_WEAK;

/* Frame 1: the opening camera, once per process, in the [diag] stream the
 * frame dump and the stats use. */
static inline void ncz_harness_log_opening(unsigned long frame, double shadow_deg,
                                           double height_frac) {
    if (frame != 1) return;
    if (shadow_deg > 0.0)
        fprintf(stderr, "[diag] opening camera: shadow %.1f deg, %.0f%% of frame "
                        "height (floor %.0f%%)\n",
                shadow_deg, height_frac * 100.0, BFW_MIN_SHADOW_FRAC * 100.0);
    else
        fprintf(stderr, "[diag] opening camera: shadow %.0f%% of frame height "
                        "(floor %.0f%%)\n",
                height_frac * 100.0, BFW_MIN_SHADOW_FRAC * 100.0);
}

/* One frame: ask the saver and report whether the opening camera is close
 * enough. Returns 1 when the saver has no opinion (no hook, or a negative
 * readout) so every other saver keeps the harness's old behaviour. The hook
 * is asked on EVERY frame -- the readout is what the [diag] log prints, and
 * the judge needs the current frame's fraction to know which frame it is
 * judging -- but only frame 1 is JUDGED: its verdict can fail the process.
 * After frame 1 the clamp keeps the camera, and a show that deliberately
 * pulls back later is not the opening shot, so later frames always pass. */
static inline int ncz_harness_opening_ok(unsigned long frame) {
    /* Neutral for a saver with no shadow readout: every saver but the black
     * hole lacks the hook and must keep the harness's old behaviour. */
    if (!ncz_hack_shadow_height_frac) return 1;
    double deg = 0.0;
    double frac = ncz_hack_shadow_height_frac(&deg);
    if (frac < 0.0) {
        /* The hook exists but has no single resolved eye for this frame (the
         * legacy analytic paths, or a frame before the first draw). Neutral,
         * not a silent pass: say so on frame 1 so a broken integration is
         * visible in the [diag] stream rather than mistaken for success. */
        if (frame == 1)
            fprintf(stderr, "[diag] opening camera: no resolved eye on frame 1 "
                            "(shadow not reported)\n");
        return 1;
    }
    ncz_harness_log_opening(frame, deg, frac);
    if (frame != 1) return 1;
    return frac + BFW_EPS >= BFW_MIN_SHADOW_FRAC;
}

#endif
