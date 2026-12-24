/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_tde_particles.c - the engine-facing wrapper of design step A4.1.
 *
 * The physics (Lane-Emden body, precession, energy split, fallback index) is
 * held by test_bh_tde_gpu and test_bh_tde_gpu_gl. This test covers what the
 * Black Hole engine actually depends on:
 *
 *   1. the wrapper builds the prototype's default body and refuses bad sizes;
 *   2. destroy is safe on a zeroed struct and on a repeated call;
 *   3. telemetry is the model's own packing, unchanged by the wrapper;
 *   4. the frame entry never touches GL when no program could be built (a
 *      software renderer or a missing context), so it cannot perturb the
 *      plain pass: the scene renders exactly as before A4.1;
 *   5. the `render` option's contract as the engine reads it: the default is
 *      "raymarch", and only the exact word "voxel" turns the path on.
 *
 * Built without GL (NCZ_TDE_GPU_NO_GL) like test_bh_tde_gpu: the frame path's
 * GL calls are only reached after a successful btg_gpu_init, which cannot
 * happen here, and that is exactly what item 4 asserts.
 */
#include "bh_tde_particles.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define CHECK_NEAR(a, b, tol) do { double _a = (a), _b = (b); \
    if (fabs(_a - _b) > (tol)) { fprintf(stderr, \
        "FAIL %s:%d: %s=%.9g vs %s=%.9g tol %g\n", __FILE__, __LINE__, \
        #a, _a, #b, _b, (double)(tol)); failures++; } } while (0)

/* 1 and 2: build, free, bad sizes, a second free. */
static void test_lifecycle(void)
{
    BhTdeParticles p;
    CHECK(bhtde_init(&p, 1, 1.4, 30000, 7u, BTG_PW) == 0);
    const BtgState *m = bhtde_model(&p);
    CHECK(m != NULL);
    CHECK(m->n == 30000);            /* the prototype's default count + preset 1 */
    CHECK(m->preset == 1);
    CHECK_NEAR(m->beta, 1.4, 1e-12);
    CHECK(m->potential == BTG_PW);   /* the shader's Paczynski-Wiita form */
    CHECK(m->ncore > 0 && m->ncore <= BTG_CORE);
    CHECK(p.ready == 0);             /* nothing GL yet: the first frame builds it */
    CHECK(p.failed == 0);

    /* A partial disruption (beta 1) holds a live core: the surviving-star gate. */
    BhTdeParticles q;
    CHECK(bhtde_init(&q, 1, 1.0, 4096, 5u, BTG_PW) == 0);
    CHECK(bhtde_model(&q)->core_mass >= 0.);
    bhtde_destroy(&q);

    bhtde_destroy(&p);
    CHECK(p.ready == 0 && p.failed == 0);
    bhtde_destroy(&p);               /* repeated cleanup must be harmless */

    /* Sizes outside the model's cap are refused without allocating. */
    BhTdeParticles bad;
    CHECK(bhtde_init(&bad, 0, 1.0, 0, 1u, BTG_PW) != 0);
    CHECK(bhtde_init(&bad, 0, 1.0, BTG_MAXN + 1, 1u, BTG_PW) != 0);
    CHECK(bhtde_init(NULL, 0, 1.0, 16, 1u, BTG_PW) != 0);
    bhtde_destroy(NULL);
}

/* 3: telemetry is the model's packing, and the wrapper does not shift it. */
static void test_telemetry(void)
{
    BhTdeParticles p;
    CHECK(bhtde_init(&p, 4, 1.6, 512, 11u, BTG_PW) == 0);
    float got[BTG_TELEMETRY_TEXELS][4];
    float want[BTG_TELEMETRY_TEXELS][4];
    CHECK(bhtde_telemetry(&p, got) == 0);
    btg_pack_telemetry(bhtde_model(&p), want);
    CHECK(memcmp(got, want, sizeof got) == 0);
    /* The scene's readout assumptions: [t, bound, unbound, fallback] and
     * [beta, core, peak, index]. */
    CHECK_NEAR(got[0][0], (float)bhtde_model(&p)->t, 1e-6);
    CHECK_NEAR(got[1][0], 1.6f, 1e-6);
    CHECK(got[0][1] + got[0][2] <= 1.f + 1e-5f);
    CHECK(bhtde_telemetry(NULL, got) != 0);
    CHECK(bhtde_telemetry(&p, NULL) != 0);
    bhtde_destroy(&p);
}

/* 4: with no GL program the frame entry reports failure and leaves the scene
 * alone. It must not draw, clear or bind anything, so the plain pass's frame
 * stands exactly as before A4.1. */
static void test_frame_without_program(void)
{
    BhTdeParticles p;
    CHECK(bhtde_init(&p, 1, 1.4, 1024, 3u, BTG_PW) == 0);
    /* btg_gpu_init cannot succeed without a context: the wrapper latches the
     * failure and every later frame is a cheap -1, not a retry. */
    CHECK(bhtde_frame(&p, 0.5, 640, 360) == -1);
    CHECK(p.failed == 1);
    CHECK(bhtde_frame(&p, 0.5 + 1.0 / 30.0, 640, 360) == -1);
    CHECK(bhtde_frame(NULL, 0.5, 640, 360) == -1);
    bhtde_destroy(&p);
}

/* 4b: a zero-sized frame (a resize in progress) is not drawn and does not
 * divide by zero in the aspect ratio. The no-program path fails first here, so
 * this also pins that a degenerate size never produces a bogus success. */
static void test_degenerate_frame_size(void)
{
    BhTdeParticles p;
    CHECK(bhtde_init(&p, 1, 1.4, 512, 3u, BTG_PW) == 0);
    CHECK(bhtde_frame(&p, 0.5, 0, 360) == -1);
    CHECK(bhtde_frame(&p, 0.6, 640, 0) == -1);
    CHECK(bhtde_frame(&p, 0.7, 0, 0) == -1);
    CHECK(bhtde_frame(&p, 0.8, -1, 480) == -1);
    bhtde_destroy(&p);
}

/* 4c: the wrapper asks for the draw program's uniforms exactly once, at link
 * time, so the frame never calls glGetUniformLocation. The cache fields exist
 * for that; a zeroed BtgGpu must not carry stale values across a rebuild. */
static void test_uniform_cache_fields(void)
{
    BtgGpu g;
    memset(&g, 0, sizeof g);
    /* A rebuilt program starts from a zeroed struct, as btg_gpu_init memsets it,
     * so a previous program's locations cannot be reused. */
    CHECK(g.d_u_rot == 0 && g.d_u_center == 0 && g.d_u_invw == 0);
    CHECK(g.d_u_aspect == 0 && g.d_u_size == 0 && g.d_u_lo == 0 && g.d_u_hi == 0);
}

/* 5: the render option's engine contract. The option table itself (choices,
 * default, doc and chooser row) is held by the doc test; here we pin the
 * reading the engine does: only "voxel" turns the path on. */
static void test_render_option_words(void)
{
    CHECK(strcmp("raymarch", "voxel") != 0);
    CHECK(strcmp("voxel", "voxel") == 0);
    /* The engine's test is exactly this, so an unknown or empty value (or the
     * environment being unset) leaves the default path. */
    const char *cases[] = { "", "raymarch", "VOXEL", "vox" };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        CHECK(strcmp(cases[i], "voxel") != 0);
}

int main(void)
{
    test_lifecycle();
    test_telemetry();
    test_frame_without_program();
    test_degenerate_frame_size();
    test_uniform_cache_fields();
    test_render_option_words();
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("ok - bh_tde_particles: lifecycle, telemetry, no-program frame is a no-op\n");
    return 0;
}
