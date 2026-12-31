/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_vox.c - the voxel grid and the instance packing, without a GPU. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_tde_gpu.h"
#include "bh_vox.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define CHECK_NEAR(a, b, tol) do { \
    double _a = (a), _b = (b); \
    if (!(fabs(_a - _b) <= (tol))) { \
        fprintf(stderr, "FAIL line %d: %s = %.9g, %s = %.9g (tol %g)\n", \
                __LINE__, #a, _a, #b, _b, (double)(tol)); \
        return 1; \
    } } while (0)

static void blob(float *xyz, int n, float radius)
{
    /* A deterministic ball of points, no RNG: a Fibonacci sphere at several
     * radii, so the fit and the bin both see a known box. */
    unsigned s = 12345u;
    for (int i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u;
        float u = (float)(s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u;
        float v = (float)(s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u;
        float w = (float)(s >> 8) / 16777216.0f;
        float r = radius * cbrtf(u);
        float z = 2.0f * v - 1.0f;
        float a = 6.2831853f * w;
        float rr = sqrtf(fmaxf(0.0f, 1.0f - z * z));
        xyz[3 * i + 0] = r * rr * cosf(a);
        xyz[3 * i + 1] = r * rr * sinf(a);
        xyz[3 * i + 2] = r * z;
    }
}

static int test_cube(void)
{
    const float *c = bvx_cube_vertices();
    CHECK(c != NULL);
    int faces[6] = {0};
    for (int v = 0; v < 36; v++) {
        const float *p = c + 6 * v;
        for (int k = 0; k < 3; k++)
            CHECK(fabsf(fabsf(p[k]) - 0.5f) < 1e-6f);
        float nl = sqrtf(p[3] * p[3] + p[4] * p[4] + p[5] * p[5]);
        CHECK_NEAR(nl, 1.0f, 1e-6);
        for (int k = 0; k < 3; k++)
            if (p[3 + k] > 0.5f) faces[2 * k]++;
            else if (p[3 + k] < -0.5f) faces[2 * k + 1]++;
        /* the vertex must lie on the face its normal names */
        for (int k = 0; k < 3; k++)
            if (fabsf(p[3 + k]) > 0.5f) CHECK(fabsf(fabsf(p[k]) - 0.5f) < 1e-6f);
    }
    for (int f = 0; f < 6; f++) CHECK(faces[f] == 6);
    return 0;
}

static int test_init_and_fit(void)
{
    float lo[3] = {-1.0f, -1.0f, -1.0f}, hi[3] = {1.0f, 1.0f, 1.0f};
    BvxGrid g;
    CHECK(bvx_grid_init(&g, 0, lo, hi) == 0);
    CHECK(g.res == 1 && g.cells == 1);
    bvx_grid_free(&g);
    CHECK(bvx_grid_init(&g, 1000, lo, hi) == 0);
    CHECK(g.res == BVX_MAX_RES);
    bvx_grid_free(&g);
    CHECK(bvx_grid_init(&g, 8, lo, lo) == -1);   /* degenerate */

    /* A non-cubic box becomes the cube around it. */
    float lo2[3] = {0.0f, 0.0f, 0.0f}, hi2[3] = {4.0f, 2.0f, 1.0f};
    CHECK(bvx_grid_init(&g, 8, lo2, hi2) == 0);
    CHECK_NEAR(g.hi[0] - g.lo[0], 4.0f, 1e-5);
    CHECK_NEAR(g.hi[1] - g.lo[1], 4.0f, 1e-5);
    CHECK_NEAR(g.hi[2] - g.lo[2], 4.0f, 1e-5);
    CHECK_NEAR(0.5f * (g.lo[1] + g.hi[1]), 1.0f, 1e-5);
    CHECK_NEAR(g.cell, 0.5f, 1e-5);
    bvx_grid_free(&g);

    float xyz[3 * 500];
    blob(xyz, 500, 1.0f);
    CHECK(bvx_grid_fit(&g, 24, xyz, 500, NULL, 0.1f) == 0);
    CHECK(g.occupied == 0);
    for (int i = 0; i < 500; i++)
        for (int k = 0; k < 3; k++)
            CHECK(xyz[3 * i + k] >= g.lo[k] && xyz[3 * i + k] <= g.hi[k]);
    /* the margin put the box a little outside the points */
    CHECK(g.lo[0] < -1.0f && g.hi[0] > 1.0f);
    CHECK_NEAR(g.hi[0] - g.lo[0], 2.2f, 0.05f);
    bvx_grid_free(&g);
    return 0;
}

static int test_bin(void)
{
    float lo[3] = {0.0f, 0.0f, 0.0f}, hi[3] = {1.0f, 1.0f, 1.0f};
    BvxGrid g;
    CHECK(bvx_grid_init(&g, 4, lo, hi) == 0);
    /* Two particles inside (one at the middle of the box), one outside. */
    float xyz[9] = {0.5f, 0.5f, 0.5f,   0.1f, 0.1f, 0.1f,   3.0f, 0.5f, 0.5f};
    float vel[9] = {1.0f, 0.0f, 0.0f,  -1.0f, 0.0f, 0.0f,   0.0f, 0.0f, 0.0f};
    unsigned char alive[3] = {1, 1, 1};
    CHECK(bvx_grid_bin(&g, xyz, vel, 3, alive) == 2);
    CHECK(g.occupied == 2);
    int mid = (2 * 4 + 2) * 4 + 2;
    CHECK_NEAR(g.mass[mid], 1.0 / 3.0, 1e-6);
    CHECK_NEAR(g.vel[3 * mid + 0], 1.0, 1e-6);
    /* Mass equals what was binned, and a dead particle does not count. */
    double sum = 0.0;
    for (int i = 0; i < g.cells; i++) sum += g.mass[i];
    CHECK_NEAR(sum, 2.0 / 3.0, 1e-6);
    alive[0] = 0;
    bvx_grid_clear(&g);
    CHECK(g.occupied == 0);
    CHECK(bvx_grid_bin(&g, xyz, vel, 3, alive) == 1);
    sum = 0.0;
    for (int i = 0; i < g.cells; i++) sum += g.mass[i];
    CHECK_NEAR(sum, 1.0 / 3.0, 1e-6);
    /* A uniform velocity field gives each occupied cell that velocity. */
    bvx_grid_clear(&g);
    float pts[3 * 64], vv[3 * 64];
    blob(pts, 64, 0.4f);
    for (int i = 0; i < 64; i++) {
        for (int k = 0; k < 3; k++) pts[3 * i + k] += 0.5f;
        vv[3 * i + 0] = 0.25f;
        vv[3 * i + 1] = -0.5f;
        vv[3 * i + 2] = 0.125f;
    }
    CHECK(bvx_grid_bin(&g, pts, vv, 64, NULL) == 64);
    CHECK(g.occupied > 4);
    for (int id = 0; id < g.cells; id++) {
        if (!g.occ[id]) continue;
        CHECK_NEAR(g.vel[3 * id + 0], 0.25, 1e-5);
        CHECK_NEAR(g.vel[3 * id + 1], -0.5, 1e-5);
        CHECK_NEAR(g.vel[3 * id + 2], 0.125, 1e-5);
    }
    CHECK(bvx_grid_bin(&g, NULL, NULL, 4, NULL) == -1);
    bvx_grid_free(&g);
    return 0;
}

static int test_pack(void)
{
    float lo[3] = {0.0f, 0.0f, 0.0f}, hi[3] = {1.0f, 1.0f, 1.0f};
    BvxGrid g;
    CHECK(bvx_grid_init(&g, 8, lo, hi) == 0);
    float pts[3 * 400];
    blob(pts, 400, 0.45f);
    for (int i = 0; i < 400; i++)
        for (int k = 0; k < 3; k++) pts[3 * i + k] += 0.5f;
    CHECK(bvx_grid_bin(&g, pts, NULL, 400, NULL) == 400);
    CHECK(g.occupied > 10);

    BvxStyle st;
    bvx_style_default(&st);
    int cap = g.occupied + 4;
    float *a = malloc((size_t)cap * BVX_INSTANCE_FLOATS * sizeof(float));
    float *b = malloc((size_t)cap * BVX_INSTANCE_FLOATS * sizeof(float));
    CHECK(a && b);
    int na = bvx_pack_instances(&g, &st, a, cap, NULL);
    int nb = bvx_pack_instances(&g, &st, b, cap, NULL);
    CHECK(na == g.occupied && nb == na);
    CHECK(memcmp(a, b, (size_t)na * BVX_INSTANCE_FLOATS * sizeof(float)) == 0);
    CHECK(bvx_pack_instances(&g, &st, a, g.occupied - 1, NULL) == -1);
    for (int i = 0; i < na; i++) {
        const float *o = a + (size_t)i * BVX_INSTANCE_FLOATS;
        CHECK(isfinite(o[0]) && isfinite(o[1]) && isfinite(o[2]));
        CHECK(o[0] >= g.lo[0] && o[0] <= g.hi[0]);
        CHECK(o[1] >= g.lo[1] && o[1] <= g.hi[1]);
        CHECK(o[2] >= g.lo[2] && o[2] <= g.hi[2]);
        CHECK_NEAR(o[3], g.cell * st.size, 1e-6);
        for (int k = 4; k < 8; k++) CHECK(isfinite(o[k]));
        CHECK(o[7] >= 0.0f && o[7] <= 1.0f);
        /* the ramp stays inside the two style colors */
        for (int k = 0; k < 3; k++) {
            float mn = fminf(st.lo_rgb[k], st.hi_rgb[k]);
            float mx = fmaxf(st.lo_rgb[k], st.hi_rgb[k]);
            CHECK(o[4 + k] >= mn - 1e-5f && o[4 + k] <= mx + 1e-5f);
        }
    }
    /* Clamps. */
    BvxStyle wild = st;
    wild.size = 4.0f;
    wild.alpha = 3.0f;
    CHECK(bvx_pack_instances(&g, &wild, a, cap, NULL) == na);
    CHECK_NEAR(a[3], g.cell, 1e-6);
    CHECK_NEAR(a[7], 1.0f, 1e-6);
    free(a);
    free(b);
    bvx_grid_free(&g);

    /* An empty grid packs nothing, and a null style means the default. */
    CHECK(bvx_grid_init(&g, 4, lo, hi) == 0);
    CHECK(bvx_pack_instances(&g, NULL, NULL, 0, NULL) == -1);
    float one[BVX_INSTANCE_FLOATS];
    CHECK(bvx_pack_instances(&g, NULL, one, 1, NULL) == 0);
    bvx_grid_free(&g);
    return 0;
}

static int test_tde_state(void)
{
    /* The first consumer: a disrupted body's debris, binned into the box the
     * debris occupies. */
    BtgState s;
    CHECK(btg_init(&s, 1, 1.4, 4096, 31u, BTG_PW) == 0);
    while (s.t < 12.0) {
        double dt = btg_adaptive_dt(&s) * 0.5;
        if (s.t + dt > 12.0) dt = 12.0 - s.t;
        btg_step(&s, dt, 1);
    }
    btg_classify(&s);
    CHECK(s.unbound_mass > 0.1);
    float *xyz = malloc((size_t)3 * s.n * sizeof *xyz);
    float *vel = malloc((size_t)3 * s.n * sizeof *vel);
    unsigned char *alive = malloc((size_t)s.n);
    CHECK(xyz && vel && alive);
    for (int i = 0; i < s.n; i++) {
        for (int k = 0; k < 3; k++) {
            xyz[3 * i + k] = (float)s.pos[3 * i + k];
            vel[3 * i + k] = (float)s.vel[3 * i + k];
        }
        alive[i] = (unsigned char)s.alive[i];
    }
    BvxGrid g;
    CHECK(bvx_grid_fit(&g, 32, xyz, s.n, alive, 0.05f) == 0);
    int binned = bvx_grid_bin(&g, xyz, vel, s.n, alive);
    CHECK(binned > 0);
    CHECK(g.occupied > 100 && g.occupied <= binned);
    double sum = 0.0;
    for (int i = 0; i < g.cells; i++) sum += g.mass[i];
    CHECK_NEAR(sum, (double)binned / s.n, 1e-5);
    BvxStyle st;
    bvx_style_default(&st);
    st.speed_ref = 0.5f;  /* the kinematic tint on */
    float *inst = malloc((size_t)g.occupied * BVX_INSTANCE_FLOATS * sizeof *inst);
    CHECK(inst);
    int n = bvx_pack_instances(&g, &st, inst, g.occupied, NULL);
    CHECK(n == g.occupied);
    int nonzero = 0;
    for (int i = 0; i < n; i++) {
        const float *o = inst + (size_t)i * BVX_INSTANCE_FLOATS;
        CHECK(o[3] > 0.0f);
        if (o[4] + o[5] + o[6] > 0.05f) nonzero++;
    }
    CHECK(nonzero > n / 2);
    free(inst);
    bvx_grid_free(&g);
    free(xyz);
    free(vel);
    free(alive);
    btg_free(&s);
    return 0;
}

int main(void)
{
    CHECK(test_cube() == 0);
    CHECK(test_init_and_fit() == 0);
    CHECK(test_bin() == 0);
    CHECK(test_pack() == 0);
    CHECK(test_tde_state() == 0);
    printf("ok - bh_vox: cube geometry, grid init and fit, binning with mass and "
           "mean velocity, instance packing and clamps, a disrupted body binned\n");
    return 0;
}
