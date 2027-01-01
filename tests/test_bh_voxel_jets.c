/* SPDX-License-Identifier: Apache-2.0 */
/* The cell renderer's jets, measured from the picture: the jets alone (a frame
 * with them minus the same frame without), seen side on by a given eye, read
 * along the spin axis in the scene's own units.
 *
 *   - zooming the camera does not move or resize the jets;
 *   - the knots move away from the hole, also while the camera zooms in;
 *   - they reach the edge of the frame;
 *   - the knot pattern does not repeat within a minute;
 *   - the two jets are not mirror images.
 *
 * Skips (77) without EGL or GLES3. */
#include "bh_voxel_points.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 512, H = 512, BINS = 230 };
static const double LOW = 7., STEP = .12; /* the axis from 7 to 34.5 r_s */
static const float LENS = 1.732f;

static BhVoxelPoints points;
static unsigned char with[W * H * 4], without[W * H * 4];
static int failures;
static int bins = BINS; /* how much of the axis is read */

static int draw(double time, double distance, float jet, unsigned char *out)
{
    BhSceneCfg cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.scene = BH_SC_QUASAR;
    cfg.seed = 7;
    BhVoxelLook look;
    memset(&look, 0, sizeof look);
    look.jet = jet;
    look.jet_class = BHJ_QUASAR;
    look.whole = 1;
    look.scale = 1.f;
    look.quality = 1.f;
    look.eye_mode = 2;
    look.eye[1] = (float)-distance;
    look.eye_lens = LENS;
    look.eye_right[0] = 1.f;
    look.eye_up[2] = 1.f;
    look.eye_forward[1] = 1.f;
    if (bvp_frame(&points, &cfg, &look, time, W, H, -1.f, 0.f, 0.f)) return -1;
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, out);
    return 0;
}

/* The light of one jet along the axis (side +1 up, -1 down) by height in r_s. */
static void profile(double distance, int side, double *out)
{
    for (int i = 0; i < BINS; ++i) {
        double z = side * (LOW + STEP * i);
        double y = (z / distance * LENS * .5 + .5) * H - .5;
        double half = 3.5 / distance * LENS * .5 * H;
        out[i] = 0.;
        if (y < 0. || y > H - 2) continue;
        int row = (int)y;
        double part = y - row;
        for (int x = (int)(W / 2 - half); x <= (int)(W / 2 + half); ++x)
            for (int c = 0; c < 3; ++c) {
                double a = with[4 * (row * W + x) + c] - without[4 * (row * W + x) + c];
                double b = with[4 * ((row + 1) * W + x) + c] - without[4 * ((row + 1) * W + x) + c];
                out[i] += (a * (1. - part) + b * part) / (2. * half + 1.);
            }
    }
}

static int jets_at(double time, double distance, double *up, double *down)
{
    if (draw(time, distance, 1.f, with) || draw(time, distance, 0.f, without)) return -1;
    const char *dump = getenv("NCZ_BH_JETS_DUMP"); /* a look at what is measured */
    if (dump) {
        char name[512];
        snprintf(name, sizeof name, "%s/t%.2f-d%.1f.ppm", dump, time, distance);
        FILE *f = time < 32. ? fopen(name, "wb") : NULL;
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", W, H);
            for (int y = H - 1; y >= 0; --y)
                for (int x = 0; x < W; ++x)
                    for (int c = 0; c < 3; ++c) {
                        int v = with[4 * (y * W + x) + c] - without[4 * (y * W + x) + c];
                        fputc(v < 0 ? 0 : v, f);
                    }
            fclose(f);
        }
    }
    profile(distance, 1, up);
    if (down) profile(distance, -1, down);
    return 0;
}

/* Knots only: the profile less its running mean over 7 r_s, lightly smoothed. */
static void knots(const double *in, double *out)
{
    double smooth[BINS];
    for (int i = 0; i < bins; ++i) {
        double sum = 0.; int n = 0;
        for (int j = i - 3; j <= i + 3; ++j)
            if (j >= 0 && j < bins) { sum += in[j]; ++n; }
        smooth[i] = sum / n;
    }
    for (int i = 0; i < bins; ++i) {
        double sum = 0.; int n = 0;
        for (int j = i - 30; j <= i + 30; ++j)
            if (j >= 0 && j < bins) { sum += smooth[j]; ++n; }
        out[i] = smooth[i] - sum / n;
    }
}

