/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_vox_gl.c - the instanced-cube path of bh_vox.
 *
 * Draws a packed grid into a depth-buffered framebuffer and requires pixels;
 * then draws a far, bright cube followed by a near, dark one and requires the
 * near cube to win, which is only true if the depth test is on (the 0.1.8
 * squares had no occlusion at all). Skips (77) without EGL or GLES3.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_vox.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define CHECK_NEAR(a, b, eps) do { float _av = (a), _bv = (b), _ev = (eps); \
    float _d = _av - _bv; if (_d < 0) _d = -_d; \
    if (!(_d <= _ev)) { fprintf(stderr, "FAIL line %d: %s != %s (%g > %g)\n", \
        __LINE__, #a, #b, (double)_d, (double)_ev); return 1; } } while (0)

/* Column-major mat4 helpers, the layout glUniformMatrix4fv wants. */
static void perspective(float *m, float fovy, float aspect, float zn, float zf)
{
    float f = 1.0f / tanf(0.5f * fovy);
    memset(m, 0, 16 * sizeof *m);
    m[0] = f / aspect;
    m[5] = f;
    m[10] = (zf + zn) / (zn - zf);
    m[11] = -1.0f;
    m[14] = 2.0f * zf * zn / (zn - zf);
}

static void view_eye(float *m, float ex, float ey, float ez)
{
    /* Looking down -z from (ex, ey, ez) at the origin, +y up. */
    float len = sqrtf(ex * ex + ey * ey + ez * ez);
    float fx = -ex / len, fy = -ey / len, fz = -ez / len;
    float rx = fz * 0.0f - fy * 0.0f, ry = 0.0f * fx - fz * 1.0f, rz = 0.0f;
    /* right = normalize(cross(forward, up=+y)) */
    rx = fy * 0.0f - fz * 1.0f;
    ry = fz * 0.0f - fx * 0.0f;
    rz = fx * 1.0f - fy * 0.0f;
    float rl = sqrtf(rx * rx + ry * ry + rz * rz);
    rx /= rl; ry /= rl; rz /= rl;
    float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
    memset(m, 0, 16 * sizeof *m);
    m[0] = rx; m[4] = ry; m[8] = rz;
    m[1] = ux; m[5] = uy; m[9] = uz;
    m[2] = -fx; m[6] = -fy; m[10] = -fz;
    m[12] = -(rx * ex + ry * ey + rz * ez);
    m[13] = -(ux * ex + uy * ey + uz * ez);
    m[14] = (fx * ex + fy * ey + fz * ez);
    m[15] = 1.0f;
}

static void mul(float *out, const float *a, const float *b)
{
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            float v = 0.0f;
            for (int k = 0; k < 4; k++) v += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = v;
        }
}

static void blob(float *xyz, int n, float radius)
{
    unsigned s = 99991u;
    for (int i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u; float u = (float)(s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; float v = (float)(s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; float w = (float)(s >> 8) / 16777216.0f;
        float r = radius * cbrtf(u), z = 2.0f * v - 1.0f, a = 6.2831853f * w;
        float rr = sqrtf(fmaxf(0.0f, 1.0f - z * z));
        xyz[3 * i + 0] = r * rr * cosf(a);
        xyz[3 * i + 1] = r * rr * sinf(a);
        xyz[3 * i + 2] = r * z;
    }
}

static int lit_pixels(const unsigned char *px, int n)
{
    int lit = 0;
    for (int i = 0; i < n; i++)
        if (px[4 * i] > 8 || px[4 * i + 1] > 8 || px[4 * i + 2] > 8) lit++;
    return lit;
}

int main(void)
{
#if defined(__APPLE__) || defined(_WIN32)
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
#else
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
#endif
    if (!eglInitialize(d, NULL, NULL)) return 77;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return 77;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    EGLint sa[] = {EGL_WIDTH, 96, EGL_HEIGHT, 96, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, sa);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(d, surface, surface, c)) return 77;

    const int W = 96, H = 96;
    GLuint fbo = 0, tex = 0, depth = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, W, H);

    float proj[16], view[16], vp[16];
    perspective(proj, 0.9f, 1.0f, 0.1f, 40.0f);
    view_eye(view, 2.4f, 1.6f, 3.2f);
    mul(vp, proj, view);
    const float light[3] = {0.4f, 0.8f, 0.6f};

    /* A packed grid from a blob. */
    const int N = 2000;
    float *xyz = malloc((size_t)3 * N * sizeof *xyz);
    CHECK(xyz);
    blob(xyz, N, 0.55f);
    BvxGrid g;
    CHECK(bvx_grid_fit(&g, 16, xyz, N, NULL, 0.05f) == 0);
    CHECK(bvx_grid_bin(&g, xyz, NULL, N, NULL) == N);
    CHECK(g.occupied > 20);
    BvxStyle st;
    bvx_style_default(&st);
    float *inst = malloc((size_t)g.occupied * BVX_INSTANCE_FLOATS * sizeof *inst);
    CHECK(inst);
    int count = bvx_pack_instances(&g, &st, inst, g.occupied, NULL);
    CHECK(count == g.occupied);

    BvxGpu gpu;
    char err[256] = {0};
    CHECK(bvx_gpu_init(&gpu, count + 8, err, (int)sizeof err) == 0);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    CHECK(bvx_gpu_draw(&gpu, inst, count, vp, light) == 0);
    unsigned char px[96 * 96 * 4];
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    int lit = lit_pixels(px, W * H);
    CHECK(lit > 150);
    /* An empty draw is a no-op, and an oversized count is refused. */
    CHECK(bvx_gpu_draw(&gpu, inst, 0, vp, light) == 0);
    CHECK(bvx_gpu_draw(&gpu, inst, gpu.cap + 1, vp, light) == -1);

    /* Depth: draw a big bright red cube far away, then a small dark blue one
     * near the camera in front of it. With depth testing the near cube wins
     * at the center even though it is drawn second. */
    float depth_inst[2 * BVX_INSTANCE_FLOATS] = {
        /* far, bright red, large */
        0.0f, 0.0f, -1.5f, 2.2f, 1.0f, 0.1f, 0.1f, 1.0f,
        /* near, dark blue, small */
        0.0f, 0.0f, 0.6f, 0.9f, 0.1f, 0.1f, 0.9f, 1.0f,
    };
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    CHECK(bvx_gpu_draw(&gpu, depth_inst, 2, vp, light) == 0);
    unsigned char center[4];
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center);
    CHECK(center[2] > center[0]);
    CHECK(center[2] > 40);

    /* The shader sources are the ones the engine can compile. */
    CHECK(strstr(bvx_vertex_shader(), "#version 300 es") != NULL);
    CHECK(strstr(bvx_vertex_shader(), "u_mvp") != NULL);
    CHECK(strstr(bvx_fragment_shader(), "u_light") != NULL);

    /* The splat path: a known particle set fills the expected cells, and the
     * cube pass draws them. The set is four particles at known world
     * positions inside a fitted box; after the splat fill and the readback
     * the grid must hold exactly the cells those positions fall in, with the
     * right counts and mean velocities, and the packed instances must draw
     * lit pixels into the framebuffer. */
    {
        const int RES = 8;
        const float lo[3] = {-0.5f, -1.0f, -0.75f};
        const float hi[3] = {0.5f, 1.0f, 0.75f};
        /* Four particles at known positions. The input box expands to
         * -1..1 along each axis. At 8 cells per axis,
         * so a cell edge is 0.25: x = -0.9 is cell 0, x = 0 is cell 4,
         * x = 0.9 is cell 7. Two particles share cell (0,0,0). */
        enum { NP = 4 };
        float pos[3 * NP] = {
            -0.9f, -0.9f, -0.9f,   /* cell (0,0,0) */
             0.9f,  0.9f,  0.9f,   /* cell (7,7,7) */
            -0.9f, -0.8f, -0.9f,   /* cell (0,0,0) again: two splats */
             0.0f,  0.0f,  0.0f,   /* cell (4,4,4) */
        };
        float vel[3 * NP] = {
            1.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f,
            1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f,
        };
        BvxGrid sg;
        CHECK(bvx_grid_init(&sg, RES, lo, hi) == 0);
        /* The CPU bin is the reference: it must fill cells (0,0,0) twice,
         * (7,7,7) once and (4,4,4) once. */
        CHECK(bvx_grid_bin(&sg, pos, vel, NP, NULL) == NP);
        CHECK(sg.occupied == 3);
        int c000 = (0 * RES + 0) * RES + 0;
        int c777 = (7 * RES + 7) * RES + 7;
        int c444 = (4 * RES + 4) * RES + 4;
        /* The bin adds 1/n of the body per particle: the cell with two
         * particles holds 2/4, the others 1/4. */
        CHECK_NEAR(sg.mass[c000], 0.5f, 1e-6);
        CHECK_NEAR(sg.mass[c777], 0.25f, 1e-6);
        CHECK_NEAR(sg.mass[c444], 0.25f, 1e-6);
        CHECK_NEAR(sg.vel[3 * c000 + 0], 1.0f, 1e-6);
        CHECK_NEAR(sg.vel[3 * c777 + 1], 1.0f, 1e-6);
        CHECK_NEAR(sg.vel[3 * c444 + 2], 1.0f, 1e-6);
        bvx_grid_free(&sg);

        /* The GPU splat path must agree: the same cells, the same counts. */
        BvxGpu gpu2;
        char err2[256] = {0};
        CHECK(bvx_gpu_init(&gpu2, 64, err2, (int)sizeof err2) == 0);
        static const float ident[9] = {1.f,0.f,0.f, 0.f,1.f,0.f, 0.f,0.f,1.f};
        float center[2] = {0.0f, 0.0f};
        CHECK(bvx_gpu_splat_fill(&gpu2, RES, lo, lo, pos, vel, NULL, NP,
                                 ident, center, 0.25f, 1.0f, 1.0f, 0.0f, 0) == -1);
        CHECK(bvx_gpu_splat_fill(&gpu2, RES, lo, hi, pos, vel, NULL, NP,
                                 ident, center, 0.25f, 1.0f, 1.0f, 0.0f, 0) == 0);
        BvxGrid gg;
        CHECK(bvx_grid_init(&gg, RES, lo, hi) == 0);
        int occ = bvx_gpu_splat_read(&gpu2, &gg);
        CHECK(occ == 3);
        CHECK_NEAR(gg.mass[c000], 2.0f, 1e-3);
        CHECK_NEAR(gg.mass[c777], 1.0f, 1e-3);
        CHECK_NEAR(gg.mass[c444], 1.0f, 1e-3);
        CHECK_NEAR(gg.vel[3 * c000 + 0], 1.0f, 1e-3);
        CHECK_NEAR(gg.vel[3 * c777 + 1], 1.0f, 1e-3);
        CHECK_NEAR(gg.vel[3 * c444 + 2], 1.0f, 1e-3);

        /* A later fill can have more particles than the first. */
        const float more[3 * (NP + 1)] = {
            -0.9f, -0.9f, -0.9f,
            -0.8f, -0.8f, -0.8f,
             0.9f,  0.9f,  0.9f,
             0.9f,  0.8f,  0.9f,
             0.0f,  0.0f,  0.0f,
        };
        CHECK(bvx_gpu_splat_fill(&gpu2, RES, lo, hi, more, NULL, NULL, NP + 1,
                                 ident, center, 0.25f, 1.0f, 1.0f, 0.0f, 0) == 0);
        CHECK(bvx_gpu_splat_read(&gpu2, &gg) == occ);
        CHECK_NEAR(gg.mass[c000], 2.0f, 1e-3);
        CHECK_NEAR(gg.mass[c777], 2.0f, 1e-3);
        CHECK_NEAR(gg.mass[c444], 1.0f, 1e-3);

        /* A rejected fill must not expose the earlier atlas. Retry with the
         * original particle count and verify that the atlas clears. */
        CHECK(bvx_gpu_splat_fill(&gpu2, RES, lo, lo, pos, vel, NULL, NP,
                                 ident, center, 0.25f, 1.0f, 1.0f, 0.0f, 0) == -1);
        CHECK(bvx_gpu_splat_read(&gpu2, &gg) == -1);
        CHECK(bvx_gpu_splat_fill(&gpu2, RES, lo, hi, pos, vel, NULL, NP,
                                 ident, center, 0.25f, 1.0f, 1.0f, 0.0f, 0) == 0);
        CHECK(bvx_gpu_splat_read(&gpu2, &gg) == occ);
        CHECK_NEAR(gg.mass[c777], 1.0f, 1e-3);

        /* The cube pass draws them: pack the read-back grid and draw into the
         * same depth-buffered framebuffer; pixels must be lit. */
        BvxStyle st;
        bvx_style_default(&st);
        float *inst2 = malloc((size_t)occ * BVX_INSTANCE_FLOATS * sizeof *inst2);
        CHECK(inst2);
        int n2 = bvx_pack_instances(&gg, &st, inst2, occ, NULL);
        CHECK(n2 == occ);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(bvx_gpu_draw(&gpu2, inst2, n2, vp, light) == 0);
        unsigned char px2[96 * 96 * 4];
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px2);
        CHECK(lit_pixels(px2, W * H) > 0);
        free(inst2);
        bvx_gpu_splat_free(&gpu2);
        bvx_gpu_destroy(&gpu2);
        bvx_grid_free(&gg);
    }

    bvx_gpu_destroy(&gpu);
    bvx_grid_free(&g);
    free(inst);
    free(xyz);
    printf("ok - bh_vox_gl: %d cubes drew %d lit pixels, near cube wins the depth "
           "test, known splat set fills the expected cells and draws, empty and "
           "oversized draws handled\n", count, lit);
    return 0;
}
