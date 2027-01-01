/* SPDX-License-Identifier: Apache-2.0 */
/* bh_compact_draw.h - the cells of the pulsar and magnetar scenes.
 *
 * A private part of bh_voxel_points.c, included there after its shaders and
 * helpers: it draws with the same camera, star field, float target and glow.
 * See bh_compact.h for the physics and for what is artistic.
 *
 * Gas is drawn twice: as fine cells laid along curves (where two noise fields
 * cross, or along field lines), which gives threads instead of shells, and as
 * a few thousand soft patches in a quarter-size target for the glow between
 * them. */
#ifndef BH_COMPACT_DRAW_H
#define BH_COMPACT_DRAW_H
#include "bh_compact.h"
#include "bh_neutron_star.h"
#include <pthread.h>
#include <stdatomic.h>

enum { C_LOOP, C_LOOP_LINE, C_BEAM, C_BEAM_LINE, C_WIND, C_WIND_LINE, C_TORUS, C_JET, C_CLOUD, C_CLOUD_LINE, C_FIRE, C_FIRE_LINE, C_BURST, C_GAS, C_FIREGAS, C_STAR, C_LAY, C_PROGRAMS };
enum { G_LOOP, G_BEAM, G_WIND, G_TORUS, G_JET, G_THREAD, G_WISP, G_GAS, G_FIRE, G_LAYERS };
enum {
    NC_LOOP = 150000, NC_BEAM = 90000, NC_WIND = 130000, NC_TORUS = 170000, NC_CJET = 70000,
    NC_THREAD = 170000, NC_WISP = 90000, NC_GAS = 8000, NC_FIRE = 190000
};
#define BHC_UNIFORMS 40

struct BhCompact {
    int scene;
    float tint[9];
    GLuint program[C_PROGRAMS];
    GLuint vao[G_LAYERS], vbo[G_LAYERS], line_vbo[G_LAYERS], gas_fbo, gas_color;
    int count[G_LAYERS], pairs[G_LAYERS], gas_width, gas_height;
    const char *name[C_PROGRAMS][BHC_UNIFORMS];
    GLint at[C_PROGRAMS][BHC_UNIFORMS];
    int names[C_PROGRAMS];
    float point_max;
    /* The cells are made on a worker, so that no frame waits for them. The
     * worker sets baked[] last; the frames take the arrays over from there. */
    uint32_t seed;
    pthread_t worker;
    int working;
    atomic_int stop, baked[G_LAYERS];
    float *cells[G_LAYERS], *line[G_LAYERS];
    int cell_count[G_LAYERS], line_count[G_LAYERS], wanted[G_LAYERS], held[G_LAYERS];
    double shown[G_LAYERS]; /* scene time a layer arrived, for its fade */
};

/* ---- cell sources -------------------------------------------------------- */

/* Two smooth fields over the nebula. They cross along curves: the filaments.
 * Space is stretched along the radius, more for the fingers that the
 * Rayleigh-Taylor instability leaves pointing inward than for the cage. */
static void thread_fields(const float P[3], float freq, float radial, uint32_t seed, float n[2])
{
    float x = P[0] / BHC_NEBULA_A, y = P[1] / BHC_NEBULA_A, z = P[2] / BHC_NEBULA_C;
    float rho = sqrtf(x * x + y * y + z * z) + 1e-4f, k = freq / (.35f + .65f * rho), s = radial * rho;
    float a = x * k + .71f * s, b = y * k - .43f * s, c = z * k + .56f * s;
    for (int i = 0; i < 2; ++i) {
        uint32_t h = seed + 977u * (uint32_t)i;
        n[i] = noise3(a + 20.f, b + 20.f, c + 20.f, h) - .5f +
               .30f * (noise3(a * 2.7f + 40.f, b * 2.7f + 40.f, c * 2.7f + 40.f, h + 31u) - .5f);
    }
}

/* One Newton step toward the curve n = 0; returns the size of the residual and
 * the direction of the curve. */
static float thread_step(float P[3], float freq, float radial, uint32_t seed, float along[3])
{
    const float h = 3.f;
    float n[2], q[2], g[2][3];
    thread_fields(P, freq, radial, seed, n);
    for (int k = 0; k < 3; ++k) {
        float Q[3] = {P[0], P[1], P[2]};
        Q[k] += h;
        thread_fields(Q, freq, radial, seed, q);
        g[0][k] = (q[0] - n[0]) / h; g[1][k] = (q[1] - n[1]) / h;
    }
    float aa = 0.f, bb = 0.f, ab = 0.f;
    for (int k = 0; k < 3; ++k) { aa += g[0][k] * g[0][k]; bb += g[1][k] * g[1][k]; ab += g[0][k] * g[1][k]; }
    float det = aa * bb - ab * ab;
    if (det < 1e-3f * aa * bb + 1e-20f) return 1.f;
    float u = (n[0] * bb - n[1] * ab) / det, v = (n[1] * aa - n[0] * ab) / det, length2 = 0.f;
    float d[3];
    for (int k = 0; k < 3; ++k) { d[k] = u * g[0][k] + v * g[1][k]; length2 += d[k] * d[k]; }
    float limit = 40.f / fmaxf(40.f, sqrtf(length2));
    for (int k = 0; k < 3; ++k) P[k] -= limit * d[k];
    along[0] = g[0][1] * g[1][2] - g[0][2] * g[1][1];
    along[1] = g[0][2] * g[1][0] - g[0][0] * g[1][2];
    along[2] = g[0][0] * g[1][1] - g[0][1] * g[1][0];
    float l = sqrtf(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]) + 1e-20f;
    for (int k = 0; k < 3; ++k) along[k] /= l;
    return fabsf(n[0]) + fabsf(n[1]);
}

/* Random order, so that the first cells of a layer are a fair sample of it. */
static void shuffle(float *v, int n, int width, uint32_t seed)
{
    Rng r = {seed * 2246822519u + (uint32_t)n};
    float hold[16];
    for (int i = n - 1; i > 0; --i) {
        int j = (int)(rnd(&r) * (float)(i + 1));
        if (j >= i) continue;
        memcpy(hold, v + (size_t)width * i, sizeof(float) * width);
        memcpy(v + (size_t)width * i, v + (size_t)width * j, sizeof(float) * width);
        memcpy(v + (size_t)width * j, hold, sizeof(float) * width);
    }
}

static float nebula_radius(const float P[3])
{
    float x = P[0] / BHC_NEBULA_A, y = P[1] / BHC_NEBULA_A, z = P[2] / BHC_NEBULA_C;
    return sqrtf(x * x + y * y + z * z);
}

/* ejecta: the red, gold and teal threads of the exploded star around the
 * nebula. Otherwise the pale wisps of the synchrotron gas inside it. line
 * gets the same threads as segments, two cells each. */
