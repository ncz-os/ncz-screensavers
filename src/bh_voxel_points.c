/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_voxel_points.h"
#include "ncz_gl.h"
#include "blackhole_thermal.h"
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
enum { L_DISK, L_STARS, L_JET, L_TDE, L_GALAXY, L_COMPANION, L_STREAM, L_SPARE };
enum {
    N_DISK = 440000, N_STARS = 52000, N_JET = 110000, N_TDE = 300000,
    N_GALAXY_BODY = 420000, N_GALAXY_CLUSTER = 110000,
    N_COMPANION = 60000, N_STREAM = 26000, DISK_GENERATIONS = 4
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

static float *bake_stars(uint32_t seed, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_STARS);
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
        put(v, i, d[0], d[1], d[2], flux, rgb[0], rgb[1], rgb[2], flux > 1.6f ? 1.9f : 1.1f);
    }
    *count = N_STARS;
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

/* A star as a filled ball of cells (its projection is limb darkened), with a
 * granulated surface, in units of its own radius. */
static float *bake_companion(uint32_t seed, float kelvin, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_COMPANION);
    if (!v) return NULL;
    Rng r = {seed * 1274126177u + 3u};
    float rgb[3];
    kelvin_rgb(kelvin > 0.f ? kelvin : 9000.f, rgb);
    for (int i = 0; i < N_COMPANION; ++i) {
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z);
        float halo = rnd(&r) < .18f;
        float radius = halo ? 1.f + .5f * powf(rnd(&r), 2.f) : powf(rnd(&r), .3333f);
        float x = s * cosf(a), y = s * sinf(a);
        float cell = noise3(x * 7.f, y * 7.f, z * 7.f, seed ^ 0x33u);
        float flux = halo ? .16f * (1.5f - radius) * 2.f : (.4f + .8f * cell) * (1.7f - radius);
        put(v, i, radius * x, radius * y, radius * z, rnd(&r),
            rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, 1.2f + .8f * rnd(&r));
    }
    *count = N_COMPANION;
    return v;
}

/* Gas pulled from the companion: a narrow stream that leads the star and
 * joins the outer disk, in units of the orbital separation, star on +x. */
static float *bake_stream(uint32_t seed, float kelvin, float reach, int *count)
{
    float *v = malloc(sizeof(float) * 8 * N_STREAM);
    if (!v) return NULL;
    Rng r = {seed * 2654435761u + 13u};
    float star[3], hot[3] = {1.f, .86f, .7f};
    kelvin_rgb(kelvin > 0.f ? kelvin : 9000.f, star);
    for (int i = 0; i < N_STREAM; ++i) {
        float s = powf(rnd(&r), .8f);
        float radius = .72f + (reach - .72f) * s, angle = 1.35f * powf(s, 1.4f);
        float width = .012f + .03f * s;
        float x = radius * cosf(angle) + width * gauss(&r), y = radius * sinf(angle) + width * gauss(&r);
        float flux = (.35f + .5f * s) * (.5f + rnd(&r));
        put(v, i, x, y, .6f * width * gauss(&r), rnd(&r),
            flux * (star[0] + (hot[0] - star[0]) * s), flux * (star[1] + (hot[1] - star[1]) * s),
            flux * (star[2] + (hot[2] - star[2]) * s), 1.f + .6f * rnd(&r));
    }
    *count = N_STREAM;
    return v;
}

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

