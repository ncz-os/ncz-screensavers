/* SPDX-License-Identifier: Apache-2.0 */
/* bh_tde_bench.c - per-frame cost of the A4.1 particle step on the host GPU.
 *
 * Design step A4.1 asks for the cost of the particle step at 30k, 100k and
 * 200k particles on the host GPU, by name. This measures it: btg_gpu_init, a
 * warm-up, then a timed loop of btg_gpu_step calls (the transform-feedback
 * substep and the core frame's move, i.e. the work one frame does when the
 * step is the adaptive step) plus, separately, the points draw. The draw is
 * reported apart from the step so the physics cost is not confused with the
 * raster cost.
 *
 * Not a test: it exits 77 like the GL tests when EGL/GLES3 is unavailable.
 * Run it with the build tree's library paths; it is a manual tool.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include "bh_tde_particles.h"

/* Timing across the three build targets. clock_gettime is POSIX only; Windows
 * has QueryPerformanceCounter and macOS has mach_absolute_time, and only the
 * monotonic counter is wanted here, so each platform gets its own. */
#ifdef _WIN32
#include <windows.h>
static double now_s(void)
{
    static LARGE_INTEGER freq;
    static int have;
    LARGE_INTEGER c;
    if (!have) { QueryPerformanceFrequency(&freq); have = 1; }
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
}
#elif defined(__APPLE__)
#include <mach/mach_time.h>
static double now_s(void)
{
    static mach_timebase_info_data_t tb;
    static int have;
    if (!have) { mach_timebase_info(&tb); have = 1; }
    return (double)mach_absolute_time() * (double)tb.numer / (double)tb.denom * 1e-9;
}
#else
#include <time.h>
static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
#endif

static EGLDisplay setup_gl(void)
{
#ifdef EGL_PLATFORM_SURFACELESS_MESA
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
#else
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
#endif
    if (!eglInitialize(d, NULL, NULL)) return EGL_NO_DISPLAY;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return EGL_NO_DISPLAY;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    if (c == EGL_NO_CONTEXT) return EGL_NO_DISPLAY;
    /* A pbuffer surface, not EGL_NO_SURFACE: transform feedback and the points
     * draw need a complete default framebuffer, or every draw is
     * GL_INVALID_FRAMEBUFFER_OPERATION. The GL test binds one for the same
     * reason. */
    EGLint sa[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(d, cfg, sa);
    if (surf == EGL_NO_SURFACE) return EGL_NO_DISPLAY;
    if (!eglMakeCurrent(d, surf, surf, c)) return EGL_NO_DISPLAY;
    return d;
}

static int run(int n)
{
    BhTdeParticles p;
    if (bhtde_init(&p, 1, 1.4, n, 12345u, BTG_PW) != 0) {
        fprintf(stderr, "init failed at %d\n", n);
        return 1;
    }
    BtgState *s = bhtde_model_mut(&p);
    BtgGpu g;
    char err[256] = {0};
    if (btg_gpu_init(&g, s, err, sizeof err) != 0) {
        fprintf(stderr, "gpu init failed at %d: %s\n", n, err);
        return 1;
    }
    /* Warm-up so shader/JIT cost and the first buffer binds are not charged. */
    for (int i = 0; i < 10; i++) btg_gpu_step(&g, s, btg_adaptive_dt(s));
    glFinish();

    const int frames = 120;
    double t0 = now_s();
    for (int i = 0; i < frames; i++)
        btg_gpu_step(&g, s, btg_adaptive_dt(s));
    glFinish();
    double step_ms = (now_s() - t0) * 1000.0 / frames;

    /* The draw alone: the same points program the scene uses, one pass. */
    glUseProgram(g.draw);
    glBindVertexArray(g.vao[g.src]);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    t0 = now_s();
    for (int i = 0; i < frames; i++)
        glDrawArrays(GL_POINTS, 0, s->n);
    glFinish();
    double draw_ms = (now_s() - t0) * 1000.0 / frames;
    glBindVertexArray(0);

    printf("%-8d  step %8.3f ms/frame   draw %8.3f ms/frame\n",
           n, step_ms, draw_ms);
    fflush(stdout);
    btg_gpu_destroy(&g);
    bhtde_destroy(&p);
    return 0;
}

int main(void)
{
    EGLDisplay d = setup_gl();
    if (d == EGL_NO_DISPLAY) return 77;
    const char *rend = (const char *)glGetString(GL_RENDERER);
    const char *vend = (const char *)glGetString(GL_VENDOR);
    printf("GL_RENDERER: %s (%s), GLES %s\n",
           rend ? rend : "?", vend ? vend : "?", (const char *)glGetString(GL_VERSION));
    printf("particles   physics (step)        raster (points draw)\n");
    int rc = 0;
    rc |= run(30000);
    rc |= run(100000);
    rc |= run(200000);
    return rc;
}