static float *bake_threads(uint32_t seed, int ejecta, int want, int *count, float **line, int *lines, atomic_int *stop)
{
    float *v = malloc(sizeof(float) * 8 * (size_t)want), *e = malloc(sizeof(float) * 16 * (size_t)want);
    if (!v || !e) { free(v); free(e); return NULL; }
    int m = 0;
    Rng r = {seed * 2654435761u + (ejecta ? 71u : 171u)};
    int n = 0;
    for (int guard = 0; n < want && guard < want && !atomic_load(stop); ++guard) {
        int finger = rnd(&r) < .42f;
        float freq = ejecta ? (finger ? 9.f : 5.2f) : 3.4f, radial = ejecta ? (finger ? 1.6f : 6.5f) : 5.f;
        uint32_t field = seed ^ (ejecta ? finger ? 0x501u : 0x502u : 0x503u);
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z);
        float rho = ejecta ? 1.f - .46f * powf(rnd(&r), 1.4f) : .22f + .66f * sqrtf(rnd(&r));
        float P[3] = {rho * s * cosf(a) * BHC_NEBULA_A, rho * s * sinf(a) * BHC_NEBULA_A, rho * z * BHC_NEBULA_C};
        float T[3] = {0, 0, 1}, rest = 1.f;
        for (int i = 0; i < 5 && rest > .012f; ++i) rest = thread_step(P, freq, radial, field, T);
        if (rest > .04f) continue;
        rho = nebula_radius(P);
        /* The outline is ragged: some sides reach out farther than others. */
        float reach = .80f + .32f * noise3(P[0] / 260.f + 9.f, P[1] / 260.f + 9.f, P[2] / 260.f + 9.f, seed ^ 0x511u);
        if (rho > (ejecta ? reach : .86f * reach) || rho < (ejecta ? .42f : .16f)) continue;
        float bundle = noise3(P[0] / 120.f + 30.f, P[1] / 120.f + 30.f, P[2] / 120.f + 30.f, seed ^ 0x512u);
        if (rnd(&r) > .12f + 1.5f * bundle * bundle) continue;
        float kind = noise3(P[0] / 210.f + 50.f, P[1] / 210.f + 50.f, P[2] / 210.f + 50.f, seed ^ 0x513u) +
                     .16f * (rnd(&r) - .5f) + .35f * (.8f - rho);
        float rgb[3], side = rnd(&r) < .5f ? -1.f : 1.f, width = ejecta ? 1.1f + 2.6f * rnd(&r) * rnd(&r) : 5.f + 9.f * rnd(&r);
        if (!ejecta) { rgb[0] = .42f + .25f * kind; rgb[1] = .55f + .2f * kind; rgb[2] = 1.f; }
        else if (kind < .46f) { rgb[0] = 1.f; rgb[1] = .20f; rgb[2] = .07f; }       /* H-alpha, [N II] */
        else if (kind < .60f) { rgb[0] = 1.f; rgb[1] = .52f; rgb[2] = .13f; }      /* [S II], He */
        else { rgb[0] = .22f; rgb[1] = .86f; rgb[2] = .62f; }                      /* [O III] */
        int steps = 5 + (int)(16.f * rnd(&r));
        float strength = .35f + 1.5f * bundle * rnd(&r), aside[3], last[8] = {0};
        for (int k = 0; k < 3; ++k) aside[k] = 1.5f * width * gauss(&r);
        for (int i = 0; i < steps && n < want; ++i) {
            float taper = sinf(3.14159f * ((float)i + .5f) / (float)steps), w = width * (1.3f - .6f * taper);
            float knot = rnd(&r) < .02f ? 3.5f : 1.f;
            float flux = strength * (.35f + .65f * taper) * (.5f + rnd(&r)) * knot;
            float step = 2.f + 4.f * rnd(&r), here[8];
            put(here, 0, P[0] + taper * aside[0], P[1] + taper * aside[1], P[2] + taper * aside[2], last[3],
                rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, 1.f);
            if (!i) here[3] = rnd(&r);
            else if (m < want) {
                memcpy(e + 16 * m, last, sizeof last);
                memcpy(e + 16 * m++ + 8, here, sizeof here);
            }
            memcpy(last, here, sizeof last);
            put(v, n++, P[0] + w * gauss(&r), P[1] + w * gauss(&r), P[2] + w * gauss(&r), rnd(&r),
                rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, knot > 1.f ? 1.8f : 1.f + .5f * rnd(&r));
            for (int k = 0; k < 3; ++k) P[k] += side * step * T[k];
            float old[3] = {T[0], T[1], T[2]}, from[3] = {P[0], P[1], P[2]}, moved = 0.f;
            if (thread_step(P, freq, radial, field, T) > .25f) break;
            for (int k = 0; k < 3; ++k) moved += (P[k] - from[k]) * (P[k] - from[k]);
            if (moved > step * step) break; /* the curve ends or turns too sharply here */
            if (T[0] * old[0] + T[1] * old[1] + T[2] * old[2] < 0.f) side = -side;
        }
    }
    shuffle(v, n, 8, seed);
    shuffle(e, m, 16, seed + 1u);
    *count = n; *line = e; *lines = m;
    return v;
}

/* Soft patches: synchrotron gas bunched by ridged noise, then the faint gas
 * that the threads of ejecta run through, in their colors. */
static float *bake_gas(uint32_t seed, const float *thread, int threads, int *count)
{
    float *v = malloc(sizeof(float) * 8 * NC_GAS);
    if (!v) return NULL;
    Rng r = {seed * 40503u + 271u};
    int n = 0;
    for (int guard = 0; n < NC_GAS * 5 / 11 && guard < 60 * NC_GAS; ++guard) {
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z), rho = .92f * powf(rnd(&r), .5f);
        float x = rho * s * cosf(a), y = rho * s * sinf(a);
        z *= rho;
        float d = ridged(x * 2.6f + 7.f, y * 2.6f + 7.f, z * 2.6f + 7.f, seed ^ 0x521u, 3);
        d = smooth(.38f, .85f, d) * (1.f - .75f * smooth(.45f, .95f, rho));
        if (rnd(&r) > d) continue;
        float outer = smooth(.35f, .9f, rho), flux = .5f + .8f * rnd(&r);
        put(v, n++, x * BHC_NEBULA_A, y * BHC_NEBULA_A, z * BHC_NEBULA_C, rnd(&r),
            flux * (.30f + .16f * outer), flux * (.52f - .18f * outer), flux * (1.f - .25f * outer),
            34.f + 80.f * rnd(&r) * (.4f + rho));
    }
    while (thread && threads > 0 && n < NC_GAS) {
        const float *q = thread + 8 * (int)(rnd(&r) * .999f * (float)threads);
        float flux = 1.1f * (.4f + rnd(&r)), top = fmaxf(q[4], fmaxf(q[5], q[6])) + 1e-6f;
        put(v, n++, q[0] + 5.f * gauss(&r), q[1] + 5.f * gauss(&r), q[2] + 5.f * gauss(&r), rnd(&r),
            flux * (q[4] / top + .10f), flux * (q[5] / top + .08f), flux * (q[6] / top + .14f), 11.f + 26.f * rnd(&r));
    }
    shuffle(v, n, 8, seed + 2u);
    *count = n;
    return v;
}

/* Field lines in bundles: place along the line, reach L in r_s, longitude; then
 * light, angle and offset of the strand in its bundle, size. */
static float *bake_loops(uint32_t seed, int magnetar, int *count)
{
    enum { BUNDLES = 58, STRANDS = 9 };
    float *v = malloc(sizeof(float) * 8 * NC_LOOP);
    if (!v) return NULL;
    Rng r = {seed * 668265263u + 311u};
    float L[BUNDLES], phi[BUNDLES], light[BUNDLES], strand[BUNDLES][STRANDS][3];
    for (int b = 0; b < BUNDLES; ++b) {
        int near_part = magnetar && b % 5 < 3; /* most stand on the strained patch */
        L[b] = magnetar ? 4.1f + 8.6f * powf(rnd(&r), near_part ? .9f : 1.5f) : 4.2f + 9.f * rnd(&r);
        phi[b] = near_part ? .62f * gauss(&r) : 6.2831853f * rnd(&r);
        light[b] = (near_part ? .8f : .4f) + .7f * rnd(&r) * rnd(&r);
        for (int k = 0; k < STRANDS; ++k) {
            strand[b][k][0] = 6.2831853f * rnd(&r); strand[b][k][1] = .12f + .88f * sqrtf(rnd(&r));
            strand[b][k][2] = .25f + 1.3f * rnd(&r) * rnd(&r);
        }
    }
    for (int i = 0; i < NC_LOOP; ++i) {
        int b = (int)(rnd(&r) * BUNDLES) % BUNDLES, k = (int)(rnd(&r) * STRANDS) % STRANDS;
        const float *q = strand[b][k];
        put(v, i, rnd(&r), L[b], phi[b], rnd(&r), light[b] * q[2] * (.5f + rnd(&r)),
            q[0] + .10f * gauss(&r), q[1] + .035f * gauss(&r), 1.f + .7f * rnd(&r));
    }
    *count = NC_LOOP;
    return v;
}

/* Cells whose places are all made in the vertex shader. */
static float *bake_random(uint32_t seed, int n, int *count)
{
    float *v = malloc(sizeof(float) * 8 * (size_t)n);
    if (!v) return NULL;
    Rng r = {seed * 374761393u + (uint32_t)n};
    for (int i = 0; i < n; ++i)
        put(v, i, rnd(&r), rnd(&r), gauss(&r), rnd(&r), .5f + rnd(&r), gauss(&r), rnd(&r), 1.f + .7f * rnd(&r));
    *count = n;
    return v;
}

