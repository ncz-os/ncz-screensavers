/* SPDX-License-Identifier: Apache-2.0 */
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include "bh_voxel_points.h"
#if defined(BH_METAL_LIBRARY) && defined(BH_TOUCH_VIEW)
#include "../ports/metal/bhm_options.h"
#endif
#include "bh_jet_knots.h"
#include "ncz_gl.h"
#include "bh_touch.h"
#include "blackhole_thermal.h"
#include "blackhole_disk.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef NCZ_SDL
#include <SDL3/SDL_thread.h>
#else
#include <pthread.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum { P_DISK, P_STAR, P_JET, P_TDE, P_CLOUD, P_WIND,
       P_STREAK, P_JET_STREAK, P_TDE_STREAK, P_WIND_STREAK, P_DOWN, P_BLUR, P_COMPOSITE };
enum { L_DISK, L_STARS, L_JET, L_TDE, L_GALAXY, L_COMPANION, L_STREAM, L_SPARE, L_WIND };
enum {
    N_DISK = 440000, N_STARS = 52000, N_FAR = 150000 /* the distant galaxy behind dry holes */, N_JET = 110000, N_TDE = 300000,
    N_GALAXY_BODY = 420000, N_GALAXY_CLUSTER = 110000,
    N_COMPANION = 60000, DISK_GENERATIONS = 4
};
#define BVP_CRITICAL 2.598076211353316 /* sqrt(27)/2 r_s */
#define DEFLECTION_X0 (-9.2)
#define DEFLECTION_X1 6.9

/* ---- geodesic tables ---------------------------------------------------- */

/* Trace u(phi) = r_s / r for a ray of impact parameter b arriving from
 * infinity (u'' = -u + 3/2 u^2) and note where it crosses each table radius,
 * inbound and, when it has a turning point, outbound. */
int bvp_lens_table(float *table, float *deflection)
{
    enum { NR = BVP_LENS_ROWS, NP = BVP_LENS_COLUMNS, LOW = 160, HIGH = 420, K = LOW + HIGH };
    const double psi_max = 3. * M_PI, r0 = 1.02, r1 = 64., phi_end = 4. * M_PI + .5;
    double inverse[NR], radius[NR];
    double *up = malloc(sizeof(double) * NR * K * 4);
    double *sample = malloc(sizeof(double) * (2 * K + 2) * 2);
    int *count = calloc(NR * 2, sizeof(int));
    double ray_x[HIGH], ray_a[HIGH];
    if (!up || !sample || !count) {
        free(up); free(sample); free(count);
        return -1;
    }
    double *down = up + (size_t)NR * K * 2;
    for (int j = 0; j < NR; ++j) { /* j rises with u, so falls with radius */
        radius[j] = r0 * pow(r1 / r0, (double)(NR - 1 - j) / (NR - 1));
        inverse[j] = 1. / radius[j];
    }
    for (int k = 0; k < K; ++k) {
        double b = k < LOW ? BVP_CRITICAL * (1. - exp(-(k + 1) * 11.5 / LOW))
                           : BVP_CRITICAL + exp(-11.5 + (k - LOW) * 15.9 / (HIGH - 1));
        double u = 0., w = 1. / b, phi = 0., step = fmin(.004, .02 * b), total = phi_end;
        int j = 0;
        while (phi < phi_end) {
            double k1u = w, k1w = -u + 1.5 * u * u;
            double u2 = u + .5 * step * k1u, w2 = w + .5 * step * k1w;
            double k2u = w2, k2w = -u2 + 1.5 * u2 * u2;
            double u3 = u + .5 * step * k2u, w3 = w + .5 * step * k2w;
            double k3u = w3, k3w = -u3 + 1.5 * u3 * u3;
            double u4 = u + step * k3u, w4 = w + step * k3w;
            double k4u = w4, k4w = -u4 + 1.5 * u4 * u4;
            double nu = u + step * (k1u + 2 * k2u + 2 * k3u + k4u) / 6.;
            double nw = w + step * (k1w + 2 * k2w + 2 * k3w + k4w) / 6.;
            if (nu > u) {
                while (j < NR && inverse[j] <= nu) {
                    double t = (inverse[j] - u) / (nu - u);
                    double *slot = up + ((size_t)j * K + count[2 * j]++) * 2;
                    slot[0] = phi + t * step; slot[1] = b;
                    ++j;
                }
            } else {
                while (j > 0 && inverse[j - 1] > nu) {
                    --j;
                    double t = (u - inverse[j]) / (u - nu);
                    double *slot = down + ((size_t)j * K + count[2 * j + 1]++) * 2;
                    slot[0] = phi + t * step; slot[1] = b;
                }
            }
            if (nu >= 1.) break;
            if (nu <= 0. && nw < 0.) {
                total = phi + step * u / (u - nu);
                break;
            }
            u = nu; w = nw; phi += step;
        }
        if (k >= LOW) {
            ray_x[k - LOW] = log(b - BVP_CRITICAL);
            ray_a[k - LOW] = total - M_PI;
        }
    }
    for (int j = 0; j < NR; ++j) {
        int row = NR - 1 - j, n = 0, rising;
        double uj = inverse[j];
        sample[0] = 0.; sample[1] = 0.; n = 1;
        for (int i = 0; i < count[2 * j]; ++i) {
            const double *slot = up + ((size_t)j * K + i) * 2;
            if (slot[0] > sample[2 * (n - 1)]) { sample[2 * n] = slot[0]; sample[2 * n + 1] = slot[1]; ++n; }
        }
        rising = n;
        for (int i = count[2 * j + 1] - 1; i >= 0; --i) {
            const double *slot = down + ((size_t)j * K + i) * 2;
            if (slot[0] > sample[2 * (n - 1)]) { sample[2 * n] = slot[0]; sample[2 * n + 1] = slot[1]; ++n; }
        }
        int at = 0;
        for (int c = 0; c < NP; ++c) {
            double psi = psi_max * c / (NP - 1), b;
            while (at < n - 2 && sample[2 * (at + 1)] < psi) ++at;
            if (n < 2 || psi >= sample[2 * (n - 1)]) b = sample[2 * (n - 1) + 1];
            else {
                double a0 = sample[2 * at], a1 = sample[2 * (at + 1)];
                double t = a1 > a0 ? (psi - a0) / (a1 - a0) : 0.;
                t = t < 0. ? 0. : t > 1. ? 1. : t;
                b = sample[2 * at + 1] + t * (sample[2 * (at + 1) + 1] - sample[2 * at + 1]);
            }
            double sine = b * uj * sqrt(fmax(0., 1. - uj));
            double cosine = sqrt(fmax(0., 1. - sine * sine));
            float *cell = table + ((size_t)row * NP + c) * 4;
            cell[0] = (float)b;
            cell[1] = (float)(at + 1 < rising || n < 2 ? cosine : -cosine);
            cell[2] = 1.f; cell[3] = 0.f;
        }
    }
    /* Magnification: the image's solid angle over the source's, from the
     * table's own derivatives. */
    for (int row = 0; row < NR; ++row) {
        double r = radius[NR - 1 - row];
        int lo = row > 0 ? row - 1 : row, hi = row < NR - 1 ? row + 1 : row;
        double dr = radius[NR - 1 - hi] - radius[NR - 1 - lo];
        for (int c = 0; c < NP; ++c) {
            float *cell = table + ((size_t)row * NP + c) * 4;
            int cl = c > 0 ? c - 1 : c, ch = c < NP - 1 ? c + 1 : c;
            double psi = psi_max * c / (NP - 1), b = cell[0], ca = cell[1];
            double b_psi = (table[((size_t)row * NP + ch) * 4] - table[((size_t)row * NP + cl) * 4]) /
                           (psi_max * (ch - cl) / (NP - 1));
            double b_r = (table[((size_t)hi * NP + c) * 4] - table[((size_t)lo * NP + c) * 4]) / dr;
            double sa = sqrt(fmax(1e-6, 1. - ca * ca));
            double across = fabs(ca) > .5 ? b_psi / (r * ca) : -b_r / sa;
            double s = fabs(sin(psi));
            double around = c == 0 ? fabs(b_psi) / r : b / (r * fmax(s, .03));
            double mu = fabs(across) * around;
            cell[2] = (float)(mu < 0. ? 0. : mu > 10. ? 10. : mu);
        }
    }
    /* Deflection of a ray from infinity against ln(b - b_crit), and its
     * derivative in that variable. */
    {
        enum { N = BVP_DEFLECTION_SIZE };
        double value[N];
        int at = 0;
        for (int i = 0; i < N; ++i) {
            double x = DEFLECTION_X0 + (DEFLECTION_X1 - DEFLECTION_X0) * i / (N - 1);
            if (x >= ray_x[HIGH - 1]) {
                double b = BVP_CRITICAL + exp(x);
                value[i] = 2. / b + (15. * M_PI / 16.) / (b * b);
            } else {
                while (at < HIGH - 2 && ray_x[at + 1] < x) ++at;
                double t = (x - ray_x[at]) / (ray_x[at + 1] - ray_x[at]);
                value[i] = ray_a[at] + t * (ray_a[at + 1] - ray_a[at]);
            }
        }
        double dx = (DEFLECTION_X1 - DEFLECTION_X0) / (N - 1);
        for (int i = 0; i < N; ++i) {
            int l = i > 0 ? i - 1 : i, h = i < N - 1 ? i + 1 : i;
            deflection[2 * i] = (float)value[i];
            deflection[2 * i + 1] = (float)((value[h] - value[l]) / (dx * (h - l)));
        }
    }
    free(up); free(sample); free(count);
    return 0;
}

/* ---- noise and random numbers ------------------------------------------- */

static uint32_t mix32(uint32_t h)
{
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h;
}
static float lattice(int x, int y, int z, uint32_t seed)
{
    uint32_t h = mix32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^
                       (uint32_t)z * 83492791u ^ seed * 2654435761u);
    return (float)(h >> 8) * (1.f / 16777216.f);
}
static float noise3(float x, float y, float z, uint32_t seed)
{
    float fx = floorf(x), fy = floorf(y), fz = floorf(z);
    int ix = (int)fx, iy = (int)fy, iz = (int)fz;
    float tx = x - fx, ty = y - fy, tz = z - fz;
    tx = tx * tx * (3.f - 2.f * tx); ty = ty * ty * (3.f - 2.f * ty); tz = tz * tz * (3.f - 2.f * tz);
    float c[2][2];
    for (int j = 0; j < 2; ++j)
        for (int k = 0; k < 2; ++k) {
            float a = lattice(ix, iy + j, iz + k, seed), b = lattice(ix + 1, iy + j, iz + k, seed);
            c[j][k] = a + tx * (b - a);
        }
    float a = c[0][0] + ty * (c[1][0] - c[0][0]), b = c[0][1] + ty * (c[1][1] - c[0][1]);
    return a + tz * (b - a);
}
static float ridged(float x, float y, float z, uint32_t seed, int octaves)
{
    float sum = 0.f, amp = .5f, norm = 0.f;
    for (int i = 0; i < octaves; ++i) {
        float n = 1.f - fabsf(2.f * noise3(x, y, z, seed + (uint32_t)i * 101u) - 1.f);
        sum += amp * n * n; norm += amp;
        x = x * 2.03f + 11.3f; y = y * 2.03f + 7.1f; z = z * 2.03f + 3.7f; amp *= .5f;
    }
    return sum / norm;
}
typedef struct { uint32_t s; } Rng;
static float rnd(Rng *r)
{
    r->s ^= r->s << 13; r->s ^= r->s >> 17; r->s ^= r->s << 5;
    return (float)(r->s >> 8) * (1.f / 16777216.f);
}
static float gauss(Rng *r) { return (rnd(r) + rnd(r) + rnd(r) + rnd(r) - 2.f) * 1.7320508f; }
/* Direction of cell k of a stellar surface. An additive recurrence (R2) on the
 * equal-area cylinder covers the sphere with far fewer holes and clumps than
 * random points, and any leading run of it does too, as the low quality tiers
 * need. The jitter hides the lattice. */
static void star_direction(uint32_t k, Rng *r, float n[3])
{
    double u = .5 + .7548776662466927 * (double)k, v = .5 + .5698402909980532 * (double)k;
    u -= floor(u); v -= floor(v);
    float z = 1.f - 2.f * (float)u + .024f * (rnd(r) - .5f);
    float a = 6.2831853f * (float)v + .04f * (rnd(r) - .5f);
    z = z > 1.f ? 1.f : z < -1.f ? -1.f : z;
    float s = sqrtf(1.f - z * z);
    n[0] = s * cosf(a); n[1] = s * sinf(a); n[2] = z;
}
static float smooth(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    return t * t * (3.f - 2.f * t);
}
static void put(float *v, int i, float a, float b, float c, float d,
                float e, float f, float g, float h)
{
    float *o = v + 8 * (size_t)i;
    o[0] = a; o[1] = b; o[2] = c; o[3] = d; o[4] = e; o[5] = f; o[6] = g; o[7] = h;
}

/* ---- cell sources ------------------------------------------------------- */

/* Turbulent disk: ridged filaments much longer in azimuth than in radius,
 * a few dim annuli, and a ragged outer edge that breaks into debris. u is
 * the normalized radius, so one field serves a disk of any size. */
static float disk_density(float u, float phi, int generation, uint32_t seed, float floor)
{
    float lr = logf(3.f + 11.f * u), cx = cosf(phi), sy = sinf(phi), g = (float)generation;
    float streak = ridged(cx * .9f, sy * .9f, lr * 15.f + g * 17.3f, seed, 3);
    float bound = smooth(.25f, .72f, streak);
    if (bound * bound < floor) return 0.f; /* cannot pass: skip the other fields */
    float clump = ridged(cx * 2.3f + 5.f, sy * 2.3f, lr * 5.f + g * 9.1f, seed ^ 0x31u, 3);
    float gap = noise3(lr * 3.3f, g * 3.7f, 1.5f, seed ^ 0x77u);
    float edge = .66f + .26f * noise3(cx * 1.3f + 3.f, sy * 1.3f, g * 2.9f, seed ^ 0x99u) +
                 .08f * noise3(cx * 4.f, sy * 4.f, g + 7.f, seed ^ 0x9bu);
    float d = smooth(.25f, .72f, streak);
    d = d * d * (.22f + .78f * smooth(.2f, .65f, clump)) * (.3f + .7f * smooth(.25f, .6f, gap));
    if (u > edge) {
        float debris = noise3(cx * 6.f, sy * 6.f, lr * 14.f + g, seed ^ 0x123u);
        d *= expf(-(u - edge) * 11.f) * (debris > .56f ? 2.4f : .22f);
    }
    return d * smooth(0.f, .03f, u);
}

/* Cells that take long to make: a first part before the first frame, the rest
 * on a thread while that part is drawn. Cells come in random order, so what
 * is there is always a fair sample, only a coarser one. */
enum { BAKE_FIRST = 60000, BAKE_SLICE = 20000, RAMP = 45 /* frames in which new cells join the picture */ };
struct BhVoxelBake {
    Rng r;
    int n, most;          /* cells made, cells wanted */
    long guard;
    float *cells;         /* one slice */
    float *dots, *lines;  /* all made so far, as they will be uploaded */
    unsigned line_vbo;
    void (*slice)(struct BhVoxelBake *);
    uint32_t seed;
    int shape, host, cluster; /* of a galaxy */
    BhSceneFrame scene;
    int threaded;
    atomic_int done, cancel;
#ifdef NCZ_SDL
    SDL_Thread *thread;
#else
    pthread_t thread;
#endif
};

static int bake_disk(struct BhVoxelBake *b, uint32_t seed, int want)
{
    float *v = b->cells;
    int n = 0;
    if (want > b->most - b->n) want = b->most - b->n;
    for (; n < want && b->guard < 40L * N_DISK; ++b->guard) {
        float u = rnd(&b->r), phi = 6.2831853f * rnd(&b->r);
        int generation = (int)(rnd(&b->r) * DISK_GENERATIONS) % DISK_GENERATIONS;
        float chance = rnd(&b->r) * .8f;
        float d = disk_density(u, phi, generation, seed, chance);
        if (chance > d) continue;
        float lr = logf(3.f + 11.f * u);
        float fine = ridged(cosf(phi) * 5.1f + 9.f, sinf(phi) * 5.1f, lr * 31.f + generation * 5.1f,
                            seed ^ 0x51u, 2);
        float w = (.55f + 1.1f * fine * fine) * (.85f + .3f * rnd(&b->r));
        float size = 1.f + .7f * rnd(&b->r);
        if (rnd(&b->r) < .006f) { w *= 4.f; size = 1.9f; }
        put(v, n++, u, phi, .6f * gauss(&b->r), rnd(&b->r),
            w, ((float)generation + .02f * rnd(&b->r)) / DISK_GENERATIONS, rnd(&b->r) - .5f, size);
    }
    if (n < want) b->most = b->n + n;
    return n;
}

static void kelvin_rgb(float kelvin, float rgb[3])
{
    /* A compact fit to blackbody chromaticity, normalized to its largest
     * channel; good from 2500 K to 40000 K. */
    float t = kelvin / 100.f, r, g, b;
    r = t <= 66.f ? 1.f : 1.292936f * powf(t - 60.f, -.1332047f);
    g = t <= 66.f ? .3900816f * logf(t) - .6318414f : 1.129891f * powf(t - 60.f, -.0755148f);
    b = t >= 66.f ? 1.f : t <= 19.f ? 0.f : .5432068f * logf(t - 10.f) - 1.196254f;
    rgb[0] = powf(fminf(1.f, fmaxf(0.f, r)), 2.2f);
    rgb[1] = powf(fminf(1.f, fmaxf(0.f, g)), 2.2f);
    rgb[2] = powf(fminf(1.f, fmaxf(0.f, b)), 2.2f);
}

/* sky_z: NAN for the ordinary sky. Otherwise the sine of the latitude the
 * camera looks along: a distant galaxy goes there, so that holes with no light
 * of their own have something to bend. The galaxy is many small faint cells
 * after the stars: large bright ones read as square blocks, and bloom smears
 * them into blotches. */
static float *bake_stars(uint32_t seed, int *count, float sky_z, const float *host)
{
    int total = N_STARS + (isnan(sky_z) ? 0 : N_FAR);
    float *v = malloc(sizeof(float) * 8 * (size_t)total);
    if (!v) return NULL;
    Rng r = {seed * 3266489917u + 77u};
    float tilt = 1.1f + .6f * rnd(&r), node = 6.28f * rnd(&r);
    for (int i = 0; i < N_STARS; ++i) {
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z);
        float d[3] = {s * cosf(a), s * sinf(a), z};
        int band = rnd(&r) < .45f;
        if (band) { /* a band of faint stars along one great circle */
            float lat = .16f * gauss(&r), lon = 6.2831853f * rnd(&r);
            float x = cosf(lat) * cosf(lon), y = cosf(lat) * sinf(lon), zz = sinf(lat);
            float y2 = y * cosf(tilt) - zz * sinf(tilt), z2 = y * sinf(tilt) + zz * cosf(tilt);
            d[0] = x * cosf(node) - y2 * sinf(node); d[1] = x * sinf(node) + y2 * cosf(node); d[2] = z2;
        }
        float m = rnd(&r), flux = .05f / powf(m + .006f, 1.25f);
        if (band) flux *= .45f;
        if (flux > 4.f) flux = 4.f;
        float rgb[3];
        kelvin_rgb(3200.f + 9000.f * powf(rnd(&r), 1.6f) + (rnd(&r) < .08f ? 12000.f : 0.f), rgb);
        float size = flux > 1.6f ? 1.9f : 1.1f;
        put(v, i, d[0], d[1], d[2], flux, rgb[0], rgb[1], rgb[2], size);
    }
    /* Offsets are in latitude, not in its sine: near a pole (the camera of a
     * merger looks that way) clamping the sine piles cells on one circle, which
     * the holes then image as bright closed lines. Past the pole the cosine
     * turns negative, which carries the cells over to the far side. */
    for (int i = N_STARS; host && i < total; ++i) {
        /* A host galaxy: one small tilted patch of stars behind the source. */
        float across[3] = {host[1], -host[0], 0.f}, len = sqrtf(across[0] * across[0] + across[1] * across[1]);
        if (len < 1e-3f) { across[0] = 1.f; across[1] = 0.f; len = 1.f; }
        across[0] /= len; across[1] /= len;
        float up[3] = {host[1] * across[2] - host[2] * across[1], host[2] * across[0] - host[0] * across[2],
                       host[0] * across[1] - host[1] * across[0]};
        float a = .11f * gauss(&r), b = .035f * gauss(&r), x = .9f * a - .44f * b, y = .44f * a + .9f * b, d[3];
        for (int k = 0; k < 3; ++k) d[k] = host[k] + x * across[k] + y * up[k];
        float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), rgb[3];
        kelvin_rgb(4500.f + 9000.f * rnd(&r), rgb); /* young, forming stars */
        put(v, i, d[0] / n, d[1] / n, d[2] / n, .35f * (.4f + 1.2f * rnd(&r)), rgb[0], rgb[1], rgb[2], 1.3f);
    }
    for (int i = N_STARS; !host && i < total; ++i) {
        float lon = 6.2831853f * rnd(&r);
        float wave = .05f * sinf(3.f * lon), off = (rnd(&r) < .7f ? .09f : .3f) * gauss(&r);
        float lat = asinf(fminf(1.f, fmaxf(-1.f, sky_z))) + off + wave;
        float lane = 1.f - .75f * expf(-powf(off / .032f, 2.f));
        float clump = .65f + .35f * sinf(7.f * lon + 3.f * sinf(2.f * lon));
        float rgb[3];
        kelvin_rgb(3600.f + 5000.f * rnd(&r), rgb);
        put(v, i, cosf(lat) * cosf(lon), cosf(lat) * sinf(lon), sinf(lat),
            .9f * lane * clump * (.4f + 1.2f * rnd(&r)), rgb[0], rgb[1], rgb[2], 1.3f);
    }
    *count = total;
    return v;
}

static float *bake_jet(uint32_t seed, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_JET);
    if (!v) return NULL;
    Rng r = {seed * 668265263u + 5u};
    for (int i = 0; i < N_JET; ++i) {
        float radial = rnd(&r);
        if (i & 1) radial *= radial * radial; /* half of the cells in a bright spine */
        put(v, i, rnd(&r), 6.2831853f * rnd(&r), radial, rnd(&r),
            .5f + rnd(&r), i & 2 ? 1.f : -1.f, 6.2831853f * rnd(&r), 1.f + .8f * rnd(&r));
    }
    *count = N_JET;
    return v;
}

static float *bake_tde(uint32_t seed, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_TDE);
    if (!v) return NULL;
    Rng r = {seed * 374761393u + 9u};
    for (int i = 0; i < N_TDE; ++i) {
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z);
        float radius = powf(rnd(&r), .62f); /* centrally condensed, as a polytrope is */
        put(v, i, radius * s * cosf(a), radius * s * sinf(a), radius * z, rnd(&r),
            .6f + .8f * rnd(&r), rnd(&r), rnd(&r), 1.f + .8f * rnd(&r));
    }
    *count = N_TDE;
    return v;
}