static int bake_galaxy(struct BhVoxelBake *b, uint32_t seed, int type, int host, const BhSceneFrame *f, int want)
{
    if (type < 0 || type >= BVP_GALAXY_SHAPES) type = 0;
    const GalaxyShape *g = &GALAXY_SHAPES[type];
    float *v = b->cells;
    Rng r = b->r;
    if (want > b->most - b->n) want = b->most - b->n;
    float h = f->gal[2] > 0.f ? f->gal[2] * .85f : 2400.f, reach = 4.2f * h;
    float phase = f->gal[3], pitch = g->pitch * (.85f + .5f * f->gal2[3]);
    int arms = g->arms == 2 && f->gal[0] > 2.5f ? (int)f->gal[0] + 1 : g->arms;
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
        /* kipthorne and the default */
        {{.20f, .035f, .004f}, {.62f, .17f, .02f}, {1.f, .46f, .11f}, {1.f, .80f, .52f}, {1.f, .97f, .93f}},
        /* singularity */
        {{.08f, .08f, .09f}, {.26f, .26f, .28f}, {.56f, .56f, .58f}, {.86f, .86f, .88f}, {1.f, 1.f, 1.f}},
        /* cygnus: magenta into cyan */
        {{.10f, .01f, .12f}, {.45f, .03f, .30f}, {.75f, .04f, .36f}, {.35f, .45f, .80f}, {.55f, .95f, 1.f}},
        /* ember */
        {{.16f, .01f, .002f}, {.55f, .06f, .01f}, {1.f, .28f, .03f}, {1.f, .62f, .16f}, {1.f, .92f, .6f}},
        /* frost */
        {{.02f, .05f, .16f}, {.08f, .20f, .46f}, {.26f, .52f, .86f}, {.66f, .84f, 1.f}, {.95f, .98f, 1.f}},
        /* synthwave */
        {{.10f, .01f, .22f}, {.42f, .03f, .52f}, {.95f, .10f, .55f}, {1.f, .52f, .28f}, {1.f, .93f, .62f}},
        /* slingshot / whitehole: blue-hot */
        {{.01f, .04f, .18f}, {.04f, .20f, .52f}, {.14f, .52f, .90f}, {.60f, .86f, 1.f}, {.96f, .99f, 1.f}},
        /* psychedelic */
        {{.42f, .02f, .02f}, {.62f, .52f, .02f}, {.04f, .62f, .30f}, {.10f, .40f, .95f}, {.92f, .55f, 1.f}},
    };
    int pick = palette == 3 ? 1 : palette == 9 ? 2 : palette == 10 ? 3 : palette == 11 ? 4 :
               palette == 8 ? 5 : palette == 4 || palette == 5 ? 6 : palette == 7 ? 7 : 0;
    memcpy(stop, table[pick], sizeof table[pick]);
}