/* The torus: arcs and threads that run around the spin axis, frozen into the
 * outflow. x: place in the flow, phi, height, random; light, ring share... */
static float *bake_torus(uint32_t seed, int *count, atomic_int *stop)
{
    float *v = malloc(sizeof(float) * 8 * NC_TORUS);
    if (!v) return NULL;
    Rng r = {seed * 1274126177u + 91u};
    int n = 0;
    for (long guard = 0; n < NC_TORUS && guard < 40L * NC_TORUS && !atomic_load(stop); ++guard) {
        float x = rnd(&r), phi = 6.2831853f * rnd(&r), h = gauss(&r), cx = cosf(phi), sy = sinf(phi);
        float arc = ridged(cx * 1.5f + 4.f, sy * 1.5f + 4.f, x * 15.f + .8f * h, seed ^ 0x531u, 3);
        float lump = noise3(cx * 2.2f + 9.f, sy * 2.2f + 9.f, x * 5.f, seed ^ 0x532u);
        float d = smooth(.42f, .88f, arc);
        d *= d * (.2f + 1.3f * lump);
        if (rnd(&r) * .8f > d) continue;
        put(v, n++, x, phi, h, rnd(&r), (.4f + 1.2f * d) * (.5f + rnd(&r)), 0.f, rnd(&r), 1.f + .6f * rnd(&r));
    }
    *count = n;
    return v;
}

/* Pair plasma on the inner field lines: place along the line, depth, longitude
 * from the site; threads along the field by ridged noise across it. */
static float *bake_fire(uint32_t seed, int *count, atomic_int *stop)
{
    float *v = malloc(sizeof(float) * 8 * NC_FIRE);
    if (!v) return NULL;
    Rng r = {seed * 3266489917u + 47u};
    int n = 0;
    for (long guard = 0; n < NC_FIRE && guard < 40L * NC_FIRE && !atomic_load(stop); ++guard) {
        float s = rnd(&r), l = powf(rnd(&r), .75f), p = 2.f * rnd(&r) - 1.f;
        float d = ridged(p * 13.f + 21.f, l * 8.f + 11.f, s * 1.5f, seed ^ 0x541u, 3);
        float lump = noise3(p * 3.f + 21.f, l * 3.f + 21.f, s * 5.f, seed ^ 0x542u);
        d = smooth(.55f, .95f, d);
        d = (.03f + d * d) * (.15f + 1.7f * lump * lump) * (1.f - .8f * p * p);
        if (rnd(&r) * .55f > d) continue;
        put(v, n++, s, l, p, rnd(&r), (.35f + 1.6f * d) * (.5f + rnd(&r)), 6.2831853f * rnd(&r), rnd(&r), 1.f + .8f * rnd(&r));
    }
    *count = n;
    return v;
}

/* ---- shaders, after VS_COMMON and BNS_HIDE ------------------------------- */

static const char CS_COMMON[] =
"uniform mat3 u_basis;\n"  /* magnetic frame, turning with the star */
"uniform vec4 u_a,u_b,u_c;\n"
"uniform mat3 u_tint;\n" /* the visit's false-color set */
/* tinted() comes before the #define, so the emit() inside it is the real one:
 * a macro does not reach text above it. */
"void tinted(vec3 d,vec3 c,float s){emit(d,u_tint*c,s);}\n"
"#define emit tinted\n"
"const float WAVE=30.,SHOCK=150.;\n"
"float h1(float x){return fract(sin(x*127.1)*43758.5453);}\n"
/* A cell near the star: bent light, hidden when the star is in the way. */
"bool nearStar(vec3 P,out vec3 dir,out vec3 k,out float mu){\n"
" if(!image(P,0,dir,k,mu))return false;\n"
" mu=min(mu,3.);return !behind(P,k);}\n"
/* Flux of a cell of fixed output, seen from a distance ref as it is baked. */
"void place(vec3 P,vec3 dir,vec3 rgb,float size,float ref,float cap){\n"
" float d=length(P-u_cam),g=min(ref*ref/(d*d),cap);\n"
" emit(dir,rgb*g*smoothstep(0.,.05*ref,d),size*clamp(sqrt(g),1.,5.));}\n"
/* The same for what surrounds the star: nothing hangs before the lens. */
"void stage(vec3 P,vec3 dir,vec3 rgb,float size,float ref,float cap){\n"
" float near=smoothstep(.22,.75,length(P-u_cam)/length(u_cam));\n"
" if(near<=0.){hide();return;}\n"
" place(P,dir,rgb*near,size,ref,cap);}\n";

static const char CS_LOOP[] =
/* u_a: story seconds since the flare (large negative: never), twist, size,
 * light; u_b: stress, flash, drift of the light, 1 for the magnetar. */
"void main(){\n"
" float L0=a_p0.y,id=h1(L0),dir1=a_p1.y>3.14159?1.:-1.;\n"
" float s=fract(a_p0.x+dir1*u_time*.035*(.5+id));\n"
" s=min(s+float(gl_VertexID&1)*u_streak,1.);\n"
" float tb=u_a.x-1.6*id-.05*L0,snapped=step(0.,tb)*u_b.w,ease=exp(-max(tb,0.)*.9);\n"
" float settle=snapped*(1.-ease*cos(max(tb,0.)*3.6));\n"
" float grow=mix(u_a.z,.62,settle),twist=mix(u_a.y,.25,settle);\n"
" float L=max(L0*mix(1.,grow,u_b.w),3.25);\n"
" float mid=(s-.5)*5.,apex=exp(-mid*mid);\n"
/* Strands wind about their bundle; the more twist, the tighter the braid. */
" float braid=a_p1.y+(5.+4.*twist)*(s-.5)+.35*u_time*(id-.5);\n"
" float wob=.05*sin(u_time*(1.1+id)+9.*s+id*40.)*(1.+2.*u_b.x*u_b.w);\n"
" L=max(L*(1.+.085*a_p1.z*cos(braid)+wob*apex),NS);\n"
" float th0=asin(sqrt(NS/L)),th=mix(th0,PI-th0,s);\n"
" float ph=a_p0.z+.115*a_p1.z*sin(braid)+twist*(s-.5)*(1.6-.05*L0);\n"
" float st=sin(th),r=L*st*st;\n"
" vec3 lp=vec3(r*st*cos(ph),r*st*sin(ph),r*cos(th));\n"
" float quiet=1.,out1=0.;\n"
" if(snapped>0.&&tb>9.&&a_p0.w>.42)quiet=mix(1.,smoothstep(9.,24.,tb),(1.-smoothstep(.12,.30,abs(s-.5))));\n"
" else if(snapped>0.){\n"
/* The top of a broken line leaves as a curling blob; the rest snaps back. */
"  out1=step(.42,a_p0.w)*(1.-smoothstep(.12,.30,abs(s-.5)));\n"
"  if(u_streak>0.&&out1>.02&&tb>.25){hide();return;}\n"
"  if(out1>0.){\n"
"   vec3 o=normalize(lp);float go=tb*(5.5+4.5*fract(a_p0.w*7.3));\n"
"   vec3 e=normalize(cross(o,vec3(.2,.3,.93)));float curl=a_p1.y+5.*tb/(1.+.3*tb)+a_p0.w*9.;\n"
"   lp+=o*go*out1+(e*cos(curl)+cross(o,e)*sin(curl))*(.35+.55*go*a_p1.z*.4)*out1;\n"
"   quiet=mix(1.,exp(-tb/1.9)*2.2*(1.-smoothstep(6.,9.,tb)),out1);}\n"
" }\n"
" vec3 P=u_basis*lp,dir,k;float mu;\n"
" if(length(P)<NS*1.004||!nearStar(P,dir,k,mu)){hide();return;}\n"
/* Light runs along the lines in pulses, brighter near the feet. */
" float run=pow(.5+.5*sin(18.*s-dir1*u_time*(1.6+2.*id)+id*50.),4.);\n"
" float feet=exp(-min(s,1.-s)*9.),hot=u_b.x*u_b.w;\n"
" float snapglow=u_b.w*step(0.,tb)*exp(-max(tb,0.)/.9)*(.4+2.2*apex);\n"
" float light=(.28+.75*run+.9*feet)*(1.+1.5*hot)*quiet+7.*snapglow;\n"
" vec3 cool=mix(vec3(.10,.30,1.),vec3(.16,.72,1.),id),live=mix(vec3(.62,.22,1.),vec3(1.,.30,.72),id);\n"
" vec3 col=mix(cool,live,clamp(hot*(.45+.75*id)+.25*feet*u_b.w,0.,1.));\n"
" col=mix(col,vec3(1.,.93,.86),clamp(snapglow*.7+out1*exp(-max(tb,0.)/1.8)*.8,0.,.9));\n"
" place(P,dir,col*a_p1.x*light*u_a.w*mu,a_p1.w,u_c.x,6.);}\n";

