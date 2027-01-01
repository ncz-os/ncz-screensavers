/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L /* clock_gettime under -std=c11 */
#include "bh_voxel_bursts.h"
#include "bh_jet_knots.h"
#include "ncz_gl.h"
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

enum { L_GAS, L_DISK, L_STREAM, L_WAKE };
enum { P_GAS, P_DISK, P_STREAM, P_WAKE, P_VOLUME, P_PASTE, P_STAR, P_WHITE };
enum { N_REMNANT = 460000, N_EJECTA = 380000, N_DISK = 150000, N_STREAM = 46000, N_WAKE = 60000 };
enum { VOL = 128, NOISE = 64 };
#define VOL_REACH 1.6f /* the volume holds coordinates up to this */

/* ---- noise and bakes ---------------------------------------------------- */

static uint32_t mix32(uint32_t h) {
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h;
}
static float lattice(int x, int y, int z, uint32_t seed) {
    return (float)(mix32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u ^
                         seed * 2654435761u) >> 8) * (1.f / 16777216.f);
}
/* Value noise 0..1 with its gradient. wrap > 0 makes it periodic. */
static float noise_grad(const float p[3], uint32_t seed, int wrap, float g[3]) {
    int i[3], j[3];
    float t[3], d[3];
    for (int k = 0; k < 3; k++) {
        float f = floorf(p[k]), x = p[k] - f;
        i[k] = (int)f; j[k] = i[k] + 1;
        if (wrap > 0) { i[k] = ((i[k] % wrap) + wrap) % wrap; j[k] = (i[k] + 1) % wrap; }
        t[k] = x * x * x * (x * (x * 6.f - 15.f) + 10.f);
        d[k] = 30.f * x * x * (x * (x - 2.f) + 1.f);
    }
    float a = lattice(i[0], i[1], i[2], seed), b = lattice(j[0], i[1], i[2], seed);
    float c = lattice(i[0], j[1], i[2], seed), e = lattice(j[0], j[1], i[2], seed);
    float f = lattice(i[0], i[1], j[2], seed), h = lattice(j[0], i[1], j[2], seed);
    float k = lattice(i[0], j[1], j[2], seed), l = lattice(j[0], j[1], j[2], seed);
    float k1 = b - a, k2 = c - a, k3 = f - a, k4 = a - b - c + e, k5 = a - c - f + k, k6 = a - b - f + h,
          k7 = -a + b + c - e + f - h - k + l;
    if (g) {
        g[0] = d[0] * (k1 + k4 * t[1] + k6 * t[2] + k7 * t[1] * t[2]);
        g[1] = d[1] * (k2 + k5 * t[2] + k4 * t[0] + k7 * t[2] * t[0]);
        g[2] = d[2] * (k3 + k6 * t[0] + k5 * t[1] + k7 * t[0] * t[1]);
    }
    return a + k1 * t[0] + k2 * t[1] + k3 * t[2] + k4 * t[0] * t[1] + k5 * t[1] * t[2] + k6 * t[2] * t[0] +
           k7 * t[0] * t[1] * t[2];
}
static float noise_at(const float p[3], float scale, uint32_t seed) {
    float q[3] = {p[0] * scale + 37.1f, p[1] * scale + 11.7f, p[2] * scale + 53.3f};
    return noise_grad(q, seed, 0, NULL);
}
static float fbm(const float p[3], float scale, uint32_t seed, int octaves) {
    float s = 0.f, a = .5f, n = 0.f;
    for (int i = 0; i < octaves; i++) {
        s += a * noise_at(p, scale, seed + (uint32_t)i * 17u); n += a;
        a *= .55f; scale *= 2.07f;
    }
    return s / n;
}
/* Moves a point down the slope of the noise, like gas gathering under its own
 * flow (the Zel'dovich approximation): an even spread turns into sheets,
 * filaments and knots. */
static void gather(float p[3], float scale, float amount, uint32_t seed) {
    float q[3] = {p[0] * scale + 5.3f, p[1] * scale + 91.7f, p[2] * scale + 23.9f}, g[3];
    noise_grad(q, seed, 0, g);
    for (int k = 0; k < 3; k++) p[k] += amount / scale * g[k];
}

/* Pulls a point onto a crumpled sheet, the middle level of a noise field. Where
 * two such sheets cross, or one cuts a shell, the points draw a thread.
 * hold 1 = onto the sheet, 0 = left where it is. */
static void thread(float p[3], float scale, float hold, uint32_t seed) {
    static const float weight[3] = {1.f, .42f, .17f}, finer[3] = {1.f, 2.3f, 5.1f};
    float goal[3] = {p[0], p[1], p[2]};
    for (int step = 0; step < 3; step++) {
        float v = 0.f, g[3] = {0.f, 0.f, 0.f};
        for (int o = 0; o < 3; o++) {
            float s = scale * finer[o], q[3] = {goal[0] * s + 13.1f, goal[1] * s + 47.9f, goal[2] * s + 71.3f}, e[3];
            v += weight[o] * (noise_grad(q, seed + (uint32_t)o * 5u, 0, e) - .5f);
            for (int k = 0; k < 3; k++) g[k] += weight[o] * s * e[k];
        }
        float n = g[0] * g[0] + g[1] * g[1] + g[2] * g[2], move = v / fmaxf(n, .5f * scale * scale);
        for (int k = 0; k < 3; k++) goal[k] -= move * g[k];
    }
    for (int k = 0; k < 3; k++) p[k] += hold * (goal[k] - p[k]);
}

/* Two crumpled sheets at once: what is left is the curve where they cross. */
static void strand(float p[3], float scale, float hold, uint32_t seed) {
    float q[3] = {p[0], p[1], p[2]};
    for (int i = 0; i < 3; i++) { thread(q, scale, 1.f, seed); thread(q, scale * .8f, 1.f, seed + 101u); }
    for (int k = 0; k < 3; k++) p[k] += hold * (q[k] - p[k]);
}

typedef struct { uint32_t s; } Rng;
static float rnd(Rng *r) {
    r->s ^= r->s << 13; r->s ^= r->s >> 17; r->s ^= r->s << 5;
    return (float)(r->s >> 8) * (1.f / 16777216.f);
}
static float gauss(Rng *r) { return (rnd(r) + rnd(r) + rnd(r) + rnd(r) - 2.f) * 1.7320508f; }
static Rng rng(uint32_t seed, uint32_t what) {
    Rng r = {mix32(seed * 2654435761u + what * 40503u) | 1u};
    return r;
}
static float step3(float a, float b, float x) {
    float t = (x - a) / (b - a);
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    return t * t * (3.f - 2.f * t);
}
static void sphere(Rng *r, float d[3]) {
    float z = 2.f * rnd(r) - 1.f, a = 6.2831853f * rnd(r), s = sqrtf(fmaxf(0.f, 1.f - z * z));
    d[0] = s * cosf(a); d[1] = s * sinf(a); d[2] = z;
}
static float length3(const float v[3]) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void unit3(float v[3]) {
    float n = length3(v);
    if (n > 1e-9f) for (int k = 0; k < 3; k++) v[k] /= n;
}
static void cell(float *out, int i, const float p[3], float size, const float c[3], float light, float phase) {
    float *v = out + 8 * i;
    v[0] = p[0]; v[1] = p[1]; v[2] = p[2]; v[3] = size;
    v[4] = c[0] * light; v[5] = c[1] * light; v[6] = c[2] * light; v[7] = phase;
}

/* One color per element, as in narrow-band and X-ray composites. */
static const float OXYGEN[3] = {.10f, .80f, .56f}, SULFUR[3] = {1.f, .20f, .07f}, HYDROGEN[3] = {1.f, .10f, .20f},
                   SILICON[3] = {1.f, .56f, .14f}, IRON[3] = {.46f, .34f, 1.f}, SHOCK[3] = {.26f, .50f, 1.f};