/* A star as a closed shell of cells with a granulated surface, in units of its
 * own radius, and a thin halo. Drawn with the far side hidden and the limb
 * darkened (cloud_star). */
static float *bake_companion(uint32_t seed, float kelvin, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_COMPANION);
    if (!v) return NULL;
    Rng r = {seed * 1274126177u + 3u};
    float rgb[3];
    kelvin_rgb(kelvin > 0.f ? kelvin : 9000.f, rgb);
    uint32_t body = 0;
    for (int i = 0; i < N_COMPANION; ++i) {
        int halo = rnd(&r) < .08f;
        float n[3], radius, flux;
        if (halo) {
            float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z);
            n[0] = s * cosf(a); n[1] = s * sinf(a); n[2] = z;
            radius = 1.f + .22f * powf(rnd(&r), 2.f);
            flux = .5f * (1.25f - radius);
        } else {
            star_direction(body++, &r, n);
            radius = 1.f - .025f * rnd(&r);
            float cell = noise3(n[0] * 7.f, n[1] * 7.f, n[2] * 7.f, seed ^ 0x33u);
            /* one shade per little cube of the surface keeps the voxels in sight */
            float grain = lattice((int)floorf(14.f * n[0]), (int)floorf(14.f * n[1]), (int)floorf(14.f * n[2]),
                                  seed ^ 0x34u);
            flux = 5.2f * (.25f + 1.5f * cell * cell) * (.55f + .9f * grain);
        }
        put(v, i, radius * n[0], radius * n[1], radius * n[2], rnd(&r),
            rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, halo ? 1.6f + .6f * rnd(&r) : 2.8f + .8f * rnd(&r));
    }
    *count = N_COMPANION;
    return v;
}

/* Gas pulled from the companion: a narrow stream that leads the star and
 * joins the outer disk, in units of the orbital separation, star on +x. */
/* Galaxy shapes, in r_s. Stars are cells; dust is the absence of cells on
 * the inner edge of an arm. Old stars are warm, arms blue-white, H II
 * regions pink. The cluster is log-uniform in radius, so the dive passes the
 * same number of stars at every scale. */
typedef struct {
    int arms; float pitch, bar, ring, floc, flat[2], bulge, young, tilt;
} GalaxyShape;

/* Shapes 0 to 8 are the --galaxy-type list in its order; the rest follow. */
static const GalaxyShape GALAXY_SHAPES[BVP_GALAXY_SHAPES] = {
    /* arms pitch bar  ring floc  flattening  bulge young view */
    {2, .32f, 0.f, 0.f, .25f, {1.f, .06f}, .22f, .46f, .75f},   /* spiral */
    {5, .42f, 0.f, 0.f, 1.f, {1.f, .07f}, .16f, .52f, .7f},     /* flocculent */
    {2, .30f, .34f, 0.f, .2f, {1.f, .06f}, .18f, .44f, .65f},   /* barred */
    {0, .3f, 0.f, 0.f, 0.f, {1.f, .12f}, .5f, 0.f, .86f},       /* lenticular */
    {0, .3f, 0.f, 0.f, 0.f, {.72f, .62f}, 1.f, 0.f, .6f},       /* elliptical */
    {1, .7f, .22f, 0.f, 1.6f, {1.f, .16f}, .05f, .7f, .75f},    /* irregular */
    {0, .3f, 0.f, 1.f, .3f, {1.f, .06f}, .34f, .5f, .8f},       /* ring */
    {2, .30f, 0.f, 0.f, .3f, {1.f, .05f}, .26f, .42f, 1.47f},   /* edge-on */
    {2, .36f, 0.f, 0.f, .35f, {1.f, .07f}, .2f, .48f, 1.45f},   /* interacting */
    {4, .40f, 0.f, 0.f, .3f, {1.f, .06f}, .18f, .52f, .6f},     /* multi-arm */
    {2, .34f, .17f, 0.f, .25f, {1.f, .06f}, .2f, .46f, .7f},    /* weak-bar */
    {2, .28f, .36f, .3f, .2f, {1.f, .06f}, .16f, .5f, .65f},    /* ringed-bar */
    {2, .34f, 0.f, 0.f, .8f, {1.f, .09f}, .2f, .46f, 1.4f},     /* starburst */
    {0, .3f, 0.f, 0.f, 0.f, {1.f, .8f}, 1.f, 0.f, .1f},         /* e0 */
    {0, .3f, 0.f, 0.f, 0.f, {.9f, .75f}, 1.f, 0.f, .1f},        /* e1 */
    {0, .3f, 0.f, 0.f, 0.f, {.8f, .7f}, 1.f, 0.f, .1f},         /* e2 */
    {0, .3f, 0.f, 0.f, 0.f, {.7f, .62f}, 1.f, 0.f, .1f},        /* e3 */
    {0, .3f, 0.f, 0.f, 0.f, {.6f, .55f}, 1.f, 0.f, .1f},        /* e4 */
    {0, .3f, 0.f, 0.f, 0.f, {.5f, .46f}, 1.f, 0.f, .1f},        /* e5 */
    {0, .3f, 0.f, 0.f, 0.f, {.4f, .38f}, 1.f, 0.f, .1f},        /* e6 */
    {0, .3f, 0.f, 0.f, 0.f, {.3f, .3f}, 1.f, 0.f, .1f},         /* e7 */
};

static const char *const GALAXY_NAMES[BVP_GALAXY_SHAPES] = {
    "spiral", "flocculent", "barred", "lenticular", "elliptical", "irregular", "ring", "edge-on",
    "interacting", "multi-arm", "weak-bar", "ringed-bar", "starburst",
    "e0", "e1", "e2", "e3", "e4", "e5", "e6", "e7"
};

int bvp_galaxy_shape(const char *name)
{
    for (int i = 0; name && i < BVP_GALAXY_SHAPES; ++i)
        if (!strcmp(name, GALAXY_NAMES[i])) return i;
    return -1;
}

const char *bvp_galaxy_name(int shape)
{
    return shape >= 0 && shape < BVP_GALAXY_SHAPES ? GALAXY_NAMES[shape] : "spiral";
}

/* Radio structure of a named host, in the galaxy's frame: a straight jet of
 * knots, and for the lobed sources the hot spots and the back-flowing lobes. */
static int host_cell(Rng *r, int host, float reach, float out[8])
{
    static const float axis_set[6][3] = {{0}, {.94f, .30f, .16f}, {.80f, .30f, .52f}, {.62f, -.70f, .35f},
                                         {.55f, .55f, .63f}, {.86f, -.40f, .32f}};
    /* length (reach), two-sided, lobes, brightening outward */
    static const float set[6][4] = {{0}, {.60f, 1, 1, 0}, {.22f, 0, 0, 0}, {.5f, 0, 0, 1},
                                    {.3f, 1, 1, 0}, {.5f, 1, 0, 0}};
    const float *a = axis_set[host], *k = set[host];
    float side = k[1] > 0.f && rnd(r) < .5f ? -1.f : 1.f, length = k[0] * reach * (side < 0.f ? .86f : 1.f);
    float pick = rnd(r), s, off[3] = {gauss(r), gauss(r), gauss(r)}, flux, size = 1.2f;
    float rgb[3] = {.72f, .86f, 1.f};
    if (k[2] > 0.f && pick < .5f) { /* lobe: a blue cocoon over the outer half */
        s = .5f + .5f * powf(rnd(r), .7f);
        float fat = (.20f - .10f * fabsf(s - .78f)) * length * (.6f + .5f * noise3(s * 9.f, side, 1.f, 7u));
        for (int i = 0; i < 3; ++i) off[i] *= fat;
        flux = .5f; rgb[0] = .22f; rgb[1] = .5f; rgb[2] = 1.f;
    } else if (k[2] > 0.f && pick < .62f) { /* hot spot */
        s = 1.f; for (int i = 0; i < 3; ++i) off[i] *= .018f * length;
        flux = 4.f; size = 1.8f; rgb[0] = rgb[1] = rgb[2] = 1.f;
    } else { /* the beam, with knots */
        s = rnd(r); for (int i = 0; i < 3; ++i) off[i] *= (.003f + .006f * s) * length;
        flux = (1.2f + 2.2f * powf(noise3(s * 14.f, side * 3.f, 2.f, 5u), 3.f)) * (k[3] > 0.f ? .3f + 2.f * s : 1.f);
        if (host == 2 && rnd(r) < .3f) { /* M87: a faint halo around the nucleus */
            s = 0.f; for (int i = 0; i < 3; ++i) off[i] = gauss(r) * .2f * reach;
            flux = .25f; rgb[0] = .5f; rgb[1] = .66f; rgb[2] = 1.f;
        }
    }
    out[0] = side * s * length * a[0] + off[0]; out[1] = side * s * length * a[1] + off[1];
    out[2] = side * s * length * a[2] + off[2]; out[3] = rnd(r);
    out[4] = rgb[0] * flux; out[5] = rgb[1] * flux; out[6] = rgb[2] * flux; out[7] = size;
    return 1;
}

static void galaxy_geometry(BhGalaxyGeometry *p, int shape, const BhSceneFrame *f)
{
    const GalaxyShape *g = &GALAXY_SHAPES[shape];
    p->shape = shape;
    p->scale = f->gal[2] > 0.f ? f->gal[2] * .85f : 2400.f;
    p->pitch = g->pitch * (.85f + .5f * f->gal2[3]);
    p->arms = g->arms == 2 && f->gal[0] > 2.5f ? (int)f->gal[0] + 1 : g->arms;
}

static int bake_galaxy(struct BhVoxelBake *b, uint32_t seed, int type, int host, const BhSceneFrame *f, int want)
{
    if (type < 0 || type >= BVP_GALAXY_SHAPES) type = 0;
    const GalaxyShape *g = &GALAXY_SHAPES[type];
    float *v = b->cells;
    Rng r = b->r;
    if (want > b->most - b->n) want = b->most - b->n;
    BhGalaxyGeometry geometry;
    galaxy_geometry(&geometry, type, f);
    float h = geometry.scale, reach = 4.2f * h;
    float phase = f->gal[3], pitch = geometry.pitch;
    int arms = geometry.arms;
    static const float warm[3] = {1.f, .78f, .5f}, blue[3] = {.55f, .72f, 1.f}, pink[3] = {1.f, .28f, .5f};
    int n = 0;
    for (; n < want && b->guard < 60L * N_GALAXY_BODY; ++b->guard) {
        float pick = rnd(&r), x, y, z, flux = .8f + .6f * rnd(&r), size = 1.f + .5f * rnd(&r);
        const float *tint = warm;
        float mixb = 0.f;
        if (host > 0 && rnd(&r) < .13f) {
            float cell[8];
            host_cell(&r, host, reach, cell);
            put(v, n++, cell[0], cell[1], cell[2], cell[3], cell[4], cell[5], cell[6], cell[7]);
            continue;
        }
        if (type == 12 && rnd(&r) < .2f) { /* starburst: an H-alpha wind of filaments off both faces */
            float up = rnd(&r) < .5f ? -1.f : 1.f, zz = reach * .55f * powf(rnd(&r), .8f);
            float a = 6.2831853f * rnd(&r), wide = (.05f + .5f * zz / reach) * reach * sqrtf(rnd(&r));
            x = wide * cosf(a); y = wide * sinf(a);
            if (noise3(x / (.05f * reach) + 40.f, y / (.05f * reach), zz / (.4f * reach), seed ^ 0x71u) < .56f) continue;
            put(v, n++, x, y, up * (zz + .03f * reach), rnd(&r), 1.f * flux, .16f * flux, .30f * flux, size);
            continue;
        }
        if (host == 4 && rnd(&r) < .3f) { /* Centaurus A: a warped lane of young stars across the spheroid */
            float radius = reach * (.15f + .5f * rnd(&r)), a = 6.2831853f * rnd(&r);
            x = radius * cosf(a); y = radius * sinf(a) * .3f;
            float warp = .28f * radius * sinf(a + 2.f * radius / reach);
            put(v, n++, x, y * .5f + warp * .3f, warp + .02f * reach * gauss(&r), rnd(&r),
                .45f * flux, .62f * flux, 1.f * flux, size);
            continue;
        }
        if (pick < g->bulge) { /* spheroid: a Hernquist profile */
            float m = sqrtf(rnd(&r) * .92f), radius = .32f * h * m / (1.f - m);
            float zz = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - zz * zz);
            float scale = g->bulge >= 1.f ? 1.5f : 1.f;
            x = radius * s * cosf(a) * scale; y = radius * s * sinf(a) * (g->bulge >= 1.f ? g->flat[0] : 1.f) * scale;
            z = radius * zz * (g->bulge >= 1.f ? g->flat[1] : .62f) * scale;
            flux *= .5f;
            if (g->bulge >= 1.f && rnd(&r) < .004f) { flux = 5.f; size = 1.9f; } /* globular clusters */
        } else if (pick < g->bulge + g->young && (arms > 0 || g->ring > 0.f)) {
            float radius, angle;
            if (g->ring > 0.f && rnd(&r) < g->ring) {
                radius = reach * (g->ring >= 1.f ? .74f : g->bar * .56f) * (1.f + .09f * gauss(&r));
                angle = 6.2831853f * rnd(&r);
            } else if (arms < 1) {
                continue;
            } else {
                radius = h * (.5f - 1.25f * logf(1.f - .96f * rnd(&r)));
                if (radius > reach) continue;
                int arm = (int)(rnd(&r) * arms) % arms;
                float spread = (.10f + .10f * g->floc) * (.6f + .5f * radius / reach);
                angle = phase + 6.2831853f * arm / arms + logf(radius / (.35f * h)) / pitch + spread * gauss(&r);
                if (type == 8 && radius > .7f * reach) angle -= 1.3f * (radius / reach - .7f); /* tidal tail */
            }
            x = radius * cosf(angle); y = radius * sinf(angle);
            float knot = noise3(x / (.11f * h), y / (.11f * h), 3.f, seed ^ 0x61u);
            float patch = noise3(x / (.45f * h), y / (.45f * h), 9.f, seed ^ 0x62u);
            if (rnd(&r) > .25f + 1.5f * knot * knot * (g->floc > .9f ? patch * 1.6f : 1.f)) continue;
            z = .035f * h * gauss(&r);
            tint = blue; mixb = .25f * rnd(&r);
            if (knot > .66f && rnd(&r) < .22f) { tint = pink; flux *= 2.4f; size = 1.7f; mixb = 0.f; }
            flux *= 1.15f;
        } else if (g->bar > 0.f && rnd(&r) < .3f) { /* bar */
            float along = g->bar * reach * .5f * gauss(&r), across = g->bar * reach * .12f * gauss(&r);
            float a = phase + (type == 5 ? .5f : 0.f);
            x = along * cosf(a) - across * sinf(a); y = along * sinf(a) + across * cosf(a);
            if (type == 5) { x += .12f * reach; y -= .06f * reach; }
            z = .05f * h * gauss(&r);
        } else { /* old disk, thinned where an arm's dust lane lies */
            float radius = h * (.25f - 1.05f * logf(1.f - .97f * rnd(&r))), angle = 6.2831853f * rnd(&r);
            if (radius > reach || g->bulge >= 1.f) continue;
            if (arms > 0 && g->floc < .9f) {
                float lane = angle - phase - logf(fmaxf(radius, 1.f) / (.35f * h)) / pitch + .22f;
                lane = lane * arms / 6.2831853f; lane -= floorf(lane + .5f);
                if (fabsf(lane) < .07f * arms / 2.f && radius > .5f * h && rnd(&r) < .85f) continue;
            }
            if (type == 5) { radius *= .6f; }
            x = radius * cosf(angle); y = radius * sinf(angle);
            if (type == 5) { x = x * 1.5f + .2f * h * gauss(&r); y += .2f * h * gauss(&r); }
            z = (type == 3 ? .09f : .06f) * h * gauss(&r);
            if (type == 7 && fabsf(z) < .012f * h && rnd(&r) < .9f) continue; /* edge-on dust lane */
            flux *= .55f;
        }
        if (type == 8 && rnd(&r) < .22f) { /* the smaller partner and the bridge to it */
            float s = rnd(&r) < .35f ? rnd(&r) : 1.f;
            x = x * .32f * (s < 1.f ? .5f : 1.f) + s * 1.25f * reach;
            y = y * .32f * (s < 1.f ? .5f : 1.f) + s * .55f * reach + (s < 1.f ? .25f * reach * sinf(3.14159f * s) : 0.f);
            z *= .4f;
        }
        put(v, n++, x, y, z, rnd(&r),
            flux * (tint[0] + mixb * (1.f - tint[0])), flux * (tint[1] + mixb * (1.f - tint[1])),
            flux * (tint[2] + mixb * (1.f - tint[2])), size);
    }
    if (n < want) b->most = b->n + n;
    b->r = r;
    return n;
}

static float *bake_cluster(uint32_t seed, float h, int count)
{
    float *v = malloc(sizeof(float) * 8 * (size_t)count);
    if (!v) return NULL;
    Rng r = {seed * 40503u + 7919u};
    for (int i = 0; i < count; ++i) {
        float radius = 28.f * powf(.16f * h / 28.f, rnd(&r));
        float zz = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - zz * zz);
        float rgb[3], flux = .05f / powf(rnd(&r) + .01f, 1.1f);
        kelvin_rgb(3400.f + 7000.f * powf(rnd(&r), 1.5f), rgb);
        if (flux > 4.f) flux = 4.f;
        put(v, i, radius * s * cosf(a), radius * s * sinf(a), radius * zz * .8f, rnd(&r),
            rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, 1.f + .6f * rnd(&r));
    }
    return v;
}

/* ---- palette ------------------------------------------------------------ */

/* Five linear-light stops from the cool outer disk to the hot inner rim for
 * the palettes the fragment shader defines procedurally. */
static void palette_stops(int palette, float stop[5][3])
{
    static const float table[][5][3] = {
        /* stylized and the default */
        {{.20f, .035f, .004f}, {.62f, .17f, .02f}, {1.f, .46f, .11f}, {1.f, .80f, .52f}, {1.f, .97f, .93f}},
        /* singularity */
        {{.08f, .08f, .09f}, {.26f, .26f, .28f}, {.56f, .56f, .58f}, {.86f, .86f, .88f}, {1.f, 1.f, 1.f}},
        /* cygnus: magenta into cyan */
        {{.10f, .01f, .12f}, {.45f, .03f, .30f}, {.75f, .04f, .36f}, {.35f, .45f, .80f}, {.55f, .95f, 1.f}},
        /* ember */
        {{.16f, .01f, .002f}, {.55f, .06f, .01f}, {1.f, .28f, .03f}, {1.f, .62f, .16f}, {1.f, .92f, .6f}},
        /* frost */
        {{.02f, .05f, .16f}, {.08f, .20f, .46f}, {.26f, .52f, .86f}, {.66f, .84f, 1.f}, {.95f, .98f, 1.f}},
        /* synthwave: cyan rim, violet, hot magenta, sunset orange and gold */
        {{.00f, .20f, .35f}, {.20f, .02f, .70f}, {1.f, .02f, .55f}, {1.f, .28f, .02f}, {1.f, .80f, .12f}},
        /* slingshot: the shader's rust, orange and gold, with the inner rim half
         * way to the blue-white of its lensed limb */
        {{.11f, .014f, .007f}, {.434f, .068f, .023f}, {1.f, .448f, .064f}, {1.f, .748f, .253f}, {.812f, .832f, .789f}},
        /* psychedelic */
        {{.42f, .02f, .02f}, {.62f, .52f, .02f}, {.04f, .62f, .30f}, {.10f, .40f, .95f}, {.92f, .55f, 1.f}},
        /* kipthorne: a paler, warm white gold */
        {{.14f, .07f, .035f}, {.42f, .24f, .12f}, {.80f, .56f, .30f}, {1.f, .84f, .60f}, {1.f, .96f, .88f}},
        /* eht: the ray tracer's afmhot curve (ehtSrgb) at .2 .4 .55 .7 .9 */
        {{.172f, .006f, .002f}, {.443f, .034f, .001f}, {.699f, .104f, .001f}, {1.f, .232f, .001f}, {1.f, .727f, .111f}},
        /* whitehole: the shader's navy, steel blue, seafoam, ice and white */
        {{.005f, .033f, .068f}, {.042f, .153f, .275f}, {.078f, .631f, .577f}, {.624f, .807f, 1.f}, {1.f, 1.f, 1.f}},
    };
    _Static_assert(sizeof table / sizeof *table == 11, "rows 0 to 10, all picked below");
    int pick = palette == 3 ? 1 : palette == 9 ? 2 : palette == 10 ? 3 : palette == 11 ? 4 :
               palette == 8 ? 5 : palette == 4 ? 6 : palette == 5 ? 10 : palette == 7 ? 7 :
               palette == 1 ? 8 : palette == 6 ? 9 : 0;
    memcpy(stop, table[pick], sizeof table[pick]);
}

/* The palette's five stops, linear light. */
static void look_stops(const BhVoxelLook *look, float stop[5][3])
{
    if (look->palette == 2) { /* thermal: the ray marcher's blackbody range */
        bh_thermal_stops(stop);
    } else if (look->has_ramp) {
        for (int i = 0; i < 5; ++i) for (int k = 0; k < 3; ++k) stop[i][k] = powf(look->ramp[i][k], 2.2f);
    } else palette_stops(look->palette, stop);
}

int bvp_sky_tint(const BhVoxelLook *look, float tint[3])
{
    if (look->palette == 0) return 0;   /* the default sky stays as it is */
    float stop[5][3];
    look_stops(look, stop);
    float peak = fmaxf(1e-3f, fmaxf(stop[2][0], fmaxf(stop[2][1], stop[2][2])));
    for (int k = 0; k < 3; ++k) tint[k] = .2f + .8f * stop[2][k] / peak;
    return 1;
}