static const char CS_BEAM[] =
/* The lighthouse: two hollow cones along the magnetic axis. What leaves the
 * star keeps its heading while the star turns on, so the beam trails off into
 * a spiral with the wavelength of the wind. u_a: turn angle, tilt, light. */
"void main(){\n"
" float side=a_p1.z<.5?-1.:1.,u=fract(a_p0.x+u_time*.045*(.8+.4*a_p0.w));\n"
" u=max(u-float(gl_VertexID&1)*u_streak,.0);\n"
" float r=NS+.05+165.*u*u;\n"
" float ph=u_a.x-(r-NS)*2.*PI/WAVE,ang=(floor(a_p0.y*17.)+.10*a_p1.y)*.3696+2.6*log(r)-.5*u_time+side;\n"
" vec3 m=vec3(sin(u_a.y)*cos(ph),sin(u_a.y)*sin(ph),cos(u_a.y)),e=vec3(-sin(ph),cos(ph),0.),q=cross(m,e);\n"
" float w=(.05+.085*r)*(.35+.65*h1(floor(a_p0.y*17.)))+.006*r*a_p0.z;\n"
" vec3 P=side*r*m+w*(cos(ang)*e+sin(ang)*q),dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();return;}\n"
" float flow=2.*PI*(r-5.2*u_time)/9.,bunch=.25+.9*pow(.5+.5*sin(flow+40.*h1(floor(a_p0.y*17.)+.5)),2.);\n"
/* Brighter when it sweeps over the viewer, gently. */
" float face=pow(max(0.,dot(normalize(side*m),k)),6.);\n"
" float light=a_p1.x*bunch*(1.+1.6*face)*(.35+1.4*exp(-(r-NS)/7.))*exp(-r/62.)*(1.-smoothstep(.8,1.,u))*smoothstep(0.,.06,u);\n"
" vec3 col=mix(vec3(.80,.86,1.),mix(vec3(.30,.48,1.),vec3(.62,.38,1.),h1(floor(a_p0.y*17.)+3.)),smoothstep(3.,22.,r));\n"
" stage(P,dir,col*light*u_a.z*mu*(1.+r*.03),a_p1.w,u_c.x,4.);}\n";

static const char CS_WIND[] =
/* The striped wind: the current sheet between the two magnetic hemispheres of
 * an oblique rotator, a surface that ripples up and down as it leaves
 * (cos(theta) = sin(tilt) sin(phase)), broken into threads and islands. */
"void main(){\n"
" float u=fract(a_p0.x+u_time*.026),r=12.+(SHOCK-14.)*u,ph=a_p0.y*2.*PI+float(gl_VertexID&1)*u_streak*(.4+a_p0.w);\n"
" float go=ph-u_a.x+r*2.*PI/WAVE,launch=a_p0.x*37.;\n"
" float tilt=u_a.y;\n" /* the sheet follows the same magnetic axis as the beams */
/* Tearing: the sheet gathers into ropes with voids between them. */
" float rope=sin(go*2.+3.*sin(ph*3.+launch))+.7*sin(ph*11.+launch*3.)+.5*sin(ph*23.-launch*5.);\n"
" float dense=smoothstep(-.3,1.5,rope);if(a_p0.w>.08+dense){hide();return;}\n"
" float lat=tilt*sin(go)+.020*a_p0.z+.035*sin(ph*7.+launch*2.+u_time*.7);\n"
" vec3 v=vec3(cos(lat)*cos(ph),cos(lat)*sin(ph),sin(lat)),P=r*v,dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();return;}\n"
" float dop=.866/(1.-.5*dot(v,k));\n"
" float crest=.45+1.1*pow(abs(cos(go)),3.);\n"
" float light=a_p1.x*crest*dop*dop*smoothstep(12.,20.,r)*(1.-smoothstep(SHOCK*.8,SHOCK,r))*(.35+22./r);\n"
" vec3 col=mix(mix(vec3(.22,.52,1.),vec3(.60,.40,1.),.5+.5*sin(go)),vec3(.8,.94,1.),clamp(dense*.5+.3*(dop-1.),0.,.7));\n"
" stage(P,dir,col*light*u_a.z*mu,a_p1.w,u_c.x,3.);}\n";

static const char CS_TORUS[] =
/* Behind the shock the wind lights up: the knotted inner ring, then wisps that
 * drift out into the torus. The side that comes toward the viewer is brighter. */
"void main(){\n"
" float x=fract(a_p0.x+u_time*.0075),ph=a_p0.y,seam=smoothstep(0.,.06,x)*(1.-smoothstep(.72,1.,x));\n"
" float ring=step(a_p0.w,.16),r=SHOCK+150.*pow(x,.85);\n"
" r*=1.+.035*sin(3.*ph+a_p0.x*9.)+.02*sin(7.*ph-a_p0.x*21.);\n"
" float h=a_p0.z*(5.+34.*x)+10.*x*sin(2.*ph+a_p0.x*17.);\n"
" float knots=1.;\n"
" if(ring>.5){r=SHOCK*(1.+.012*a_p0.z+.02*sin(5.*ph+.2*u_time));h=2.6*a_p0.z*(.4+a_p1.z);seam=1.;\n"
"  knots=.12+2.6*pow(.5+.5*sin(ph*13.+2.*sin(ph*3.+.13*u_time)+1.2*sin(ph*5.)),5.);}\n"
" vec3 out1=vec3(cos(ph),sin(ph),0.),P=vec3(r*out1.xy,h),dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();return;}\n"
" float dop=.87/(1.-.49*dot(out1,k));dop=dop*dop*sqrt(dop);\n"
" float light=a_p1.x*seam*knots*dop*(1.-.45*x);\n"
" vec3 col=mix(vec3(.80,.90,1.),vec3(.34,.44,1.),clamp(x*1.2-.35*(dop-1.),0.,1.));\n"
" stage(P,dir,col*light*u_a.z*mu,a_p1.w,u_c.x,3.);}\n";

static const char CS_JET[] =
/* Jets along the spin axis: a bright core in a helix of threads, bent by the
 * kink instability more and more with height, and slowly whipping. */
"void main(){\n"
" float side=a_p1.z<.5?-1.:1.,u=fract(a_p0.x+u_time*.017*(.85+.3*a_p0.w)),z=NS*3.+560.*pow(u,1.25);\n"
" float grow=z/560.,ph=a_p0.y*2.*PI,strand=floor(a_p0.w*5.);\n"
" float R=(1.6+.052*z)*(.18+.40*abs(a_p0.z));\n"
" if(a_p0.w<.55){ph=strand*1.2566+z*.035-.5*u_time+.22*a_p0.z;R=(1.6+.052*z)*(.72+.12*a_p1.y);}\n"
" vec2 bend1=vec2(sin(z*.0125*side+.11*u_time),cos(z*.0165-.09*u_time*side))*95.*grow*grow+\n"
"  vec2(sin(z*.041+.31*u_time),cos(z*.037*side-.27*u_time))*13.*grow;\n"
" vec3 P=vec3(R*cos(ph)+bend1.x,R*sin(ph)+bend1.y,z*side),dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();return;}\n"
" float dop=.917/(1.-.4*side*k.z);\n"
" float knot=.35+1.3*pow(.5+.5*sin(z*.085-1.25*u_time+2.*sin(z*.023)+a_p0.w),3.);\n"
" float light=a_p1.x*knot*dop*dop*dop*smoothstep(0.,.05,u)*pow(1.-u,1.2);\n"
" vec3 col=mix(vec3(.84,.92,1.),vec3(.40,.42,1.),clamp(u*1.1+.1*a_p0.z,0.,1.));\n"
" stage(P,dir,col*light*u_a.z*mu,a_p1.w,u_c.x,3.);}\n";