/* A big bake is split into fixed parts, each with its own random stream, so the
 * gas is the same whatever the number of cores. */
enum { PARTS = 8 };
typedef struct { void (*bake)(float *out, uint32_t seed, int part, int from, int to); float *out; uint32_t seed; int part, from, to; } Part;
static void *bake_part(void *arg) {
    const Part *p = arg;
    p->bake(p->out, p->seed, p->part, p->from, p->to);
    return NULL;
}
static float *bake_all(void (*bake)(float *, uint32_t, int, int, int), uint32_t seed, int n) {
    float *out = malloc(sizeof(float) * 8 * (size_t)n);
    pthread_t thread_id[PARTS];
    Part part[PARTS];
    int up[PARTS];
    if (!out) return NULL;
    for (int i = 0; i < PARTS; i++) {
        part[i] = (Part){bake, out, seed, i, (int)((long)n * i / PARTS), (int)((long)n * (i + 1) / PARTS)};
        up[i] = i + 1 < PARTS && !pthread_create(&thread_id[i], NULL, bake_part, &part[i]);
        if (!up[i]) bake_part(&part[i]);
    }
    for (int i = 0; i < PARTS; i++) if (up[i]) pthread_join(thread_id[i], NULL);
    return out;
}

static void bake_remnant(float *out, uint32_t seed, int part, int from, int to) {
    enum { BUBBLES = 15 };
    float bubble[BUBBLES][4];
    Rng r = rng(seed, 1);
    for (int i = 0; i < BUBBLES; i++) { sphere(&r, bubble[i]); bubble[i][3] = .30f + .34f * rnd(&r); }
    float jet[3];
    sphere(&r, jet); jet[2] *= .4f; unit3(jet);
    r = rng(seed, 1000u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        /* Spread the kinds evenly, so a shorter draw keeps the mix. */
        float d[3], p[3], u = rnd(&r), light = 1.f, size = 1.f;
        const float *color = OXYGEN;
        sphere(&r, d);
        if (u < .72f) { /* the shocked ejecta */
            float w = rnd(&r), radius = .70f;
            int layer = (int)(3.f * rnd(&r)), loose = w > .90f, rim = w < .08f;
            for (int b = 0; b < BUBBLES; b++) { /* gas sits on the edges of bubbles */
                float c = dot3(d, bubble[b]), edge = bubble[b][3], a = acosf(fmaxf(-1.f, fminf(1.f, c)));
                if (a >= edge) continue;
                float to = edge * powf(a / edge, .30f), e[3];
                for (int k = 0; k < 3; k++) e[k] = d[k] - c * bubble[b][k];
                unit3(e);
                for (int k = 0; k < 3; k++) d[k] = cosf(to) * bubble[b][k] + sinf(to) * e[k];
                radius += .13f * (edge - .28f) * (1.f - a / edge);
            }
            /* The same crumpled sheets cut a shell in threads. */
            if (!loose && !rim) {
                float scale = w < .72f ? 3.4f + 1.1f * (float)layer : 8.f + 1.5f * (float)layer;
                for (int k = 0; k < 3; k++) {
                    thread(d, scale, 1.f, seed + 6 + (uint32_t)layer * 31u + (w < .72f ? 0u : 200u));
                    unit3(d);
                }
            }
            for (int k = 0; k < 3; k++) d[k] += (loose ? .03f : .0016f) * gauss(&r);
            unit3(d);
            radius += .055f * (float)(layer - 1) + (loose ? .05f : .0022f) * gauss(&r);
            radius *= .84f + .34f * fbm(d, 1.5f, seed + 3, 3);
            for (int k = 0; k < 3; k++) p[k] = d[k] * radius;
            gather(p, 7.f, .12f, seed + 5); gather(p, 30.f, .15f, seed + 8);
            if (loose) light *= .30f;
            /* Rayleigh-Taylor fingers: knots with tails that point inward. */
            float finger = fbm(d, 17.f, seed + 9, 2);
            if ((loose || rim) && finger > .56f) {
                float pull = 1.f + (finger - .56f) * .9f * rnd(&r);
                for (int k = 0; k < 3; k++) p[k] *= pull;
            }
            float kind = fbm(p, 2.6f, seed + 11, 4), fine = fbm(p, 14.f, seed + 12, 2), side = fbm(d, 1.3f, seed + 13, 2);
            color = kind + .22f * (fine - .5f) > .515f ? OXYGEN : kind + .3f * (fine - .5f) > .42f ? SULFUR : SILICON;
            if (side > .60f && radius > .70f) color = IRON;
            light *= .16f + 2.3f * step3(.40f, .72f, fbm(p, 4.f, seed + 14, 3));
        } else if (u < .86f) { /* the outer shock: thin, wrinkled, broken into arcs */
            if (rnd(&r) < .8f) for (int k = 0; k < 3; k++) { thread(d, 4.4f, 1.f, seed + 23); unit3(d); }
            for (int k = 0; k < 3; k++) d[k] += .0018f * gauss(&r);
            unit3(d);
            float radius = 1.f + .10f * (fbm(d, 2.2f, seed + 21, 3) - .5f);
            for (int k = 0; k < 3; k++) p[k] = d[k] * radius;
            gather(p, 12.f, .10f, seed + 22); gather(p, 30.f, .14f, seed + 24);
            float back = radius * (1.f + .004f * gauss(&r)) / length3(p);
            for (int k = 0; k < 3; k++) p[k] *= back;
            color = SHOCK; light = .75f * step3(.40f, .66f, fbm(d, 2.f, seed + 25, 3));
        } else if (u < .93f) { /* the two fans of fast knots */
            float s = rnd(&r) < .62f ? 1.f : -1.f, q[3] = {gauss(&r), gauss(&r), .35f * gauss(&r)};
            float reach = .75f + .72f * powf(rnd(&r), 1.6f);
            for (int k = 0; k < 3; k++) d[k] = s * jet[k] + .17f * q[k];
            unit3(d);
            for (int k = 0; k < 3; k++) p[k] = d[k] * reach;
            strand(p, 7.f, .97f, seed + 31); gather(p, 23.f, .2f, seed + 32); gather(p, 50.f, .16f, seed + 33);
            color = rnd(&r) < .55f ? SULFUR : SILICON;
            light = .8f * step3(1.5f, .7f, reach);
        } else { /* cold ejecta inside, and slow old clumps in front of the shock */
            int old = rnd(&r) < .25f;
            float radius = old ? .78f + .22f * rnd(&r) : .62f * cbrtf(rnd(&r));
            for (int k = 0; k < 3; k++) p[k] = d[k] * radius;
            strand(p, 4.2f, .985f, seed + 41); gather(p, 34.f, .16f, seed + 43);
            color = old ? HYDROGEN : SULFUR; light = old ? .7f : .26f;
        }
        size = .55f + 1.1f * rnd(&r) * rnd(&r);
        light *= .55f + 1.5f * powf(rnd(&r), 8.f) + .5f * rnd(&r);
        float tint[3], w = .12f * rnd(&r);
        for (int k = 0; k < 3; k++) tint[k] = color[k] + w * (1.f - color[k]);
        cell(out, i, p, size, tint, light, rnd(&r));
    }
}

/* Ejecta of the thermonuclear explosion in velocity space. The companion lies
 * toward +x and leaves a cone of about 35 degrees behind it. */