static unsigned bake_ramp(const BhVoxelLook *look)
{
    enum { N = 64 };
    float texel[N * 4], stop[5][3];
    look_stops(look, stop);
    for (int i = 0; i < N; ++i) {
        float t = 4.f * i / (N - 1);
        int a = (int)t; if (a > 3) a = 3;
        t -= (float)a;
        for (int k = 0; k < 3; ++k) texel[4 * i + k] = stop[a][k] + t * (stop[a + 1][k] - stop[a][k]);
        texel[4 * i + 3] = 1.f;
    }
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, N, 1, 0, GL_RGBA, GL_FLOAT, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

/* ---- shaders ------------------------------------------------------------ */

/* ---- black hole birth ---------------------------------------------------- */

/* Both birth scenes keep all of their cells in one layer, one run per part,
 * every part in units of its own size so that the frame only scales, turns
 * and fades it. */
#define L_BIRTH L_SPARE
enum {
    N_BIRTH_STAR = 70000, N_BIRTH_SHOCK = 40000, N_BIRTH_GAS = 90000,
    N_BIRTH_NS = 36000, N_BIRTH_TAIL = 32000, BIRTH_TAIL_BANDS = 8,
    N_BIRTH_COLLAPSE = N_BIRTH_STAR + N_BIRTH_SHOCK + 2 * N_BIRTH_GAS,
    N_BIRTH_NEUTRON = N_BIRTH_NS + N_BIRTH_TAIL + 2 * N_BIRTH_GAS
};
#define BIRTH_TAIL_TURNS 8.1681409f /* 2.6 pi, the longest tail of bh_birth.h */
#define BIRTH_NS_SEEN 1.27f         /* 1/sqrt(1 - r_s/R): the size its own lensing shows */

static void birth_direction(Rng *r, float n[3])
{
    float z = 2.f * rnd(r) - 1.f, a = 6.2831853f * rnd(r), s = sqrtf(1.f - z * z);
    n[0] = s * cosf(a); n[1] = s * sinf(a); n[2] = z;
}

/* Filamentary gas of a homologous explosion: cells gather on a web of ridges,
 * the outer edge is drawn out into fingers. kind 0 hot inner gas, 1 cooling
 * filaments, 2 the red equatorial and 3 the blue polar part of a kilonova. */
static void birth_gas(float *v, int first, int count, uint32_t seed, int kind)
{
    Rng r = {seed * 2246822519u + 17u + (uint32_t)kind * 977u};
    for (int i = 0; i < count;) {
        float n[3];
        birth_direction(&r, n);
        float mu = fabsf(n[2]);
        float edge = .78f + .44f * noise3(n[0] * 4.1f + 3.3f, n[1] * 4.1f, n[2] * 4.1f, seed ^ 0x51u);
        float rq = .12f + (edge - .12f) * powf(rnd(&r), .45f);
        float q[3] = {n[0] * rq, n[1] * rq, n[2] * rq};
        float web = ridged(q[0] * 3.4f, q[1] * 3.4f, q[2] * 3.4f, seed ^ 0x77u, 3);
        float lump = noise3(q[0] * 1.6f + 7.7f, q[1] * 1.6f, q[2] * 1.6f, seed ^ 0x13u);
        web *= web;
        float keep, rgb[3], flux;
        if (kind == 0) {
            float heat = fminf(fmaxf(.9f - .9f * rq + .6f * web, 0.f), 1.f);
            keep = (.05f + 2.4f * web) * heat * (.3f + 1.4f * lump);
            rgb[0] = 1.f; rgb[1] = .5f + .42f * heat; rgb[2] = .12f + .6f * heat * heat;
            flux = .5f + heat;
        } else if (kind == 1) {
            keep = (.012f + 2.8f * web) * (.2f + 1.8f * lump * lump);
            float rim = smooth(edge - .14f, edge, rq);
            rgb[0] = .8f + .2f * web - .25f * rim; rgb[1] = .1f + .5f * web + .5f * rim; rgb[2] = .05f + .1f * web + .9f * rim;
            flux = .55f + .8f * web + .3f * rim;
        } else if (kind == 2) {
            keep = (1.f - smooth(.28f, .72f, mu)) * (.01f + 2.6f * web) * (.25f + 1.6f * lump);
            rgb[0] = 1.f; rgb[1] = .16f + .3f * web; rgb[2] = .05f + .1f * web;
            flux = .6f + .8f * web;
        } else {
            keep = smooth(.36f, .88f, mu) * (.01f + 2.f * web) * (.35f + 1.3f * lump);
            rgb[0] = .42f; rgb[1] = .5f + .2f * web; rgb[2] = 1.f;
            flux = .6f + .8f * web;
        }
        if (rnd(&r) > keep) continue;
        float tall = kind < 2 ? 1.32f : 1.f; /* a collapsar's ejecta runs ahead along the jets */
        put(v, first + i, q[0], q[1], q[2] * tall, rnd(&r),
            rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, 1.1f + .9f * rnd(&r));
        ++i;
    }
}

/* The collapsing star: a convecting surface of bright cells between dark
 * lanes with arching prominences, the same surface as the shock lights it,
 * then the two ages of the ejecta. */
static float *bake_birth_collapse(uint32_t seed, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_BIRTH_COLLAPSE);
    if (!v) return NULL;
    Rng r = {seed * 3266489917u + 5u};
    uint32_t surface = 0, lit = 0;
    for (int i = 0; i < N_BIRTH_STAR; ++i) {
        float pick = rnd(&r), n[3];
        if (pick < .24f) birth_direction(&r, n);
        else star_direction(surface++, &r, n);
        float big = ridged(n[0] * 3.1f, n[1] * 3.1f, n[2] * 3.1f, seed ^ 0x21u, 1);
        float fine = ridged(n[0] * 10.5f, n[1] * 10.5f, n[2] * 10.5f, seed ^ 0x22u, 1);
        float lanes = fminf(.62f * big + .46f * fine, 1.f), cell = 1.f - lanes;
        float giant = .55f + .9f * noise3(n[0] * 1.9f, n[1] * 1.9f + 7.f, n[2] * 1.9f, seed ^ 0x23u);
        float radius, flux, rgb[3];
        if (pick < .24f) { /* chromosphere and prominences */
            float arch = smooth(.5f, .78f, noise3(n[0] * 2.4f, n[1] * 2.4f, n[2] * 2.4f + 5.f, seed ^ 0x24u));
            float strand = ridged(n[0] * 6.f, n[1] * 6.f, n[2] * 6.f, seed ^ 0x25u, 2);
            float h = powf(rnd(&r), 2.f) * (.06f + .34f * arch * strand);
            radius = 1.f + h;
            flux = .5f * strand * strand * (.3f + arch) * expf(-h * 5.f);
            rgb[0] = 1.f; rgb[1] = .42f; rgb[2] = .12f;
        } else {
            radius = 1.f - .02f * rnd(&r);
            flux = (.07f + 1.35f * powf(cell, 1.6f)) * giant;
            rgb[0] = 1.f; rgb[1] = .2f + .55f * cell; rgb[2] = .03f + .3f * cell * cell;
        }
        put(v, i, n[0] * radius, n[1] * radius, n[2] * radius, rnd(&r),
            rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, (pick < .24f ? 1.7f : 4.1f) + 1.f * rnd(&r));
    }
    for (int i = 0; i < N_BIRTH_SHOCK; ++i) {
        float n[3];
        star_direction(lit++, &r, n);
        float boil = ridged(n[0] * 5.3f, n[1] * 5.3f, n[2] * 5.3f, seed ^ 0x26u, 2);
        float spike = rnd(&r) < .25f ? .3f * powf(rnd(&r), 2.f) * boil : 0.f;
        float radius = 1.f - .03f * rnd(&r) + spike, flux = (.06f + 2.2f * boil * boil * boil) * expf(-spike * 6.f);
        put(v, N_BIRTH_STAR + i, n[0] * radius, n[1] * radius, n[2] * radius, rnd(&r),
            (.75f + .1f * boil) * flux, (.7f + .2f * boil) * flux, flux, 3.8f + 1.f * rnd(&r));
    }
    birth_gas(v, N_BIRTH_STAR + N_BIRTH_SHOCK, N_BIRTH_GAS, seed, 0);
    birth_gas(v, N_BIRTH_STAR + N_BIRTH_SHOCK + N_BIRTH_GAS, N_BIRTH_GAS, seed, 1);
    *count = N_BIRTH_COLLAPSE;
    return v;
}

/* One neutron star in units of its radius (spin axis z, magnetic axis tilted
 * from it): a grainy blue-white crust with cracks and two hot polar caps,
 * closed loops of the dipole field, and the two polar beams. Then the pair of
 * tidal tails (unit radius at the stars) in BIRTH_TAIL_BANDS runs from the
 * stars outward, so a shorter tail is fewer runs; within a run the cells are
 * in random order, as everywhere, so any leading part of it is a fair sample.
 * Last, the two parts of the kilonova. */
static float *bake_birth_neutron(uint32_t seed, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_BIRTH_NEUTRON);
    if (!v) return NULL;
    Rng r = {seed * 668265263u + 11u};
    const float ct = cosf(.44f), st = sinf(.44f);
    uint32_t crust = 0;
    for (int i = 0; i < N_BIRTH_NS; ++i) {
        float pick = rnd(&r), x, y, z, flux, rgb[3] = {.72f, .84f, 1.f};
        if (pick < .58f) {
            float n[3];
            star_direction(crust++, &r, n);
            float grain = noise3(n[0] * 14.f, n[1] * 14.f, n[2] * 14.f, seed ^ 0x31u);
            float crack = ridged(n[0] * 6.f, n[1] * 6.f, n[2] * 6.f, seed ^ 0x32u, 2);
            float pole = fabsf(n[2] * ct + n[0] * st); /* cosine from the magnetic axis */
            float cap = smooth(.86f, .95f, pole);
            float radius = BIRTH_NS_SEEN * (1.f - .015f * rnd(&r));
            x = n[0] * radius; y = n[1] * radius; z = n[2] * radius;
            flux = .3f + .6f * grain + 1.1f * crack * crack * crack + 3.5f * cap;
            rgb[0] += .25f * cap; rgb[1] += .14f * cap;
        } else {
            float lx, ly, lz;
            if (pick < .88f) { /* field lines r = L sin^2(theta) on a few shells */
                float L = BIRTH_NS_SEEN * (1.45f + .5f * (float)(int)(4.f * rnd(&r)) + .05f * gauss(&r));
                float phi = 6.2831853f * ((float)(int)(10.f * rnd(&r)) / 10.f) + .035f * gauss(&r);
                float t0 = asinf(sqrtf(BIRTH_NS_SEEN / L)), th = t0 + (3.14159265f - 2.f * t0) * rnd(&r);
                float s = sinf(th), rr = L * s * s;
                lx = rr * s * cosf(phi); ly = rr * s * sinf(phi); lz = rr * cosf(th);
                flux = .8f * BIRTH_NS_SEEN / rr;
            } else { /* polar beams */
                float h = BIRTH_NS_SEEN + 2.2f * powf(rnd(&r), 1.5f), w = .13f * h * sqrtf(rnd(&r)), a = 6.2831853f * rnd(&r);
                lx = w * cosf(a); ly = w * sinf(a); lz = rnd(&r) < .5f ? h : -h;
                flux = .9f * expf(-(h - BIRTH_NS_SEEN) * 1.1f);
                rgb[0] = .86f; rgb[1] = .8f;
            }
            x = lx * ct + lz * st; y = ly; z = lz * ct - lx * st;
        }
        put(v, i, x, y, z, rnd(&r), rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, (pick < .58f ? 3.4f : 1.5f) + .9f * rnd(&r));
    }
    for (int i = 0; i < N_BIRTH_TAIL; ++i) {
        int band = i / (N_BIRTH_TAIL / BIRTH_TAIL_BANDS);
        float de = BIRTH_TAIL_TURNS * ((float)band + rnd(&r)) / (float)BIRTH_TAIL_BANDS;
        int arm = rnd(&r) < .5f, strand = (int)(3.f * rnd(&r));
        float w = .035f + .045f * de;
        float radius = 1.f + .29f * powf(de, 1.25f) + w * (((float)strand - 1.f) * .8f + .28f * gauss(&r)) +
                       .5f * w * sinf(de * 4.3f + 2.1f * (float)arm);
        float phi = (arm ? 0.f : 3.14159265f) - de, hot = expf(-.8f * de);
        float clump = .3f + 1.2f * noise3(de * 3.1f, radius * 1.7f, 7.f * (float)arm, seed ^ 0x41u);
        float flux = clump * (1.f + 3.5f * hot) * (1.f - .6f * de / BIRTH_TAIL_TURNS);
        put(v, N_BIRTH_NS + i, radius * cosf(phi), radius * sinf(phi), (.03f + .026f * de) * gauss(&r), rnd(&r),
            (1.f - .2f * hot) * flux, (.34f + .52f * hot) * flux, (.1f + .9f * hot) * flux, 1.f + .8f * rnd(&r));
    }
    birth_gas(v, N_BIRTH_NS + N_BIRTH_TAIL, N_BIRTH_GAS, seed, 2);
    birth_gas(v, N_BIRTH_NS + N_BIRTH_TAIL + N_BIRTH_GAS, N_BIRTH_GAS, seed, 3);
    *count = N_BIRTH_NEUTRON;
    return v;
}

/* normalize(e), not e/=el: Intel's OpenGL driver on Windows left e unscaled
 * after "if(..){..}else e/=el;", and the disk and jets vanished. */
static const char VS_COMMON[] =
"#version 300 es\n"
"precision highp float;\n"
"precision highp sampler2D;\n"
"layout(location=0) in vec4 a_p0;\n"
"layout(location=1) in vec4 a_p1;\n"
"uniform sampler2D u_lens, u_deflection, u_ramp;\n"
"uniform vec3 u_cam;\n"
"uniform mat3 u_view;\n"   /* columns: right, up, forward */
"uniform vec4 u_proj;\n"   /* x scale, y scale, sub-pixel offset */
"uniform vec4 u_holes[3];\n"
"uniform int u_nholes, u_order;\n"
"uniform float u_px, u_time, u_gain, u_beam, u_streak, u_grow;\n"
"out vec4 v_color;\n"
"const float PI=3.14159265359, BC=2.59807621;\n"
"const float R0=1.02, R1=64., PSI=9.42477796, X0=-9.2, X1=6.9;\n"
"vec3 lens(float r,float psi){\n"
" vec2 uv=vec2(clamp(psi/PSI,0.,1.),clamp(log(r/R0)/log(R1/R0),0.,1.));\n"
" return textureLod(u_lens,uv*vec2(255./256.,63./64.)+vec2(.5/256.,.5/64.),0.).xyz;}\n"
"vec3 lens_at(float row,float psi){\n" /* the same, for a radius looked up before */
" return textureLod(u_lens,vec2(clamp(psi/PSI,0.,1.)*(255./256.)+.5/256.,row),0.).xyz;}\n"
"vec2 deflection(float b){\n" /* angle, and its derivative in b */
" float d=max(b-BC,1e-4),x=(log(d)-X0)/(X1-X0);\n"
" vec2 a=textureLod(u_deflection,vec2(clamp(x,0.,1.)*(255./256.)+.5/256.,.5),0.).xy;\n"
" return vec2(a.x,a.y/d);}\n"
"vec3 ramp(float t){return textureLod(u_ramp,vec2(clamp(t,0.,1.)*(63./64.)+.5/64.,.5),0.).rgb;}\n"
/* Light of a source at P bent by a hole that is not its own: the thin-lens
 * primary image, kept outside that hole's shadow. */
"vec3 bend(vec3 dir,vec3 P,vec4 H,inout float mu){\n"
" vec3 hv=H.xyz-u_cam;float Dl=length(hv);vec3 hd=hv/Dl;\n"
" float along=dot(P-u_cam,hd),Dls=along-Dl;\n"
" if(Dls<=0.)return dir;\n"
" float cb=clamp(dot(dir,hd),-1.,1.),beta=acos(cb);\n"
" vec3 e=dir-cb*hd;float el=length(e);if(el<1e-6)return dir;e=normalize(e);\n"
" float tE2=2.*H.w*Dls/(Dl*along);\n"
/* Behind the lens the image jumps across the ring; a streak must not span it. */
" if(u_streak>0.&&beta*beta<.5*tE2){mu=-1.;return dir;}\n"
" float th=.5*(beta+sqrt(beta*beta+4.*tE2));\n"
" float edge=(BC+.03)*H.w/Dl;\n"
" th=max(th,edge*smoothstep(0.,2.*H.w,Dls));\n"
" float t4=th*th*th*th;mu*=clamp(t4/max(t4-tE2*tE2,1e-9),1.,6.);\n"
" return hd*cos(th)+e*sin(th);}\n"
/* The image of order u_order of a source at P. own names the hole whose
 * geodesic table applies (-1: none). k is the direction the light leaves
 * the source in, for the Doppler factor. */
"bool image(vec3 P,int own,out vec3 dir,out vec3 k,out float mu){\n"
" vec3 v=P-u_cam;dir=normalize(v);k=-dir;mu=1.;\n"
" bool strong=false;\n"
" if(own>=0){\n"
"  vec4 H=u_holes[own];vec3 d=P-H.xyz;float rl=length(d),r=rl/H.w;\n"
"  if(r<R1*.98){\n"
"   strong=true;\n"
"   if(r<1.05)return false;\n"
"   vec3 dh=d/rl,cv=u_cam-H.xyz;float Dl=length(cv),D=Dl/H.w;vec3 ch=cv/Dl;\n"
"   float c=clamp(dot(dh,ch),-1.,1.),psi0=acos(c);\n"
"   vec3 e=dh-c*ch;float el=length(e);\n"
"   if(u_streak>0.&&el<.05)return false;\n"
"   if(el<1e-5)e=cross(ch,vec3(.31,.2,.93));\n"
"   e=normalize(e);\n"
"   float side=u_order==1?-1.:1.;\n"
"   float psi=u_order==0?psi0:u_order==1?2.*PI-psi0:2.*PI+psi0;\n"
"   float row=clamp(log(r/R0)/log(R1/R0),0.,1.)*(63./64.)+.5/64.;\n"
"   vec3 q=lens_at(row,psi);\n"
"   for(int i=0;i<2;i++)q=lens_at(row,psi+asin(clamp(q.x/D,0.,.98)));\n"
"   float st=clamp(q.x*sqrt(1.-1./D)/D,0.,.999);\n"
"   dir=-ch*sqrt(1.-st*st)+side*e*st;\n"
"   float sa=sqrt(max(0.,1.-q.y*q.y));\n"
"   k=q.y*dh+sa*side*(ch-c*dh)/max(sqrt(1.-c*c),1e-4);\n"
"   mu=q.z;\n"
"  }\n"
" }\n"
" if(!strong&&u_order>0)return false;\n"
" for(int j=0;j<3;j++){\n"
"  if(j>=u_nholes)break;\n"
"  if(strong&&j==own)continue;\n"
"  if(u_holes[j].w>0.)dir=bend(dir,P,u_holes[j],mu);}\n"
" return mu>0.;}\n"
"void hide(){gl_Position=u_streak>0.?vec4(0.,0.,-1e7,1.):vec4(2.,2.,2.,1.);gl_PointSize=1.;v_color=vec4(0.);}\n"
"void emit(vec3 dir,vec3 rgb,float size){\n"
" vec3 q=dir*u_view;\n"
" if(u_streak>0.){\n"
/* A line end. w is the cosine of the angle from the line of sight. Near 90
 * degrees 1/w changes so fast along a short trail that it passes zero within a
 * pixel of the end; the color there is infinite and bloom spreads it over the
 * frame. z = w - .4 makes the clipper cut trails at a cosine of .2, still far
 * outside the picture. A color that is not finite is dropped. */
"  vec3 c=rgb*(u_gain*u_px);if(!(c.r+c.g+c.b<1e8))c=vec3(0.);\n"
"  gl_Position=vec4(q.x*u_proj.x+u_proj.z*q.z,q.y*u_proj.y+u_proj.w*q.z,q.z-.4,q.z);\n"
"  gl_PointSize=1.;v_color=vec4(c,1.);return;}\n"
" if(q.z<=.05){hide();return;}\n"
" gl_Position=vec4(q.x/q.z*u_proj.x+u_proj.z,q.y/q.z*u_proj.y+u_proj.w,0.,1.);\n"
" float s=clamp(size*u_px*u_grow,1.,24.);gl_PointSize=s;\n"
" v_color=vec4(rgb*(u_gain*u_px*u_px/(s*s)),1.);}\n";

static const char VS_DISK[] =
"uniform vec4 u_center;\n"  /* orbit center, r_s of the mass orbited */
"uniform mat3 u_basis;\n"
"uniform vec4 u_disk;\n"    /* inner, outer radius (r_s), angular rate scale, brightness */
"uniform vec4 u_disk2;\n"   /* generation life (s), thickness, own hole, reference radius */
"uniform vec4 u_disk3;\n"   /* rotation sense, phase, color shift, inner cutoff */
"uniform vec4 u_fil;\n"     /* strands, hot spots, tidal arms, color shift.
                              * strands -1: a pair's smooth disk; -2: a stream */
"uniform vec4 u_shade;\n"   /* a hole's own color, companion or hole angle */
"void main(){\n"
" float u=a_p0.x,r=mix(u_disk.x,u_disk.y,u);\n"
" float om=u_disk3.x*u_disk.z*sqrt(.5/(r*r*r))/u_center.w;\n"
" float ph=fract(u_time/u_disk2.x+a_p1.y),env=sin(PI*ph);env*=env;\n"
" float head=a_p0.y+u_disk3.y+om*(ph-.3)*u_disk2.x;\n"
/* A stream is a spiral, not an orbit: its stroke runs along the arm below. */
" float tail=float(gl_VertexID&1)*u_streak*(.5+a_p0.w),sr=r;\n"
" if(u_fil.x<-1.5)sr=mix(u_disk.x,u_disk.y,u+tail/2.4);\n"
" else tail*=min(1.,7./r);\n"
" float phi=head-tail*u_disk3.x;r=sr;\n"
" float h=u_disk2.y*r*(.5+u);\n"
" float c=cos(phi),s=sin(phi);\n"
" vec3 P=u_center.xyz+u_basis*(vec3(r*c,r*s,a_p0.z*h)*u_center.w);\n"
" vec3 vh=u_basis*vec3(-s,c,0.)*u_disk3.x;\n"
" int own=int(u_disk2.z);\n"
/* A stellar-mass hole's disk: fine strands wound into a spiral, a flickering
 * inner part, orbiting hot spots and the two arms a companion's tide raises.
 * Both ends of a streak read the pattern at its head, or one would be dropped
 * alone and the line would run off screen. Points in the dark gaps are
 * dropped before the lensing solve, which pays for the pattern. */
" float fil=1.;\n"
/* One hole's own disk in the multi-hole scenes: the quasar disk's fine,
 * continuous rings and spiral, with no gaps, and the two trailing arms a
 * companion's tide raises. */
" if(u_fil.x<0.&&u_fil.x>-1.5){\n"
"  float band=.5+.5*sin(u*24.+2.*head*u_disk3.x+1.8*sin(u*9.));\n"
"  fil=.45+1.1*band*band;\n"
"  fil*=1.+u_fil.y*cos(2.*(head-u_shade.w)+u_disk3.x*5.*log(r));}\n"
/* Gas from the circumbinary disk's wall falling to a hole (Farris et al.
 * 2014): a soft trailing arm from u_disk.x, at the hole, to u_disk.y. */