static unsigned bake_ramp(const BhVoxelLook *look)
{
    enum { N = 64 };
    float texel[N * 4], stop[5][3];
    if (look->palette == 2) { /* thermal: blackbody colors, 2600 K to 16000 K */
        for (int i = 0; i < 5; ++i) kelvin_rgb(2600.f * powf(16000.f / 2600.f, i / 4.f), stop[i]);
        for (int i = 0; i < 5; ++i) for (int k = 0; k < 3; ++k) stop[i][k] *= .25f + .75f * i / 4.f;
    } else if (look->has_ramp) {
        for (int i = 0; i < 5; ++i) for (int k = 0; k < 3; ++k) stop[i][k] = powf(look->ramp[i][k], 2.2f);
    } else palette_stops(look->palette, stop);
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
" vec3 e=dir-cb*hd;float el=length(e);if(el<1e-6)return dir;e/=el;\n"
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
"   if(el<1e-5){e=normalize(cross(ch,vec3(.31,.2,.93)));el=1e-5;}else e/=el;\n"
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
" if(u_streak>0.){\n" /* a line end: let the clipper cut it at the eye plane */
"  gl_Position=vec4(q.x*u_proj.x+u_proj.z*q.z,q.y*u_proj.y+u_proj.w*q.z,0.,q.z);\n"
"  gl_PointSize=1.;v_color=vec4(rgb*(u_gain*u_px),1.);return;}\n"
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
"void main(){\n"
" float u=a_p0.x,r=mix(u_disk.x,u_disk.y,u);\n"
" float om=u_disk3.x*u_disk.z*sqrt(.5/(r*r*r))/u_center.w;\n"
" float ph=fract(u_time/u_disk2.x+a_p1.y),env=sin(PI*ph);env*=env;\n"
" float phi=a_p0.y+u_disk3.y+om*(ph-.3)*u_disk2.x-float(gl_VertexID&1)*u_streak*u_disk3.x*(.5+a_p0.w)*min(1.,7./r);\n"
" float h=u_disk2.y*r*(.5+u);\n"
" float c=cos(phi),s=sin(phi);\n"
" vec3 P=u_center.xyz+u_basis*(vec3(r*c,r*s,a_p0.z*h)*u_center.w);\n"
" vec3 vh=u_basis*vec3(-s,c,0.)*u_disk3.x;\n"
" int own=int(u_disk2.z);\n"
" vec3 dir,k;float mu;\n"
" if(env<.002||r<u_disk3.w||!image(P,own,dir,k,mu)){hide();return;}\n"
" float beta=min(sqrt(.5/max(r-1.,.45)),.72);\n"
" float g=(own>=0?sqrt(max(1.-1./r,.03)):1.)*sqrt(1.-beta*beta)/(1.-beta*dot(vh,k));\n"
" float x=pow(u_disk2.w/r,.75);\n"
" float lum=a_p1.x*env*mu*pow(g,3.*u_beam)*u_disk.w*(.11+1.5*pow(x,2.6));\n"
" vec3 col=ramp(x*mix(1.,g,u_disk3.z)+.07*a_p1.z);\n"
" emit(dir,col*lum,a_p1.w*(1.+.8*u));}\n";

static const char VS_STAR[] =
/* A source at infinity: solve theta - deflection(b(theta)) = beta by Newton
 * from the thin-lens root (the function is increasing and concave, so the
 * iteration approaches from below). side -1 is the image on the far side. */
"uniform float u_cap;\n" /* the brightest star */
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
"  vec3 e=s-cb*hd;float el=length(e);if(el<1e-6)continue;e/=el;\n"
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
" emit(s,a_p1.rgb*min(a_p0.w,u_cap)*mu,a_p1.w);}\n";

static const char VS_JET[] =
"uniform vec4 u_center;\n"
"uniform mat3 u_basis;\n"
"uniform vec4 u_jet;\n"   /* length, base height, base width, flow speed (r_s/s) */
"uniform vec4 u_jet2;\n"  /* strength, flow speed / c, beaming exponent, own hole */
"void main(){\n"
" float s=fract(a_p0.x+u_time*u_jet.w/u_jet.x*(.75+.5*a_p0.w));\n"
" s=max(s-float(gl_VertexID&1)*u_streak*(.3+s),0.);\n"
" float z=u_jet.y+u_jet.x*s*s;\n"
" float R=u_jet.z*pow(z/u_jet.y,.56)*sqrt(a_p0.z);\n"
" float ang=a_p0.y+.9*log(z)-.6*u_time;\n"
" vec3 P=u_center.xyz+u_basis*(vec3(R*cos(ang),R*sin(ang),z*a_p1.y)*u_center.w);\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,int(u_jet2.w),dir,k,mu)){hide();return;}\n"
" vec3 vh=u_basis*vec3(0.,0.,a_p1.y);\n"
" float bf=u_jet2.y,dop=sqrt(1.-bf*bf)/(1.-bf*dot(vh,k));\n"
" float knot=.55+.45*sin(7.*log(z)-2.2*u_time+a_p1.z*.35);\n"
" float fade=smoothstep(0.,.02,s)*pow(1.-s,1.5)*(.25+1.4/(1.+.05*z));\n"
" float lum=a_p1.x*u_jet2.x*pow(dop,u_jet2.z)*knot*fade*mu*(1.6-a_p0.z);\n"
" vec3 col=mix(vec3(.82,.9,1.),vec3(.36,.55,1.),clamp(a_p0.z*.8+s*.5,0.,1.));\n"
" emit(dir,col*lum,a_p1.w);}\n";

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
" float r,f,turns=0.,sma;\n"
" if(ecc<1.){\n"
"  sma=rp/(1.-ecc);float n=sqrt(GM/(sma*sma*sma)),M=n*tau;\n"
"  float kk=floor(M/(2.*PI)+.5),Mw=M-2.*PI*kk;\n"
"  float E=abs(Mw)<.4?sign(Mw)*pow(6.*abs(Mw),1./3.):Mw+.85*ecc*sign(Mw);\n"
"  for(int i=0;i<8;i++)E=clamp(E-(E-ecc*sin(E)-Mw)/(1.-ecc*cos(E)+1e-4),-PI,PI);\n"
"  r=sma*(1.-ecc*cos(E));\n"
"  f=2.*atan(sqrt(1.+ecc)*sin(.5*E),sqrt(1.-ecc)*cos(.5*E))+2.*PI*kk;\n"
"  turns=M/(2.*PI);\n"
"  float advance=3.*PI/(rp*(1.+ecc));\n"
"  f+=advance*max(turns,0.);\n"
"  float c=smoothstep(.8,1.9,turns);\n"
"  if(c>0.){\n"
"   float rc=rp0*(1.5+1.5*a_p1.z),wc=sqrt(GM/(rc*rc*rc));\n"
"   float fc=2.*PI+advance+wc*(tau-2.*PI/n);\n"
"   f=mix(f,fc,c);r=mix(r,rc,c);}\n"
"  turns=c;\n"
" }else{\n"
"  sma=rp/(ecc-1.);float n=sqrt(GM/(sma*sma*sma)),M=n*tau;\n"
"  float H=abs(M)<1.?sign(M)*pow(6.*abs(M),1./3.):sign(M)*log(2.*abs(M)/ecc+1.8);\n"
"  for(int i=0;i<8;i++)H-=clamp((ecc*sinh(H)-H-M)/(ecc*cosh(H)-1.+1e-4),-1.,1.);\n"
"  r=sma*(ecc*cosh(H)-1.);\n"
"  f=2.*atan(sqrt((ecc+1.)/(ecc-1.))*tanh(.5*H));\n"
"  sma=-sma;\n"
" }\n"
" if(r<1.25){hide();return;}\n"
" float phi=u_tde.z+u_tde.w*f;\n"
" float zz=e.z*mix(u_tde2.w*rp0*(1.-.75*on),.05*r,turns);\n"
" r+=(a_p1.y-.5)*mix(.25+.02*max(tau,0.),.5,turns)*on;\n"
" vec3 P=u_holes[0].xyz+vec3(r*cos(phi),r*sin(phi),zz)*u_holes[0].w;\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,0,dir,k,mu)){hide();return;}\n"
" vec3 vh=vec3(-sin(phi),cos(phi),0.)*u_tde.w;\n"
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
"void main(){\n"
" vec3 lp=a_p0.xyz;float c=cos(u_cloud.x),s=sin(u_cloud.x);\n"
" lp.xy=vec2(c*lp.x-s*lp.y,s*lp.x+c*lp.y);\n"
" vec3 P=u_center.xyz+u_basis*(lp*u_center.w);\n"
" vec3 dir,k;float mu;\n"
" if(!image(P,int(u_cloud.y),dir,k,mu)){hide();return;}\n"
" float d=length(P-u_cam),g=min(u_cloud.z*u_cloud.z/(d*d),u_cloud.w);\n"
" emit(dir,a_p1.rgb*(g*mu),a_p1.w*clamp(sqrt(g),1.,3.));}\n";

static const char FS_POINT[] =
"#version 300 es\n"
"precision mediump float;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"void main(){vec2 p=gl_PointCoord*2.-1.;o=vec4(v_color.rgb*max(0.,1.-.55*dot(p,p)),1.);}\n";

static const char FS_LINE[] =
"#version 300 es\n"
"precision mediump float;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"void main(){if(v_color.a<.999)discard;o=v_color;}\n";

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
"uniform vec4 u_tone;\n" /* exposure, bloom, low-range scale, unused */
"in vec2 v_uv;out vec4 o;\n"
"void main(){\n"
" vec3 c=texture(u_source,min(v_uv*u_part.xy,u_part.zw)).rgb+texture(u_bloom,v_uv).rgb*u_tone.y;\n"
" c=1.-exp(-c*u_tone.x*u_tone.z);\n"
" c=pow(c,vec3(1./2.2));\n"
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
    if (!cells) return -1;
    if (pairs > count) pairs = count;
    p->pairs[layer] = 0;
    if (pairs > 0) {
        float *twice = malloc(sizeof(float) * 16 * (size_t)pairs);
        if (!twice) { free(cells); return -1; }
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
    if (attach(&p->fbo, &p->color, w, h, 1) || glGetError() != GL_NO_ERROR) {
        /* No float color buffers: eight bits, with the range folded down. */
        while (glGetError() != GL_NO_ERROR) {}
        p->half_float = 0;
        if (attach(&p->fbo, &p->color, w, h, 0)) return -1;
    }
    /* From the output size: the glow keeps its reach when the picture shrinks. */
    p->bloom_width = out_w / 4 > 1 ? out_w / 4 : 1;
    p->bloom_height = out_h / 4 > 1 ? out_h / 4 : 1;
    for (int i = 0; i < 2; ++i)
        if (attach(&p->bloom_fbo[i], &p->bloom_color[i], p->bloom_width, p->bloom_height, p->half_float))
            return -1;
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
        free(cells);
        if (!cells || !b->dots) return -1;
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
        glUniform4f(U(program, "u_disk2"), d->life, d->thickness, (float)d->own, d->reference);
        glUniform4f(U(program, "u_disk3"), d->spin, d->phase, d->shift, d->cutoff);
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

static void cloud(BhVoxelPoints *p, const Frame *f, int layer, int first, int count,
                  const float center[4], const float *basis, float spin, int own,
                  float reference, float cap, float gain, int orders)
{
    begin(p, P_CLOUD, f, gain * f->exposure);
    glUniform4fv(U(P_CLOUD, "u_center"), 1, center);
    glUniformMatrix3fv(U(P_CLOUD, "u_basis"), 1, GL_FALSE, basis ? basis : IDENTITY);
    glUniform4f(U(P_CLOUD, "u_cloud"), spin, (float)own, reference, cap);
    for (int order = 0; order < orders; ++order) {
        glUniform1i(U(P_CLOUD, "u_order"), order);
        points(p, layer, first, count);
    }
}

static void jets(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, float strength,
                 float length, float width)
{
    if (!p->count[L_JET] && upload(p, L_JET, bake_jet(cfg->seed, &p->count[L_JET]), N_JET, N_JET / 2 + 1)) return;
    int n = (int)((float)p->count[L_JET] * f->quality), streaks = n / 2;
    for (int pass = 0; pass < 2; ++pass) {
        int program = pass ? P_JET : P_JET_STREAK;
        begin(p, program, f, (pass ? 1.1f : .11f) * f->exposure * (float)N_JET / (float)(n > 0 ? n : 1));
        if (!pass) { glUniform1f(U(program, "u_streak"), .05f); p->lines = 1; }
        glUniform4f(U(program, "u_center"), f->holes[0], f->holes[1], f->holes[2], f->holes[3]);
        glUniformMatrix3fv(U(program, "u_basis"), 1, GL_FALSE, IDENTITY);
        glUniform4f(U(program, "u_jet"), length, 1.9f, width, 16.f);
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

static void stars(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, float gain, float cap)
{
    if (!p->count[L_STARS] && upload(p, L_STARS, bake_stars(cfg->seed, &p->count[L_STARS]), N_STARS, 0)) return;
    begin(p, P_STAR, f, gain * f->exposure);
    glUniform1f(U(P_STAR, "u_cap"), cap);
    int n = p->count[L_STARS];
    points(p, L_STARS, 0, n);
    for (int j = 0; j < f->nholes; ++j) {
        if (f->holes[4 * j + 3] <= 0.f) continue;
        glUniform1i(U(P_STAR, "u_order"), j + 1);
        points(p, L_STARS, 0, n);
    }
}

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
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

int bvp_filling(const BhVoxelPoints *p) { return p->disk_bake || p->galaxy_bake; }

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
    static const BhVoxelLook plain = {.palette = 1};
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
    if (p->ramp_palette != look->palette) {
        if (p->ramp) glDeleteTextures(1, &p->ramp);
        p->ramp = bake_ramp(look);
        p->ramp_palette = look->palette;
    }
    if (more_disk(p, cfg->seed, look->whole)) goto fail;

    BhSceneFrame scene;
    bh_scene_frame(cfg, time, &scene);
    Frame f = {.time = time, .nholes = 1,
               .disk_emission = 1.f - look->disk_dim,
               .beam = look->beaming < 0.f ? 1.f : look->beaming,
               .exposure = look->exposure > 0.f ? look->exposure : 1.f,
               .quality = look->quality > 0.f ? fminf(1.f, fmaxf(.1f, look->quality)) : 1.f};
    if (force) f.quality = fminf(1.f, fmaxf(.05f, (float)atof(force)));
    f.grow = fminf(1.6f, powf(f.quality, -.35f));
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
    float distance = 36.f, azimuth = .35f + .021f * t;
    switch (cfg->scene) {
    case BH_SC_QUASAR: distance = 46.f; if (tilt < 0.f) tilt = 1.385f + .06f * sinf(.043f * t); break;
    case BH_SC_BINARY: distance = 52.f; if (tilt < 0.f) tilt = 1.08f + .12f * sinf(.037f * t); break;
    case BH_SC_MERGER: distance = 50.f; if (tilt < 0.f) tilt = 1.02f + .10f * sinf(.05f * t); break;
    case BH_SC_THREE: distance = 46.f; if (tilt < 0.f) tilt = .82f + .12f * sinf(.031f * t); break;
    case BH_SC_TDE: distance = 54.f; if (tilt < 0.f) tilt = .95f + .08f * sinf(.045f * t); azimuth = .6f + .006f * t; break;
    case BH_SC_GALAXY: distance = scene.zoom[0]; if (tilt < 0.f) tilt = 1.30f; azimuth = .5f + .004f * t; break;
    default: if (tilt < 0.f) tilt = 1.37f + .07f * sinf(.047f * t); break;
    }
    camera(&f, distance, tilt, azimuth, w, h, jx, jy);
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
        if (z > 0.f && D > 1.05f) {
            float sine = fminf(2.598076f * sqrtf(1.f - 1.f / D) / D, .9999f);
            p->hole_at[0] = x / z * f.proj[0] * (float)w / (float)h;
            p->hole_at[1] = y / z * f.proj[1];
            p->hole_at[2] = f.proj[1] * sine / sqrtf(1.f - sine * sine);
            p->hole_at[3] = D;
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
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
    if (!(skip & 1)) stars(p, &f, cfg, cfg->scene == BH_SC_GALAXY ? .55f * scene.zoom[1] : dry ? 12.f : .55f, dry ? .3f : 4.f);

    float outer = look->disk_outer > 3.5f ? look->disk_outer + 2.f : 14.f;
    Disk d = {.center = {0, 0, 0, 1}, .inner = 3.f, .outer = outer, .rate = 7.6f, .brightness = fade,
              .life = 44.f, .thickness = .028f, .reference = 3.f, .spin = spin, .shift = .55f,
              .cutoff = 0.f, .streak = .16f, .own = 0};
    switch (cfg->scene) {
    case BH_SC_QUASAR:
        d.outer = fmaxf(outer, 44.f); d.life = 70.f; d.reference = 5.5f; d.brightness = 1.f;
        disk(p, &f, &d);
        if (look->jet > 0.f) jets(p, &f, cfg, 1.6f * look->jet, 170.f, .6f);
        if (look->wind > 0.f) wind(p, &f, cfg, look->wind, look->wind_speed);
        break;
    case BH_SC_BINARY: case BH_SC_MERGER: case BH_SC_THREE:
        for (int i = 0; i < f.nholes; ++i) {
            memcpy(d.center, f.holes + 4 * i, sizeof d.center);
            d.outer = fmaxf(scene.scn[0], 3.4f);
            d.own = i; d.phase = 2.1f * (float)i; d.life = 30.f;
            d.brightness = fade * (cfg->scene == BH_SC_THREE ? 1.f : scene.fx[2]) * .42f; d.streak = .22f;
            d.share = cfg->scene == BH_SC_THREE ? .3f : .27f;
            disk(p, &f, &d);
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
                cloud(p, &f, L_COMPANION, 0, p->count[L_COMPANION], scene.tde, IDENTITY,
                      0.f, 0, distance, 4.f, fade, 2);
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
        if (look->galaxy_off) break;
        double period = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[BH_SC_GALAXY];
        int shape = look->galaxy_type < 0 || look->galaxy_type >= BVP_GALAXY_SHAPES ? 0 : look->galaxy_type;
        int host = look->galaxy_host < 0 || look->galaxy_host > 5 ? 0 : look->galaxy_host;
        long key = ((long)floor(time / period) * 32 + shape) * 8 + host;
        if (more_galaxy(p, cfg->seed + (uint32_t)(key / 256) * 7919u, shape, host, &scene, key, look->whole)) goto fail;
        /* The galaxy's plane, tipped from the nuclear disk's and from the
         * line of sight. */
        float a = GALAXY_SHAPES[shape].tilt;
        float ca = cosf(tilt - a), sa = sinf(tilt - a), cz = cosf(azimuth), sz = sinf(azimuth);
        /* normal = the camera direction turned by a toward the pole */
        float normal[3] = {sa * cz, sa * sz, ca};
        float ax[3] = {-sz, cz, 0.f};
        float ay[3] = {normal[1] * ax[2] - normal[2] * ax[1], normal[2] * ax[0] - normal[0] * ax[2],
                       normal[0] * ax[1] - normal[1] * ax[0]};
        float basis[9] = {ax[0], ax[1], ax[2], ay[0], ay[1], ay[2], normal[0], normal[1], normal[2]};
        static const float origin[4] = {0, 0, 0, 1};
        int body = (int)((float)N_GALAXY_BODY * f.quality), cluster = (int)((float)N_GALAXY_CLUSTER * f.quality);
        if (body > p->galaxy_body) body = p->galaxy_body;
        if (body > p->galaxy_shown) body = p->galaxy_shown;
        if (cluster > p->galaxy_cluster) cluster = p->galaxy_cluster;
        float wide = 1.f - scene.zoom[2];
        cloud(p, &f, L_GALAXY, p->galaxy_cluster, body, origin, basis, .01f * t, -1, 26000.f, 3.f,
              fade * .8f * (.22f + .78f * wide) * (float)N_GALAXY_BODY / (float)(body > 0 ? body : 1), 1);
        cloud(p, &f, L_GALAXY, 0, cluster, origin, basis, 0.f, 0, distance, 14.f,
              fade * 1.3f * (float)N_GALAXY_CLUSTER / (float)(cluster > 0 ? cluster : 1), 1);
        break;
    }
    default:
        disk(p, &f, &d);
        if (look->companion > 0.f && !(skip & 8)) {
            float size = look->companion_size > 0.f ? look->companion_size : 1.f;
            float radius = 2.6f * size, separation = outer + radius + 4.5f;
            if (!p->count[L_COMPANION]) {
                upload(p, L_COMPANION, bake_companion(cfg->seed, look->companion_kelvin, &p->count[L_COMPANION]), N_COMPANION, 0);
                upload(p, L_STREAM, bake_stream(cfg->seed, look->companion_kelvin, (outer - 1.f) / separation,
                                                &p->count[L_STREAM]), N_STREAM, 0);
            }
            float angle = spin * .045f * t + 1.9f;
            float star[4] = {separation * cosf(angle), separation * sinf(angle), 0.f, radius};
            static const float origin[4] = {0, 0, 0, 1};
            float orbit[4] = {0, 0, 0, separation};
            (void)origin;
            float stream_basis[9] = {1, 0, 0, 0, spin, 0, 0, 0, 1};
            cloud(p, &f, L_COMPANION, 0, p->count[L_COMPANION], star, IDENTITY, .02f * t, 0,
                  distance, 4.f, look->companion * 1.1f, 2);
            cloud(p, &f, L_STREAM, 0, p->count[L_STREAM], orbit, stream_basis, spin * angle, 0,
                  distance, 4.f, look->companion * .9f, 2);
        }
        if (look->jet > 0.f && cfg->scene == BH_SC_SINGLE && look->companion > 0.f)
            jets(p, &f, cfg, .35f * look->jet, 60.f, .45f);
        break;
    }

    if (p->broken) goto fail;
    /* Glow: a quarter-size copy blurred twice, the second pass wider. */
    glDisable(GL_BLEND);
    float bx = 1.f / (float)p->bloom_width, by = 1.f / (float)p->bloom_height;
    glViewport(0, 0, p->bloom_width, p->bloom_height);
    glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[0]);
    screen(p, P_DOWN, p->color, .25f * bx * (float)w / (float)p->buffer_width, .25f * by * (float)h / (float)p->buffer_height);
    for (int pass = 0; pass < 2; ++pass) {
        float reach = pass ? 2.f : 1.f;
        glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[1]);
        screen(p, P_BLUR, p->bloom_color[0], bx * reach, 0.f);
        glBindFramebuffer(GL_FRAMEBUFFER, p->bloom_fbo[0]);
        screen(p, P_BLUR, p->bloom_color[1], 0.f, by * reach);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glViewport(0, 0, out_w, out_h);
    glUseProgram(p->post[2]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, p->bloom_color[0]);
    glUniform1i(U(P_COMPOSITE, "u_bloom"), 1);
    glUniform4f(U(P_COMPOSITE, "u_tone"), 1.f, .38f * (look->bloom < 0.f ? 1.f : look->bloom),
                p->half_float ? 1.f : 4.f, 0.f);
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
    for (int i = 0; i < BVP_PROGRAMS; ++i) if (p->program[i]) glDeleteProgram(p->program[i]);
    for (int i = 0; i < 3; ++i) if (p->post[i]) glDeleteProgram(p->post[i]);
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
