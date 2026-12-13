/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_framing_hook.c - the harness opening judge with the saver hook DEFINED.
 *
 * tests/test_bh_framing.c exercises the harness with NO hook installed (every
 * other saver): ncz_harness_opening_ok() must return 1 ("no opinion"). This
 * companion binary defines the weak hook ncz_hack_shadow_height_frac() -- the
 * same symbol src/gles3_blackhole.c defines for the Black Hole engine -- so
 * the judged frame-1 path actually runs: the judge reads the hook's height
 * fraction on every frame (the readout is what the [diag] log prints), logs
 * it on frame 1, and returns whether frame 1 meets the floor. Frames after
 * the first always pass -- a show that pulls back later is not the opening
 * shot -- but the hook is still asked, once per frame.
 *
 * The engine's bh_shadow_reading() (src/gles3_blackhole.c) is the producer the
 * harness consumes; it is static and needs the GL engine state, so it cannot
 * be linked here. What this test pins is the contract between the two: the
 * judge compares the hook's fraction against BFW_MIN_SHADOW_FRAC with BFW_EPS,
 * treats a negative readout as "no single resolved eye" (neutral), and judges
 * frame 1 only. The fraction/angle geometry the producer computes is the same
 * bfw_shadow_height_frac()/bh_mass_shadow() pair test_bh_framing.c checks
 * against the telemetry formula.
 *
 * Build and run (no hook binary first, so the weak symbol is absent here):
 *   cc -std=c11 -O2 -Wall -Wextra -Isrc -o tests/test_bh_framing_hook \
 *      tests/test_bh_framing_hook.c -lm
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bh_framing.h"
#include "gles3_harness.h"

static int g_fail;
/* Format-string-safe CHECK, the same contract as tests/test_bh_framing.c:
 * the message arguments are a printf-style format plus its values, but the
 * helper carries __attribute__((format(printf, ...))) so the compiler checks
 * every call site (-Wformat=2) -- that attribute IS the stray-'%'
 * protection, so no run-time scan of the rendered text is made here (it
 * would false-positive on a legitimate literal '%', e.g. "100%% done"). What
 * is checked at run time is the render itself: a negative result or
 * truncation, either of which would hide the real failure reason. The
 * failure line is emitted through a fixed "%s" format so the rendered text
 * is never re-parsed as a format string. */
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

/* The fake saver's readout, set per check. */
static double g_frac;      /* what the hook returns */
static double g_deg;       /* what the hook writes to *deg_out */
static int g_hook_calls;   /* how many times the judge asked */

/* The weak hook, defined strongly here so ncz_harness_opening_ok()'s weak
 * reference resolves to it (the same linkage src/gles3_blackhole.c uses). */
double ncz_hack_shadow_height_frac(double *deg_out) {
    g_hook_calls++;
    if (deg_out) *deg_out = g_deg;
    return g_frac;
}

int main(void) {
    /* A compliant opening: the hook reports a shadow above the floor, so the
     * judge passes frame 1 and logs the readout. */
    g_frac = 0.5; g_deg = 28.0; g_hook_calls = 0;
    CHECK(ncz_harness_opening_ok(1) == 1,
          "a frame-1 shadow of %.2f (floor %.2f) must pass", g_frac, BFW_MIN_SHADOW_FRAC);
    CHECK(g_hook_calls == 1, "the judge must ask the hook exactly once, asked %d", g_hook_calls);

    /* A failing opening: the hook reports a shadow under the floor, so the
     * judge fails frame 1 -- this is the return value the harness raises as an
     * error (src/gles3_harness.c draw_and_swap). */
    g_frac = 0.1; g_deg = 5.0; g_hook_calls = 0;
    CHECK(ncz_harness_opening_ok(1) == 0,
          "a frame-1 shadow of %.2f under the floor %.2f must fail", g_frac, BFW_MIN_SHADOW_FRAC);
    CHECK(g_hook_calls == 1, "the judge must ask the hook exactly once, asked %d", g_hook_calls);

    /* The boundary: exactly at the floor passes (the judge carries BFW_EPS),
     * and one epsilon under fails. */
    g_frac = BFW_MIN_SHADOW_FRAC; g_deg = 20.0;
    CHECK(ncz_harness_opening_ok(1) == 1, "a shadow exactly at the floor must pass");
    g_frac = BFW_MIN_SHADOW_FRAC - 2.0 * BFW_EPS; g_deg = 20.0;
    CHECK(ncz_harness_opening_ok(1) == 0, "a shadow a hair under the floor must fail");

    /* No single resolved eye: a negative readout is neutral (return 1), not a
     * silent pass -- the judge says so on frame 1 and keeps every other saver's
     * old behaviour. */
    g_frac = -1.0; g_deg = 0.0; g_hook_calls = 0;
    CHECK(ncz_harness_opening_ok(1) == 1, "a negative readout must be neutral (pass)");
    CHECK(g_hook_calls == 1, "the judge must still ask the hook, asked %d", g_hook_calls);

    /* Only frame 1 is JUDGED (its verdict can fail the process); every frame
     * still ASKS the hook, because the readout is logged per frame and the
     * judge must see the current frame's fraction to know which frame it is
     * judging. So the call count is 1 per ncz_harness_opening_ok() call --
     * frame 2 and frame 60 each ask once -- while their verdicts are always
     * "pass" no matter what the hook reports: a show that pulls back later is
     * not the opening shot. */
    g_frac = 0.05; g_deg = 3.0; g_hook_calls = 0;
    CHECK(ncz_harness_opening_ok(2) == 1, "frame 2 must pass even under the floor");
    CHECK(g_hook_calls == 1, "frame 2 must still ask the hook exactly once, asked %d", g_hook_calls);
    g_frac = 0.05; g_deg = 3.0; g_hook_calls = 0;
    CHECK(ncz_harness_opening_ok(60) == 1, "frame 60 must pass even under the floor");
    CHECK(g_hook_calls == 1, "frame 60 must still ask the hook exactly once, asked %d", g_hook_calls);

    /* The judge's fraction is the hook's: the geometry the producer reports is
     * read straight through (the same bfw_shadow_height_frac the engine uses),
     * so a readout the rule would pass is passed by the judge. */
    {
        double r = 10.0;
        g_frac = bfw_shadow_height_frac(r, BFW_DEFAULT_FOV, 1.0);
        g_deg = 28.5;
        CHECK(g_frac >= BFW_MIN_SHADOW_FRAC, "the 10 r_s readout must be above the floor");
        CHECK(ncz_harness_opening_ok(1) == 1, "the 10 r_s readout must pass the judge");
    }

    /* The CHECK macro itself: a message that CONTAINS a '%' is passed as
     * data, never as a format string, by giving the macro an explicit "%s"
     * format and the buffer as the argument. That is the safe pattern. */
    {
        char buf[512];
        snprintf(buf, sizeof buf, "%s: %d%% done", "stray-percent", 7);
        CHECK(1, "%s", buf);          /* buf is data behind an explicit %s */
        CHECK(1, "plain message");
    }

    if (g_fail) {
        fprintf(stderr, "test_bh_framing_hook: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_bh_framing_hook: hook-defined opening judge checks passed\n");
    return 0;
}