static const char CS_CLOUD[] =
/* Nebula cells hang nearly still; the hot gas inside pushes them out. */
"void main(){\n"
" vec3 P=a_p0.xyz*(1.+.006*sin(u_time*.12+a_p0.w*6.28));\n"
" P+=u_a.y*vec3(sin(P.y*.021+u_time*.23),sin(P.z*.019+u_time*.19),sin(P.x*.023-u_time*.21));\n"
" vec3 v=P-u_cam;float d=length(v);\n"
" if(dot(v,u_view[2])<.3*d+4.){hide();return;}\n" /* never a segment across the eye plane */
" float light=1.+.35*sin(u_time*.5*(.5+a_p0.w)+a_p0.w*40.);\n"
" if(u_streak>0.)light*=smoothstep(90.,620.,d);\n" /* up close a line would look like a wire */
" place(P,v/d,a_p1.rgb*light*u_a.z,a_p1.w,u_c.x,5.);}\n";

static const char CS_FIRE[] =
/* Pair plasma that the magnetic field cannot let go: cells on closed lines
 * below u_a.x, which shrinks as the plasma shines itself away. */
"void main(){\n"
" float reach=u_a.x,l=a_p0.y,s=min(a_p0.x+float(gl_VertexID&1)*u_streak*(.4+a_p0.w),1.),rise=u_time*(.16+.12*a_p0.w);\n"
" float L=NS*1.03+(reach-NS)*l;\n"
" float th0=asin(sqrt(min(NS/L,1.))),th=mix(th0,PI-th0,s),ph=a_p0.z*1.25+.09*sin(5.*l+7.*s+rise*3.);\n"
" float st=sin(th),r=L*st*st;\n"
/* Convection rolls: small, and never off the field lines by much. */
" vec3 roll=vec3(sin(9.*th+rise*5.+a_p0.z*8.),sin(7.*ph-rise*4.+l*9.),cos(8.*th+rise*4.5+l*6.))*.11*(reach-NS)*l*st;\n"
" vec3 lp=vec3(r*st*cos(ph),r*st*sin(ph),r*cos(th))+roll,P=u_basis*lp,dir,k;float mu;\n"
" if(length(P)<NS*1.003||!nearStar(P,dir,k,mu)){hide();return;}\n"
" vec3 axis=u_basis*vec3(1.,0.,0.);\n"
/* Light leaves best between the field lines, over the open side. */
" float pulse=.55+.85*pow(max(0.,.5+.5*dot(axis,k)),2.)+.5*pow(abs(dot(u_basis[2],k)),6.);\n"
" float cell=.55+.9*pow(.5+.5*sin(12.*ph+9.*l-rise*7.+5.*s),2.);\n"
" float edge=smoothstep(.55,1.,l);\n"
" float light=a_p1.x*pulse*cell*(1.5-.7*edge)*u_a.y;\n"
" vec3 core=mix(vec3(1.,.66,.30),vec3(.92,.95,1.),u_a.w),rim=mix(vec3(1.,.16,.05),vec3(1.,.55,.30),u_a.w);\n"
" vec3 col=mix(core,rim,clamp(edge*.9+.35*(a_p1.z-.5),0.,1.));\n"
" place(P,dir,col*light*u_a.z*mu,a_p1.w,u_c.x,6.);}\n";

static const char CS_BURST[] =
/* The outflow of the first second: rays bunched into sprays, drawn as streaks. */
"void main(){\n"
" float t=u_a.x,ray=floor(a_p0.y*46.),z=2.*h1(ray+.3)-1.,a=6.2831853*h1(ray+7.7);\n"
" float wide=.03+.13*h1(ray+11.)*h1(ray+2.);\n"
" vec3 v=normalize(vec3(sqrt(1.-z*z)*vec2(cos(a),sin(a)),z)+wide*vec3(a_p0.z,a_p1.y,2.*a_p0.w-1.)+.8*u_basis[0]);\n"
" float go=(3.+15.*a_p0.x*(.4+.6*h1(ray+3.)))*max(t-.25*h1(ray+5.),0.)-float(gl_VertexID&1)*u_streak*(.5+a_p0.w);\n"
" if(go<0.){hide();return;}\n"
" vec3 P=v*(NS+go)+.035*go*sin(go*vec3(.9,.7,.8)+ray*vec3(1.,2.,3.)+3.*a_p0.w),dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();return;}\n"
" float light=a_p1.x*(.1+1.6*pow(.5+.5*sin(go*1.7+ray*4.),3.))*exp(-t/1.7)*smoothstep(0.,.4,t)/(1.+.03*go);\n"
" vec3 col=mix(vec3(1.,.90,.80),vec3(.45,.55,1.),clamp(go*.035+.4*a_p0.w,0.,1.));\n"
" place(P,dir,col*light*u_a.z*mu,a_p1.w,u_c.x,4.);}\n";

/* Soft patches: a world-size disk of gas, torn by noise in the fragment. */
static const char CS_PATCH[] =
"out vec3 v_puff;\n"
"void puff(vec3 P,vec3 rgb,float radius,float seed){\n"
" vec3 q=(P-u_cam)*u_view;v_puff=vec3(seed*61.,h1(seed)*6.2832,0.);\n"
" if(q.z<radius*.35){hide();return;}\n"
" float s=radius/q.z*u_proj.y*u_a.w;\n" /* u_a.w: target height in pixels */
" gl_Position=vec4(q.x/q.z*u_proj.x+u_proj.z,q.y/q.z*u_proj.y+u_proj.w,0.,1.);\n"
" float cut=min(s,u_c.y);gl_PointSize=max(cut,1.);\n"
" v_color=vec4(u_tint*rgb*u_gain*min(1.,s*s)*smoothstep(radius*.35,radius*1.6,q.z),1.);}\n";

static const char CS_GAS[] =
"void main(){\n"
" vec3 P=a_p0.xyz+14.*vec3(sin(u_time*.10+a_p0.w*20.),sin(u_time*.08+a_p0.w*31.),sin(u_time*.09+a_p0.w*43.));\n"
/* Seen from its middle the gas is all around: thin it out for the close views. */
" puff(P,a_p1.rgb*u_a.z,a_p1.w,a_p0.w);}\n";

static const char CS_FIREGAS[] =
"void main(){\n"
" float L=NS*1.05+(u_a.x-NS)*a_p0.y,th0=asin(sqrt(min(NS/L,1.))),th=mix(th0,PI-th0,a_p0.x),ph=a_p0.z*1.25;\n"
" float st=sin(th),r=L*st*st;\n"
" vec3 P=u_basis*vec3(r*st*cos(ph),r*st*sin(ph),r*cos(th)),dir,k;float mu;\n"
" if(!nearStar(P,dir,k,mu)){hide();v_puff=vec3(0.);return;}\n"
" float pulse=.5+.8*pow(max(0.,.5+.5*dot(u_basis[0],k)),2.);\n"
" vec3 col=mix(vec3(1.,.34,.09),vec3(1.,.72,.42),u_b.x*(1.-.5*a_p0.y));\n"
" puff(P,col*a_p1.x*pulse*u_a.y*u_a.z,.30+.55*a_p1.z*(u_a.x-NS)*.4,a_p0.w+u_time*.004);}\n";

static const char CF_PATCH[] =
"#version 300 es\n"
"precision highp float;\n"
"in vec4 v_color;in vec3 v_puff;out vec4 o;\n"
"float h2(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}\n"
"float n2(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);\n"
" return mix(mix(h2(i),h2(i+vec2(1,0)),f.x),mix(h2(i+vec2(0,1)),h2(i+vec2(1,1)),f.x),f.y);}\n"
"void main(){\n"
" vec2 p=gl_PointCoord*2.-1.;float r2=dot(p,p);if(r2>1.)discard;\n"
" float c=cos(v_puff.y),s=sin(v_puff.y);vec2 q=mat2(c,s,-s,c)*p*vec2(1.2,3.1)+v_puff.x;\n"
" float w=1.-abs(2.*n2(q*1.7+n2(q*2.3))-1.);\n"
" float f=1.-r2;o=vec4(v_color.rgb*f*f*(.12+1.5*w*w*w),1.);}\n";

