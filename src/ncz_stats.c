/* SPDX-License-Identifier: Apache-2.0 */
#define _GNU_SOURCE
#include "ncz_stats.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <GLES3/gl32.h>
#include <EGL/egl.h>

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
}

static double t0, t_first, t_prev;
static unsigned long nframes;
static unsigned nc, nl;
static double ms_c, ms_l;
#define CAP 40000
static float early[CAP], steady[CAP];
static int ne, ns;
static float recent[720]; static double recent_t[720]; static int nr;

/* Interposers: the executable's own definitions win over libGLESv2's. */
void glCompileShader(GLuint s) {
    static void (*real)(GLuint);
    if (!real) real = (void (*)(GLuint))dlsym(RTLD_NEXT, "glCompileShader");
    if (!real) real = (void (*)(GLuint))eglGetProcAddress("glCompileShader");
    if (!real) return;
    double a = now_ms();
    real(s);
    ms_c += now_ms() - a; nc++;
}
void glLinkProgram(GLuint p) {
    static void (*real)(GLuint);
    if (!real) real = (void (*)(GLuint))dlsym(RTLD_NEXT, "glLinkProgram");
    if (!real) real = (void (*)(GLuint))eglGetProcAddress("glLinkProgram");
    if (!real) return;
    double a = now_ms();
    real(p);
    ms_l += now_ms() - a; nl++;
}

/* Optional per-frame trace (NCZ_STATS_TRACE=1): one "[trace]" line per
 * presented frame with the frame index and the inter-frame interval. Used to
 * document the adaptive render-scale controller (docs/RENDER-SCALE-CONTINUOUS.md);
 * off by default so a normal run stays quiet. */
static int g_trace;
/* Inter-frame interval of the last presented frame (ms), or -1 before the
 * second frame. The adaptive render-scale controller reads this every frame
 * to drive the continuous resolution scale. */
static double g_last_frame_ms = -1.0;

void ncz_stats_start(void) {
    t0 = now_ms();
    g_last_frame_ms = -1.0;
    const char *tr = getenv("NCZ_STATS_TRACE");
    g_trace = tr && *tr && strcmp(tr, "0") != 0;
}

double ncz_stats_last_frame_ms(void) { return g_last_frame_ms; }

void ncz_stats_frame(void) {
    double t = now_ms();
    nframes++;
    if (nframes == 1) { t_first = t - t0; t_prev = t; return; }
    double dt = t - t_prev;
    t_prev = t;
    g_last_frame_ms = dt;
    if (g_trace) fprintf(stderr, "[trace] frame=%lu dt=%.2f ms\n", nframes, dt);
    if (t - t0 < 5000.0) { if (ne < CAP) early[ne++] = (float)dt; }
    else if (ns < CAP) steady[ns++] = (float)dt;
    recent[nr % 720] = (float)dt; recent_t[nr % 720] = t; nr++;
}

static int cmpf(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}
static void pct(float *v, int n, double *p50, double *p95, double *p99, double *mx) {
    *p50 = *p95 = *p99 = *mx = 0;
    if (n <= 0) return;
    qsort(v, n, sizeof(float), cmpf);
    *p50 = v[n / 2]; *p95 = v[(int)(n * 0.95)]; *p99 = v[(int)(n * 0.99)]; *mx = v[n - 1];
}

/* Walk the recent ring newest->oldest until an entry is older than the cutoff,
 * collecting the frame times still inside the window. Both ncz_stats_p95_recent
 * and ncz_stats_recent_count use this identical walk so their counts agree. */
static int recent_window(int seconds, float *w, int wcap) {
    double t = now_ms(), cutoff = t - seconds * 1000.0;
    int n = 0;
    int total = nr < 720 ? nr : 720;
    for (int i = 0; i < total; i++) {
        int k = (nr - 1 - i) % 720; if (k < 0) k += 720;
        if (recent_t[k] < cutoff) break;
        if (w && n < wcap) w[n] = recent[k];
        n++;
    }
    return (w && n > wcap) ? wcap : n;
}

int ncz_stats_recent_count(int seconds) {
    return recent_window(seconds, NULL, 0);
}

double ncz_stats_p95_recent(int seconds) {
    float w[720];
    int n = recent_window(seconds, w, 720);
    if (n <= 0) return -1;
    qsort(w, n, sizeof(float), cmpf);
    int idx = (int)(n * 0.95);
    if (idx > n - 1) idx = n - 1;
    if (idx < 0) idx = 0;
    return w[idx];
}

void ncz_stats_print(void) {
    double a50, a95, a99, amx, b50, b95, b99, bmx;
    pct(early, ne, &a50, &a95, &a99, &amx);
    pct(steady, ns, &b50, &b95, &b99, &bmx);
    fprintf(stderr,
            "[stats] compiles=%u (%.1f ms) links=%u (%.1f ms) first_frame=%.0f ms frames=%lu | "
            "first5s n=%d p50=%.2f p95=%.2f p99=%.2f max=%.2f | steady n=%d p50=%.2f p95=%.2f p99=%.2f max=%.2f ms\n",
            nc, ms_c, nl, ms_l, t_first, nframes, ne, a50, a95, a99, amx, ns, b50, b95, b99, bmx);
    fflush(stderr);
}