static void bake_ejecta(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 2000u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float d[3], p[3];
        sphere(&r, d);
        /* Lopsided, lobed and fingered: the burning started off center. */
        float lobe = .70f + .66f * (fbm(d, 1.35f, seed + 51, 3) - .32f) + .30f * step3(.55f, .80f, fbm(d, 5.5f, seed + 52, 3));
        float v = powf(rnd(&r), .50f), layer = v + .30f * (fbm(d, 3.1f, seed + 53, 3) - .5f);
        for (int k = 0; k < 3; k++) p[k] = d[k] * v * lobe;
        p[1] += .06f; p[2] -= .05f;
        float hold = rnd(&r);
        gather(p, 3.4f, .20f, seed + 55);
        if (hold < .45f) strand(p, 4.2f, 1.f - .02f * fabsf(gauss(&r)), seed + 56);
        else if (hold < .85f) strand(p, 7.5f, 1.f - .02f * fabsf(gauss(&r)), seed + 57);
        gather(p, 36.f, .16f, seed + 58);
        float n = length3(p), cone = n > 1e-4f ? acosf(fmaxf(-1.f, fminf(1.f, p[0] / n))) : 1.f, edge = .62f;
        edge *= .82f + .36f * fbm(p, 4.f, seed + 59, 2);
        const float *color = layer < .40f ? IRON : layer < .72f ? SILICON : OXYGEN;
        float light = (hold < .85f ? 1.f : .4f) * (.25f + 2.f * step3(.40f, .72f, fbm(p, 5.f, seed + 60, 3)));
        if (cone < edge && n > .05f) { /* pushed aside onto the wall of the cone */
            float to = edge * powf(cone / edge, .22f), s = hypotf(p[1], p[2]);
            if (s < 1e-5f) { p[1] = s = 1e-5f; p[2] = 0.f; }
            float f = n * sinf(to) / s;
            p[0] = n * cosf(to); p[1] *= f; p[2] *= f; light *= 1.25f;
        }
        if (layer >= .72f && fbm(p, 5.f, seed + 61, 2) > .56f) color = SULFUR;
        float tint[3], w = .22f * rnd(&r);
        for (int k = 0; k < 3; k++) tint[k] = color[k] + w * (1.f - color[k]);
        light *= .55f + 1.5f * powf(rnd(&r), 8.f) + .5f * rnd(&r);
        cell(out, i, p, .5f + 1.2f * rnd(&r) * rnd(&r), tint, light, rnd(&r));
    }
}

/* p0: radius, angle, height, size. p1: color, life phase. */
static float *bake_accretion(uint32_t seed, int *count) {
    float *out = malloc(sizeof(float) * 8 * N_DISK);
    if (!out) return NULL;
    Rng r = rng(seed, 3);
    int n = 0;
    for (int tries = 0; n < N_DISK && tries < 30 * N_DISK; tries++) {
        float q = rnd(&r), rad = .10f + 1.50f * powf(q, .72f), a = 6.2831853f * rnd(&r);
        float s = a + 5.2f * logf(rad), at[3] = {rad * cosf(a), rad * sinf(a), 0.f};
        float wind[3] = {2.1f * cosf(s), 2.1f * sinf(s), 2.6f * rad};
        float d = fbm(wind, 2.2f, seed + 71, 4) * .65f + fbm(at, 7.f, seed + 72, 3) * .35f;
        float arm = .5f + .5f * cosf(2.f * a + 4.4f * logf(rad) + .8f);
        d = step3(.40f, .62f, d + .13f * (arm - .4f) * rad) * step3(1.62f, 1.30f, rad + .5f * (fbm(at, 3.f, seed + 73, 2) - .5f));
        if (rnd(&r) > .025f + .975f * d) continue;
        float hot = powf(.16f / fmaxf(rad, .16f), .55f), p[3] = {rad, a, (.008f + .030f * rad) * gauss(&r)};
        float c[3] = {.62f + .38f * (1.f - hot), .26f + .56f * hot, .10f + 1.05f * hot * hot + .10f * hot};
        cell(out, n++, p, .5f + .9f * rnd(&r) * rnd(&r), c, (.13f + 1.1f * powf(hot, 2.4f)) * (.35f + 1.3f * d) * (.4f + 1.2f * rnd(&r)), rnd(&r));
    }
    *count = n;
    return out;
}

/* Along the stream: p0 = place 0..1, offsets across, size. */
static float *bake_stream(uint32_t seed, int *count) {
    float *out = malloc(sizeof(float) * 8 * N_STREAM);
    if (!out) return NULL;
    Rng r = rng(seed, 4);
    for (int i = 0; i < N_STREAM; i++) {
        float s = rnd(&r), q[3] = {s * 5.f, .9f * gauss(&r), .9f * gauss(&r)};
        float along[3] = {q[0], 0.f, 0.f};
        thread(q, .75f, .9f, seed + 81); thread(q, 1.4f, rnd(&r) < .6f ? .93f : .4f, seed + 82); gather(q, 7.f, .16f, seed + 83);
        float p[3] = {q[0] / 5.f, q[1], q[2]}, clump = .35f + 1.6f * step3(.4f, .75f, fbm(along, 3.f, seed + 84, 3));
        float c[3] = {1.f, .46f + .20f * s, .20f + .34f * s * s};
        cell(out, i, p, .6f + rnd(&r) * rnd(&r), c, clump * (.4f + 1.1f * rnd(&r)), rnd(&r));
    }
    *count = N_STREAM;
    return out;
}

/* Gas torn off the companion: direction and speed from its surface. */
static float *bake_wake(uint32_t seed, int *count) {
    float *out = malloc(sizeof(float) * 8 * N_WAKE);
    if (!out) return NULL;
    Rng r = rng(seed, 5);
    for (int i = 0; i < N_WAKE; i++) {
        float d[3], p[3], v = .12f + .95f * powf(rnd(&r), 1.4f);
        sphere(&r, d);
        d[0] = 1.15f * fabsf(d[0]) + .25f; d[1] *= .62f; d[2] *= .62f;
        unit3(d);
        for (int k = 0; k < 3; k++) p[k] = d[k] * v;
        strand(p, 6.f, .97f, seed + 91); gather(p, 36.f, .16f, seed + 93);
        cell(out, i, p, .5f + rnd(&r) * rnd(&r), HYDROGEN, (.4f + 1.3f * step3(.42f, .7f, fbm(p, 7.f, seed + 94, 2))) *
             (.35f + 2.f * powf(rnd(&r), 5.f)), rnd(&r));
    }
    *count = N_WAKE;
    return out;
}

