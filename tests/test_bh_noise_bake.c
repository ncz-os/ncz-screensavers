/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_noise_bake.c - contract test for the Black Hole baked noise field.
 *
 * The Black Hole shader used to evaluate a four-octave value-noise fbm per
 * pixel. The field is now baked once on the CPU into a tileable RGBA8
 * texture (src/bh_noise_bake.c). This test pins the properties the shader
 * and the upload path depend on:
 *
 *   - The bake is deterministic: the same seed gives byte-identical output,
 *     and a different seed gives a different field.
 *   - The field is tileable: the wrapped neighbour columns and rows are
 *     continuous, so GL_REPEAT shows no seam.
 *   - The statistics match the procedural path the shader used: a uniform
 *     lattice (mean ~0.5) and an fbm sum whose mean and spread are close to
 *     the shader's 0.5/0.25/0.125/0.0625 gains over uniform octaves.
 *   - The arguments are validated instead of written past the buffer.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_noise_bake.h"

/* The shader's fbm gains over uniform octaves: the expected mean of the
 * baked fbm sum is sum(gain) * 0.5. */
#define EXPECT_FBM_MEAN (0.5f * 0.9375f)
/* A single interpolated octave: the lattice is uniform (std 1/sqrt(12) =
 * 0.2887) and the smoothstep interpolation smooths it, so the sampled
 * field is a little NARROWER than the lattice. The bound is generous
 * because it only has to catch a field that is wrong by a lot. */
#define EXPECT_OCTAVE_MEAN 0.50
#define EXPECT_OCTAVE_STD_LO 0.15
#define EXPECT_OCTAVE_STD_HI 0.25
/* The fbm sum is the four octaves with the shader's gains, so its spread
 * is much narrower than a single octave's. */
#define EXPECT_FBM_STD_LO 0.08
#define EXPECT_FBM_STD_HI 0.18

static void test_determinism(void) {
    const int N = 128;
    size_t bytes = (size_t)N * N * 4u;
    uint8_t *a = malloc(bytes), *b = malloc(bytes), *c = malloc(bytes);
    assert(a && b && c);
    assert(bh_noise_bake(a, N, 16, BH_NOISE_SEED) == 0);
    assert(bh_noise_bake(b, N, 16, BH_NOISE_SEED) == 0);
    assert(bh_noise_bake(c, N, 16, BH_NOISE_SEED + 1u) == 0);
    assert(memcmp(a, b, bytes) == 0); /* same seed -> same bytes */
    assert(memcmp(a, c, bytes) != 0); /* other seed -> other field */
    free(a); free(b); free(c);
    printf("ok determinism\n");
}

static void test_arguments(void) {
    uint8_t px[4 * 64];
    /* A non-power-of-two size would break the mip chain. */
    assert(bh_noise_bake(px, 63, 16, BH_NOISE_SEED) == -1);
    /* Too small. */
    assert(bh_noise_bake(px, 8, 16, BH_NOISE_SEED) == -1);
    /* Zero cells. */
    assert(bh_noise_bake(px, 64, 0, BH_NOISE_SEED) == -1);
    /* The finest octave (8 x cells) must fit the tile an integer number of
     * times, or the field would not wrap exactly. */
    assert(bh_noise_bake(px, 64, 16, BH_NOISE_SEED) == -1);
    /* A null buffer is rejected, not written. */
    assert(bh_noise_bake(NULL, 64, 8, BH_NOISE_SEED) == -1);
    printf("ok arguments\n");
}

/* The wrapped difference between the last and the first row/column must be
 * no larger than the typical neighbour difference inside the field: a
 * seam would show up as a much larger jump. */
static void test_tileable(void) {
    const int N = 256;
    uint8_t *px = malloc((size_t)N * N * 4u);
    assert(px);
    assert(bh_noise_bake(px, N, 32, BH_NOISE_SEED) == 0);
    for (int ch = 0; ch < 4; ch++) {
        /* Interior neighbour differences, along x and along y. */
        double sx = 0, sy = 0, wx = 0, wy = 0;
        int nx = 0, ny = 0;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N - 1; x++) {
                int d = (int)px[((size_t)y * N + x) * 4 + ch] -
                        (int)px[((size_t)y * N + x + 1) * 4 + ch];
                sx += fabs((double)d);
                nx++;
            }
        for (int y = 0; y < N - 1; y++)
            for (int x = 0; x < N; x++) {
                int d = (int)px[((size_t)y * N + x) * 4 + ch] -
                        (int)px[((size_t)(y + 1) * N + x) * 4 + ch];
                sy += fabs((double)d);
                ny++;
            }
        /* The wrapped pair is the last texel against the first. */
        for (int y = 0; y < N; y++) {
            int d = (int)px[((size_t)y * N + (N - 1)) * 4 + ch] -
                    (int)px[((size_t)y * N + 0) * 4 + ch];
            wx += fabs((double)d);
        }
        for (int x = 0; x < N; x++) {
            int d = (int)px[((size_t)(N - 1) * N + x) * 4 + ch] -
                    (int)px[((size_t)0 * N + x) * 4 + ch];
            wy += fabs((double)d);
        }
        double mx = sx / nx, my = sy / ny;
        double mxw = wx / N, myw = wy / N;
        /* Allow a generous margin: the test is about the absence of a
         * STRUCTURAL seam, not about exact statistics. */
        assert(mxw < mx * 3.0 + 1.0);
        assert(myw < my * 3.0 + 1.0);
    }
    free(px);
    printf("ok tileable\n");
}