static const char CF_LAY[] =
"#version 300 es\n"
"precision mediump float;\n"
"uniform sampler2D u_source;in vec2 v_uv;out vec4 o;\n"
"void main(){o=vec4(texture(u_source,v_uv).rgb,0.);}\n";

/* ---- GL ------------------------------------------------------------------ */

static GLint bhc_at(BhCompact *c, int program, const char *name)
{
    for (int i = 0; i < c->names[program]; ++i)
        if (c->name[program][i] == name) return c->at[program][i];
    GLint found = glGetUniformLocation(c->program[program], name);
    if (c->names[program] < BHC_UNIFORMS) {
        int i = c->names[program]++;
        c->name[program][i] = name; c->at[program][i] = found;
    }
    return found;
}
#define CU(name) bhc_at(c, program, name)

/* pairs: the leading cells that are also drawn as streaks; line: ready-made
 * segments to use for them instead. Both arrays are freed. */
static int bhc_upload(BhCompact *c, int layer, float *cells, int count, int pairs, float *line)
{
    if (!cells) { free(line); return -1; }
    if (!line && pairs > count) pairs = count;
    float *twice = line;
    if (pairs > 0 && !twice) { /* each cell twice, for the two ends of a streak */
        twice = malloc(sizeof(float) * 16 * (size_t)pairs);
        if (!twice) { free(cells); return -1; }
        for (int i = 0; i < pairs; ++i) {
            memcpy(twice + 16 * i, cells + 8 * i, sizeof(float) * 8);
            memcpy(twice + 16 * i + 8, cells + 8 * i, sizeof(float) * 8);
        }
    }
    glGenVertexArrays(1, &c->vao[layer]);
    glGenBuffers(1, &c->vbo[layer]);
    glBindVertexArray(c->vao[layer]);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    if (pairs > 0) {
        glGenBuffers(1, &c->line_vbo[layer]);
        glBindBuffer(GL_ARRAY_BUFFER, c->line_vbo[layer]);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 16 * pairs, twice, GL_STATIC_DRAW);
    }
    free(twice);
    glBindBuffer(GL_ARRAY_BUFFER, c->vbo[layer]);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 8 * count, cells, GL_STATIC_DRAW);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    free(cells);
    c->count[layer] = count; c->pairs[layer] = pairs;
    return 0;
}

static void compact_free(BhCompact *c)
{
    if (!c) return;
    atomic_store(&c->stop, 1);
    if (c->working) pthread_join(c->worker, NULL);
    for (int i = 0; i < G_LAYERS; ++i) { free(c->cells[i]); free(c->line[i]); }
    for (int i = 0; i < C_PROGRAMS; ++i) if (c->program[i]) glDeleteProgram(c->program[i]);
    for (int i = 0; i < G_LAYERS; ++i) {
        if (c->vao[i]) glDeleteVertexArrays(1, &c->vao[i]);
        if (c->vbo[i]) glDeleteBuffers(1, &c->vbo[i]);
        if (c->line_vbo[i]) glDeleteBuffers(1, &c->line_vbo[i]);
    }
    if (c->gas_fbo) glDeleteFramebuffers(1, &c->gas_fbo);
    if (c->gas_color) glDeleteTextures(1, &c->gas_color);
    free(c);
}

/* vs: up to three parts after VS_COMMON. */
static GLuint bhc_link(const char *a, const char *b, const char *d, const char *fs)
{
    size_t n = strlen(BNS_HIDE) + strlen(a) + strlen(b) + strlen(d) + 1;
    char *body = malloc(n);
    if (!body) return 0;
    snprintf(body, n, "%s%s%s%s", BNS_HIDE, a, b, d);
    GLuint p = link(VS_COMMON, body, fs);
    free(body);
    return p;
}

static void bhc_baked(BhCompact *c, int layer, float *cells, int count, int pairs, float *line)
{
    if (!cells) { free(line); line = NULL; count = pairs = 0; } /* no memory: publish nothing */
    c->cells[layer] = cells; c->line[layer] = line;
    c->cell_count[layer] = count; c->line_count[layer] = pairs;
    atomic_store(&c->baked[layer], 1);
}

/* Makes the cells of the scene, the quick layers first. No GL in here. */
static void *bhc_bake(void *argument)
{
    BhCompact *c = argument;
    uint32_t seed = c->seed;
    int n = 0, magnetar = c->scene == BH_SC_MAGNETAR;
    float *cells = bake_loops(seed, magnetar, &n);
    bhc_baked(c, G_LOOP, cells, n, n * 3 / 5, NULL);
    if (magnetar) {
        cells = bake_random(seed, 26000, &n);
        bhc_baked(c, G_WIND, cells, n, n, NULL);
        cells = bake_fire(seed, &n, &c->stop);
        bhc_baked(c, G_FIRE, cells, n, n * 2 / 5, NULL);
        return NULL;
    }
    cells = bake_random(seed, NC_BEAM, &n);
    bhc_baked(c, G_BEAM, cells, n, n / 2, NULL);
    cells = bake_random(seed + 1u, NC_WIND, &n);
    bhc_baked(c, G_WIND, cells, n, n / 2, NULL);
    cells = bake_random(seed + 2u, NC_CJET, &n);
    bhc_baked(c, G_JET, cells, n, 0, NULL);
    float *line = NULL;
    int lines = 0, patches = 0;
    n = 0;
    cells = bake_threads(seed, 1, NC_THREAD, &n, &line, &lines, &c->stop);
    float *gas = bake_gas(seed, cells, n, &patches);
    bhc_baked(c, G_GAS, gas, patches, 0, NULL);
    bhc_baked(c, G_THREAD, cells, n, lines, line);
    n = 0;
    cells = bake_torus(seed, &n, &c->stop);
    bhc_baked(c, G_TORUS, cells, n, 0, NULL);
    line = NULL; lines = n = 0;
    cells = bake_threads(seed, 0, NC_WISP, &n, &line, &lines, &c->stop);
    bhc_baked(c, G_WISP, cells, n, lines, line);
    return NULL;
}

/* Takes over what the worker has ready: one layer a frame, or all of them,
 * waiting for the worker, when the frame has to be whole. */
static int bhc_collect(BhCompact *c, double time, int whole)
{
    if (whole && c->working) { pthread_join(c->worker, NULL); c->working = 0; }
    for (int i = 0; i < G_LAYERS; ++i) {
        if (!c->wanted[i] || c->held[i] || !atomic_load(&c->baked[i])) continue;
        float *cells = c->cells[i], *line = c->line[i];
        c->cells[i] = c->line[i] = NULL;
        c->held[i] = 1;
        c->shown[i] = whole ? -1e9 : time;
        if (bhc_upload(c, i, cells, c->cell_count[i], c->line_count[i], line)) return -1;
        if (!whole) break;
    }
    return 0;
}

/* A layer that arrives late fades in. */
static float bhc_fade(const BhCompact *c, int layer, double time)
{
    return smooth(0.f, 1.5f, (float)fmin(9., fabs(time - c->shown[layer])));
}