/* Bins the cells into the volume: color and density as square roots. */
static unsigned char *volume_bytes(const float *cells, int count) {
    size_t n = (size_t)VOL * VOL * VOL;
    float *grid = calloc(n * 4, sizeof(float)), *line = malloc(sizeof(float) * 4 * VOL);
    unsigned char *bytes = malloc(n * 4);
    if (!grid || !line || !bytes) { free(bytes); bytes = NULL; goto done; }
    for (int i = 0; i < count; i++) {
        const float *c = cells + 8 * (size_t)i;
        float q[3], f[3];
        int at[3], inside = 1;
        for (int k = 0; k < 3; k++) {
            q[k] = (c[k] / VOL_REACH * .5f + .5f) * VOL - .5f;
            at[k] = (int)floorf(q[k]); f[k] = q[k] - (float)at[k];
            inside &= at[k] >= 1 && at[k] < VOL - 2;
        }
        if (!inside) continue;
        for (int m = 0; m < 8; m++) {
            float w = (m & 1 ? f[0] : 1.f - f[0]) * (m & 2 ? f[1] : 1.f - f[1]) * (m & 4 ? f[2] : 1.f - f[2]);
            float *g = grid + 4 * (((size_t)(at[2] + (m >> 2 & 1)) * VOL + (size_t)(at[1] + (m >> 1 & 1))) * VOL +
                                   (size_t)(at[0] + (m & 1)));
            for (int k = 0; k < 3; k++) g[k] += w * c[4 + k];
            g[3] += w;
        }
    }
    /* One narrow blur per axis hides the count noise of the cells. */
    for (int axis = 0; axis < 3; axis++) {
        size_t stride = axis == 0 ? 1 : axis == 1 ? VOL : (size_t)VOL * VOL;
        for (int a = 0; a < VOL; a++)
            for (int b = 0; b < VOL; b++) {
                size_t start = axis == 0 ? ((size_t)a * VOL + (size_t)b) * VOL :
                               axis == 1 ? (size_t)a * VOL * VOL + (size_t)b : (size_t)a * VOL + (size_t)b;
                for (int i = 0; i < VOL; i++) memcpy(line + 4 * i, grid + 4 * (start + (size_t)i * stride), 16);
                for (int i = 1; i < VOL - 1; i++)
                    for (int k = 0; k < 4; k++)
                        grid[4 * (start + (size_t)i * stride) + (size_t)k] =
                            .5f * line[4 * i + k] + .25f * (line[4 * i - 4 + k] + line[4 * i + 4 + k]);
            }
    }
    double mean = 0.;
    size_t used = 0;
    for (size_t i = 0; i < n; i++) if (grid[4 * i + 3] > .02f) { mean += grid[4 * i + 3]; used++; }
    float scale = used ? (float)(.16 * (double)used / mean) : 1.f;
    for (size_t i = 0; i < 4 * n; i++) bytes[i] = (unsigned char)(255.f * sqrtf(fminf(1.f, grid[i] * scale)) + .5f);
done:
    free(grid); free(line);
    return bytes;
}
static unsigned volume_texture(const unsigned char *bytes) {
    unsigned texture = 0;
    if (!bytes) return 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_3D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, VOL, VOL, VOL, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return texture;
}
static unsigned bake_volume(const float *cells, int count) {
    unsigned char *bytes = volume_bytes(cells, count);
    unsigned texture = volume_texture(bytes);
    free(bytes);
    return texture;
}

/* Periodic noise: R three octaves, G ridged. */
static unsigned bake_noise(uint32_t seed) {
    unsigned char *bytes = malloc((size_t)NOISE * NOISE * NOISE * 2);
    unsigned texture = 0;
    if (!bytes) return 0;
    size_t at = 0;
    for (int z = 0; z < NOISE; z++) for (int y = 0; y < NOISE; y++) for (int x = 0; x < NOISE; x++) {
        float s = 0.f, m = 0.f, a = .5f;
        for (int o = 0, w = 6; o < 3; o++, w *= 2) {
            float p[3] = {(float)x * (float)w / NOISE, (float)y * (float)w / NOISE, (float)z * (float)w / NOISE};
            float v = noise_grad(p, seed + (uint32_t)o * 7u, w, NULL), e = 1.f - fabsf(2.f * v - 1.f);
            s += a * v; m += a * e * e; a *= .55f;
        }
        bytes[at++] = (unsigned char)(255.f * fminf(1.f, s / .92625f)); bytes[at++] = (unsigned char)(255.f * fminf(1.f, m / .92625f));
    }
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_3D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RG8, NOISE, NOISE, NOISE, 0, GL_RG, GL_UNSIGNED_BYTE, bytes);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    free(bytes);
    return texture;
}

/* ---- shaders ------------------------------------------------------------ */

static const char COMMON[] =
"#version 300 es\n"
"precision highp float;\n"
"precision highp sampler3D;\n"
"uniform sampler3D u_volume,u_noise;\n"
"uniform vec3 u_cam;\n"
"uniform mat3 u_view;\n"   /* columns: right, up, forward */
"uniform vec4 u_proj;\n"
"uniform vec4 u_ball;\n"   /* center and scale of the expanding gas, 0 = none */
"uniform mat3 u_turn;\n"   /* columns: the gas axes in the world */
"uniform vec4 u_star;\n"   /* companion center and radius */
"uniform vec4 u_look;\n"   /* opacity, light, heat 0..1, detail */
"uniform float u_time,u_gain,u_px,u_quality;\n"
"uniform vec4 u_tone;\n"   /* a color the gas ages to, and how far it has */
"const float REACH=1.6;\n"
"vec4 gas(vec3 q){vec4 g=textureLod(u_volume,q/REACH*.5+.5,0.);return g*g;}\n"
/* Opacity between the eye and a point of the gas. */
"float shade(vec3 P){\n"
" if(u_ball.w<=0.||u_look.x<=0.)return 1.;\n"
" vec3 a=(u_cam-u_ball.xyz)/u_ball.w*u_turn,b=(P-u_ball.xyz)/u_ball.w*u_turn,d=b-a;\n"
" float L=length(d);if(L<1e-5)return 1.;\n"
" float from=0.,m=-dot(a,d)/(L*L),near2=dot(a+m*d,a+m*d),R=1.25;\n"
" if(near2>R*R)return 1.;\n"
" from=clamp(m-sqrt(R*R-near2)/L,0.,1.);\n"
" float sum=0.;for(int i=0;i<9;i++)sum+=gas(a+d*mix(from,1.,(float(i)+.4)/9.)).a;\n"
" return exp(-u_look.x*sum*L*(1.-from)/9.);}\n";

static const char VS_HEAD[] =
"layout(location=0) in vec4 a_p0;\n"
"layout(location=1) in vec4 a_p1;\n"
"out vec3 v_color;\n"
"void hide(){gl_Position=vec4(2.,2.,2.,1.);gl_PointSize=1.;v_color=vec3(0.);}\n"
/* A cell of real size (world units): its surface brightness does not depend on
 * the distance; below a pixel it dims instead. */
"void put(vec3 P,float size,vec3 rgb){\n"
" vec3 v=P-u_cam,q=v*u_view;\n"
" if(q.z<=1e-4){hide();return;}\n"
" if(u_star.w>0.){\n" /* behind the companion */
"  vec3 s=u_star.xyz-u_cam;float L=length(v),t=dot(s,v)/L;vec3 o=s-v/L*t;\n"
"  if(t<L&&dot(o,o)<u_star.w*u_star.w*.94){hide();return;}}\n"
/* Everything follows u_px, half the short side of the target, so a smaller
 * target gives the same picture. */
" float unit=u_px/540.,a=size*u_proj.y*540./q.z,b=min(a*(1.+min(a*.14,1.1)),24.);\n"
" float shown=max(b*unit,1.),f=min(a*a*unit*unit/(shown*shown),1.);\n"
" gl_Position=vec4(q.x/q.z*u_proj.x+u_proj.z,q.y/q.z*u_proj.y+u_proj.w,0.,1.);\n"
" gl_PointSize=shown;\n"
" v_color=rgb*(u_gain*f/(1.+.012*b*b));}\n";

static const char VS_GAS[] =
"void main(){\n"
" vec3 q=a_p0.xyz;\n"
" float slow=u_time*.045+a_p1.w*6.2831853;\n"
" float knot=.55+.45*sin(slow+dot(q,vec3(5.,3.,4.)));knot=mix(1.,.35+1.5*knot*knot,.7);\n"
" vec3 P=u_ball.xyz+u_turn*q*u_ball.w;\n"
" float r=length(q),near=length(P-u_cam)/u_ball.w;\n"
" vec3 hot=mix(vec3(1.,.38,.10),vec3(.80,.90,1.),(1.-smoothstep(.20,.95,r)))*dot(a_p1.rgb,vec3(.5,.4,.3));\n"
" vec3 c=mix(a_p1.rgb,hot*1.6,u_look.z);\n"
" c=mix(c,u_tone.rgb*dot(c,vec3(.45,.40,.35)),u_tone.a);\n"
" c*=u_look.y*knot*shade(P)*smoothstep(.015,.10,near);\n"
" put(P,a_p0.w*u_look.w*u_ball.w,c);}\n";

/* The disk: every cell lives for a while on its orbit and is born again at its
 * place in the pattern, so the shear never winds the pattern up. */