" if(u_fil.x<-1.5){\n"
"  float d=head-u_shade.w+u_disk3.x*2.4*u;\n"
"  d=atan(sin(d),cos(d));\n"
"  fil=4.*exp(-d*d*48.)*smoothstep(0.,.35,u)*(1.-smoothstep(.72,1.,u));}\n"
" if(u_fil.x>0.){\n"
"  float lr=log(r),in0=u_disk.x,w=u_time*u_disk3.x;\n"
"  float s1=.5+.5*cos(9.*head+u_disk3.x*27.*lr-1.3*w+1.7*sin(3.*head-u_disk3.x*9.*lr));\n"
"  float s2=.5+.5*cos(3.*head+u_disk3.x*31.*lr-.7*w);\n"
"  fil*=mix(1.,.07+3.3*s1*s1*s1*s1*(.35+1.3*s2*s2),u_fil.x);\n"
"  fil*=1.+.45*exp(-(r-in0)/2.)*sin(7.3*u_time+r*11.)*sin(4.1*u_time+a_p0.w*6.28);\n"
"  if(u_fil.y>0.){\n"
"   float d1=r-in0*1.6,d2=r-in0*2.5;\n"
"   float a=max(cos(head-2.4*w),0.),b=max(cos(head-1.3*w+2.6),0.);\n"
"   fil*=1.+u_fil.y*(60.*exp(-d1*d1*3.)*pow(a,28.)+40.*exp(-d2*d2*2.)*pow(b,36.));}\n"
"  if(u_fil.z>0.){\n"
"   float arm=.5+.5*cos(2.*head+u_disk3.x*6.5*lr-.22*w);\n"
"   fil*=mix(1.,.10+4.2*pow(arm,5.),u_fil.z);}}\n"
" if(fil<.2){hide();return;}\n"
" vec3 dir,k;float mu;\n"
" if(env<.002||r<u_disk3.w||!image(P,own,dir,k,mu)){hide();return;}\n"
" float beta=min(sqrt(.5/max(r-1.,.45)),.72);\n"
" float g=(own>=0?sqrt(max(1.-1./r,.03)):1.)*sqrt(1.-beta*beta)/(1.-beta*dot(vh,k));\n"
" float x=pow(u_disk2.w/r,.75);\n"
" float lum=a_p1.x*env*mu*pow(g,3.*u_beam)*u_disk.w*(.11+1.5*pow(x,2.6))*fil;\n"
" vec3 col=ramp(x*mix(1.,g,u_disk3.z)*(u_fil.w>0.?u_fil.w:1.)+.07*a_p1.z);\n"
" if(u_shade.r+u_shade.g+u_shade.b>0.)col=mix(col,dot(col,vec3(.2126,.7152,.0722))*u_shade.rgb,smoothstep(0.,.45,u));\n"
" emit(dir,col*lum,a_p1.w*(1.+.8*u));}\n";

static const char VS_STAR[] =
/* A source at infinity: solve theta - deflection(b(theta)) = beta by Newton
 * from the thin-lens root (the function is increasing and concave, so the
 * iteration approaches from below). side -1 is the image on the far side. */
"uniform float u_cap;\n" /* the brightest star */
"uniform vec3 u_tint;\n"
"void main(){\n"
" vec3 s=a_p0.xyz;float mu=1.;\n"
" for(int j=0;j<3;j++){\n"
"  if(j>=u_nholes)break;\n"
"  vec4 H=u_holes[j];if(H.w<=0.)continue;\n"
"  float side=1.;\n"
"  if(u_order>0){if(j!=u_order-1)continue;side=-1.;}\n"
"  vec3 hv=H.xyz-u_cam;float Dl=length(hv),D=Dl/H.w;vec3 hd=hv/Dl;\n"
"  float cb=clamp(dot(s,hd),-1.,1.),beta=acos(cb);\n"
"  if(side<0.&&beta>.7){hide();return;}\n"
"  vec3 e=s-cb*hd;float el=length(e);if(el<1e-6)continue;e=normalize(e);\n"
"  float target=side*beta,K=1./sqrt(1.-1./D);\n"
"  float th=.5*(target+sqrt(target*target+8./D));\n"
"  float lo=asin(min((BC+.0005)/(D*K),.99));th=max(th,lo);\n"
"  float dF=1.;\n"
"  for(int i=0;i<4;i++){\n"
"   float tc=min(th,1.35),b=D*K*sin(tc);vec2 a=deflection(b);\n"
"   dF=1.-a.y*D*K*cos(tc);\n"
"   th=max(th-(th-a.x-target)/dF,lo);}\n"
"  float w=side>0.?(1.-smoothstep(.8,1.5,beta)):1.;\n"
"  mu*=mix(1.,clamp(abs(sin(th)/max(sin(beta),1e-4))/max(dF,.02),0.,30.),w);\n"
"  th=mix(beta,th,w);\n"
"  s=hd*cos(th)+side*e*sin(th);}\n"
" if(mu<.004){hide();return;}\n"
" emit(s,a_p1.rgb*u_tint*min(a_p0.w,u_cap)*mu,a_p1.w);}\n";

static const char VS_JET[] =
"uniform vec4 u_center;\n"
"uniform mat3 u_basis;\n"
"uniform vec4 u_jet;\n"   /* length, base height, base width, flow speed (r_s/s) */
"uniform vec4 u_jet2;\n"  /* strength, flow speed / c, beaming exponent, own hole */
"uniform vec3 u_jet3;\n"  /* end structure share, lobe size (0: hot spot only), knot seed */
BH_JET_KNOTS_GLSL
"void main(){\n"
" float s=fract(a_p0.x+u_time*u_jet.w/u_jet.x*(.75+.5*a_p0.w));\n"
/* Cells crowd toward the source, where the jet is looked at most closely. */
" float z=u_jet.y+u_jet.x*s*(.12+.88*s*s*s);\n"
" z=max(z-float(gl_VertexID&1)*u_streak*min(14.+.8*z,80.),u_jet.y);\n"
" float R=u_jet.z*pow(z/u_jet.y,.56)*sqrt(a_p0.z);\n"
" float ang=a_p0.y+.9*log(z)-.6*u_time;\n"
" vec3 Q=vec3(R*cos(ang),R*sin(ang),z);\n"
/* Some cells make the end of the jet: a compact hot spot and, for a radio
 * galaxy, the diffuse lobe around it. */
" float pick=fract(a_p1.z*7.31),spot=0.;\n"
" bool tip=pick<u_jet3.x;\n"
" if(tip){\n"
"  spot=step(pick,u_jet3.x*(u_jet3.y>0.?.12:1.));\n"
"  float c=2.*fract(a_p0.x*13.7)-1.,r=sqrt(a_p0.z),phi=a_p0.y+.03*u_time;\n"
"  float wide=u_jet.x*mix(u_jet3.y,.022,spot);\n"
"  Q=wide*r*vec3(sqrt(1.-c*c)*cos(phi),sqrt(1.-c*c)*sin(phi),c*.85)+vec3(0.,0.,u_jet.y+u_jet.x*(1.-.8*u_jet3.y*(1.-spot)));\n"
" }\n"
" vec3 P=u_center.xyz+u_basis*(vec3(Q.xy,Q.z*a_p1.y)*u_center.w);\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,int(u_jet2.w),dir,k,mu)){hide();return;}\n"
" vec3 vh=u_basis*vec3(0.,0.,a_p1.y);\n"
" float bf=u_jet2.y,dop=sqrt(1.-bf*bf)/(1.-bf*dot(vh,k));\n"
/* Knots from discrete ejections, carried out at about 7 r_s a second, the two
 * sides with their own events and speeds; a faster, fainter train overtakes. */
" uint salt=uint(u_jet3.z)*2246822519u+(a_p1.y>0.?0x9e3779b9u:0x3c6ef372u);\n"
" float v=a_p1.y>0.?7.4:6.5;\n"
" vec2 kn=jk_train(u_time-z/v,1.1,salt)+.6*jk_train(u_time-z/(1.9*v),1.7,salt^0x5bd1e995u);\n"
" if(!tip){\n"
"  P=u_center.xyz+u_basis*(vec3(Q.xy*(1.+.3*min(kn.y,1.5)),Q.z*a_p1.y)*u_center.w);\n"
"  if(!image(P,int(u_jet2.w),dir,k,mu)){hide();return;}\n"
" }\n"
" float knot=.12+2.4*kn.x*(1.-.6*a_p0.z);\n"
" float fade=smoothstep(0.,.02,s)*(.45+1.4/(1.+.05*z))*(1.-.45*s)*(1.-smoothstep(.86,1.,s));\n"
/* Cells thin out with height, so each stands for more of the jet. */
" float spread=clamp(u_jet.x*(.12+3.52*s*s*s)/55.,.45,2.2);\n"
" float lum=a_p1.x*u_jet2.x*pow(dop,u_jet2.z)*knot*fade*spread*mu*(1.6-a_p0.z);\n"
" vec3 col=mix(vec3(.82,.9,1.),vec3(.36,.55,1.),clamp(a_p0.z*.8+s*.5,0.,1.));\n"
" if(tip){\n"
"  lum=a_p1.x*u_jet2.x*mu*mix(u_jet3.y>0.?.16:.9,1.1,spot);\n"
"  col=mix(vec3(.30,.52,1.),vec3(.95,.97,1.),spot);\n"
" }\n"
/* A jet aimed at the camera is faded out well before it gets there: cells
 * passing close by would streak across the picture. */
" vec3 eye=u_cam-u_center.xyz;\n"
" lum*=1.-smoothstep(.55,.85,dot(P-u_center.xyz,eye)/dot(eye,eye));\n"
/* Nearer cells spread out on screen: their dots fade, so that the trails,
 * fanning out from the source, are what is seen there. */
" float near=clamp(length(eye)/max(distance(P,u_cam),1.),1.,3.);\n"
" lum*=u_streak>0.?1.6:1./(near*near);\n"
" emit(dir,col*lum,a_p1.w*(tip?1.:(1.+.7*min(kn.x,1.5))*min(near,1.5)));}\n";

/* The wind of a quasar without jets, on the cells of the jet: gas lifted off
 * the disk on both sides in a wide hollow cone, as in the ray marcher. */
static const char VS_WIND[] =
"uniform vec4 u_center;\n"
"uniform vec4 u_wind;\n"  /* reach along the axis, flow speed (r_s/s), strength, beaming exponent */
"void main(){\n"
" float s=fract(a_p0.x+u_time*u_wind.y/u_wind.x*(.75+.5*a_p0.w));\n"
" s=max(s-float(gl_VertexID&1)*u_streak*(.3+s),0.);\n"
" float h=.3+u_wind.x*s,foot=3.6+8.*a_p0.z,R=foot+.72*h;\n"
" float bunch=a_p0.y+.16*sin(7.*a_p0.y+9.*a_p0.z)+.09*sin(17.*a_p0.y);\n"
" float ang=bunch+1.5*log(1.+.3*h)-.12*u_time;\n"
" vec3 P=u_center.xyz+vec3(R*cos(ang),R*sin(ang),h*a_p1.y)*u_center.w;\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,0,dir,k,mu)){hide();return;}\n"
" vec3 vh=normalize(vec3(.72*cos(ang),.72*sin(ang),a_p1.y));\n"
" float dop=.98/(1.-.2*dot(vh,k));\n"
" float clump=.52+.48*sin(.5*h-.8*u_time*u_wind.y/1.6+a_p1.z);\n"
" float fade=smoothstep(.02,.2,s)*(1.-smoothstep(.7,1.,s))*exp(-1.23*h/17.);\n"
" float lum=a_p1.x*u_wind.z*pow(dop,u_wind.w)*clump*fade*mu;\n"
" emit(dir,mix(vec3(1.,.8,.58),vec3(.36,.58,1.),smoothstep(1.3,13.,h))*lum,a_p1.w);}\n";

static const char VS_TDE[] =
/* The frozen-in model of a tidal disruption: every cell keeps the star's
 * pericenter and takes an orbital energy set by its depth in the hole's
 * potential at pericenter, then moves on its own Kepler orbit, solved here.
 * The bound half returns (the t^-5/3 fallback follows from the energy
 * spread), precesses, and settles into a ring; the unbound half escapes. */
"uniform vec4 u_tde;\n"   /* time since pericenter, pericenter distance, angle, sense */
"uniform vec4 u_tde2;\n"  /* GM, eccentricity spread, arrival spread (s), star size */
"uniform vec4 u_tde3;\n"  /* flare, brightness, cycle fade, unused */
"void main(){\n"
" vec3 e=a_p0.xyz;float rp0=u_tde.y,GM=u_tde2.x;\n"
" float tau=u_tde.x-e.y*u_tde2.z-float(gl_VertexID&1)*u_streak*(.5+a_p0.w);\n"
" float on=smoothstep(-.8,.5,tau);\n"
" float de=max(abs(u_tde2.y*e.x*on),.012),ecc=1.+(e.x<0.?-de:de);\n"
" float rp=rp0*(1.+u_tde2.w*e.x*(1.-.7*on));\n"
" float r,f,turns=0.,sma,slope=0.;\n"
" if(ecc<1.){\n"
"  sma=rp/(1.-ecc);float n=sqrt(GM/(sma*sma*sma)),M=n*tau;\n"
"  float kk=floor(M/(2.*PI)+.5),Mw=M-2.*PI*kk;\n"
"  float E=abs(Mw)<.4?sign(Mw)*pow(6.*abs(Mw),1./3.):Mw+.85*ecc*sign(Mw);\n"
"  for(int i=0;i<8;i++)E=clamp(E-(E-ecc*sin(E)-Mw)/(1.-ecc*cos(E)+1e-4),-PI,PI);\n"
"  r=sma*(1.-ecc*cos(E));\n"
"  f=2.*atan(sqrt(1.+ecc)*sin(.5*E),sqrt(1.-ecc)*cos(.5*E))+2.*PI*kk;\n"
"  turns=M/(2.*PI);\n"
"  slope=ecc*sin(f)/max(1.+ecc*cos(f),.05);\n" /* radial over tangential speed */
"  float advance=3.*PI/(rp*(1.+ecc));\n"
"  f+=advance*max(turns,0.);\n"
"  float c=smoothstep(.8,1.9,turns);\n"
"  if(c>0.){\n"
"   float rc=rp0*(1.5+1.5*a_p1.z),wc=sqrt(GM/(rc*rc*rc));\n"
"   float fc=2.*PI+advance+wc*(tau-2.*PI/n);\n"
"   f=mix(f,fc,c);r=mix(r,rc,c);slope*=1.-c;}\n"
"  turns=c;\n"
" }else{\n"
"  sma=rp/(ecc-1.);float n=sqrt(GM/(sma*sma*sma)),M=n*tau;\n"
"  float H=abs(M)<1.?sign(M)*pow(6.*abs(M),1./3.):sign(M)*log(2.*abs(M)/ecc+1.8);\n"
"  for(int i=0;i<8;i++)H-=clamp((ecc*sinh(H)-H-M)/(ecc*cosh(H)-1.+1e-4),-1.,1.);\n"
"  r=sma*(ecc*cosh(H)-1.);\n"
"  f=2.*atan(sqrt((ecc+1.)/(ecc-1.))*tanh(.5*H));\n"
"  slope=ecc*sin(f)/max(1.+ecc*cos(f),.05);\n"
"  sma=-sma;\n"
" }\n"
" if(r<1.25){hide();return;}\n"
" float phi=u_tde.z+u_tde.w*f;\n"
" float zz=e.z*mix(u_tde2.w*rp0*(1.-.75*on),.05*r,turns);\n"
" r+=(a_p1.y-.5)*mix(.25+.02*max(tau,0.),.5,turns)*on;\n"
" vec3 P=u_holes[0].xyz+vec3(r*cos(phi),r*sin(phi),zz)*u_holes[0].w;\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,0,dir,k,mu)){hide();return;}\n"
" vec3 vh=normalize(vec3(-sin(phi),cos(phi),0.)*u_tde.w+slope*vec3(cos(phi),sin(phi),0.));\n"
" float beta=min(sqrt(max(.5*(2./r-1./sma),0.)),.72);\n"
" float g=sqrt(max(1.-1./r,.03))*sqrt(1.-beta*beta)/(1.-beta*dot(vh,k));\n"
" float age=max(tau,0.);\n"
" float heat=turns+.8*on*exp(-age/5.)+.5*(1.-smoothstep(rp0,3.*rp0,r))*on;\n"
" float temp=mix(.34+.3*exp(-age/22.),.97,clamp(heat,0.,1.));\n"
" temp=mix(temp,clamp(pow(3.4/r,.6)+.12*u_tde3.x,0.,1.),turns);\n"
" vec3 col=mix(vec3(1.,.82,.55),ramp(temp*mix(1.,g,.5)),on);\n"
" float away=ecc>1.?exp(-age/38.)*(1.-smoothstep(30.,70.,r)):1.;\n"
" float lum=a_p1.x*mu*pow(g,3.*u_beam)*u_tde3.z*away*mix(.3,u_tde3.y*(.5+1.6*heat*(1.+u_tde3.x)),on);\n"
" emit(dir,col*lum,a_p1.w);}\n";

static const char VS_CLOUD[] =
"uniform vec4 u_center;\n"  /* position, scale */
"uniform mat3 u_basis;\n"
"uniform vec4 u_cloud;\n"   /* spin angle, own hole, reference distance, flux cap */
"uniform float u_shell;\n" /* cells nearer the center than this (model units) form an opaque surface; 0 = none */
"uniform float u_limb;\n"  /* 1: a star, darker again toward the limb */
"void main(){\n"
" vec3 lp=a_p0.xyz;float c=cos(u_cloud.x),s=sin(u_cloud.x);\n"
" lp.xy=vec2(c*lp.x-s*lp.y,s*lp.x+c*lp.y);\n"
" vec3 P=u_center.xyz+u_basis*(lp*u_center.w);\n"
" vec3 dir,k;float mu;\n"
" float face=1.;\n"
/* Only the near side shows, darker toward the limb. P-u_center is the outward
 * normal and P-u_cam points away from the camera, so on the near side their dot
 * product is negative and face is positive. */
" if(u_shell>0.&&dot(lp,lp)<u_shell*u_shell){\n"
"  face=-dot(normalize(P-u_center.xyz),normalize(P-u_cam));\n"
"  if(face<=0.){hide();return;}\n"
"  face=u_limb>0.?face*(.4+.6*face):.3+.7*face;}\n"
" if(!image(P,int(u_cloud.y),dir,k,mu)){hide();return;}\n"
" float d=length(P-u_cam),g=min(u_cloud.z*u_cloud.z/(d*d),u_cloud.w);\n"
" emit(dir,a_p1.rgb*(g*mu*face),a_p1.w*clamp(sqrt(g),1.,3.));}\n";

static const char FS_POINT[] =
"#version 300 es\n"
"precision mediump float;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"void main(){vec2 p=gl_PointCoord*2.-1.;o=vec4(v_color.rgb*max(0.,1.-.55*dot(p,p)),1.);}\n";

/* For every cell drawn as a trail. A segment with one hidden end is clipped to
 * almost nothing, and the values extrapolated from it can be infinite or not a
 * number: hence the full precision, the two sided test and the clamp. */
static const char FS_LINE[] =
"#version 300 es\n"
"precision highp float;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"void main(){if(!(v_color.a>.999&&v_color.a<1.001))discard;o=vec4(clamp(v_color.rgb,0.,100.),1.);}\n";

static const char VS_SCREEN[] =
"#version 300 es\n"
"out vec2 v_uv;\n"
"void main(){vec2 p=vec2(float(gl_VertexID&1),float(gl_VertexID>>1))*2.;v_uv=p;gl_Position=vec4(p*2.-1.,0.,1.);}\n";

static const char FS_DOWN[] =
"#version 300 es\n"
"precision mediump float;\n"
"uniform sampler2D u_source;\n"
"uniform vec2 u_texel;\n"
"uniform vec4 u_part;\n" /* the part of the source that holds the picture, and its last texel */
"in vec2 v_uv;out vec4 o;\n"
"vec3 at(vec2 d){return texture(u_source,min(v_uv*u_part.xy+u_texel*d,u_part.zw)).rgb;}\n"
"void main(){vec3 c=at(vec2(-1.,-1.))+at(vec2(1.,-1.))+at(vec2(-1.,1.))+at(vec2(1.));\n"
" o=vec4(min(c*.25,vec3(24.)),1.);}\n";

static const char FS_BLUR[] =
"#version 300 es\n"
"precision mediump float;\n"
"uniform sampler2D u_source;\n"
"uniform vec2 u_texel;\n"
"in vec2 v_uv;out vec4 o;\n"
"void main(){vec3 c=texture(u_source,v_uv).rgb*.227;\n"
" c+=(texture(u_source,v_uv+u_texel*1.385).rgb+texture(u_source,v_uv-u_texel*1.385).rgb)*.316;\n"
" c+=(texture(u_source,v_uv+u_texel*3.231).rgb+texture(u_source,v_uv-u_texel*3.231).rgb)*.0703;\n"
" o=vec4(c,1.);}\n";

static const char FS_COMPOSITE[] =
"#version 300 es\n"
"precision highp float;\n"
"uniform sampler2D u_source,u_bloom;\n"
"uniform vec4 u_part;\n"
"uniform vec4 u_tone;\n" /* exposure, bloom, low-range scale, flash wash */
"in vec2 v_uv;out vec4 o;\n"
"void main(){\n"
" vec3 c=texture(u_source,min(v_uv*u_part.xy,u_part.zw)).rgb+texture(u_bloom,v_uv).rgb*u_tone.y;\n"
" c=1.-exp(-c*u_tone.x*u_tone.z);\n"
" c=pow(max(c,0.),vec3(1./2.2));\n"
" c=mix(c,vec3(.90,.94,1.),u_tone.w*(1.-.4*smoothstep(0.,.75,length(v_uv-.5))));\n"
" float n=fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);\n"
" o=vec4(c+(n-.5)/255.,1.);}\n";

/* A vacuum merger has no gas, so its cells are the sky itself, bent. One cell
 * per block of screen pixels: its ray is followed past the holes with the
 * superposed pull the ray marcher uses (not full general relativity), and the
 * cell takes the color of the sky where the ray ends up, or black where a hole
 * takes it. The shadows, their bridge and the rings of light are therefore the
 * same shapes as in the ray view, in blocks. */
