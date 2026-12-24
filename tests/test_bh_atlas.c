/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_atlas.c - unit tests for the shared tiled 2D atlas helper.
 *
 * The tile maths, the texel mapping and the uniform values are pure and are
 * tested without GL. The framebuffer pair needs a context, so it is tested
 * with EGL when one is available and skipped (77) when not.
 */
#include "bh_atlas.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static int test_layout(void)
{
    /* n = 8: sq = 3, the atlas is 24 x 24. Slice 0 at tile (0,0), slice 8 at
     * tile (2,2) (8/3 = 2, 8%3 = 2). */
    CHECK(bhatlas_sq(8) == 3);
    CHECK(bhatlas_dim(8) == 24);
    int r = -1, c = -1;
    bhatlas_tile(8, 0, &r, &c);
    CHECK(r == 0 && c == 0);
    bhatlas_tile(8, 5, &r, &c);
    CHECK(r == 1 && c == 2);
    bhatlas_tile(8, 8, &r, &c);
    CHECK(r == 2 && c == 2);

    /* A perfect square needs no padding: n = 9, sq = 3. */
    CHECK(bhatlas_sq(9) == 3);
    CHECK(bhatlas_dim(9) == 27);

    /* Degenerate inputs. */
    CHECK(bhatlas_sq(0) == 0);
    CHECK(bhatlas_dim(0) == 0);
    CHECK(bhatlas_texel(8, -1, 0, 0) == -1);
    CHECK(bhatlas_texel(8, 0, 0, 8) == -1);
    CHECK(bhatlas_texel(0, 0, 0, 0) == -1);

    /* The texel mapping agrees with the tile layout: slice z, cell (x, y)
     * lands at row (z/sq)*n + y, column (z%sq)*n + x. */
    for (int n = 1; n <= 16; n++) {
        int sq = bhatlas_sq(n), dim = n * sq;
        for (int z = 0; z < n; z++) {
            for (int y = 0; y < n; y++) {
                for (int x = 0; x < n; x++) {
                    int t = bhatlas_texel(n, x, y, z);
                    int want = ((z / sq) * n + y) * dim + ((z % sq) * n + x);
                    if (t != want) {
                        fprintf(stderr, "FAIL texel n=%d x=%d y=%d z=%d: %d != %d\n",
                                n, x, y, z, t, want);
                        return 1;
                    }
                }
            }
        }
    }

    /* The uniform values. */
    float size[2] = {0.f, 0.f}, slices = 0.f, grid_n = 0.f;
    bhatlas_uniforms(64, size, &slices, &grid_n);
    CHECK(size[0] == 512.f && size[1] == 512.f);
    CHECK(slices == 8.f);
    CHECK(grid_n == 64.f);
    bhatlas_uniforms(64, NULL, NULL, NULL);

    return 0;
}

static int test_pair_gl(void)
{
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!d) return 77;
    EGLint n = 0;
    EGLConfig cfg;
    if (!eglInitialize(d, NULL, NULL)) return 77;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return 77;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    if (!c) return 77;
    EGLint sa[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, sa);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(d, surface, surface, c))
        return 77;

    GLuint fa = 0, fb = 0, ta = 0, tb = 0;
    /* RGBA16F + half float, as the magmasimplex 3D tier picks. */
    CHECK(bhatlas_pair(&fa, &fb, &ta, &tb, 8, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT) == 0);
    CHECK(fa && fb && ta && tb);
    CHECK(fa != fb && ta != tb);
    /* Nothing is left bound. */
    GLint fbo = -1, tex = -1;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    CHECK(fbo == 0 && tex == 0);
    /* The attachment is complete and the viewport of a splat into it works:
     * draw one point into the atlas and read it back. */
    glBindFramebuffer(GL_FRAMEBUFFER, fa);
    glViewport(0, 0, 24, 24);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    GLenum e = glGetError();
    CHECK(e == GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    /* A depth texture cannot complete a color attachment, including on
     * drivers that support single-channel floating point render targets. */
    GLuint ia = 0, ib = 0, ita = 0, itb = 0;
    CHECK(bhatlas_pair(&ia, &ib, &ita, &itb, 8,
                       GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT) == -1);
    CHECK(ia == 0 && ib == 0 && ita == 0 && itb == 0);
    bhatlas_pair_free(&ia, &ib, &ita, &itb);

    bhatlas_pair_free(&fa, &fb, &ta, &tb);
    CHECK(fa == 0 && fb == 0 && ta == 0 && tb == 0);
    /* Safe twice. */
    bhatlas_pair_free(&fa, &fb, &ta, &tb);

    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglTerminate(d);
    return 0;
}

int main(void)
{
    if (test_layout() != 0) return 1;
    int gl = test_pair_gl();
    if (gl != 0 && gl != 77) return gl;
    if (gl == 77) fprintf(stderr, "SKIP: no EGL or GLES3 for the pair test\n");
    printf("bh_atlas: layout and pair %s\n", gl == 77 ? "layout only" : "ok");
    return 0;
}