static const char VS_DISK[] =
"uniform vec4 u_white;\n" /* white dwarf, light */
"void main(){\n"
" float r=a_p0.x,life=4.,age=fract(u_time/life+a_p1.w)*life;\n"
" float turn=1.15/(r*sqrt(r)+.05),a=a_p0.y+turn*(age-.5*life)*.10+u_time*.42;\n"
" float w=smoothstep(0.,1.5,age)*(1.-smoothstep(life-1.5,life,age));\n"
" vec3 q=vec3(r*cos(a),r*sin(a),a_p0.z);\n"
" float rim=1.+1.8*exp(-(((r-1.42)/.16)*((r-1.42)/.16)))*exp(-((sin(.5*(a-.62)))*(sin(.5*(a-.62))))*9.);\n" /* where the stream lands */
" put(u_white.xyz+u_turn*q,.021*a_p0.w,a_p1.rgb*(w*rim*u_white.w));}\n";

static const char VS_STREAM[] =
"uniform vec4 u_white;\n"
"void main(){\n"
" float s=fract(a_p0.x+u_time*.085),k=1.-s;\n"
/* From the inner Lagrange point, thrown ahead by the rotation, to the rim. */
" vec3 A=vec3(3.02,0.,0.),B=vec3(1.75,-.62,0.),C=vec3(1.06,.93,0.);\n"
" vec3 P=k*k*A+2.*k*s*B+s*s*C,T=normalize(2.*k*(B-A)+2.*s*(C-B)),N=vec3(-T.y,T.x,0.);\n"
" float wide=mix(.17,.055,sqrt(s))*(1.+.25*sin(s*31.+u_time*1.3));\n"
" P+=N*a_p0.y*wide+vec3(0.,0.,a_p0.z*wide*.8);\n"
" float w=smoothstep(0.,.06,s)*(1.-smoothstep(.93,1.,s));\n"
" put(u_white.xyz+u_turn*P,.020*a_p0.w,a_p1.rgb*(w*u_white.w*(.5+.9*s)));}\n";

/* Envelope torn from the companion; u_wake: how far it got, light. */
static const char VS_WAKE[] =
"uniform vec4 u_wake;\n"
"void main(){\n"
" vec3 q=a_p0.xyz;float n=length(q);\n"
" vec3 P=u_star.xyz+u_turn*(q/max(n,1e-4)*(u_star.w*.92+n*u_wake.x));\n"
" float r=n;\n"
" vec3 c=mix(a_p1.rgb,vec3(1.,.72,.46),u_wake.z*.8);\n"
" put(P,a_p0.w*u_wake.y,c*(u_wake.w*shade(P)*(1.-smoothstep(.5,1.3,r))));}\n";

static const char FS_CELL[] =
"in vec3 v_color;\n"
"out vec4 o;\n"
"void main(){vec2 p=gl_PointCoord*2.-1.;float d=dot(p,p);if(d>1.)discard;d=1.-d;o=vec4(v_color*(d*d*1.6),1.);}\n";

static const char VS_FULL[] =
"out vec2 v_uv;\n"
"void main(){vec2 p=vec2(float(gl_VertexID&1),float(gl_VertexID>>1))*2.;v_uv=p;gl_Position=vec4(p*2.-1.,0.,1.);}\n";

/* The diffuse gas, marched through the voxels at half size. rgb: light toward
 * the eye, a: what passes from behind. */
static const char FS_VOLUME[] =
"in vec2 v_uv;out vec4 o;\n"
"void main(){\n"
" vec2 p=(v_uv*2.-1.-u_proj.zw)/u_proj.xy;vec3 D=normalize(u_view*vec3(p,1.));\n"
" vec3 a=(u_cam-u_ball.xyz)/u_ball.w*u_turn,d=D*u_turn;\n"
" float m=-dot(a,d),q2=dot(a,a)-m*m,R=1.5;\n"
" if(q2>R*R){o=vec4(0.,0.,0.,1.);return;}\n"
" float h=sqrt(R*R-q2),t0=max(m-h,.02),t1=m+h;\n"
" if(t1<=t0){o=vec4(0.,0.,0.,1.);return;}\n"
" if(u_star.w>0.){\n" /* the companion hides what is behind it */
"  vec3 s=(u_star.xyz-u_cam)/u_ball.w;float w=u_star.w/u_ball.w,ts=dot(s,D),e=dot(s,s)-ts*ts;\n"
"  if(e<w*w&&ts>0.)t1=min(t1,max(t0,ts-sqrt(w*w-e)));}\n"
" int n=int(mix(22.,46.,u_quality));float dt=(t1-t0)/float(n);\n"
" float t=t0+dt*fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));\n"
" vec3 c=vec3(0.);float T=1.;\n"
" for(int i=0;i<46;i++){\n"
"  if(i>=n||T<.015)break;\n"
"  vec3 x=a+d*t;t+=dt;vec4 g=gas(x);if(g.a<.004)continue;\n"
"  vec2 n1=textureLod(u_noise,x*.83+.13,0.).rg,n2=textureLod(u_noise,x*2.31+n1.r*.35,0.).rg;\n"
"  float web=n1.g*.55+n2.g*.75,den=g.a*clamp(-.12+2.9*web*web+1.5*(n2.r-.5),0.,3.5);\n"
"  float tau=u_look.x*den*dt,pass=exp(-tau);\n"
"  vec3 tint=g.rgb/max(g.a,.004);\n"
"  float r=length(x),lum=dot(tint,vec3(.5,.4,.3));\n"
"  vec3 hot=mix(vec3(1.,.30,.06),vec3(.80,.90,1.),clamp((1.-smoothstep(.10,.85,r))*.80+.70*(web-.55),0.,1.))*lum;\n"
"  vec3 e=mix(tint,hot*1.5,u_look.z)*(.10+2.6*web*web);\n"
"  e*=mix(1.,2.6*exp(-1.6*r),step(.001,u_look.x)*.8);\n" /* lit from the radioactive middle */
"  c+=T*e*(u_look.x>0.?(1.-pass)*1.15+den*dt*.35:den*dt*1.1);T*=pass;}\n"
" o=vec4(c*u_look.y*u_gain,T);}\n";

static const char FS_PASTE[] =
"uniform sampler2D u_source;\n"
"in vec2 v_uv;out vec4 o;\n"
"void main(){o=texture(u_source,v_uv);o.rgb=mix(o.rgb,u_tone.rgb*dot(o.rgb,vec3(.45,.40,.35)),u_tone.a);}\n";

/* The companion: a star that fills its Roche lobe, found by stepping along the
 * ray to the surface, with convection cells, dark limb and a ragged edge. */