static const char FS_LENS[] =
"#version 300 es\n"
"precision highp float;\n"
"uniform vec4 u_holes[3];\n"
"uniform vec3 u_eye,u_tint;\n"
"uniform mat3 u_view;\n"       /* columns: right, up, forward */
"uniform vec4 u_proj;\n"       /* x scale, y scale, offset */
"uniform vec4 u_cell;\n"       /* cell size in pixels, picture width, height, seed */
"uniform vec4 u_merge;\n"      /* seconds since the merger, remnant r_s, ringing, ring rate */
"uniform vec2 u_look;\n"       /* exposure, fade */
"out vec4 o;\n"
"float sh1(vec2 p){vec3 q=fract(vec3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return fract((q.x+q.y)*q.z);}\n"
"vec2 sh2(vec2 p){vec3 q=fract(vec3(p.xyx)*vec3(.1031,.1030,.0973));q+=dot(q,q.yzx+33.33);return fract((q.xx+q.yz)*q.zy);}\n"
"float vnoise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);\n"
" return mix(mix(sh1(i),sh1(i+vec2(1,0)),f.x),mix(sh1(i+vec2(0,1)),sh1(i+1.),f.x),f.y);}\n"
/* Detail finer than the sky one cell covers becomes its mean: no shimmer. */
"float fbm(vec2 p,float fw){float v=0.,a=.5,k=1.;\n"
" for(int i=0;i<4;i++){v+=a*mix(vnoise(p),.5,smoothstep(.7,2.,fw*k));p=p*2.03+vec2(17.13,-11.7);a*=.5;k*=2.;}return v;}\n"
"vec3 starcolor(float bv){return bv<.45?mix(vec3(.45,.62,1.),vec3(1.),clamp((bv+.4)/.85,0.,1.)):\n"
" mix(vec3(1.),vec3(1.,.32,.10),clamp((bv-.45)/1.55,0.,1.));}\n"
"vec3 stars(vec2 fuv,float fid,float K,float dens,float off,float amp,float fw){\n"
" vec2 g=(fuv*.5+.5)*K,c=floor(g),h=c+vec2(fid*37.1,fid*91.7)+off+u_cell.w;\n"
" if(sh1(h)>dens)return vec3(0.);\n"
" float u=sh1(h+17.3),mag=u*u*u;\n"
" float foot=fw*K*.24,rad=clamp(max(mix(.09,.17,sqrt(mag)),foot),.0,.45);\n"
" float s=1.-smoothstep(0.,rad,length(g-c-(sh2(h+3.1)*.5+.25)));\n"
" return mix(vec3(1.),starcolor(2.4*sh1(h+7.)-.4),.45+.55*mag)*s*amp*(.25+1.9*mag);}\n"
"vec3 sky(vec3 d,float fw){\n"
" vec3 ad=abs(d);float m=max(ad.x,max(ad.y,ad.z));vec2 fuv;float fid;\n"
" if(ad.x>=ad.y&&ad.x>=ad.z){fuv=d.yz/m;fid=d.x>0.?0.:1.;}\n"
" else if(ad.y>=ad.z){fuv=d.xz/m;fid=d.y>0.?2.:3.;}\n"
" else{fuv=d.xy/m;fid=d.z>0.?4.:5.;}\n"
" fuv=atan(fuv)*1.2732395;\n"
/* A distant galaxy behind the pair, as in the ray view. */
" float lat=asin(clamp(d.z,-1.,1.))-asin(u_view[2].z)-.05*sin(3.*atan(d.y,d.x));\n"
" float n=fbm(d.xy*17.+vec2(3.1,lat*19.),fw*19.),k=fbm(d.yx*47.-vec2(lat*33.,7.7),fw*47.);\n"
" float lanes=(1.-.85*exp(-pow((lat+.09*(n-.5))/.028,2.)))*(1.-.6*smoothstep(.5,.72,k)*exp(-lat*lat/.012));\n"
" float spread=exp(-lat*lat/.04),cloud=spread*lanes*(.18+1.9*smoothstep(.28,.72,n))*(.45+1.1*k);\n"
" float dens=1.+5.*spread*lanes;\n"
" vec3 c=cloud*vec3(.072,.063,.061)*u_tint*u_tint;\n"
" c+=stars(fuv,fid,208.,.008*dens,0.,.45,fw)+stars(fuv,fid,48.,.05,311.,1.0,fw);\n"
" return (c+vec3(.0021,.0032,.0075))*u_tint;}\n"
"void main(){\n"
" vec2 ndc=(floor(gl_FragCoord.xy)+.5)*u_cell.x/u_cell.yz*2.-1.;\n"
" vec3 ray=normalize(u_view*vec3((ndc-u_proj.zw)/u_proj.xy,1.));\n"
" float tr=u_merge.x,rem=smoothstep(0.,.8,tr);\n"
" if(tr>0.){\n" /* the remnant's spin, as the ray view shapes its shadow */
"  vec3 eye=u_eye/u_merge.y;float R=length(eye);vec3 los=eye/R,side=cross(vec3(0,0,1),los);float s=length(side);\n"
"  if(s>1e-5&&dot(los,ray)<0.){side/=s;float a=.67*rem*s,scale=sqrt(max(1.-1./R,.001))/R;\n"
"   vec3 b=(ray-dot(ray,los)*los)/scale;float near=1.-smoothstep(3.8,8.,length(b));\n"
"   if(near>0.){float h=dot(b,side)-a;b+=side*near*(.16*a*a*a*smoothstep(0.,2.6,-h)*h-a);\n"
"    vec3 t=b*scale;ray=normalize(t-los*sqrt(max(1.-dot(t,t),0.)));}}}\n"
" vec3 v=ray,x=u_eye;\n"
" for(int k=0;k<3;k++){float rs=u_holes[k].w;if(rs<=0.)continue;\n"
"  vec3 away=u_eye-u_holes[k].xyz,rad=normalize(away);\n"
"  v+=rad*dot(rad,ray)*(sqrt(max(1.-rs/length(away),1e-6))-1.);}\n"
/* The new hole rings down: a quadrupole wobble of its shadow that dies away.
 * Its size is drawn large enough to see; the label says so. */
" float wob=tr>0.?u_merge.z*exp(-max(tr-.6,0.)/1.5)*smoothstep(0.,.6,tr)*cos(u_merge.w*tr):0.;\n"
" bool took=false;float prev=0.,far=length(u_eye)+40.,near=1e9;\n"
" for(int i=0;i<220;i++){\n"
"  vec3 acc=vec3(0.);float mr=1e9,pr=1e9;\n"
"  for(int k=0;k<3;k++){float rs=u_holes[k].w;if(rs<=0.)continue;\n"
"   vec3 q=x-u_holes[k].xyz;float r2=dot(q,q),r=sqrt(r2);\n"
"   if(wob!=0.){vec2 e=vec2(dot(q,u_view[0]),dot(q,u_view[1]));rs*=1.+wob*(e.x*e.x-e.y*e.y)/max(dot(e,e),1e-4);}\n"
"   if(r<rs*1.01){took=true;break;}\n"
"   vec3 h=cross(q,v);acc-=1.5*rs*dot(h,h)*q/(r2*r2*r);\n"
"   mr=min(mr,r-rs*.8);pr=min(pr,abs(r/rs-1.5));near=min(near,r/rs);}\n"
"  if(took)break;\n"
"  float dt=clamp(.22*mr,.003,7.)*mix(.46,1.,smoothstep(0.,.9,pr));\n"
"  v+=acc*(.5*(dt+prev));prev=dt;x+=v*dt;\n"
"  if(dot(x,x)>far*far&&dot(x,v)>0.)break;\n"
" }\n"
" vec3 d=normalize(v);\n"
" float fw=min(length(fwidth(d)),.12);\n"
/* Light that skirted a shadow closely comes from all round the sky: the thin
 * bright edge the ray view shows, a cell wide here. */
" vec3 col=took?vec3(0.):(sky(d,fw)+vec3(.05,.045,.04)*u_tint*(1.-smoothstep(1.5,2.1,near)))*u_look.x;\n"
/* The ray view's tone curve, so the two show the same sky. */
" float L=dot(col,vec3(.2126,.7152,.0722));col/=1.+L;\n"
" float top=max(col.r,max(col.g,col.b));if(top>1.)col/=top;\n"
" col=mix(col,vec3(1.),smoothstep(2.5,14.,L)*.55);\n"
" o=vec4(max(pow(col,vec3(1./2.2))-.018,0.)*u_look.y,1.);}\n";

/* The cells on screen: flat blocks with a lit edge and a shaded one. */
static const char FS_BLOCKS[] =
"#version 300 es\n"
"precision highp float;\n"
"uniform sampler2D u_source;\n"
"uniform vec4 u_cell;\n" /* cell size in pixels, picture origin x, y, smooth */
"out vec4 o;\n"
"void main(){\n"
" vec2 at=gl_FragCoord.xy-u_cell.yz,inside=mod(at,u_cell.x);\n"
" vec3 c=u_cell.w>.5?texture(u_source,at/(u_cell.x*vec2(textureSize(u_source,0)))).rgb\n"
"  :texelFetch(u_source,ivec2(floor(at/u_cell.x)),0).rgb;\n"
" float edge=u_cell.x>=4.&&u_cell.w<.5?1.:0.;\n"
" if(inside.x>u_cell.x-1.||inside.y<1.)c*=1.-.22*edge;\n"
" else if(inside.x<1.||inside.y>u_cell.x-1.)c*=1.+.10*edge;\n"
" float n=fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);\n"
" o=vec4(c+(n-.5)/255.,1.);}\n";

static GLuint compile(GLenum kind, const char *a, const char *b)
{
    GLuint shader = glCreateShader(kind);
    const char *source[2] = {a, b ? b : ""};
    glShaderSource(shader, 2, source, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {0};
        glGetShaderInfoLog(shader, sizeof log, NULL, log);
        fprintf(stderr, "blackhole: voxel shader: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint link(const char *vs_a, const char *vs_b, const char *fs)
{
    GLuint v = compile(GL_VERTEX_SHADER, vs_a, vs_b), f = compile(GL_FRAGMENT_SHADER, fs, NULL), p = 0;
    if (v && f) {
        p = glCreateProgram();
        glAttachShader(p, v); glAttachShader(p, f);
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024] = {0};
            glGetProgramInfoLog(p, sizeof log, NULL, log);
            fprintf(stderr, "blackhole: voxel program: %s\n", log);
            glDeleteProgram(p);
            p = 0;
        }
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    return p;
}

/* Uniform locations are looked up once per (program, name literal). */
static GLint location(BhVoxelPoints *p, int program, const char *name)
{
    int n = p->uniform_count[program];
    for (int i = 0; i < n; ++i)
        if (p->uniform_name[program][i] == name) return p->uniform_location[program][i];
    GLuint handle = program < BVP_PROGRAMS ? p->program[program] : p->post[program - BVP_PROGRAMS];
    GLint found = glGetUniformLocation(handle, name);
    if (n < BVP_UNIFORM_CACHE) {
        p->uniform_name[program][n] = name;
        p->uniform_location[program][n] = found;
        p->uniform_count[program] = n + 1;
    }
    return found;
}
#define U(program, name) location(p, program, name)

/* pairs: the leading cells that are also drawn as streaks. They go a second
 * time into a buffer that holds each of them twice, one per line end, so
 * that nothing needs instancing (one-vertex instances are slow on some
 * drivers). */
static int upload(BhVoxelPoints *p, int layer, float *cells, int count, int pairs)
{
    if (!cells) { p->count[layer] = 0; return -1; } /* a bake may have set it already */
    if (pairs > count) pairs = count;
    p->pairs[layer] = 0;
    if (pairs > 0) {
        float *twice = malloc(sizeof(float) * 16 * (size_t)pairs);
        if (!twice) { free(cells); p->count[layer] = 0; return -1; }
        for (int i = 0; i < pairs; ++i) {
            memcpy(twice + 16 * i, cells + 8 * i, sizeof(float) * 8);
            memcpy(twice + 16 * i + 8, cells + 8 * i, sizeof(float) * 8);
        }
        if (!p->line_vbo[layer]) glGenBuffers(1, &p->line_vbo[layer]);
        glBindBuffer(GL_ARRAY_BUFFER, p->line_vbo[layer]);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 16 * pairs, twice, GL_STATIC_DRAW);
        free(twice);
        p->pairs[layer] = pairs;
    }
    if (!p->vao[layer]) glGenVertexArrays(1, &p->vao[layer]);
    if (!p->vbo[layer]) glGenBuffers(1, &p->vbo[layer]);
    glBindVertexArray(p->vao[layer]);
    glBindBuffer(GL_ARRAY_BUFFER, p->vbo[layer]);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 8 * count, cells, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    free(cells);
    p->count[layer] = count;
    return 0;
}

static GLuint float_texture(int w, int h, GLenum internal, GLenum format, const float *data)
{
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, w, h, 0, format, GL_FLOAT, data);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

/* Programs are built on first use: a scene needs four to six of them, and a
 * build can take longer than several frames. */
static int program_ready(BhVoxelPoints *p, int i)
{
    static const char *const body[BVP_PROGRAMS] = {VS_DISK, VS_STAR, VS_JET, VS_TDE, VS_CLOUD, VS_WIND,
                                                    VS_DISK, VS_JET, VS_TDE, VS_WIND};
    if (!p->program[i]) p->program[i] = link(VS_COMMON, body[i], i >= P_STREAK ? FS_LINE : FS_POINT);
    if (!p->program[i]) p->broken = 1;
    return p->program[i] != 0;
}

static int setup(BhVoxelPoints *p)
{
    static const char *const post[3] = {FS_DOWN, FS_BLUR, FS_COMPOSITE};
    if (!program_ready(p, P_DISK) || !program_ready(p, P_STREAK) || !program_ready(p, P_STAR)) return -1;
    for (int i = 0; i < 3; ++i)
        if (!(p->post[i] = link(VS_SCREEN, NULL, post[i]))) return -1;
    float *table = malloc(sizeof(float) * 4 * BVP_LENS_ROWS * BVP_LENS_COLUMNS);
    float deflection[2 * BVP_DEFLECTION_SIZE];
    if (!table || bvp_lens_table(table, deflection)) { free(table); return -1; }
    p->lens = float_texture(BVP_LENS_COLUMNS, BVP_LENS_ROWS, GL_RGBA16F, GL_RGBA, table);
    p->deflection = float_texture(BVP_DEFLECTION_SIZE, 1, GL_RG16F, GL_RG, deflection);
    free(table);
    glGenVertexArrays(1, &p->empty_vao);
    p->ramp_palette = -1;
    p->galaxy_key = -1;
    if (p->budget <= 0.f) p->budget = 1.f;
    return glGetError() == GL_NO_ERROR ? 0 : -1;
}

static int attach(GLuint *fbo, GLuint *texture, int w, int h, int half_float)
{
    if (!*fbo) glGenFramebuffers(1, fbo);
    if (*texture) glDeleteTextures(1, texture);
    glGenTextures(1, texture);
    glBindTexture(GL_TEXTURE_2D, *texture);
    if (half_float) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *texture, 0);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE ? 0 : -1;
}

void bvp_picture(const BhVoxelPoints *p, int out_w, int out_h, float scale, int *w, int *h)
{
    if (!(scale > 0.f) || scale > 1.f) scale = 1.f;
    if (p->scale_limit > 0.f && scale > p->scale_limit) scale = p->scale_limit;
    float pixels = (float)out_w * (float)out_h * scale * scale;
    if (p->pixel_limit > 0 && pixels > (float)p->pixel_limit) scale *= sqrtf((float)p->pixel_limit / pixels);
    *w = scale >= .999f ? out_w : (int)((float)out_w * scale) & ~1;
    *h = scale >= .999f ? out_h : (int)((float)out_h * scale) & ~1;
    if (*w < 2) *w = out_w;
    if (*h < 2) *h = out_h;
}

/* The cells' buffer, for an output of w by h: as large as the limits allow.
 * Smaller pictures use a part of it, so a change of size allocates nothing. */
static int targets(BhVoxelPoints *p, int out_w, int out_h)
{
    if (p->width == out_w && p->height == out_h) return 0;
    int w, h;
    p->width = p->height = 0;
    bvp_picture(p, out_w, out_h, 1.f, &w, &h);
    while (glGetError() != GL_NO_ERROR) {}
    p->half_float = 1;
#ifdef BHM_OPTIONS_H
    if (bhm_option(BHM_BLEND)) p->half_float = 0;
#endif
    if (!p->half_float || attach(&p->fbo, &p->color, w, h, 1) || glGetError() != GL_NO_ERROR) {
        /* No float color buffers: eight bits, with the range folded down. */
        while (glGetError() != GL_NO_ERROR) {}
        p->half_float = 0;
        if (attach(&p->fbo, &p->color, w, h, 0)) return -1;
    }
    /* From the output size: the glow keeps its reach when the picture shrinks. */
    int divisor = 4;
#ifdef BHM_OPTIONS_H
    if (bhm_option(BHM_GLOW) && out_w >= 16 && out_h >= 16) divisor = 8;
#endif
    for (;;) {
        p->bloom_width = out_w / divisor > 1 ? out_w / divisor : 1;
        p->bloom_height = out_h / divisor > 1 ? out_h / divisor : 1;
        int i = 0;
        for (; i < 2; ++i)
            if (attach(&p->bloom_fbo[i], &p->bloom_color[i], p->bloom_width, p->bloom_height, p->half_float))
                break;
        if (i == 2) break;
        if (divisor == 4) return -1;
        while (glGetError() != GL_NO_ERROR) {}
        divisor = 4;
    }
    p->width = out_w; p->height = out_h;
    p->buffer_width = w; p->buffer_height = h;
    return 0;
}

/* ---- frame -------------------------------------------------------------- */

typedef struct {
    float position[3], view[9], proj[4], px;
    float holes[12];
    int nholes;
    double time;
    float beam, exposure, quality, disk_emission;
    float grow;   /* fewer cells, larger dots: the picture keeps its cover */
    float disk_thick, jet_scale, star_gain, star_tint[3];
} Frame;

static void camera(Frame *f, float distance, float inclination, float azimuth,
                   int w, int h, float jx, float jy)
{
    float si = sinf(inclination), ci = cosf(inclination);
    float pos[3] = {distance * si * cosf(azimuth), distance * si * sinf(azimuth), distance * ci};
    float fwd[3] = {-pos[0] / distance, -pos[1] / distance, -pos[2] / distance};
    float right[3] = {-sinf(azimuth), cosf(azimuth), 0.f}; /* forward x up for an up vector along z */
    float up[3] = {right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2],
                   right[0] * fwd[1] - right[1] * fwd[0]};
    memcpy(f->position, pos, sizeof pos);
    memcpy(f->view, right, sizeof right);
    memcpy(f->view + 3, up, sizeof up);
    memcpy(f->view + 6, fwd, sizeof fwd);
    float aspect = (float)w / (float)h, tangent = .36f;
    if (aspect >= 1.f) { f->proj[0] = 1.f / (tangent * aspect); f->proj[1] = 1.f / tangent; }
    else { f->proj[0] = 1.f / tangent; f->proj[1] = aspect / tangent; }
    f->proj[2] = -2.f * jx / (float)w;
    f->proj[3] = -2.f * jy / (float)h;
    f->px = sqrtf((float)w * (float)h / (1920.f * 1080.f));
}

#ifdef BH_TOUCH_VIEW
static void unit(float v[3])
{
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n > 1e-6f) { v[0] /= n; v[1] /= n; v[2] /= n; }
}

/* The viewer's roll, about the line of sight. */
static void roll(Frame *f, float angle)
{
    float *right = f->view, *up = f->view + 3;
    float c = cosf(angle), s = sinf(angle);
    for (int i = 0; i < 3; ++i) {
        float x = right[i], y = up[i];
        right[i] = c * x + s * y;
        up[i] = c * y - s * x;
    }
}

/* The viewer's piloted eye and roll (bh_touch.h), as the ray shader's touchView
 * does it: between the two eyes go round the hole and not through it. */
static void pilot(Frame *f, const float touch[BH_TOUCH_FLOATS])
{
    float *right = f->view, *up = f->view + 3, *fwd = f->view + 6;
    float weight = touch[7];
    if (weight > 0.f) {
        const float *to = touch + 4, *look = touch + 8;
        float *at = f->position;
        float r0 = sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
        float r1 = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        r0 = fmaxf(r0, 1e-4f); r1 = fmaxf(r1, 1e-4f);
        float d[3], side[3];
        for (int i = 0; i < 3; ++i) d[i] = at[i] / r0 * (1.f - weight) + to[i] / r1 * weight;
        d[2] += 1e-5f;
        unit(d);
        for (int i = 0; i < 3; ++i) at[i] = d[i] * (r0 * (1.f - weight) + r1 * weight);
        for (int i = 0; i < 3; ++i) fwd[i] = fwd[i] * (1.f - weight) + look[i] * weight;
        unit(fwd);
        side[0] = fwd[1]; side[1] = -fwd[0]; side[2] = 0.f; /* forward x world up */
        if (side[0] * side[0] + side[1] * side[1] < 1e-8f) memcpy(side, right, sizeof side);
        unit(side);
        for (int i = 0; i < 3; ++i) side[i] = right[i] * (1.f - weight) + side[i] * weight;
        float along = side[0] * fwd[0] + side[1] * fwd[1] + side[2] * fwd[2];
        for (int i = 0; i < 3; ++i) right[i] = side[i] - fwd[i] * along;
        unit(right);
        up[0] = right[1] * fwd[2] - right[2] * fwd[1];
        up[1] = right[2] * fwd[0] - right[0] * fwd[2];
        up[2] = right[0] * fwd[1] - right[1] * fwd[0];
    }
    roll(f, touch[3]);
}

/* The viewer's pan (bh_touch.h) turns the gaze, as the ray shader does it.
 * proj already holds the lens and the zoom. */
static void pan(Frame *f, const float touch[BH_TOUCH_FLOATS])
{
    float *right = f->view, *up = f->view + 3, *fwd = f->view + 6;
    float tx = touch[12] / fmaxf(fabsf(f->proj[1]), 1e-3f), ty = touch[13] / fmaxf(fabsf(f->proj[1]), 1e-3f);
    if (tx == 0.f && ty == 0.f) return;
    for (int i = 0; i < 3; ++i) fwd[i] -= right[i] * tx;
    unit(fwd);
    float along = right[0] * fwd[0] + right[1] * fwd[1] + right[2] * fwd[2];
    for (int i = 0; i < 3; ++i) right[i] -= fwd[i] * along;
    unit(right);
    for (int i = 0; i < 3; ++i) fwd[i] -= up[i] * ty;
    unit(fwd);
    up[0] = right[1] * fwd[2] - right[2] * fwd[1];
    up[1] = right[2] * fwd[0] - right[0] * fwd[2];
    up[2] = right[0] * fwd[1] - right[1] * fwd[0];
}

/* The viewer's turn (touch[0] around the disk axis, touch[1] towards the pole)
 * on a camera that was given as an eye and not as angles. */
static void turn(Frame *f, float yaw, float pitch)
{
    float *v[4] = {f->position, f->view, f->view + 3, f->view + 6};
    const float *axis = f->view; /* right */
    float d = sqrtf(f->position[0] * f->position[0] + f->position[1] * f->position[1] + f->position[2] * f->position[2]);
    float polar = acosf(fmaxf(-1.f, fminf(1.f, f->position[2] / fmaxf(d, 1e-6f))));
    pitch = fmaxf(.02f - polar, fminf(3.12f - polar, pitch));
    float c = cosf(yaw), s = sinf(yaw);
    for (int k = 0; k < 4; ++k) {
        float x = v[k][0], y = v[k][1];
        v[k][0] = c * x - s * y;
        v[k][1] = s * x + c * y;
    }
    float a[3] = {axis[0], axis[1], axis[2]};
    c = cosf(pitch), s = sinf(pitch);
    for (int k = 0; k < 4; ++k) {
        float *p = v[k], along = a[0] * p[0] + a[1] * p[1] + a[2] * p[2];
        float n[3] = {a[1] * p[2] - a[2] * p[1], a[2] * p[0] - a[0] * p[2], a[0] * p[1] - a[1] * p[0]};
        for (int i = 0; i < 3; ++i) p[i] = c * p[i] + s * n[i] + (1.f - c) * along * a[i];
    }
}
#endif