static BhCompact *compact_setup(const BhSceneCfg *cfg)
{
    static const struct { const char *patch, *body; unsigned scenes; } part[C_STAR] = {
        [C_LOOP] = {"", CS_LOOP, 3}, [C_LOOP_LINE] = {"", CS_LOOP, 3},
        [C_BEAM] = {"", CS_BEAM, 1}, [C_BEAM_LINE] = {"", CS_BEAM, 1}, [C_WIND] = {"", CS_WIND, 1}, [C_WIND_LINE] = {"", CS_WIND, 1},
        [C_TORUS] = {"", CS_TORUS, 1}, [C_JET] = {"", CS_JET, 1}, [C_CLOUD] = {"", CS_CLOUD, 1}, [C_CLOUD_LINE] = {"", CS_CLOUD, 1},
        [C_FIRE] = {"", CS_FIRE, 2}, [C_FIRE_LINE] = {"", CS_FIRE, 2}, [C_BURST] = {"", CS_BURST, 2},
        [C_GAS] = {CS_PATCH, CS_GAS, 1}, [C_FIREGAS] = {CS_PATCH, CS_FIREGAS, 2},
    };
    BhCompact *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    int magnetar = cfg->scene == BH_SC_MAGNETAR;
    unsigned mine = magnetar ? 2u : 1u;
    c->scene = cfg->scene;
    GLfloat range[2] = {1.f, 64.f};
    glGetFloatv(GL_ALIASED_POINT_SIZE_RANGE, range);
    c->point_max = range[1];
    for (int i = 0; i < C_STAR; ++i) {
        if (!(part[i].scenes & mine)) continue;
        int lines = i == C_LOOP_LINE || i == C_BEAM_LINE || i == C_CLOUD_LINE || i == C_WIND_LINE || i == C_FIRE_LINE || i == C_BURST;
        c->program[i] = bhc_link(CS_COMMON, part[i].patch, part[i].body,
                                 part[i].patch[0] ? CF_PATCH : lines ? FS_LINE : FS_POINT);
        if (!c->program[i]) goto fail;
    }
    if (!(c->program[C_STAR] = link(VS_COMMON, BNS_VS, BNS_FS)) ||
        !(c->program[C_LAY] = link(VS_SCREEN, NULL, CF_LAY))) goto fail;
    c->seed = cfg->seed;
    memcpy(c->tint, bhc_tint(cfg), sizeof c->tint);
    static const unsigned layers[G_LAYERS] = {[G_LOOP] = 3, [G_BEAM] = 1, [G_WIND] = 3, [G_TORUS] = 1, [G_JET] = 1,
                                              [G_THREAD] = 1, [G_WISP] = 1, [G_GAS] = 1, [G_FIRE] = 2};
    for (int i = 0; i < G_LAYERS; ++i) c->wanted[i] = (layers[i] & mine) != 0;
    c->working = !pthread_create(&c->worker, NULL, bhc_bake, c);
    if (!c->working) bhc_bake(c);
    return c;
fail:
    compact_free(c);
    return NULL;
}

static void bhc_begin(BhVoxelPoints *p, BhCompact *c, int program, const Frame *f, const float basis[9], float gain)
{
    glUseProgram(c->program[program]);
    glUniform1i(CU("u_lens"), 0);
    glUniform1i(CU("u_deflection"), 1);
    glUniform1i(CU("u_ramp"), 2);
    glUniform3fv(CU("u_cam"), 1, f->position);
    glUniformMatrix3fv(CU("u_view"), 1, GL_FALSE, f->view);
    glUniformMatrix3fv(CU("u_basis"), 1, GL_FALSE, basis);
    glUniform4fv(CU("u_proj"), 1, f->proj);
    glUniform4fv(CU("u_holes"), 3, f->holes);
    glUniform1i(CU("u_nholes"), f->nholes);
    glUniform1i(CU("u_order"), 0);
    glUniform1f(CU("u_px"), f->px);
    glUniform1f(CU("u_time"), (float)f->time);
    glUniform1f(CU("u_gain"), gain * f->exposure * (p->half_float ? 1.f : .25f));
    glUniform1f(CU("u_streak"), 0.f);
    glUniformMatrix3fv(CU("u_tint"), 1, GL_FALSE, c->tint);
}

/* Draws the first count cells of a layer. They are in random order, so a share
 * of them is fair. */
static void bhc_cells(BhVoxelPoints *p, const BhCompact *c, int layer, int count, int lines)
{
    if (count <= 0) return;
    glBindVertexArray(c->vao[layer]);
    glBindBuffer(GL_ARRAY_BUFFER, lines ? c->line_vbo[layer] : c->vbo[layer]);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, (void *)0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, (void *)16);
    glDrawArrays(lines ? GL_LINES : GL_POINTS, 0, lines ? 2 * count : count);
    p->cells += (unsigned long)count;
}

static void bhc_layer(BhVoxelPoints *p, BhCompact *c, int program, int layer, const Frame *f,
                      const float basis[9], float gain, const float a[4], const float b[4], float reference, float share)
{
    static const float none[4] = {0};
    int n = (int)((float)c->count[layer] * f->quality * share);
    if (gain <= 0.f || n < 1) return;
    bhc_begin(p, c, program, f, basis, gain * bhc_fade(c, layer, f->time) * (float)c->count[layer] / (float)n);
    glUniform4fv(CU("u_a"), 1, a);
    glUniform4fv(CU("u_b"), 1, b ? b : none);
    glUniform4f(CU("u_c"), reference, 0.f, 0.f, 0.f);
    bhc_cells(p, c, layer, n, 0);
}

static void bhc_lines(BhVoxelPoints *p, BhCompact *c, int program, int layer, const Frame *f, const float basis[9],
                      float gain, const float a[4], const float b[4], float reference, float share, float streak)
{
    static const float none[4] = {0};
    int n = (int)((float)c->pairs[layer] * f->quality * share);
    if (gain <= 0.f || n < 1) return;
    bhc_begin(p, c, program, f, basis, gain * bhc_fade(c, layer, f->time) * (float)c->pairs[layer] / (float)n);
    glUniform4fv(CU("u_a"), 1, a);
    glUniform4fv(CU("u_b"), 1, b ? b : none);
    glUniform4f(CU("u_c"), reference, 0.f, 0.f, 0.f);
    glUniform1f(CU("u_streak"), streak);
    bhc_cells(p, c, layer, n, 1);
}