static const char FS_STAR[] =
"uniform vec4 u_white;\n"
"uniform vec4 u_burn;\n" /* heat on the near side, puffing up, lobe shape 0..1, light */
"in vec2 v_uv;out vec4 o;\n"
"float skin(vec3 q){\n" /* distance to the surface, radius 1 */
" float r=length(q),c=-q.x/max(r,1e-4);\n"
" float tip=u_burn.z*(.40*pow(max(c,0.),9.)+.05*c);\n"
" float w=textureLod(u_noise,q*.23+vec3(0.,0.,u_time*.004),0.).r-.5;\n"
" return r-1.-tip-.05*w;}\n"
"void main(){\n"
" vec2 p=(v_uv*2.-1.-u_proj.zw)/u_proj.xy;vec3 D=normalize(u_view*vec3(p,1.));\n"
" vec3 a=(u_cam-u_star.xyz)/u_star.w*u_turn,d=D*u_turn;float m=-dot(a,d),q2=dot(a,a)-m*m;\n"
" if(m<0.||q2>5.){o=vec4(0.);return;}\n"
" float t=max(0.,m-1.7),low=1e3;bool hit=false;vec3 x=a;\n"
" for(int i=0;i<26;i++){x=a+d*t;float s=skin(x);low=min(low,s);if(s<.004){hit=true;break;}t+=s*.8;if(t>m+1.7)break;}\n"
" vec3 c=vec3(0.);float A=0.;\n"
" vec3 warm=mix(vec3(1.,.50,.17),vec3(1.,.66,.34),u_burn.x);\n"
" if(hit){\n"
"  vec2 e=vec2(.02,0.);vec3 N=normalize(vec3(skin(x+e.xyy)-skin(x-e.xyy),skin(x+e.yxy)-skin(x-e.yxy),skin(x+e.yyx)-skin(x-e.yyx)));\n"
"  float mu=clamp(-dot(N,d),0.,1.);vec3 f=vec3(0.,0.,u_time*.006);\n"
"  vec2 n1=textureLod(u_noise,x*.62+f,0.).rg,n2=textureLod(u_noise,x*1.9-f*1.7+n1.r*.22,0.).rg,n3=textureLod(u_noise,x*4.7+f,0.).rg;\n"
"  float cells=.55*n1.r+.45*n2.r,lane=.5*n2.g+.5*n3.g;\n"
"  float b=(.22+.78*pow(mu,.6))*(.06+4.2*pow(cells,2.4))*(1.45-1.35*lane);\n"
"  b*=1.-.42*smoothstep(.55,1.,-normalize(x).x)*u_burn.z;\n" /* gravity darkening toward the tip */
"  c=warm*b*1.25;c=mix(c,c*vec3(1.,.55,.35),(1.-smoothstep(.15,.55,cells))*.6);\n"
"  float face=dot(normalize(x),vec3(-1.,0.,0.));\n" /* lit by the disk, then burned by the blast */
"  c+=vec3(.55,.72,1.)*.20*smoothstep(-.1,1.,face)*(1.-u_burn.x);\n"
"  c+=vec3(1.,.74,.48)*u_burn.x*1.5*smoothstep(-.35,.9,face)*(.05+1.9*n2.g*n2.g+.7*n3.g*n3.g);\n"
"  c=mix(c,c*c*vec3(1.25,.8,.7),u_burn.x*.7);c+=vec3(1.,.36,.12)*u_burn.x*.35*lane;A=1.;\n"
" }else{\n"
"  vec3 y=a+d*m;float n=textureLod(u_noise,normalize(y)*.9+vec3(0.,0.,u_time*.01),0.).g;\n"
"  float f=textureLod(u_noise,y*1.4+vec3(0.,u_time*.012,0.),0.).g,s=length(y)-1.;\n"
"  c=warm*(1.-smoothstep(.2,1.1,s))*(.34*exp(-low*16.)*(.3+2.2*f*f)+.50*exp(-low*7.)*pow(f,3.)*(.3+n)+.03*exp(-low*3.));}\n"
" float T=hit?shade(u_cam+D*t*u_star.w):shade(u_star.xyz);\n"
" o=vec4(c*T*u_burn.w*u_gain,A*T);}\n";

/* The white dwarf: a point with a soft glare, hidden by the companion. */
static const char VS_WHITE[] =
"uniform vec4 u_white;\n"
"out float v_light;\n"
"void main(){\n"
" vec3 v=u_white.xyz-u_cam,q=v*u_view;gl_PointSize=1.;gl_Position=vec4(2.,2.,2.,1.);v_light=0.;\n"
" if(q.z<=.1||u_white.w<=0.)return;\n"
" vec3 s=u_star.xyz-u_cam;float L=length(v),t=dot(s,v)/L,o=length(s-v/L*t);\n"
" float seen=t<L?smoothstep(.97,1.03,o/max(u_star.w,1e-4)):1.;\n"
" gl_Position=vec4(q.x/q.z*u_proj.x+u_proj.z,q.y/q.z*u_proj.y+u_proj.w,0.,1.);\n"
" gl_PointSize=u_px*min(.165+.054*u_white.w,.40);v_light=seen*u_white.w*u_gain;}\n";
static const char FS_WHITE[] =
"in float v_light;out vec4 o;\n"
"void main(){float r=length(gl_PointCoord*2.-1.);if(r>1.)discard;float e=1.-r*r;\n"
" o=vec4(vec3(.62,.80,1.)*v_light*e*e*(.0035/(r*r+.0012)+.05*e*e),1.);}\n";

static unsigned link_pair(const char *const vs[3], const char *const fs[3]) {
    unsigned id[2], p = 0;
    for (int i = 0; i < 2; i++) {
        const char *const *source = i ? fs : vs;
        GLint ok = 0;
        id[i] = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(id[i], 3, source, NULL);
        glCompileShader(id[i]);
        glGetShaderiv(id[i], GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024] = {0};
            glGetShaderInfoLog(id[i], sizeof log, NULL, log);
            fprintf(stderr, "blackhole: burst shader: %s\n", log);
            glDeleteShader(id[i]);
            if (i) glDeleteShader(id[0]);
            return 0;
        }
    }
    p = glCreateProgram();
    glAttachShader(p, id[0]); glAttachShader(p, id[1]);
    glLinkProgram(p);
    glDeleteShader(id[0]); glDeleteShader(id[1]);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok) return p;
    char log[1024] = {0};
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    fprintf(stderr, "blackhole: burst program: %s\n", log);
    glDeleteProgram(p);
    return 0;
}
static unsigned build(const char *head, const char *body, const char *fs) {
    return link_pair((const char *[3]){COMMON, head, body}, (const char *[3]){COMMON, fs, ""});
}

static int upload(BhVoxelBursts *v, int layer, const float *cells) {
    if (!cells) return -1;
    if (!v->vao[layer]) glGenVertexArrays(1, &v->vao[layer]);
    if (!v->vbo[layer]) glGenBuffers(1, &v->vbo[layer]);
    glBindVertexArray(v->vao[layer]);
    glBindBuffer(GL_ARRAY_BUFFER, v->vbo[layer]);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(float) * 8 * (size_t)v->count[layer]), cells, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return 0;
}

static int add(BhVoxelBursts *v, int layer, float *cells) {
    int bad = upload(v, layer, cells);
    free(cells);
    return bad;
}

typedef struct {
    const float *position, *view, *proj;
    float ball[4], turn[9], star[4], look[4], white[4], wake[4], burn[4], tone[4];
    float time, gain, px, quality;
} Look;
static void begin(const BhVoxelBursts *v, int program, const Look *l);
static int volume(BhVoxelBursts *v, const Look *l, int w, int h, int half_float);
static float rise(double a, double b, double x) { return (float)bhs_sstep(a, b, x); }
#include "bh_traveler.h"
/* Set for the Credits film only (bh_traveler.h). */
int bh_film_whole_star;
#include "bh_voxel_collapse.h"