/* Stand where the ray marcher's camera stands and look through its lens. */
static void ray_eye(Frame *f, const BhVoxelLook *look, int w, int h)
{
    memcpy(f->position, look->eye, sizeof f->position);
    float d = sqrtf(look->eye[0] * look->eye[0] + look->eye[1] * look->eye[1] + look->eye[2] * look->eye[2]);
    if (look->eye_mode == 2) {
        memcpy(f->view, look->eye_right, sizeof look->eye_right);
        memcpy(f->view + 3, look->eye_up, sizeof look->eye_up);
        memcpy(f->view + 6, look->eye_forward, sizeof look->eye_forward);
    } else {
        float fwd[3] = {-look->eye[0] / d, -look->eye[1] / d, -look->eye[2] / d};
        float n = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1]);
        float right[3] = {n > 1e-4f ? fwd[1] / n : 0.f, n > 1e-4f ? -fwd[0] / n : 1.f, 0.f};
        float up[3] = {right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2],
                       right[0] * fwd[1] - right[1] * fwd[0]};
        memcpy(f->view, right, sizeof right);
        memcpy(f->view + 3, up, sizeof up);
        memcpy(f->view + 6, fwd, sizeof fwd);
    }
    f->proj[1] = look->eye_lens;
    f->proj[0] = look->eye_lens * (float)h / (float)w;
}

static void begin(BhVoxelPoints *p, int program, const Frame *f, float gain)
{
    program_ready(p, program); /* a failed build ends the frame, see bvp_frame */
    glUseProgram(p->program[program]);
    glUniform1i(U(program, "u_lens"), 0);
    glUniform1i(U(program, "u_deflection"), 1);
    glUniform1i(U(program, "u_ramp"), 2);
    glUniform3fv(U(program, "u_cam"), 1, f->position);
    glUniformMatrix3fv(U(program, "u_view"), 1, GL_FALSE, f->view);
    glUniform4fv(U(program, "u_proj"), 1, f->proj);
    glUniform4fv(U(program, "u_holes"), 3, f->holes);
    glUniform1i(U(program, "u_nholes"), f->nholes);
    glUniform1i(U(program, "u_order"), 0);
    glUniform1f(U(program, "u_px"), f->px);
    glUniform1f(U(program, "u_time"), (float)f->time);
    glUniform1f(U(program, "u_gain"), gain * (p->half_float ? 1.f : .25f));
    glUniform1f(U(program, "u_beam"), f->beam);
    glUniform1f(U(program, "u_grow"), program == P_STAR || f->grow <= 0.f ? 1.f : f->grow);
    glUniform1f(U(program, "u_streak"), 0.f);
    p->lines = 0;
}

static void points(BhVoxelPoints *p, int layer, int first, int count)
{
    if (p->lines && first + count > p->pairs[layer]) count = p->pairs[layer] - first;
    if (count <= 0 || p->broken) return;
    glBindVertexArray(p->vao[layer]);
    if (p->lines) { /* both ends of a streak are the same cell: the shader tells them apart by parity */
        glBindBuffer(GL_ARRAY_BUFFER, p->line_vbo[layer]);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)(size_t)(64 * first));
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)(size_t)(64 * first + 16));
        glDrawArrays(GL_LINES, 0, 2 * count);
    } else {
        glBindBuffer(GL_ARRAY_BUFFER, p->vbo[layer]);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)(size_t)(32 * first));
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)(size_t)(32 * first + 16));
        glDrawArrays(GL_POINTS, 0, count);
    }
    p->cells += (unsigned long)count;
}

static const float IDENTITY[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

typedef struct {
    float center[4];
    const float *basis;
    float inner, outer, rate, brightness, life, thickness, reference, spin, phase, shift, cutoff, streak;
    float share; /* part of the cell budget this disk takes, 0 for all of it */
    int own;
    float fil[3]; /* u_fil: all zero for the plain disk */
    float tint;   /* color temperature against the plain disk, 0 = the same */
    float shade[4]; /* u_shade */
} Disk;

/* Of the first n disk cells made, how many are streaks (11 of every 20). */
static int disk_streaks(int n) { return n / 20 * 11 + (n % 20 < 11 ? n % 20 : 11); }

/* Cells that come in slices are gathered in memory and uploaded once: some
 * drivers charge for the whole buffer on every write or mapping of a part. */
static unsigned filled(const float *cells, size_t bytes)
{
    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, cells, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return buffer;
}

/* Draw a layer from these buffers from now on. */
static void install(BhVoxelPoints *p, int layer, unsigned dots, unsigned lines, int count, int pairs)
{
    if (!p->vao[layer]) glGenVertexArrays(1, &p->vao[layer]);
    glBindVertexArray(p->vao[layer]);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);
    glDeleteBuffers(1, &p->vbo[layer]);
    glDeleteBuffers(1, &p->line_vbo[layer]);
    p->vbo[layer] = dots; p->line_vbo[layer] = lines;
    p->count[layer] = count; p->pairs[layer] = pairs;
}

static struct BhVoxelBake *start_bake(uint32_t state, int most, void (*slice)(struct BhVoxelBake *))
{
    struct BhVoxelBake *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->r.s = state ? state : 1u;
    b->most = most;
    b->slice = slice;
    b->cells = malloc(sizeof(float) * 8 * BAKE_FIRST);
    atomic_init(&b->done, 0);
    atomic_init(&b->cancel, 0);
    if (!b->cells) { free(b); return NULL; }
    return b;
}

static int bake_rest(void *data)
{
    struct BhVoxelBake *b = data;
    while (b->n < b->most && !atomic_load(&b->cancel)) b->slice(b);
    atomic_store_explicit(&b->done, 1, memory_order_release);
    return 0;
}

#ifndef NCZ_SDL
static void *bake_thread(void *data) { bake_rest(data); return NULL; }
#endif

/* From here on the thread owns the cells, until done. Without a thread the
 * rest is made at once. */
static void bake_on(struct BhVoxelBake *b, int whole)
{
    if (!whole) {
#ifdef NCZ_SDL
        b->thread = SDL_CreateThread(bake_rest, "Voxel cells", b);
        b->threaded = b->thread != NULL;
#else
        b->threaded = pthread_create(&b->thread, NULL, bake_thread, b) == 0;
#endif
    }
    if (!b->threaded) bake_rest(b);
}

static void bake_join(struct BhVoxelBake *b)
{
    if (!b->threaded) return;
#ifdef NCZ_SDL
    SDL_WaitThread(b->thread, NULL);
#else
    pthread_join(b->thread, NULL);
#endif
    b->threaded = 0;
}

static void end_bake(struct BhVoxelBake **bake)
{
    struct BhVoxelBake *b = *bake;
    if (!b) return;
    atomic_store(&b->cancel, 1);
    bake_join(b);
    free(b->cells);
    free(b->dots);
    free(b->lines);
    glDeleteBuffers(1, &b->line_vbo); /* 0 once it is drawn from */
    free(b);
    *bake = NULL;
}

/* Of every 20 disk cells 11 are streaks: they go twice, one per line end,
 * into their own buffer; dots into the other. */
static void slice_disk(struct BhVoxelBake *b)
{
    int n = bake_disk(b, b->seed, b->n ? BAKE_SLICE : BAKE_FIRST);
    for (int i = 0; i < n; ++i) {
        int at = b->n + i, streaks = disk_streaks(at);
        const float *cell = b->cells + 8 * i;
        if (at % 20 < 11) {
            memcpy(b->lines + 16 * (size_t)streaks, cell, 32);
            memcpy(b->lines + 16 * (size_t)streaks + 8, cell, 32);
        } else memcpy(b->dots + 8 * (size_t)(at - streaks), cell, 32);
    }
    b->n += n;
}

/* The disk cells: whole = all of them now. */
static int more_disk(BhVoxelPoints *p, uint32_t seed, int whole)
{
    int most = (int)((float)N_DISK * p->budget);
    struct BhVoxelBake *b = p->disk_bake;
    if (!b && p->disk_cells) {
        if (whole) p->disk_shown = p->disk_cells;
        if (p->disk_shown < p->disk_cells) p->disk_shown += most / RAMP + 1;
        return 0;
    }
    if (!b) {
        if (!(b = p->disk_bake = start_bake(seed * 2246822519u + 0x9E3779B9u, most, slice_disk))) return -1;
        b->seed = seed;
        b->dots = malloc((size_t)(most - disk_streaks(most)) * 32);
        b->lines = malloc((size_t)disk_streaks(most) * 64);
        if (!b->dots || !b->lines) return -1;
        slice_disk(b);
        int streaks = disk_streaks(b->n);
        if (!whole) { /* the picture until the rest is there */
            install(p, L_DISK, filled(b->dots, (size_t)(b->n - streaks) * 32),
                    filled(b->lines, (size_t)streaks * 64), b->n, streaks);
            p->disk_shown = b->n;
        }
        bake_on(b, whole);
    }
    if (whole) bake_join(b);
    if (!atomic_load_explicit(&b->done, memory_order_acquire)) return 0;
    int streaks = disk_streaks(b->n);
    if (!b->line_vbo) { /* one upload a frame */
        b->line_vbo = filled(b->lines, (size_t)streaks * 64);
        if (!whole) return 0;
    }
    install(p, L_DISK, filled(b->dots, (size_t)(b->n - streaks) * 32), b->line_vbo, b->n, streaks);
    b->line_vbo = 0;
    p->disk_cells = b->n;
    if (whole) p->disk_shown = b->n;
    end_bake(&p->disk_bake);
    return 0;
}

static void slice_galaxy(struct BhVoxelBake *b)
{
    int n = bake_galaxy(b, b->seed, b->shape, b->host, &b->scene, b->n ? BAKE_SLICE : BAKE_FIRST);
    memcpy(b->dots + 8 * (size_t)(b->cluster + b->n), b->cells, (size_t)n * 32);
    b->n += n;
}

static void install_galaxy(BhVoxelPoints *p, const struct BhVoxelBake *b)
{
    install(p, L_GALAXY, filled(b->dots, (size_t)(b->cluster + b->n) * 32), 0, b->cluster + b->n, 0);
    p->galaxy_body = b->n;
}

/* The galaxy of this cycle: the cluster comes first in the buffer. */
static int more_galaxy(BhVoxelPoints *p, uint32_t seed, int shape, int host, const BhSceneFrame *scene,
                       long key, int whole)
{
    int most = (int)((float)N_GALAXY_BODY * p->budget), cluster = (int)((float)N_GALAXY_CLUSTER * p->budget);
    struct BhVoxelBake *b;
    if (p->galaxy_key != key) {
        end_bake(&p->galaxy_bake);
        p->galaxy_key = -1;
        if (!(b = p->galaxy_bake = start_bake(seed * 40503u + (uint32_t)shape * 977u + 1u, most, slice_galaxy))) return -1;
        b->seed = seed; b->shape = shape; b->host = host; b->cluster = cluster; b->scene = *scene;
        float *cells = bake_cluster(seed, scene->gal[2] > 0.f ? scene->gal[2] * .85f : 2400.f, cluster);
        b->dots = malloc((size_t)(most + cluster) * 32);
        if (cells && b->dots) memcpy(b->dots, cells, (size_t)cluster * 32);
        int baked = cells && b->dots;
        free(cells);
        if (!baked) return -1;
        slice_galaxy(b);
        if (!whole) install_galaxy(p, b);
        p->galaxy_shown = b->n;
        p->galaxy_cluster = cluster;
        p->galaxy_key = key;
        bake_on(b, whole);
    }
    if (!(b = p->galaxy_bake)) {
        if (whole) p->galaxy_shown = p->galaxy_body;
        if (p->galaxy_shown < p->galaxy_body) p->galaxy_shown += most / RAMP + 1;
        return 0;
    }
    if (whole) bake_join(b);
    if (!atomic_load_explicit(&b->done, memory_order_acquire)) return 0;
    install_galaxy(p, b);
    if (whole) p->galaxy_shown = b->n;
    end_bake(&p->galaxy_bake);
    return 0;
}

/* One disk: the direct image, the image under the hole, and (for a third of
 * the cells) the image that makes the photon ring. The first part of the
 * cells is drawn as short streaks along the orbit, the rest as dots. */
static void disk(BhVoxelPoints *p, const Frame *f, const Disk *d)
{
    /* The cells are in random order, so any run of them is a fair sample. */
    float share = d->share > 0.f ? fminf(d->share, 1.f) : 1.f;
    int n = (int)((float)N_DISK * f->quality * share);
    if (n > p->count[L_DISK]) n = p->count[L_DISK];
    if (n > p->disk_shown) n = p->disk_shown;
    if (n < 20 || f->disk_emission <= 0.f || d->brightness <= 0.f || d->outer <= d->inner) return;
    /* The images behind and around the hole are small: with few cells to
     * spend, half of them there still cover it. */
    float extra = f->quality >= .7f ? 1.f : .5f + .5f * smooth(.25f, .7f, f->quality);
    int streaks = disk_streaks(n);
    for (int pass = 0; pass < 2; ++pass) {
        if (p->skip & (pass ? 4 : 2)) continue;
        if (pass && d->fil[0] < -1.5f) continue; /* a stream is strokes only: dots read as grain */
        int program = pass ? P_DISK : P_STREAK, count = pass ? n - streaks : streaks;
        float gain = (pass ? .26f / .45f : .034f / .55f) * f->exposure * (float)N_DISK / (float)n;
        float scale = p->half_float ? 1.f : .25f;
        begin(p, program, f, gain);
        if (!pass) {
            glUniform1f(U(program, "u_streak"), d->streak);
            p->lines = 1;
        }
        glUniform4fv(U(program, "u_center"), 1, d->center);
        glUniformMatrix3fv(U(program, "u_basis"), 1, GL_FALSE, d->basis ? d->basis : IDENTITY);
        glUniform4f(U(program, "u_disk"), d->inner, d->outer, d->rate, d->brightness * f->disk_emission);
        glUniform4f(U(program, "u_disk2"), d->life, d->thickness * f->disk_thick, (float)d->own, d->reference);
        glUniform4f(U(program, "u_disk3"), d->spin, d->phase, d->shift, d->cutoff);
        glUniform4f(U(program, "u_fil"), d->fil[0], d->fil[1], d->fil[2], d->tint);
        glUniform4fv(U(program, "u_shade"), 1, d->shade);
        points(p, L_DISK, 0, count);
        if (d->own < 0) continue;
        int second = (int)((float)count * extra), third = second / 3;
        if (third < 1) continue;
        glUniform1i(U(program, "u_order"), 1);
        glUniform1f(U(program, "u_gain"), gain * scale * (float)count / (float)second);
        points(p, L_DISK, 0, second);
        glUniform1i(U(program, "u_order"), 2);
        glUniform1f(U(program, "u_gain"), gain * scale * (float)count / (float)third);
        points(p, L_DISK, 0, third);
    }
    p->lines = 0;
}

static float cloud_shell, cloud_limb; /* see u_shell and u_limb; set around the calls that need them */
static void cloud(BhVoxelPoints *p, const Frame *f, int layer, int first, int count,
                  const float center[4], const float *basis, float spin, int own,
                  float reference, float cap, float gain, int orders)
{
    begin(p, P_CLOUD, f, gain * f->exposure);
    glUniform4fv(U(P_CLOUD, "u_center"), 1, center);
    glUniformMatrix3fv(U(P_CLOUD, "u_basis"), 1, GL_FALSE, basis ? basis : IDENTITY);
    glUniform4f(U(P_CLOUD, "u_cloud"), spin, (float)own, reference, cap);
    glUniform1f(U(P_CLOUD, "u_shell"), cloud_shell);
    glUniform1f(U(P_CLOUD, "u_limb"), cloud_limb);
    for (int order = 0; order < orders; ++order) {
        glUniform1i(U(P_CLOUD, "u_order"), order);
        points(p, layer, first, count);
    }
}

/* A stellar body: an opaque, limb darkened surface. When a low quality tier
 * draws only a part of the cells they grow to keep the surface closed, at the
 * fill cost of the full set. */
static void cloud_star(BhVoxelPoints *p, const Frame *f, const float center[4], float spin,
                       float reference, float gain)
{
    int count = p->count[L_COMPANION], drawn = (int)((float)count * f->quality);
    if (drawn < 1) return;
    Frame solid = *f;
    solid.grow = fminf(2.f, 1.f / sqrtf(f->quality));
    cloud_shell = 1.02f; cloud_limb = 1.f;
    cloud(p, &solid, L_COMPANION, 0, drawn, center, IDENTITY, spin, 0, reference, 4.f,
          gain * (float)count / (float)drawn, 2);
    cloud_shell = cloud_limb = 0.f;
}

static void jets(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, float strength,
                 float length, float width, int jet_class)
{
    /* a hot spot ends a quasar's jet, a lobe a radio galaxy's */
    float tip = jet_class == BHJ_RADIO ? .24f : jet_class == BHJ_QUASAR ? .035f : 0.f;
    float lobe = jet_class == BHJ_RADIO ? .17f : 0.f;
    if (!p->count[L_JET] && upload(p, L_JET, bake_jet(cfg->seed, &p->count[L_JET]), N_JET, N_JET / 2 + 1)) return;
    /* most of a long jet is off the frame and costs no fill, so every cell is used */
    int n = (int)((float)p->count[L_JET] * f->quality), streaks = n / 2;
    for (int pass = 0; pass < 2; ++pass) {
        int program = pass ? P_JET : P_JET_STREAK;
        begin(p, program, f, (pass ? 1.1f : .11f) * f->exposure * (float)N_JET / (float)(n > 0 ? n : 1));
        if (!pass) { glUniform1f(U(program, "u_streak"), jet_class ? .025f : .05f); p->lines = 1; }
        glUniform4f(U(program, "u_center"), f->holes[0], f->holes[1], f->holes[2], f->holes[3]);
        glUniformMatrix3fv(U(program, "u_basis"), 1, GL_FALSE, IDENTITY);
        /* a classed jet's length is its class's own */
        glUniform4f(U(program, "u_jet"), length * (jet_class ? 1.f : f->jet_scale), 1.9f, width, 16.f);
        glUniform3f(U(program, "u_jet3"), tip, lobe, (float)(cfg->seed & 0xffffu));
        glUniform4f(U(program, "u_jet2"), strength, .917f, 1.1f * f->beam, 0.f);
        points(p, L_JET, pass ? streaks : 0, pass ? n - streaks : streaks);
        glUniform1i(U(program, "u_order"), 1);
        points(p, L_JET, pass ? streaks : 0, (pass ? n - streaks : streaks) / 2);
    }
    p->lines = 0;
}

static void wind(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, float strength, float speed)
{
    if (!p->count[L_JET] && upload(p, L_JET, bake_jet(cfg->seed, &p->count[L_JET]), N_JET, N_JET / 2 + 1)) return;
    int n = (int)((float)p->count[L_JET] * f->quality), streaks = n / 2;
    for (int pass = 0; pass < 2; ++pass) {
        begin(p, pass ? P_WIND : P_WIND_STREAK, f, (pass ? .95f : .055f) * f->exposure * (float)N_JET / (float)(n > 0 ? n : 1));
        int program = pass ? P_WIND : P_WIND_STREAK;
        if (!pass) { glUniform1f(U(program, "u_streak"), .03f); p->lines = 1; }
        glUniform4f(U(program, "u_center"), f->holes[0], f->holes[1], f->holes[2], f->holes[3]);
        glUniform4f(U(program, "u_wind"), 27.f, 1.3f * speed, strength, 3.f * f->beam);
        points(p, L_JET, pass ? streaks : 0, pass ? n - streaks : streaks);
        glUniform1i(U(program, "u_order"), 1);
        points(p, L_JET, pass ? streaks : 0, (pass ? n - streaks : streaks) / 2);
    }
    p->lines = 0;
}

static void stars(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, float gain, float cap,
                  float sky_z, const float *host)
{
    /* Baked again if the distant galaxy is wanted and missing, or the reverse. */
    int want_galaxy = !isnan(sky_z) || host, has_galaxy = p->count[L_STARS] > N_STARS;
    if (!p->count[L_STARS] || want_galaxy != has_galaxy) {
        if (host && isnan(sky_z)) sky_z = 0.f; /* room for its cells */
        int made = 0;
        float *cells = bake_stars(cfg->seed, &made, sky_z, host);
        if (upload(p, L_STARS, cells, made, 0)) return;
    }
    begin(p, P_STAR, f, gain * f->star_gain * f->exposure);
    glUniform1f(U(P_STAR, "u_cap"), cap);
    int white = f->star_tint[0] + f->star_tint[1] + f->star_tint[2] <= 0.f;
    glUniform3f(U(P_STAR, "u_tint"), white ? 1.f : f->star_tint[0], white ? 1.f : f->star_tint[1],
                white ? 1.f : f->star_tint[2]);
    int n = p->count[L_STARS];
    if (n > N_STARS) /* a slower machine draws less of the galaxy: its cells are in random order */
        n = N_STARS + (int)((float)(n - N_STARS) * f->quality * p->budget);
    points(p, L_STARS, 0, n);
    for (int j = 0; j < f->nholes; ++j) {
        if (f->holes[4 * j + 3] <= 0.f) continue;
        glUniform1i(U(P_STAR, "u_order"), j + 1);
        points(p, L_STARS, 0, n);
    }
}

typedef struct BhCompact BhCompact;
#include "bh_compact_draw.h"