/* Correlation of a[i] with b[i + shift]. */
static double match(const double *a, const double *b, int shift)
{
    double ab = 0., aa = 0., bb = 0.;
    for (int i = 0; i < bins; ++i) {
        int j = i + shift;
        if (j < 0 || j >= bins) continue;
        ab += a[i] * b[j]; aa += a[i] * a[i]; bb += b[j] * b[j];
    }
    return aa > 0. && bb > 0. ? ab / sqrt(aa * bb) : 0.;
}

static void expect(int ok, const char *what, double value)
{
    fprintf(stderr, "%s %s: %.3f\n", ok ? "ok  " : "FAIL", what, value);
    if (!ok) ++failures;
}

static int egl(void)
{
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
    if (!eglInitialize(d, NULL, NULL)) return -1;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return -1;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    EGLint sa[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, sa);
    return surface == EGL_NO_SURFACE || !eglMakeCurrent(d, surface, surface, c) ? -1 : 0;
}

int main(void)
{
    if (egl()) return 77;
    static double up[BINS], down[BINS], other[BINS], a[BINS], b[BINS];
    if (jets_at(20., 60., up, down)) return 77;
    knots(up, a);
    knots(down, b);

    double mirrored = match(a, b, 0);
    expect(mirrored < .7, "the two jets differ (correlation)", mirrored);

    /* Far end of the profile, 31 to 34 r_s, against 10 to 14, at a distance
     * where the frame's edge is at 35. */
    double near_light = 0., far_light = 0.;
    for (int i = 0; i < 33; ++i) near_light += up[25 + i] + down[25 + i], far_light += up[200 + i % 26] + down[200 + i % 26];
    expect(far_light > .15 * near_light, "light near the frame edge / near the hole", far_light / (near_light + 1e-9));

    if (jets_at(20., 45., other, NULL)) return 1;
    knots(other, b);
    double zoom = match(a, b, 0);
    expect(zoom > .6, "same knots at the same place after a zoom (correlation)", zoom);

    /* A slow camera zoom in, as on a flight: each step the best shift of the
     * knot pattern must be outward. */
    bins = 158; /* 7 to 26 r_s: inside the frame for the whole sequence */
    int inward = 0, steps = 0;
    double travelled = 0.;
    for (int k = 0; k < 24; ++k) {
        double t = 30. + .25 * k, distance = 130. * exp(-.18 * .25 * k);
        if (jets_at(t, distance, up, NULL)) return 1;
        knots(up, b);
        if (k) {
            int best = 0; double top = -2.;
            for (int s = -20; s <= 30; ++s) {
                double m = match(a, b, s);
                if (m > top) top = m, best = s;
            }
            ++steps;
            travelled += best * STEP;
            inward += best < 0;
        }
        memcpy(a, b, sizeof a);
    }
    expect(inward <= 2, "steps with knots moving inward while zooming in", inward);
    expect(travelled > .25 * steps * 2., "distance the knots travelled outward, r_s", travelled);

    bins = BINS;

    /* No period: the pattern at a later time never comes back. What stands
     * still (the jet's own fading with height) is taken out first. */
    enum { LAGS = 560 };
    static double seen[LAGS + 1][BINS];
    static const double none[BINS];
    double mean[BINS];
    memcpy(mean, none, sizeof mean);
    for (int k = 0; k <= LAGS; ++k) {
        if (jets_at(k ? 104. + .1 * (k - 1) : 100., 60., other, NULL)) return 1;
        knots(other, seen[k]);
        for (int i = 0; i < BINS; ++i) mean[i] += seen[k][i] / (LAGS + 1);
    }
    double worst = -1.;
    for (int k = 0; k <= LAGS; ++k)
        for (int i = 0; i < BINS; ++i) seen[k][i] -= mean[i];
    for (int k = 1; k <= LAGS; ++k) {
        double m = match(seen[0], seen[k], 0);
        if (m > worst) worst = m;
    }
    /* a few knots match by chance up to about .85; a period gives .99 */
    expect(worst < .9, "closest repeat of the knot pattern within a minute", worst);

    /* A day of running: still drawn, still moving. */
    if (jets_at(90000., 60., up, NULL) || jets_at(90000.25, 60., other, NULL)) return 1;
    knots(up, a);
    knots(other, b);
    int best = 0; double top = -2.;
    for (int s = -20; s <= 30; ++s) {
        double m = match(a, b, s);
        if (m > top) top = m, best = s;
    }
    expect(best > 0, "outward shift after 25 hours of running, bins", best);

    bvp_free(&points);
    return failures ? 1 : 0;
}