static int setup(BhVoxelBursts *v, const BhSceneCfg *cfg) {
    int variant = cfg->scene == BH_SC_COLLAPSE ? bhcl_type(cfg) : cfg->scene == BH_SC_GRB || cfg->scene == BH_SC_GRB_FAR ? bhcl_kind(cfg) : 0;
    if (v->ready && v->scene == cfg->scene && v->seed == cfg->seed && v->variant == variant) return 0;
    bvb_free(v);
    struct timespec t0, t1;
    while (glGetError() != GL_NO_ERROR) {}
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (bhcl_scene(cfg->scene)) { /* the cells follow from the background thread */
        if (bvc_programs(v, cfg) || !(v->noise = bake_noise(cfg->seed)) || bvc_start(v, cfg)) return -1;
        glGenVertexArrays(1, &v->empty);
        v->scene = cfg->scene; v->seed = cfg->seed; v->variant = variant;
        v->ready = glGetError() == GL_NO_ERROR;
        return v->ready ? 0 : -1;
    }
    int ia = cfg->scene == BH_SC_TYPE_IA;
    static const struct { const char *head, *vs, *fs; int ia; } list[BVB_PROGRAMS] = {
        [P_GAS] = {VS_HEAD, VS_GAS, FS_CELL, 0}, [P_DISK] = {VS_HEAD, VS_DISK, FS_CELL, 1},
        [P_STREAM] = {VS_HEAD, VS_STREAM, FS_CELL, 1}, [P_WAKE] = {VS_HEAD, VS_WAKE, FS_CELL, 1},
        [P_VOLUME] = {"", VS_FULL, FS_VOLUME, 0}, [P_PASTE] = {"", VS_FULL, FS_PASTE, 0},
        [P_STAR] = {"", VS_FULL, FS_STAR, 1}, [P_WHITE] = {"", VS_WHITE, FS_WHITE, 1},
    };
    for (int i = 0; i < BVB_PROGRAMS; i++)
        if (list[i].vs && (ia || !list[i].ia) && !(v->program[i] = build(list[i].head, list[i].vs, list[i].fs))) return -1;
    float *cells = ia ? bake_all(bake_ejecta, cfg->seed, N_EJECTA) : bake_all(bake_remnant, cfg->seed, N_REMNANT);
    v->count[L_GAS] = ia ? N_EJECTA : N_REMNANT;
    if (!cells) return -1;
    v->volume = bake_volume(cells, v->count[L_GAS]);
    if (add(v, L_GAS, cells) || !v->volume || !(v->noise = bake_noise(cfg->seed))) return -1;
    if (ia && (add(v, L_DISK, bake_accretion(cfg->seed, &v->count[L_DISK])) ||
               add(v, L_STREAM, bake_stream(cfg->seed, &v->count[L_STREAM])) ||
               add(v, L_WAKE, bake_wake(cfg->seed, &v->count[L_WAKE])))) return -1;
    glGenVertexArrays(1, &v->empty);
    v->scene = cfg->scene; v->seed = cfg->seed; v->variant = variant;
    v->ready = glGetError() == GL_NO_ERROR;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fprintf(stderr, "[diag] blackhole burst gas cells=%d build_ms=%.0f\n",
            v->count[L_GAS] + v->count[L_DISK] + v->count[L_STREAM] + v->count[L_WAKE],
            1e3 * (double)(t1.tv_sec - t0.tv_sec) + 1e-6 * (double)(t1.tv_nsec - t0.tv_nsec));
    return v->ready ? 0 : -1;
}

int bvb_prepare(BhVoxelBursts *v, const BhSceneCfg *cfg, uint32_t seed) {
    BhSceneCfg c = *cfg;
    c.seed = seed;
    int bad = setup(v, &c);
    if (bad) {
        bvb_free(v);
        while (glGetError() != GL_NO_ERROR) {}
    }
    return bad;
}

static int target(BhVoxelBursts *v, int w, int h, int half_float) {
    if (v->width == w && v->height == h) return 0;
    v->width = v->height = 0;
    if (!v->fbo) glGenFramebuffers(1, &v->fbo);
    if (!v->color) glGenTextures(1, &v->color);
    glBindTexture(GL_TEXTURE_2D, v->color);
    if (half_float) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, v->color, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return -1;
    v->width = w; v->height = h;
    return 0;
}

/* ---- frame -------------------------------------------------------------- */

void bvb_camera(const BhSceneCfg *cfg, double time, int w, int h, float jx, float jy,
                const BhTourCamera *tour,
                float position[3], float view[9], float proj[4]) {
    BhbCamera c;
    double ts = bvb_time(cfg, time), T = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[cfg->scene];
    if (bhcl_scene(cfg->scene)) bhcl_camera(cfg, ts, bvb_cycle(cfg, time), &c);
    else if (cfg->scene == BH_SC_REMNANT) bhb_remnant_camera(cfg->seed, ts, T, &c);
    else bhb_ia_camera(cfg->seed, ts, T, &c);
    if (tour && cfg->scene == BH_SC_REMNANT) {
        /* The fly-through keeps its path: a tour turns the whole path about
         * the remnant (off) and looks about on the way (az). */
        float *turned[4] = {c.pos, c.view, c.view + 3, c.view + 6};
        for (int i = 0; i < 4; ++i) {
            double a = tour->off + (i ? tour->az : 0.), x = turned[i][0], y = turned[i][1];
            turned[i][0] = (float)(x * cos(a) - y * sin(a));
            turned[i][1] = (float)(x * sin(a) + y * cos(a));
        }
    } else if (tour) {
        double d = sqrt((double)c.pos[0] * c.pos[0] + (double)c.pos[1] * c.pos[1] + (double)c.pos[2] * c.pos[2]);
        BhSceneFrame scene;
        bh_scene_frame(cfg, time, &scene);
        BhTourPose base = {atan2(c.pos[1], c.pos[0]), asin(c.pos[2] / d), d}, pose;
        bha_resolve(tour, cfg, &scene, 0., 0., (double)w / h, &base, &pose);
        float at[3] = {0.f, 0.f, 0.f};
        c.pos[0] = (float)(pose.dist * cos(pose.el) * cos(pose.az));
        c.pos[1] = (float)(pose.dist * cos(pose.el) * sin(pose.az));
        c.pos[2] = (float)(pose.dist * sin(pose.el));
        bhb_look(&c, at);
    }
    memcpy(position, c.pos, sizeof c.pos);
    memcpy(view, c.view, sizeof c.view);
    float aspect = (float)w / (float)h;
    proj[0] = aspect >= 1.f ? 1.f / (c.tangent * aspect) : 1.f / c.tangent;
    proj[1] = aspect >= 1.f ? 1.f / c.tangent : aspect / c.tangent;
    proj[2] = -2.f * jx / (float)w;
    proj[3] = -2.f * jy / (float)h;
}

static void begin(const BhVoxelBursts *v, int program, const Look *l) {
    unsigned p = v->program[program];
#define AT(name) glGetUniformLocation(p, name)
    glUseProgram(p);
    glUniform1i(AT("u_volume"), 3); glUniform1i(AT("u_noise"), 4); glUniform1i(AT("u_source"), 5);
    glUniform3fv(AT("u_cam"), 1, l->position);
    /* view holds right, up, forward in turn: uploaded as columns, so v*u_view projects
     * and u_view*ray goes back to the world. */
    glUniformMatrix3fv(AT("u_view"), 1, GL_FALSE, l->view);
    glUniform4fv(AT("u_proj"), 1, l->proj);
    glUniform4fv(AT("u_ball"), 1, l->ball);
    glUniformMatrix3fv(AT("u_turn"), 1, GL_FALSE, l->turn);
    glUniform4fv(AT("u_star"), 1, l->star);
    glUniform4fv(AT("u_look"), 1, l->look);
    glUniform4fv(AT("u_white"), 1, l->white);
    glUniform4fv(AT("u_wake"), 1, l->wake);
    glUniform4fv(AT("u_burn"), 1, l->burn);
    glUniform4fv(AT("u_tone"), 1, l->tone);
    glUniform1f(AT("u_time"), l->time);
    glUniform1f(AT("u_gain"), l->gain);
    glUniform1f(AT("u_px"), l->px);
    glUniform1f(AT("u_quality"), l->quality);
#undef AT
}

static void points(const BhVoxelBursts *v, int program, int layer, Look *l, unsigned long *cells) {
    int n = (int)((float)v->count[layer] * l->quality);
    float gain = l->gain;
    if (n < 1) return;
    l->gain = gain * (float)v->count[layer] / (float)n;
    begin(v, program, l);
    l->gain = gain;
    glBindVertexArray(v->vao[layer]);
    glDrawArrays(GL_POINTS, 0, n);
    *cells += (unsigned long)n;
}