static void screen(BhVoxelPoints *p, int program, GLuint source, float tx, float ty)
{
    glUseProgram(p->post[program - BVP_PROGRAMS]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, source);
    glUniform1i(U(program, "u_source"), 0);
    glUniform2f(U(program, "u_texel"), tx, ty);
    if (source == p->color) { /* the picture may fill only a part of its buffer */
        float bw = (float)p->buffer_width, bh = (float)p->buffer_height;
        float pw = (float)p->picture_width, ph = (float)p->picture_height;
        glUniform4f(U(program, "u_part"), pw / bw, ph / bh, (pw - .5f) / bw, (ph - .5f) / bh);
    }
    glBindVertexArray(p->empty_vao);
#ifdef BHM_OPTIONS_H
    bhm_overwrite();
#endif
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

/* ---- a vacuum merger's bent sky ------------------------------------------ */

/* Cells along the longer side at full quality. Across a room on a large
 * television, 320 hard blocks read as a broken picture: the TV draws twice as
 * many each way and blends them. A slow chip still falls back to half. */
#if defined(TARGET_OS_TV) && TARGET_OS_TV
enum { LENS_COLUMNS = 640, LENS_MIN_PX = 2, LENS_SMOOTH = 1 };
#else
enum { LENS_COLUMNS = 320, LENS_MIN_PX = 3, LENS_SMOOTH = 0 };
#endif

static int lens_cells(BhVoxelPoints *p, const Frame *f, const BhSceneFrame *scene, uint32_t seed,
                      float fade, int chosen, int out_w, int out_h, GLuint draw, GLuint read)
{
    if (!p->post[3] && !(p->post[3] = link(VS_SCREEN, NULL, FS_LENS))) return -1;
    if (!p->post[4] && !(p->post[4] = link(VS_SCREEN, NULL, FS_BLOCKS))) return -1;
    /* A slower machine draws larger blocks. */
    float share = f->quality * (p->budget > 0.f ? p->budget : 1.f);
    int longer = out_w > out_h ? out_w : out_h;
    int px = (int)((float)longer / ((float)LENS_COLUMNS * sqrtf(fmaxf(.25f, share))) + .5f);
    if (px < LENS_MIN_PX) px = LENS_MIN_PX;
    int cols = (out_w + px - 1) / px, rows = (out_h + px - 1) / px;
    if (cols != p->lens_w || rows != p->lens_h) {
        p->lens_w = p->lens_h = 0;
        if (attach(&p->lens_fbo, &p->lens_color, cols, rows, 0)) return -1;
        p->lens_w = cols; p->lens_h = rows;
    }
    int white = f->star_tint[0] + f->star_tint[1] + f->star_tint[2] <= 0.f;
    float tint[3], holes[12] = {0};
    for (int k = 0; k < 3; ++k) tint[k] = white ? 1.f : chosen ? sqrtf(fmaxf(0.f, f->star_tint[k])) : f->star_tint[k];
    memcpy(holes, f->holes, sizeof(float) * 4 * (size_t)f->nholes);

    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, p->lens_fbo);
    glViewport(0, 0, cols, rows);
    glUseProgram(p->post[3]);
    const int lens = BVP_PROGRAMS + 3, blocks = BVP_PROGRAMS + 4;
    glUniform4fv(U(lens, "u_holes"), 3, holes);
    glUniform3fv(U(lens, "u_eye"), 1, f->position);
    glUniform3fv(U(lens, "u_tint"), 1, tint);
    glUniformMatrix3fv(U(lens, "u_view"), 1, GL_FALSE, f->view);
    glUniform4f(U(lens, "u_proj"), f->proj[0], f->proj[1], 0.f, 0.f); /* no jitter: cells stay put */
    glUniform4f(U(lens, "u_cell"), (float)px, (float)out_w, (float)out_h, (float)(seed % 8191u));
    float since = scene->gw2[1] > 0.f ? scene->gw2[0] - scene->gw2[1] : -1.f;
    glUniform4f(U(lens, "u_merge"), since, scene->fx[3] > 0.f ? scene->fx[3] : 1.f,
                .09f * fminf(1.5f, fmaxf(0.f, scene->gw[0])), scene->gw2[3]);
    glUniform2f(U(lens, "u_look"), f->exposure, fade);
    glBindVertexArray(p->empty_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    glViewport(p->at_x, p->at_y, out_w, out_h);
    glUseProgram(p->post[4]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, p->lens_color);
    glUniform1i(U(blocks, "u_source"), 0);
    glUniform4f(U(blocks, "u_cell"), (float)px, (float)p->at_x, (float)p->at_y, (float)LENS_SMOOTH);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    p->cells = (unsigned long)cols * (unsigned long)rows;
    return 0;
}

int bvp_filling(const BhVoxelPoints *p) { return p->disk_bake || p->galaxy_bake; }
#include "bh_companion.h"
#include "bh_voxel_binaries.h"

int bvp_prepare(BhVoxelPoints *p, int w, int h)
{
    if (p->failed) return -1;
    if (p->ready && p->width == w && p->height == h) return 0;
    GLint draw, read;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    while (glGetError() != GL_NO_ERROR) {}
    /* NCZ_BH_VOXEL_NO_CELLS: a test hook, a GPU that cannot build them. */
    if (getenv("NCZ_BH_VOXEL_NO_CELLS") || (!p->ready && setup(p)) || targets(p, w, h)) p->failed = 1;
    else p->ready = 1;
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    if (!p->failed) return 0;
    while (glGetError() != GL_NO_ERROR) {}
    fprintf(stderr, "[diag] blackhole voxel: fine-cell renderer unavailable\n");
    return -1;
}

void bvp_limits(BhVoxelPoints *p, float cells, float scale, long pixels)
{
    cells = cells > 0.f ? fminf(1.f, fmaxf(.05f, cells)) : 1.f;
    if (cells != p->budget) { /* made again at the new size */
        end_bake(&p->disk_bake);
        end_bake(&p->galaxy_bake);
        p->count[L_DISK] = p->disk_cells = p->disk_shown = 0;
        p->galaxy_body = p->galaxy_cluster = p->galaxy_shown = 0;
        p->galaxy_key = -1;
    }
    if (scale != p->scale_limit || pixels != p->pixel_limit) p->width = p->height = 0;
    p->budget = cells;
    p->scale_limit = scale;
    p->pixel_limit = pixels;
}

int bvp_frame(BhVoxelPoints *p, const BhSceneCfg *cfg, const BhVoxelLook *look,
              double time, int out_w, int out_h, float inclination, float jx, float jy)
{
    static const BhVoxelLook plain = {.palette = 0};
    if (!look) look = &plain;
    if (p->failed || out_w < 1 || out_h < 1) return -1;
    int w, h; /* the picture drawn; the last pass brings it to the output size */
    GLint draw, read, viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_VIEWPORT, viewport);
    while (glGetError() != GL_NO_ERROR) {}
    if (bvp_prepare(p, out_w, out_h)) goto fail;
    static const char *force, *size, *leave; /* measurement aids */
    static int looked;
    if (!looked) {
        looked = 1;
        force = getenv("NCZ_BH_VOXEL_QUALITY"); size = getenv("NCZ_BH_VOXEL_SCALE"); leave = getenv("NCZ_BH_VOXEL_SKIP");
    }
    bvp_picture(p, out_w, out_h, size ? (float)atof(size) : look->scale, &w, &h);
    p->picture_width = w; p->picture_height = h;
    jx *= (float)w / (float)out_w; jy *= (float)h / (float)out_h;
    if (p->ramp_palette != look->palette || (look->has_ramp && memcmp(p->ramp_stops, look->ramp, sizeof p->ramp_stops))) {
        if (p->ramp) glDeleteTextures(1, &p->ramp);
        p->ramp = bake_ramp(look);
        p->ramp_palette = look->palette;
        memcpy(p->ramp_stops, look->ramp, sizeof p->ramp_stops);
    }
    if (!bhc_scene(cfg->scene) && cfg->scene != BH_SC_WINDS && !bhb_voxel(cfg->scene) &&
        !(cfg->scene == BH_SC_MERGER && 1.f - look->disk_dim < .05f) && /* a vacuum merger has no disk */
        more_disk(p, cfg->seed, look->whole)) goto fail;

    BhSceneFrame scene;
    bh_scene_frame(cfg, time, &scene);
    Frame f = {.time = time, .nholes = 1,
               .disk_thick = look->disk_thick > 0.f ? look->disk_thick : 1.f,
               .jet_scale = look->jet_scale > 0.f ? look->jet_scale : 1.f,
               .star_gain = look->star_gain > 0.f ? look->star_gain : 1.f,
               .star_tint = {look->star_tint[0], look->star_tint[1], look->star_tint[2]},
               .disk_emission = 1.f - look->disk_dim,
               .beam = look->beaming < 0.f ? 1.f : look->beaming,
               .exposure = look->exposure > 0.f ? look->exposure : 1.f,
               .quality = look->quality > 0.f ? fminf(1.f, fmaxf(.1f, look->quality)) : 1.f};
    if (force) f.quality = fminf(1.f, fmaxf(.05f, (float)atof(force)));
    f.grow = fminf(1.6f, powf(f.quality, -.35f));
    /* A merger has no disk, so no cell reads the ramp: the palette tints the
     * light of its sky instead, or choosing colors would change nothing. */
    /* Over the object's own star color too: a chosen palette has to show. */
    if (cfg->scene == BH_SC_MERGER) bvp_sky_tint(look, f.star_tint);
    int group = cfg->scene == BH_SC_BINARY || cfg->scene == BH_SC_MERGER || cfg->scene == BH_SC_THREE;
    float total = 0.f;
    f.holes[3] = 1.f;
    if (group) {
        f.nholes = 0;
        for (int i = 0; i < 3; ++i)
            if (scene.holes[4 * i + 3] > .025f) {
                memcpy(f.holes + 4 * f.nholes++, scene.holes + 4 * i, 4 * sizeof(float));
                total += scene.holes[4 * i + 3];
            }
        if (!f.nholes) { f.nholes = 1; f.holes[3] = total = 1.f; }
    }
    float spin = look->spin_sign < 0.f ? -1.f : 1.f;
    float t = (float)time, fade = scene.fade;
    float tilt = inclination >= 0.f ? fmaxf(.05f, fminf(3.09f, inclination)) : -1.f;
    float distance = 36.f, azimuth = .35f + .021f * t, hole = 1.f;
    switch (cfg->scene) {
    case BH_SC_QUASAR: distance = 46.f; if (tilt < 0.f) tilt = 1.385f + .06f * sinf(.043f * t); break;
    case BH_SC_BINARY: distance = 52.f; if (tilt < 0.f) tilt = 1.08f + .12f * sinf(.037f * t); break;
    case BH_SC_MERGER: distance = 50.f; if (tilt < 0.f) tilt = 1.02f + .10f * sinf(.05f * t); break;
    case BH_SC_THREE: distance = 46.f; if (tilt < 0.f) tilt = .82f + .12f * sinf(.031f * t); break;
    case BH_SC_TDE: distance = 54.f; if (tilt < 0.f) tilt = .95f + .08f * sinf(.045f * t); azimuth = .6f + .006f * t; break;
    case BH_SC_GALAXY: distance = scene.zoom[0]; if (tilt < 0.f) tilt = 1.30f; azimuth = .5f + .004f * t; break;
    case BH_SC_PULSAR: case BH_SC_MAGNETAR: {
        BhcCamera view = bhc_camera(cfg, time);
        distance = view.distance; azimuth = view.azimuth; if (tilt < 0.f) tilt = view.tilt; break;
    }
    case BH_SC_BIRTH: case BH_SC_BIRTH_NS: {
        /* The camera keeps the story in frame: see bh_birth_camera. */
        double cycle = cfg->cycle > 0. ? cfg->cycle : 0.;
        distance = (cfg->scene == BH_SC_BIRTH_NS ? 1.5f : 1.05f) * (float)bh_birth_camera(cfg->scene == BH_SC_BIRTH_NS ? BH_BIRTH_NEUTRON : BH_BIRTH_COLLAPSE,
                                                 cycle > 0. ? fmod(time, cycle) : time, cycle);
        if (tilt < 0.f) tilt = 1.12f + .08f * sinf(.045f * t);
        azimuth = .6f + .012f * t;
        hole = scene.fx[3];
        f.holes[3] = hole; f.nholes = hole > .05f ? 1 : 0;
        break;
    }
    default: if (tilt < 0.f) tilt = 1.37f + .07f * sinf(.047f * t); break;
    }
    if (look->touring) {
        fade *= (float)look->tour.fade;
        if (!bhx_scene(cfg->scene) && !bhb_voxel(cfg->scene)) {
            BhTourPose base = {azimuth, 1.5707963267948966 - tilt, distance}, pose;
            bha_resolve(&look->tour, cfg, &scene, look->disk_outer, 0., (double)w / h, &base, &pose);
            azimuth = (float)pose.az;
            tilt = (float)(1.5707963267948966 - pose.el);
            distance = (float)pose.dist;
        }
    }
    /* The bent sky is seen nearly along the orbit's plane, as the ray view
     * frames it: the shadows cross in front of each other and pull together.
     * A camera tour takes its own height, as in the ray view. */
    int bent_sky = cfg->scene == BH_SC_MERGER && f.disk_emission < .05f;
    if (bent_sky && inclination < 0.f && !look->touring) tilt = 1.34f + .08f * sinf(.05f * t);
    BhxView binaries;
    /* The angles before the viewer's turn: what lies in the world is placed by
     * these, or it turns with the viewer and looks as if nothing moved. */
    float world_tilt = tilt, world_azimuth = azimuth;
#ifdef BH_TOUCH_VIEW
    float touch[BH_TOUCH_FLOATS];
    bh_touch_view(touch);
    azimuth += touch[0];
    tilt = fmaxf(.02f, fminf(3.12f, tilt + touch[1]));
#endif
    if (bhx_scene(cfg->scene)) binaries_camera(p, &f, cfg, look, inclination, &binaries, w, h, jx, jy);
    else camera(&f, distance, tilt, azimuth, w, h, jx, jy);
#ifdef BH_TOUCH_VIEW
    if (!bhx_scene(cfg->scene)) {
        if (look->eye_mode && !bhb_voxel(cfg->scene)) {
            ray_eye(&f, look, w, h);
            turn(&f, touch[0], touch[1]);
        }
        pilot(&f, touch);
    }
    else if (touch[0] != 0.f || touch[1] != 0.f) {   /* turn about the pair's own target */
        camera(&f, binaries.distance, fmaxf(.02f, fminf(3.12f, binaries.tilt + touch[1])), binaries.azimuth + touch[0],
               w, h, jx, jy);
        for (int i = 0; i < 3; ++i) f.position[i] += binaries.target[i];
        if (cfg->scene != BH_SC_XRAY) { f.nholes = 0; f.holes[3] = 0.f; }
    }
    if (bhx_scene(cfg->scene)) roll(&f, touch[3]); /* after the turn, which makes the camera anew */
    float zoom = touch[2];
    if (cfg->scene == BH_SC_GALAXY && cfg->gal_true) /* close in, the lens lengthens (bh_truescale.h) */
        zoom *= (float)bhts_tele(cfg->dive, bhts_view_at(cfg->dive, time, cfg->cycle), cfg->gal_focal > 0. ? cfg->gal_focal : 1. / .72);
    if ((cfg->scene == BH_SC_PULSAR || cfg->scene == BH_SC_MAGNETAR) && zoom > 1.f) {
        /* A pinch on a close shot stops before the neutron star covers the
         * screen: past that there is only its surface to see. */
        const float *at = f.position;
        float d = sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
        if (d > 1.01f * BHC_STAR) {
            float across = tanf(asinf(BHC_STAR / d)) * fmaxf(fabsf(f.proj[0]), fabsf(f.proj[1]));
            zoom = fminf(zoom, fmaxf(1.f, .8f / across));
        }
    }
    f.proj[0] *= zoom;
    f.proj[1] *= zoom;
    pan(&f, touch);
#else
    if (look->eye_mode && !bhx_scene(cfg->scene) && !bhb_voxel(cfg->scene)) ray_eye(&f, look, w, h);
#endif
    if (cfg->scene == BH_SC_PULSAR && w < h) {
        /* The whole nebula is wider than an upright screen at the landscape's
         * angle: the lens widens as the camera backs out to see all of it. */
        const float *at = f.position;
        float out = sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
        float wide = 1.f + .3f * fmaxf(0.f, fminf(1.f, (out - 480.f) / 420.f));
        f.proj[0] /= wide;
        f.proj[1] /= wide;
    }
    /* A merger with no gas is drawn as its bent sky, through the ray view's
     * wider lens: the same amount of sky around the pair. */
    if (bent_sky) { f.proj[0] /= 1.3f; f.proj[1] /= 1.3f; }
    { /* What the shared overlays ask the ray marcher's probe for. */
        int heavy = 0;
        for (int i = 1; i < f.nholes; ++i) if (f.holes[4 * i + 3] > f.holes[4 * heavy + 3]) heavy = i;
        const float *hole = f.holes + 4 * heavy;
        float d[3] = {hole[0] - f.position[0], hole[1] - f.position[1], hole[2] - f.position[2]};
        float x = d[0] * f.view[0] + d[1] * f.view[1] + d[2] * f.view[2];
        float y = d[0] * f.view[3] + d[1] * f.view[4] + d[2] * f.view[5];
        float z = d[0] * f.view[6] + d[1] * f.view[7] + d[2] * f.view[8];
        float range = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), rs = hole[3] > 0.f ? hole[3] : 1.f;
        float D = range / rs;
        memset(p->hole_at, 0, sizeof p->hole_at);
        p->view_rs = D; p->view_lens = f.proj[1];
        p->view_inclination = tilt * 57.29578f;
        if (cfg->scene == BH_SC_XRAY && range > 0.f) /* that scene's disk lies in z = 0 */
            p->view_inclination = acosf(fminf(1.f, fabsf(d[2]) / range)) * 57.29578f;
        if (look->eye_mode) { /* the ray marcher's figures: from the scene's centre to the eye */
            float out = sqrtf(f.position[0] * f.position[0] + f.position[1] * f.position[1] + f.position[2] * f.position[2]);
            p->view_rs = out;
            if (out > 0.f) p->view_inclination = acosf(fmaxf(-1.f, fminf(1.f, f.position[2] / out))) * 57.29578f;
        }
        if (!f.nholes) { /* no hole to measure from, or to point at */
            if (!look->eye_mode) p->view_rs = p->view_inclination = 0.f;
        } else if (z > 0.f && D > 1.05f) {
            float sine = fminf(2.598076f * sqrtf(1.f - 1.f / D) / D, .9999f);
            p->hole_at[0] = x / z * f.proj[0] * (float)w / (float)h;
            p->hole_at[1] = y / z * f.proj[1];
            p->hole_at[2] = f.proj[1] * sine / sqrtf(1.f - sine * sine);
            p->hole_at[3] = D;
            if (bhc_scene(cfg->scene)) p->hole_at[2] = f.proj[1] * (float)bhc_star_tangent(D);
        }
    }
    int bursts = bhb_voxel(cfg->scene);
    if (bursts) { /* no hole: nothing bends the stars, nothing to point at */
        bvb_camera(cfg, time, w, h, jx, jy, look->touring ? &look->tour : NULL, f.position, f.view, f.proj);
#ifdef BH_TOUCH_VIEW
        /* The bursts fly their own camera, so the viewer's turn goes on top of it. */
        if (touch[0] != 0.f || touch[1] != 0.f) {
            const float *at = f.position, origin[3] = {0.f, 0.f, 0.f};
            float r = fmaxf(sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]), 1e-4f);
            float az = atan2f(at[1], at[0]) + touch[0];
            float polar = fmaxf(.02f, fminf(3.12f, acosf(fmaxf(-1.f, fminf(1.f, at[2] / r))) + touch[1]));
            BhbCamera turned = {{r * sinf(polar) * cosf(az), r * sinf(polar) * sinf(az), r * cosf(polar)}, {0}, 0.f};
            bhb_look(&turned, origin);
            memcpy(f.position, turned.pos, sizeof turned.pos);
            memcpy(f.view, turned.view, sizeof turned.view);
        }
        pilot(&f, touch);
        f.proj[0] *= touch[2];
        f.proj[1] *= touch[2];
        pan(&f, touch);
#endif
        f.nholes = 0; memset(f.holes, 0, sizeof f.holes);
        memset(p->hole_at, 0, sizeof p->hole_at);
        p->view_rs = p->view_lens = p->view_inclination = 0.f;
    }

    {
        float d2 = 0.f;
        for (int i = 0; i < 3; ++i) {
            float d = f.position[i] - (bhx_scene(cfg->scene) ? binaries.target[i] : 0.f);
            d2 += d * d;
        }
        p->eye_units = sqrtf(d2);
    }
#ifdef BH_TOUCH_VIEW
    if (cfg->scene == BH_SC_SINGLE) bh_touch_camera(f.position);