static void test_statistics(void) {
    const int N = 512;
    uint8_t *px = malloc((size_t)N * N * 4u);
    assert(px);
    assert(bh_noise_bake(px, N, BH_NOISE_CELLS, BH_NOISE_SEED) == 0);
    for (int ch = 0; ch < 4; ch++) {
        double sum = 0, sum2 = 0;
        size_t n = (size_t)N * N;
        for (size_t i = 0; i < n; i++) {
            double v = px[i * 4 + ch] / 255.0;
            sum += v;
            sum2 += v * v;
        }
        double mean = sum / (double)n;
        double std = sqrt(sum2 / (double)n - mean * mean);
        if (ch == 1) {
            /* The fbm sum: the shader's gains over uniform octaves. */
            assert(fabs(mean - EXPECT_FBM_MEAN) < 0.02);
            assert(std > EXPECT_FBM_STD_LO && std < EXPECT_FBM_STD_HI);
        } else {
            /* A single uniform octave, smoothed by the interpolation. */
            assert(fabs(mean - EXPECT_OCTAVE_MEAN) < 0.02);
            assert(std > EXPECT_OCTAVE_STD_LO && std < EXPECT_OCTAVE_STD_HI);
        }
    }
    free(px);
    printf("ok statistics\n");
}

/* The lattice itself must be uniform, like the shader's hash21: mean 0.5
 * and std 1/sqrt(12) = 0.2887, with no correlation between neighbours.
 * Sampling every 8th texel lands exactly on a lattice point (8 texels per
 * cell at 512 texels and 64 cells).
 *
 * Channel 1 is the fbm SUM, not a single octave, so it is checked
 * separately: its lattice mean is sum(gain) * 0.5 and its spread is the
 * weighted sum of the octaves'. */
static void test_lattice_uniform(void) {
    const int N = 512;
    uint8_t *px = malloc((size_t)N * N * 4u);
    assert(px);
    assert(bh_noise_bake(px, N, BH_NOISE_CELLS, BH_NOISE_SEED) == 0);
    for (int ch = 0; ch < 4; ch++) {
        double sum = 0, sum2 = 0;
        int n = 0;
        for (int y = 0; y < N; y += 8)
            for (int x = 0; x < N; x += 8) {
                double v = px[((size_t)y * N + x) * 4 + ch] / 255.0;
                sum += v;
                sum2 += v * v;
                n++;
            }
        double mean = sum / n;
        double std = sqrt(sum2 / n - mean * mean);
        if (ch == 1) {
            assert(fabs(mean - EXPECT_FBM_MEAN) < 0.02);
            assert(std > EXPECT_FBM_STD_LO && std < EXPECT_FBM_STD_HI);
        } else {
            assert(fabs(mean - 0.5) < 0.02);
            assert(fabs(std - 0.2887) < 0.03);
        }
    }
    free(px);
    printf("ok lattice uniform\n");
}

/* The default configuration must bake without error and use the whole
 * 0..255 range in every channel, so the texture is not wasting bits. The
 * fbm sum (channel 1) is a weighted sum of four octaves, so it cannot
 * reach the extremes: its range is narrower by construction. */
static void test_defaults(void) {
    const int N = BH_NOISE_TEX_SIZE;
    uint8_t *px = malloc((size_t)N * N * 4u);
    assert(px);
    assert(bh_noise_bake(px, N, BH_NOISE_CELLS, BH_NOISE_SEED) == 0);
    for (int ch = 0; ch < 4; ch++) {
        int mn = 255, mx = 0;
        for (size_t i = 0; i < (size_t)N * N; i++) {
            int v = px[i * 4 + ch];
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }
        if (ch == 1) {
            /* The fbm sum spans roughly [0.06, 0.94] of the range. */
            assert(mn >= 4 && mn <= 24);
            assert(mx >= 220 && mx <= 250);
        } else {
            /* A single octave reaches both extremes. */
            assert(mn <= 2);
            assert(mx >= 253);
        }
    }
    free(px);
    printf("ok defaults\n");
}

int main(void) {
    test_arguments();
    test_determinism();
    test_tileable();
    test_statistics();
    test_lattice_uniform();
    test_defaults();
    printf("baked noise contract ok\n");
    return 0;
}