/* The volume at half size, then over the picture. */
static int volume(BhVoxelBursts *v, const Look *l, int w, int h, int half_float) {
    GLint draw;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    int hw = w > 2 ? w / 2 : 1, hh = h > 2 ? h / 2 : 1;
    if (target(v, hw, hh, half_float)) return -1;
    glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
    glViewport(0, 0, hw, hh);
    glDisable(GL_BLEND);
    begin(v, P_VOLUME, l);
    glBindVertexArray(v->empty);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)draw);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_SRC_ALPHA);
    begin(v, P_PASTE, l);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, v->color);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBlendFunc(GL_ONE, GL_ONE);
    return 0;
}

int bvb_draw(BhVoxelBursts *v, const BhSceneCfg *cfg, double time, int w, int h,
             const float position[3], const float view[9], const float proj[4],
             float quality, float gain, int half_float, unsigned long *cells) {
    if (setup(v, cfg) || bvc_collect(v)) return -1;
    double ts = bvb_time(cfg, time), T = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[cfg->scene];
    float fade = rise(0., 1.5, ts) * rise(0., 2., T - ts);
    Look l = {.position = position, .view = view, .proj = proj, .time = (float)ts, .gain = gain * fade,
              .px = .5f * (float)(w < h ? w : h), .quality = quality};
    /* Columns of the turn: the axes of the gas in the world. */
    l.turn[0] = l.turn[4] = l.turn[8] = 1.f;
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_3D, v->volume);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_3D, v->noise);
    if (bhcl_scene(cfg->scene)) {
        if (bvc_draw(v, cfg, ts, bvb_cycle(cfg, time), &l, w, h, half_float, cells)) return -1;
    } else if (cfg->scene == BH_SC_REMNANT) {
        l.ball[3] = (float)bhb_remnant_grow(ts);
        l.look[1] = .34f; l.look[3] = .0042f;
        if (volume(v, &l, w, h, half_float)) return -1;
        l.look[1] = .80f;
        points(v, P_GAS, L_GAS, &l, cells);
    } else {
        BhbIa s;
        bhb_ia(ts, T, &s);
        float co = cosf(s.orbit), si = sinf(s.orbit), half = .5f * BHB_IA_SEPARATION;
        l.turn[0] = co; l.turn[1] = si; l.turn[3] = -si; l.turn[4] = co;
        float blast = s.radius, tau = (float)s.since;
        l.white[0] = -half * co; l.white[1] = -half * si;
        /* The blast is centered on the white dwarf; the view drifts to it. */
        l.ball[0] = l.white[0]; l.ball[1] = l.white[1]; l.ball[3] = blast > 0.f ? blast : 0.f;
        /* Reduced flashing: no brightening of the white dwarf, and the blast
         * comes up over twelve seconds at a little over half the light. */
        int calm = cfg->grb_burst == BH_BIRTH_FLASH_OFF;
        float quiet = calm ? .55f : 1.f;
        float hit = tau > 0.f ? rise(3.4, 5.5, tau) : 0.f, later = tau > 0.f ? rise(14., 24., tau) : 0.f;
        l.star[0] = half * co; l.star[1] = half * si; l.star[3] = BHB_IA_DONOR * (1.f + .45f * later - .10f * hit * (1.f - later));
        l.burn[0] = hit * (1.f - .55f * later); l.burn[2] = 1.f - hit; l.burn[3] = 1.f;
        /* Thin gas transmits more as it spreads; the falling opacity bares the
         * layers from outside in. Heat turns into line light after the peak. */
        l.look[0] = tau > 0.f ? 9.f * (1.f - .93f * rise(9., 40., tau)) : 0.f;
        l.look[2] = 1.f - .96f * rise(5., 30., tau);
        l.look[1] = tau > 0.f ? quiet * rise(0., calm ? 12. : 1.6, tau) * (.36f + .06f * rise(6., 26., tau) - .08f * rise(30., 46., tau)) : 0.f;
        l.look[3] = .0058f - .0018f * rise(8., 22., tau);
        l.white[3] = (tau < 0.f ? 1.f : 1.f - rise(0., 1.2, tau)) * .42f;
        /* The companion is a point once the gas is much wider than the orbit. */
        if (l.star[3] * proj[1] * l.px / s.distance > .6f) {
            begin(v, P_STAR, &l);
            glBindVertexArray(v->empty);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            float r = 2.3f * l.star[3], q[3];
            for (int k = 0; k < 3; k++)
                q[k] = (l.star[0] - position[0]) * view[3 * k] + (l.star[1] - position[1]) * view[3 * k + 1] -
                       position[2] * view[3 * k + 2];
            float cx = (q[0] / q[2] * proj[0] * .5f + .5f) * (float)w, cy = (q[1] / q[2] * proj[1] * .5f + .5f) * (float)h;
            float half_box = r / fmaxf(q[2] - r, .1f) * proj[1] * .5f * (float)h + 2.f;
            int x0 = (int)fmaxf(0.f, cx - half_box), y0 = (int)fmaxf(0.f, cy - half_box);
            int x1 = (int)fminf((float)w, cx + half_box), y1 = (int)fminf((float)h, cy + half_box);
            if (q[2] > r && x1 > x0 && y1 > y0) {
                glEnable(GL_SCISSOR_TEST);
                glScissor(x0, y0, x1 - x0, y1 - y0);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                glDisable(GL_SCISSOR_TEST);
            }
            glBlendFunc(GL_ONE, GL_ONE);
        }
        if (blast > 0.f && volume(v, &l, w, h, half_float)) return -1;
        if (l.white[3] > 0.f) {
            points(v, P_DISK, L_DISK, &l, cells);
            points(v, P_STREAM, L_STREAM, &l, cells);
        }
        if (blast > 0.f) {
            points(v, P_GAS, L_GAS, &l, cells);
            if (hit > 0.f) {
                l.wake[0] = .9f * fmaxf(0.f, blast - 3.2f) * .42f; l.wake[1] = .012f + .0040f * blast;
                l.wake[2] = 1.f - later; l.wake[3] = hit * (.55f - .15f * later);
                points(v, P_WAKE, L_WAKE, &l, cells);
            }
        }
        /* The white dwarf: a point of light with a soft glare. */
        l.white[3] = tau < (calm ? 8.f : 1.5f)
                         ? (1.f + (calm ? 0.f : 5.f * s.simmer * s.simmer)) * (1.f - rise(.2, calm ? 8. : 1.5, tau)) : 0.f;
        if (l.white[3] > 0.f) {
            begin(v, P_WHITE, &l);
            glBindVertexArray(v->empty);
            glDrawArrays(GL_POINTS, 0, 1);
        }
    }
    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_3D, 0);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_3D, 0);
    glActiveTexture(GL_TEXTURE0);
    return 0;
}

void bvb_free(BhVoxelBursts *v) {
    int whole = v->whole;
    bvc_end(v);
    for (int i = 0; i < BVB_PROGRAMS; i++) if (v->program[i]) glDeleteProgram(v->program[i]);
    for (int i = 0; i < BVB_LAYERS; i++) {
        if (v->vao[i]) glDeleteVertexArrays(1, &v->vao[i]);
        if (v->vbo[i]) glDeleteBuffers(1, &v->vbo[i]);
    }
    if (v->empty) glDeleteVertexArrays(1, &v->empty);
    if (v->volume) glDeleteTextures(1, &v->volume);
    if (v->noise) glDeleteTextures(1, &v->noise);
    if (v->color) glDeleteTextures(1, &v->color);
    if (v->fbo) glDeleteFramebuffers(1, &v->fbo);
    memset(v, 0, sizeof *v);
    v->whole = whole;
}