/* The soft patches go to their own quarter-size target, then over the scene. */
static int bhc_gas(BhVoxelPoints *p, BhCompact *c, int program, int layer, int count, const Frame *f,
                   const float basis[9], float gain, float reach, float bright, float heat, int w, int h)
{
    int gw = w / 4 > 1 ? w / 4 : 1, gh = h / 4 > 1 ? h / 4 : 1;
    if (gain <= 0.f || bright <= 0.f || count < 1 || count > c->count[layer]) return 0;
    if (c->gas_width != gw || c->gas_height != gh) {
        c->gas_width = c->gas_height = 0;
        glActiveTexture(GL_TEXTURE3);
        int bad = attach(&c->gas_fbo, &c->gas_color, gw, gh, p->half_float);
        glActiveTexture(GL_TEXTURE0);
        if (bad) return -1;
        c->gas_width = gw; c->gas_height = gh;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, c->gas_fbo);
    glViewport(0, 0, gw, gh);
    glClear(GL_COLOR_BUFFER_BIT);
    int n = (int)((float)count * f->quality);
    bhc_begin(p, c, program, f, basis, gain * bhc_fade(c, layer, f->time) * (float)count / (float)(n > 0 ? n : 1));
    glUniform4f(CU("u_a"), reach, bright, 1.f, (float)gh);
    glUniform4f(CU("u_b"), heat, 0.f, 0.f, 0.f);
    glUniform4f(CU("u_c"), 0.f, fminf(c->point_max, .45f * (float)gh), 0.f, 0.f);
    bhc_cells(p, c, layer, n, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    glViewport(0, 0, w, h);
    program = C_LAY;
    glUseProgram(c->program[program]);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, c->gas_color);
    glUniform1i(CU("u_source"), 3);
    glBindVertexArray(p->empty_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    return 0;
}

static void bhc_star(BhVoxelPoints *p, BhCompact *c, const Frame *f, const float basis[9], const float look[4],
                     const float site[4], const float cool[3], const float hot[3], int h)
{
    int program = C_STAR;
    float D = sqrtf(f->position[0] * f->position[0] + f->position[1] * f->position[1] + f->position[2] * f->position[2]);
    float tangent = (float)bhc_star_tangent(D), pixel = 2.f / (f->proj[1] * (float)h);
    float half = fmaxf(4.2f * tangent, 22.f * f->px * pixel);
    bhc_begin(p, c, program, f, basis, 1.f);
    glUniform4f(CU("u_star"), half, fmaxf(tangent, .5f * pixel), 0.f, 0.f);
    float scale = f->exposure * (p->half_float ? 1.f : .25f);
    glUniform4f(CU("u_look"), look[0] * scale, look[1], look[2], look[3]);
    glUniform4f(CU("u_site"), site[0], site[1], site[2] * scale, site[3]);
    float cool_t[3], hot_t[3];
    for (int i = 0; i < 3; i++) {
        cool_t[i] = c->tint[i] * cool[0] + c->tint[3 + i] * cool[1] + c->tint[6 + i] * cool[2];
        hot_t[i] = c->tint[i] * hot[0] + c->tint[3 + i] * hot[1] + c->tint[6 + i] * hot[2];
    }
    glUniform3fv(CU("u_cool"), 1, cool_t);
    glUniform3fv(CU("u_hot"), 1, hot_t);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(p->empty_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBlendFunc(GL_ONE, GL_ONE);
}

/* The star's magnetic frame: axis tilted from the spin (z) and turned by angle. */
static void bhc_basis(float tilt, float angle, float m[9])
{
    float st = sinf(tilt), ct = cosf(tilt), s = sinf(angle), c = cosf(angle);
    const float packed[9] = {ct * c, ct * s, -st, -s, c, 0.f, st * c, st * s, ct};
    memcpy(m, packed, sizeof packed);
}

/* Everything but the star field and the glow, into the bound float target.
 * whole: wait for every layer. Returns 0, or -1 when this GPU cannot. */
static int compact_draw(BhVoxelPoints *p, const BhSceneCfg *cfg, const Frame *f, int whole, int w, int h)
{
    if (p->compact && p->compact->scene != cfg->scene) { compact_free(p->compact); p->compact = NULL; }
    if (!p->compact && !(p->compact = compact_setup(cfg))) return -1;
    BhCompact *c = p->compact;
    if (bhc_collect(c, f->time, whole)) return -1;
    double t = f->time;
    float D = sqrtf(f->position[0] * f->position[0] + f->position[1] * f->position[1] + f->position[2] * f->position[2]);
    float basis[9];
    if (cfg->scene == BH_SC_MAGNETAR) {
        static const float cool[3] = {.20f, .07f, .52f}, hot[3] = {1.f, .84f, .74f};
        BhcFlare fl = bhc_flare(cfg, t);
        float angle = (float)fmod(t * 2. * M_PI / BHC_MAGNETAR_TURN, 2. * M_PI) + 6.2831853f * bhs_u(cfg->seed, 0, 195);
        bhc_basis(bhc_obliquity(cfg), angle, basis);
        float heat = fl.since > 0.f ? expf(-fl.since / 9.f) : 0.f;
        /* the peak must not wash out the field lines; a short burst is weaker */
        const float flash = .55f * fl.flash + .30f * fl.pre;
        if (fl.since < 0.f && fl.pre > .02f) { /* a little trapped plasma */
            fl.fire = .45f * fl.pre;
            fl.fire_reach = BHC_STAR * 1.5f;
        }
        if (fl.fire > 0.f &&
            bhc_gas(p, c, C_FIREGAS, G_FIRE, 1500, f, basis, .016f, fl.fire_reach, fl.fire + 1.2f * flash, heat, w, h))
            return -1;
        float foot = asinf(sqrtf(BHC_STAR / fmaxf(fl.fire_reach, BHC_STAR * 1.35f)));
        const float look[4] = {.95f + .4f * fl.fire + 1.2f * flash, .35f, 1.5f * fl.crack, 1.5f * fl.fire + 2.f * flash};
        const float site[4] = {0.f, foot, .035f + .10f * fl.fire + 1.5f * flash, (float)fmod(t, 600.)};
        bhc_star(p, c, f, basis, look, site, cool, hot, h);
        const float a[4] = {fl.since, fl.twist, fl.inflate, 1.f}, b[4] = {fminf(1.f, fl.stress + fl.pre), flash, 0.f, 1.f};
        bhc_lines(p, c, C_LOOP_LINE, G_LOOP, f, basis, .030f, a, b, 31.f, 1.f, .035f);
        bhc_layer(p, c, C_LOOP, G_LOOP, f, basis, .10f, a, b, 31.f, 1.f);
        const float fire[4] = {fl.fire_reach, fl.fire, 1.f, heat};
        if (fl.fire > 0.f) {
            bhc_lines(p, c, C_FIRE_LINE, G_FIRE, f, basis, .035f, fire, NULL, 31.f, 1.f, .05f);
            bhc_layer(p, c, C_FIRE, G_FIRE, f, basis, .13f, fire, NULL, 31.f, 1.f);
        }
        const float burst[4] = {fl.since, 0.f, 1.f, 0.f};
        if (fl.since > 0.f && fl.since < 9.f)
            bhc_lines(p, c, C_BURST, G_WIND, f, basis, .22f, burst, NULL, 31.f, 1.f, .22f);
        return 0;
    }
    static const float cool[3] = {.05f, .19f, .80f}, hot[3] = {.80f, .90f, 1.f};
    const float tilt = bhc_obliquity(cfg);
    float angle = (float)fmod(t * 2. * M_PI / BHC_PULSAR_TURN, 2. * M_PI);
    bhc_basis(tilt, angle, basis);
    /* How much of each scale is on stage: what is far larger than the view
     * becomes a faint backdrop, what is far smaller fades into the star. */
    float inside = smooth(700.f, 60.f, D), close = smooth(110.f, 30.f, D);
    float backdrop = 1.f - .84f * inside;
    /* The field lines of the star join below 160 r_s; the nebula, faint by
     * then, gives up cells for them and keeps its light. */
    float share = 1.f - .5f * smooth(330.f, 165.f, D);
    if (bhc_gas(p, c, C_GAS, G_GAS, c->count[G_GAS], f, basis, .0052f * (1.f - .8f * inside), 0.f, 1.f, 0.f, w, h)) return -1;
    const float wisp[4] = {0.f, 5.f, 1.f, 0.f}, thread[4] = {0.f, 0.f, 1.f, 0.f};
    bhc_layer(p, c, C_CLOUD, G_WISP, f, basis, .16f * backdrop, wisp, NULL, 1200.f, share);
    bhc_layer(p, c, C_CLOUD, G_THREAD, f, basis, 1.3f * backdrop, thread, NULL, 1200.f, share);
    bhc_lines(p, c, C_CLOUD_LINE, G_WISP, f, basis, .030f * backdrop, wisp, NULL, 1200.f, share, 1.f);
    bhc_lines(p, c, C_CLOUD_LINE, G_THREAD, f, basis, .13f * backdrop, thread, NULL, 1200.f, share, 1.f);
    const float look[4] = {.95f, .8f, .10f, 0.f}, site[4] = {0.f, .5f, .12f + 2.4f * smooth(80.f, 420.f, D), (float)fmod(t, 600.)};
    bhc_star(p, c, f, basis, look, site, cool, hot, h);
    const float plain[4] = {angle, tilt, 1.f, 0.f};
    bhc_layer(p, c, C_TORUS, G_TORUS, f, basis, .80f * (1.f - .65f * close), plain, NULL, 420.f, share);
    bhc_layer(p, c, C_JET, G_JET, f, basis, .9f * (1.f - .85f * close), plain, NULL, 420.f, 1.f);
    bhc_lines(p, c, C_WIND_LINE, G_WIND, f, basis, .07f, plain, NULL, 130.f, 1.f, .010f);
    bhc_layer(p, c, C_WIND, G_WIND, f, basis, .60f, plain, NULL, 130.f, 1.f);
    bhc_lines(p, c, C_BEAM_LINE, G_BEAM, f, basis, .016f, plain, NULL, 40.f, 1.f, .012f);
    bhc_layer(p, c, C_BEAM, G_BEAM, f, basis, .05f, plain, NULL, 40.f, 1.f);
    if (D < 160.f) {
        const float a[4] = {-1e6f, 0.f, 1.f, 1.f}, b[4] = {0};
        float on = smooth(160.f, 50.f, D);
        bhc_lines(p, c, C_LOOP_LINE, G_LOOP, f, basis, .022f * on, a, b, 24.f, 1.f, .035f);
        bhc_layer(p, c, C_LOOP, G_LOOP, f, basis, .06f * on, a, b, 24.f, 1.f);
    }
    return 0;
}
#undef CU
#endif
