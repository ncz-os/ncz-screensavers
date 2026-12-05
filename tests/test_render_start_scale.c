/* SPDX-License-Identifier: Apache-2.0 */
/* Start-scale policy for the shared GLES3 harness.
 *
 * On a weak GPU class the harness starts shader hacks at half resolution so
 * the heaviest shaders stay smooth, unless the hack says it wants the native
 * resolution: a linked ncz_hack_native_scale() that returns 1.
 *
 * The harness lives in gles3_harness.c and pulls in the Wayland/EGL plumbing,
 * so the policy expression is restated here in its own small function. Keep it
 * identical to the weak-class branch in hack_init_once() of gles3_harness.c.
 *
 * This program is built twice (see meson.build):
 *
 *   1. with a weak ncz_hack_native_scale() that returns 1, standing in for the
 *      Black Hole hook: a weak class must start at 1.0;
 *   2. with no definition at all, standing in for an ordinary hack: a weak
 *      class still starts at 0.5.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>

#include "ncz_render.h"

/* The hook is linked weakly, exactly as in gles3_harness.c. */
extern int ncz_hack_native_scale(void) __attribute__((weak));

/* The weak-class start scale, mirrored from hack_init_once(). The hook is
 * called directly: with no definition linked the weak reference is NULL, which
 * this program must notice rather than lean on. NCZ_NO_HOOK builds an ordinary
 * hack with no hook at all, so that check is compiled out there. */
double ncz_start_scale(int scale_is_set, double configured, const char *gpu_class) {
    double rscale = configured;
#ifndef NCZ_NO_HOOK
    if (!scale_is_set && !strcmp(gpu_class, "weak") &&
        !(ncz_hack_native_scale && ncz_hack_native_scale()))
        rscale = 0.5;
#else
    (void)ncz_hack_native_scale;
    if (!scale_is_set && !strcmp(gpu_class, "weak"))
        rscale = 0.5;
#endif
    return rscale;
}

#ifdef NCZ_EXPECT_NATIVE
/* The stand-in hook must be linked: an NCZ_EXPECT_NATIVE run that lost its
 * definition would otherwise pass without testing anything. */
int ncz_hook_is_linked(void) { return ncz_hack_native_scale != NULL; }
#endif

int main(void) {
    int fails = 0;
    double s;

#ifdef NCZ_EXPECT_NATIVE
    if (!ncz_hook_is_linked()) {
        fprintf(stderr, "FAIL: the native-scale hook was not linked\n");
        return 1;
    }
#endif

    /* A measured weak GPU with no explicit user scale. */
    s = ncz_start_scale(0, 1.0, "weak");
    printf("weak class start scale: %.2f\n", s);
#ifdef NCZ_EXPECT_NATIVE
    if (s != 1.0) {
        fprintf(stderr, "FAIL: weak class started at %.2f, expected 1.00\n", s);
        fails++;
    }
#else
    if (s != 0.5) {
        fprintf(stderr, "FAIL: weak class started at %.2f, expected 0.50\n", s);
        fails++;
    }
#endif

    /* Strong and mid classes are untouched everywhere. */
    if (ncz_start_scale(0, 1.0, "strong") != 1.0 ||
        ncz_start_scale(0, 1.0, "mid") != 1.0) {
        fprintf(stderr, "FAIL: strong/mid class start scale changed\n");
        fails++;
    }
    /* A render scale the user chose is never overridden. */
    if (ncz_start_scale(1, 0.75, "weak") != 0.75) {
        fprintf(stderr, "FAIL: explicit user scale overridden on a weak class\n");
        fails++;
    }
    /* The value is a valid controller start scale. */
    if (ncz_start_scale(0, 1.0, "weak") < NCZ_RENDER_SCALE_MIN ||
        ncz_start_scale(0, 1.0, "weak") > NCZ_RENDER_SCALE_MAX) {
        fprintf(stderr, "FAIL: start scale outside the controller range\n");
        fails++;
    }

    if (fails) {
        fprintf(stderr, "%d check(s) failed\n", fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