#endif
    if (getenv("NCZ_BH_CAMERA_LOG")) /* for measuring how fast the picture turns */
        fprintf(stderr, "[camera] t=%.3f pos=%.5f,%.5f,%.5f right=%.6f,%.6f,%.6f up=%.6f,%.6f,%.6f proj=%.5f,%.5f\n", time,
                f.position[0], f.position[1], f.position[2], f.view[0], f.view[1], f.view[2], f.view[3], f.view[4], f.view[5],
                f.proj[0], f.proj[1]);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    if (bent_sky) { /* nothing but the sky the holes bend */
        if (lens_cells(p, &f, &scene, cfg->seed, fade, look->palette != 0, out_w, out_h, (GLuint)draw, (GLuint)read)) goto fail;
        if (glGetError() == GL_NO_ERROR) return 0;
        goto fail;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    glViewport(0, 0, w, h);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, p->ramp);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, p->deflection);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, p->lens);
    p->cells = 0;

    int skip = leave ? atoi(leave) : 0;
    p->skip = skip;
    /* Holes without gas show only against the sky, so there it is brighter. */
    int ring = scene.scn[2] > scene.scn[1] && scene.scn[1] > 0.f && scene.scn[3] > 0.f;
    int dry = group && (f.disk_emission < .05f || (scene.fx[2] <= 0.f && cfg->scene != BH_SC_THREE && !ring));
    if (!(skip & 1)) stars(p, &f, cfg, cfg->scene == BH_SC_GALAXY ? .55f * scene.zoom[1] : dry ? 1.2f : .75f, 4.f,
                          dry && cfg->scene == BH_SC_MERGER ? f.view[8] : NAN, NULL);

    float outer = look->disk_outer > 3.5f ? look->disk_outer + 2.f : 14.f;
    Disk d = {.center = {0, 0, 0, 1}, .inner = look->disk_inner > 0.f ? look->disk_inner : 3.f, .outer = outer, .rate = 7.6f, .brightness = fade,
              .life = 44.f, .thickness = .028f, .reference = 3.f, .spin = spin, .shift = .55f,
              .cutoff = 0.f, .streak = .16f, .own = 0};
    if (bursts) {
        p->bursts.whole = look->whole;
        p->bursts.wash = 0.f;
        if (bvb_draw(&p->bursts, cfg, time, w, h, f.position, f.view, f.proj, f.quality,
                     f.exposure * (p->half_float ? 1.f : .25f), p->half_float, &p->cells)) goto fail;
    } else switch (cfg->scene) {
    case BH_SC_PULSAR: case BH_SC_MAGNETAR:
        if (compact_draw(p, cfg, &f, look->whole, w, h)) goto fail;
        break;
    case BH_SC_QUASAR:
        d.outer = fmaxf(outer, 44.f); d.life = 70.f; d.reference = 5.5f; d.brightness = 1.f;
        disk(p, &f, &d);
        if (look->jet > 0.f) { /* a fixed length in the scene: never follows the camera */
            int kind = look->jet_class ? look->jet_class : BHJ_QUASAR;
            jets(p, &f, cfg, (kind == BHJ_QUASAR ? 1.5f : 1.6f) * look->jet,
                 bh_jet_length(kind), 1.2f, kind);
        }
        if (look->wind > 0.f) wind(p, &f, cfg, look->wind, look->wind_speed);
        break;
    case BH_SC_BINARY: case BH_SC_MERGER: case BH_SC_THREE:
        for (int i = 0; i < f.nholes; ++i) {
            /* Each hole's own disk, strands and all. Its radius (in the
             * hole's r_s) and its turning rate follow the mass by
             * themselves; see bh_mini_disk for the rest. */
            Disk mine = d;
            BhMiniDisk own = bh_mini_disk(&scene, i);
            float a = i || cfg->scene == BH_SC_MERGER ? bh_disk_spin(cfg->scene, cfg->seed, i, 0.f, 0) : -1.f;
            if (a >= 0.f) mine.inner = bh_disk_edge(a, 1.);
            /* The same illustrative tilt the ray marcher gives this disk. */
            BhDiskTide tide = bh_disk_tide(cfg, &scene, i, time, look->mini_tilt, fmaxf(a, 0.f));
            const float *n = tide.core;
            float across = hypotf(n[0], n[1]);
            float basis[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            if (across > 1e-4f) {
                float e1[3] = {-n[1] / across, n[0] / across, 0.f};
                float e2[3] = {n[1] * e1[2] - n[2] * e1[1], n[2] * e1[0] - n[0] * e1[2], n[0] * e1[1] - n[1] * e1[0]};
                memcpy(basis, e1, sizeof e1); memcpy(basis + 3, e2, sizeof e2); memcpy(basis + 6, n, 3 * sizeof(float));
                mine.basis = basis;
            }
            memcpy(mine.center, f.holes + 4 * i, sizeof mine.center);
            /* In this hole's r_s: center[3] is r_s and VS_DISK multiplies
             * every radius by it, so the size on screen is M times this. */
            /* Never inside its own inner edge, where it would not be drawn. */
            mine.outer = fmaxf(fmaxf(scene.scn[0], 3.4f) * own.size, mine.inner * 1.25f);
            mine.own = i; mine.phase = 2.1f * (float)i; mine.life = 40.f;
            /* Total light, not light per area: each disk gets the same number
             * of cells whatever its size, each with its own flux, so the sum
             * is brightness x cells and the light per area follows as 1/M.
             * (The ray marcher shades a surface and so takes own.surface.)
             * The extra size factor keeps the small disk from saturating to a
             * white ball over its own shadow. */
            mine.brightness = fade * (cfg->scene == BH_SC_THREE ? 1.f : scene.fx[2]) * .075f * own.light * own.size * own.size * own.size;
            mine.thickness *= own.thick; mine.tint = own.temp;
            mine.fil[0] = -1.f; mine.streak = .24f;
            for (int k = 0; k < 3; ++k) mine.shade[k] = own.tint[k] * own.shade;
            /* The companion's direction in this disk's own plane. */
            if (cfg->scene != BH_SC_THREE && f.nholes > 1) {
                const float *other = f.holes + 4 * (1 - i);
                float to[3] = {other[0] - mine.center[0], other[1] - mine.center[1], other[2] - mine.center[2]};
                const float *b = mine.basis ? mine.basis : IDENTITY;
                mine.shade[3] = atan2f(to[0] * b[3] + to[1] * b[4] + to[2] * b[5],
                                       to[0] * b[0] + to[1] * b[1] + to[2] * b[2]);
                mine.fil[1] = .38f;
            }
            mine.share = cfg->scene == BH_SC_THREE ? .3f : .27f;
            disk(p, &f, &mine);
        }
        /* The streams that feed the pair from the circumbinary wall. */
        if (cfg->scene != BH_SC_THREE && f.nholes == 2 && scene.fx[2] > 0.f && scene.scn[1] > 0.f && total > 0.f)
            for (int i = 0; i < 2; ++i) {
                const float *h = f.holes + 4 * i;
                Disk flow = d;
                flow.center[0] = flow.center[1] = flow.center[2] = 0.f;
                flow.center[3] = total;
                flow.own = -1;
                flow.inner = hypotf(h[0], h[1]) / total;
                flow.outer = 1.08f * scene.scn[1] / total;
                flow.reference = flow.outer * .42f; flow.thickness = .02f; flow.streak = .3f; flow.life = 30.f;
                flow.phase = 1.3f * (float)i; flow.share = .1f;
                flow.fil[0] = -2.f;
                flow.shade[0] = 1.25f; flow.shade[1] = .95f; flow.shade[2] = .62f;
                flow.shade[3] = atan2f(h[1], h[0]);
                flow.brightness = fade * scene.fx[2] * scene.scn[3] * .2f;
                disk(p, &f, &flow);
            }
        if (scene.scn[2] > scene.scn[1] && scene.scn[1] > 0.f) {
            /* The circumbinary disk orbits the total mass. With one hole
             * left it is that hole's own disk and takes its geodesics. */
            Disk ring = d;
            float mass = total > 0.f ? total : 1.f;
            ring.center[0] = ring.center[1] = ring.center[2] = 0.f;
            ring.own = -1;
            if (f.nholes == 1) { memcpy(ring.center, f.holes, 3 * sizeof(float)); mass = f.holes[3]; ring.own = 0; }
            ring.center[3] = mass;
            ring.inner = fmaxf(scene.scn[1] / mass, 3.f); ring.outer = scene.scn[2] / mass;
            ring.reference = ring.inner * .42f; ring.streak = .09f; ring.life = 80.f; ring.phase = .7f;
            ring.thickness = .04f; ring.share = f.nholes == 1 ? .8f : .46f;
            ring.brightness = fade * scene.scn[3] * 2.2f;
            disk(p, &f, &ring);
        }
        break;
    case BH_SC_BIRTH: case BH_SC_BIRTH_NS: {
        /* The timeline of bh_birth.h, drawn part by part (slots: bh_birth_frame). */
        int ns = cfg->scene == BH_SC_BIRTH_NS, own = hole > .05f ? 0 : -1, orders = own < 0 ? 1 : 2;
        if (!p->count[L_BIRTH] &&
            upload(p, L_BIRTH, ns ? bake_birth_neutron(cfg->seed, &p->count[L_BIRTH])
                                  : bake_birth_collapse(cfg->seed, &p->count[L_BIRTH]),
                   ns ? N_BIRTH_NEUTRON : N_BIRTH_COLLAPSE, 0)) goto fail;
        float flash = scene.tde2[0], shell = scene.tde[3], glow = scene.tde2[3], q = f.quality;
        float center[4] = {0, 0, 0, 1};
/* A leading part of each run, brighter by what was left out. */
        Frame solid = f; /* for the stellar surfaces, as in cloud_star */
        solid.grow = fminf(2.f, 1.f / sqrtf(q));
        const Frame *part = &f;
#define BIRTH_PART(first, cells, at, basis, turn, lens, gain, images) do { \
            int drawn_ = (int)((float)(cells) * q); \
            if (drawn_ > 0) cloud(p, part, L_BIRTH, first, drawn_, at, basis, turn, lens, distance, 4.f, \
                                  (gain) * (float)(cells) / (float)drawn_, images); \
        } while (0)
        if (scene.tde3[3] > 0.f && hole > .5f) {
            d.outer = fmaxf(scene.tde3[2], 3.6f); d.brightness = fade * scene.tde3[3] * .55f;
            d.share = .45f; /* the gas and the jets need the rest of the frame's cells */
            disk(p, &f, &d);
        }
        if (!ns) {
            float surface = scene.tde[1], shock = scene.tde[2];
            if (surface > 0.f && scene.tde[0] > 0.f) {
                center[3] = scene.tde[0];
                cloud_shell = 1.02f;
                part = &solid;
                BIRTH_PART(0, N_BIRTH_STAR, center, IDENTITY, .02f * t, -1,
                           fade * surface * (1.f - .8f * shock) * 12.f, 1);
                if (shock > 0.f)
                    BIRTH_PART(N_BIRTH_STAR, N_BIRTH_SHOCK, center, IDENTITY, .02f * t, -1,
                               fade * surface * shock * (.5f + 1.5f * shock) * (3.6f + 2.4f * flash), 1);
                cloud_shell = 0.f;
                part = &f;
            }
            if (shell > 0.f && glow > 0.f) {
                float young = expf(-scene.tde3[1] / 12.f);
                center[3] = shell;
                BIRTH_PART(N_BIRTH_STAR + N_BIRTH_SHOCK, N_BIRTH_GAS, center, IDENTITY, 0.f, own,
                           fade * glow * young * (1.f + 1.5f * flash) * 1.5f, orders);
                BIRTH_PART(N_BIRTH_STAR + N_BIRTH_SHOCK + N_BIRTH_GAS, N_BIRTH_GAS, center, IDENTITY, 0.f, own,
                           fade * fmaxf(glow, .05f) * (1.f - .7f * young) * 1.5f, orders);
            }
        } else {
            float ex = scene.holes[4] - scene.holes[0], ey = scene.holes[5] - scene.holes[1];
            float el = sqrtf(ex * ex + ey * ey), stretch = fmaxf(scene.tidal[0], 1.f) - 1.f;
            if (el > 1e-4f) { ex /= el; ey /= el; } else { ex = cosf(scene.tde3[0]); ey = sinf(scene.tde3[0]); }
            /* Tides draw each star out along the line between the two. */
            float pull[9] = {1.f + stretch * ex * ex, stretch * ex * ey, 0, stretch * ex * ey, 1.f + stretch * ey * ey, 0, 0, 0, 1};
            float size = fmaxf(shell / 3.f, 1.f), gone = scene.holes[3] <= 0.f;
            float fading = gone ? smooth(.02f, .35f, scene.tidal[1]) : 1.f;
            cloud_shell = 1.3f;
            part = &solid;
            for (int i = 0; i < 2; ++i)
                if (scene.holes[4 * i + 3] > 0.f)
                    BIRTH_PART(0, N_BIRTH_NS, scene.holes + 4 * i, pull, scene.scn[i], -1,
                               fade * (2.7f + 4.6f * scene.tidal[3]), 1);
            if (scene.tde[0] > 0.f && scene.tde[1] > 0.f) {
                /* The hypermassive remnant: one out-of-round star turning fast. */
                float a = scene.tde[0] / BIRTH_NS_SEEN, b = scene.tde[1] / BIRTH_NS_SEEN, c = cosf(4.f * t), s = sinf(4.f * t);
                float turn[9] = {a * c, a * s, 0, -b * s, b * c, 0, 0, 0, .85f * b};
                center[3] = 1.f;
                BIRTH_PART(0, (int)(.58f * N_BIRTH_NS), center, turn, 0.f, -1, fade * (3.2f + 5.5f * scene.tde[2]), 1);
            }
            cloud_shell = 0.f;
            part = &f;
            if (scene.tidal[2] > 0.f && fading > 0.f) {
                float reach = fminf(scene.tidal[2] / BIRTH_TAIL_TURNS, 1.f) * (float)BIRTH_TAIL_BANDS;
                int per = N_BIRTH_TAIL / BIRTH_TAIL_BANDS;
                center[3] = gone ? 1.9f * size
                                 : sqrtf(scene.holes[0] * scene.holes[0] + scene.holes[1] * scene.holes[1]) +
                                   scene.holes[3] * fmaxf(scene.tidal[0], 1.f) * .85f;
                /* The band the tail is growing into fades in. */
                for (int band = 0; band < BIRTH_TAIL_BANDS && (float)band < reach; ++band)
                    BIRTH_PART(N_BIRTH_NS + band * per, per, center, IDENTITY, scene.tde3[0], own,
                               fade * fading * 1.5f * fminf(reach - (float)band, 1.f), orders);
            }
            if (shell > 0.f && glow > 0.f) {
                float k = scene.scn[3];
                center[3] = shell;
                BIRTH_PART(N_BIRTH_NS + N_BIRTH_TAIL, N_BIRTH_GAS, center, IDENTITY, 0.f, own,
                           fade * fmaxf(glow, .05f) * (.55f + .7f * k) * 1.8f, orders);
                BIRTH_PART(N_BIRTH_NS + N_BIRTH_TAIL + N_BIRTH_GAS, N_BIRTH_GAS, center, IDENTITY, 0.f, own,
                           fade * glow * (1.7f - 1.45f * k) * (1.f + flash) * 1.1f, orders);
            }
        }
#undef BIRTH_PART
        if (scene.tde2[1] > 0.f && hole > .5f)
            jets(p, &f, cfg, .5f * scene.tde2[1] * fade, fmaxf(2.f * scene.tde2[2], 6.f), .4f, BHJ_PLAIN);
        break;
    }
    case BH_SC_TDE: {
        d.outer = fmaxf(scene.tde3[2], 3.6f); d.brightness = fade * scene.tde3[3] * .55f;
        disk(p, &f, &d);
        /* A direct capture has a single intact star until horizon crossing.
         * The Kepler debris shader would send half of it out again. */
        if (cfg->tidal_strength > 0. && cfg->tidal_regime == BH_TIDAL_CAPTURE) {
            if (scene.tde[3] > 0.f) {
                if (!p->count[L_COMPANION] &&
                    upload(p, L_COMPANION, bake_companion(cfg->seed, 5800.f, &p->count[L_COMPANION]),
                           N_COMPANION, 0)) goto fail;
                cloud_star(p, &f, scene.tde, 0.f, distance, fade);
            }
            break;
        }
        if (!p->count[L_TDE] && upload(p, L_TDE, bake_tde(cfg->seed, &p->count[L_TDE]), N_TDE, N_TDE / 2 + 1)) goto fail;
        int n = (int)((float)p->count[L_TDE] * f.quality);
        float rp = scene.tde2[1] > 0.f ? scene.tde2[1] : 5.5f;
        int trails = n / 2;
        for (int pass = 0; pass < 2; ++pass) {
            int program = pass ? P_TDE : P_TDE_STREAK, first = pass ? trails : 0, count = pass ? n - trails : trails;
            begin(p, program, &f, (pass ? .52f : .07f) * f.exposure * (float)N_TDE / (float)n);
            if (!pass) { glUniform1f(U(program, "u_streak"), .22f); p->lines = 1; }
            glUniform4f(U(program, "u_tde"), scene.tde2[0], rp, scene.tde2[2], scene.tde2[3] < 0.f ? -1.f : 1.f);
            glUniform4f(U(program, "u_tde2"), .72f * rp * rp * rp, .62f, .45f, .16f);
            glUniform4f(U(program, "u_tde3"), scene.tde3[1], 1.f, fade, 0.f);
            points(p, L_TDE, first, count);
            glUniform1i(U(program, "u_order"), 1);
            points(p, L_TDE, first, count / 2);
        }
        p->lines = 0;
        break;
    }
    case BH_SC_GALAXY: {
        d.brightness = fade * smooth(900.f, 60.f, distance);
        if (d.brightness > 0.f) disk(p, &f, &d);
        if (look->wind > 0.f) wind(p, &f, cfg, fade * look->wind, look->wind_speed);
        p->galaxy.scale = 0.f;
        if (look->galaxy_off) break;
        double period = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[BH_SC_GALAXY];
        int shape = look->galaxy_type < 0 || look->galaxy_type >= BVP_GALAXY_SHAPES ? 0 : look->galaxy_type;
        int host = look->galaxy_host < 0 || look->galaxy_host > 5 ? 0 : look->galaxy_host;
        long key = ((long)floor(time / period) * 32 + shape) * 8 + host;
        if (more_galaxy(p, cfg->seed + (uint32_t)(key / 256) * 7919u, shape, host, &scene, key, look->whole)) goto fail;
        galaxy_geometry(&p->galaxy, shape, &scene);
        p->galaxy.pitch = atanf(p->galaxy.pitch);
        /* The galaxy's plane, tipped from the nuclear disk's and from the
         * line of sight. */
        float a = GALAXY_SHAPES[shape].tilt;
        float ca = cosf(world_tilt - a), sa = sinf(world_tilt - a), cz = cosf(world_azimuth), sz = sinf(world_azimuth);
        /* normal = the camera direction turned by a toward the pole */
        float normal[3] = {sa * cz, sa * sz, ca};
        float ax[3] = {-sz, cz, 0.f};
        float ay[3] = {normal[1] * ax[2] - normal[2] * ax[1], normal[2] * ax[0] - normal[0] * ax[2],
                       normal[0] * ax[1] - normal[1] * ax[0]};
        float basis[9] = {ax[0], ax[1], ax[2], ay[0], ay[1], ay[2], normal[0], normal[1], normal[2]};
        float origin[4] = {0, 0, 0, 1}; /* where the galaxy's center is */
        int body = (int)((float)N_GALAXY_BODY * f.quality), cluster = (int)((float)N_GALAXY_CLUSTER * f.quality);
        if (body > p->galaxy_body) body = p->galaxy_body;
        if (body > p->galaxy_shown) body = p->galaxy_shown;
        if (cluster > p->galaxy_cluster) cluster = p->galaxy_cluster;
        float wide = 1.f - scene.zoom[2];
        /* True size: the galaxy has its own camera distance (the drawn disk,
         * 4.2 h out, is 100,000 light-years across) and no hole bends it
         * from there. */
        Frame own = f;
        float reference = distance, shine = fade;
        if (cfg->gal_true && distance > 0.f) {
            /* This engine's galaxy ends 4.2 scale lengths out (8.4 across), unlike
             * the ray shader's (9.4): both stand for 100,000 light-years. */
            float h_model = scene.gal[2] * .85f;
            float eye = (float)(bhts_galaxy_distance(cfg->dive, bhts_view_at(cfg->dive, time, cfg->cycle), cfg->gal_focal > 0. ? cfg->gal_focal : 1. / .72,
                                                    8.4 * h_model) / distance);
            for (int i = 0; i < 3; ++i) own.position[i] *= eye;
            own.nholes = 0;
            own.holes[3] = 0.f;
            reference = distance * eye;
            shine *= scene.zoom[3];
            double unit = 8.4 * h_model / cfg->dive->disk_m;
            for (int i = 0; i < 3; ++i)
                origin[i] = (float)(unit * (cfg->dive->center_u * ax[i] + cfg->dive->center_v * ay[i]));
            p->galaxy_k = cosf(a);
            p->galaxy_lean = sinf(a);
        }
        if (!(shine > .001f)) break;
        cloud(p, &own, L_GALAXY, p->galaxy_cluster, body, origin, basis, .01f * t, -1, 26000.f, 3.f,
              shine * .8f * (.22f + .78f * wide) * (float)N_GALAXY_BODY / (float)(body > 0 ? body : 1), 1);
        cloud(p, &own, L_GALAXY, 0, cluster, origin, basis, 0.f, 0, reference, 14.f,
              shine * 1.3f * (float)N_GALAXY_CLUSTER / (float)(cluster > 0 ? cluster : 1), 1);
        break;
    }
    case BH_SC_XRAY: case BH_SC_JETS: case BH_SC_WINDS:
        if (binaries_draw(p, &f, cfg, look, &binaries, &d, w, h)) goto fail;
        break;
    default:
        if (look->companion > 0.f && !(skip & 8)) {
            if (xrb_draw(p, &f, cfg, look, &d, spin, t, distance, w, h)) goto fail;
        } else {
            stellar_disk(&d, look);
            disk(p, &f, &d);
        }
        /* a jet of the record without a star beside it (a galaxy nucleus) is drawn brighter */
        if (look->jet > 0.f && cfg->scene == BH_SC_SINGLE && (look->companion > 0.f || look->own_jet))
        {
            /* lengths are fixed in the scene, by class: see bh_jet_class.h */
            float power = (look->companion > 0.f ? .35f : .8f) * look->jet;
            switch (look->jet_class) {
            case BHJ_STELLAR:
                jets(p, &f, cfg, power, bh_jet_length(BHJ_STELLAR), .24f, BHJ_STELLAR);
                break;
            case BHJ_RADIO:
                jets(p, &f, cfg, 1.1f * power, bh_jet_length(BHJ_RADIO), .9f, BHJ_RADIO);
                break;
            case BHJ_QUASAR:
                jets(p, &f, cfg, 1.1f * power, bh_jet_length(BHJ_QUASAR), 1.f, BHJ_QUASAR);
                break;
            case BHJ_ACTIVE:
                jets(p, &f, cfg, .9f * power, bh_jet_length(BHJ_ACTIVE), .75f, BHJ_ACTIVE);
                break;
            default:
                jets(p, &f, cfg, power, bh_jet_length(BHJ_PLAIN), .45f, BHJ_PLAIN);
            }
        }
        break;
    }

    if (p->broken) goto fail;
    /* Glow: a smaller copy blurred twice, the second pass wider. */
    glDisable(GL_BLEND);
    float bx = 1.f / (float)p->bloom_width, by = 1.f / (float)p->bloom_height;
    float bloom_gain = .38f * (look->bloom < 0.f ? 1.f : look->bloom);
    /* A field of stars alone glows into grey blotches at quarter size. */
    if (dry) bloom_gain = 0.f;
    glViewport(0, 0, p->bloom_width, p->bloom_height);
    glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[0]);
#ifdef BHM_OPTIONS_H
    bhm_cell_size(w, h, p->bloom_width, p->bloom_height);
    if (!p->half_float && bhm_option(BHM_BLEND)) bhm_used(BHM_BLEND);
    if (bloom_gain > 0.f && p->bloom_width < out_w / 4) bhm_used(BHM_GLOW);
#endif
    if (bloom_gain > 0.f) {
        screen(p, P_DOWN, p->color, .25f * bx * (float)w / (float)p->buffer_width, .25f * by * (float)h / (float)p->buffer_height);
    } else {
        /* No glow: the composite still samples this target, so it must be black. */
        static const GLfloat black[4] = {0.f, 0.f, 0.f, 1.f};
        glClearBufferfv(GL_COLOR, 0, black);
    }
    /* Keep the blur radius in output pixels when the glow is coarser. */
    if (p->bloom_width < out_w / 4) {
        bx = 1.f / (float)(out_w / 4);
        by = 1.f / (float)(out_h / 4);
    }
    for (int pass = 0; bloom_gain > 0.f && pass < 2; ++pass) {
        float reach = pass ? 2.f : 1.f;
        glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[1]);
        screen(p, P_BLUR, p->bloom_color[0], bx * reach, 0.f);
        glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[0]);
        screen(p, P_BLUR, p->bloom_color[1], 0.f, by * reach);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glViewport(p->at_x, p->at_y, out_w, out_h);
    glUseProgram(p->post[2]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, p->bloom_color[0]);
    glUniform1i(U(P_COMPOSITE, "u_bloom"), 1);
    glUniform4f(U(P_COMPOSITE, "u_tone"), 1.f, bloom_gain,
                p->half_float ? 1.f : 4.f, bursts ? p->bursts.wash : 0.f);
    screen(p, P_COMPOSITE, p->color, 0.f, 0.f);

    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    if (glGetError() == GL_NO_ERROR) return 0;

fail:
    p->failed = 1;
    end_bake(&p->disk_bake);
    end_bake(&p->galaxy_bake);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glUseProgram(0);
    while (glGetError() != GL_NO_ERROR) {}
    fprintf(stderr, "[diag] blackhole voxel: fine-cell renderer cannot draw\n");
    return -1;
}

void bvp_free(BhVoxelPoints *p)
{
    compact_free(p->compact);
    binaries_free(p);
    bvb_free(&p->bursts);
    for (int i = 0; i < BVP_PROGRAMS; ++i) if (p->program[i]) glDeleteProgram(p->program[i]);
    for (int i = 0; i < 5; ++i) if (p->post[i]) glDeleteProgram(p->post[i]);
    if (p->lens_fbo) glDeleteFramebuffers(1, &p->lens_fbo);
    if (p->lens_color) glDeleteTextures(1, &p->lens_color);
    for (int i = 0; i < BVP_LAYERS; ++i) {
        if (p->vao[i]) glDeleteVertexArrays(1, &p->vao[i]);
        if (p->vbo[i]) glDeleteBuffers(1, &p->vbo[i]);
        if (p->line_vbo[i]) glDeleteBuffers(1, &p->line_vbo[i]);
    }
    if (p->empty_vao) glDeleteVertexArrays(1, &p->empty_vao);
    GLuint textures[] = {p->lens, p->deflection, p->ramp, p->color, p->bloom_color[0], p->bloom_color[1]};
    for (unsigned i = 0; i < sizeof textures / sizeof *textures; ++i)
        if (textures[i]) glDeleteTextures(1, &textures[i]);
    GLuint buffers[] = {p->fbo, p->bloom_fbo[0], p->bloom_fbo[1]};
    for (unsigned i = 0; i < 3; ++i) if (buffers[i]) glDeleteFramebuffers(1, &buffers[i]);
    end_bake(&p->disk_bake);
    end_bake(&p->galaxy_bake);
    memset(p, 0, sizeof *p);
}
