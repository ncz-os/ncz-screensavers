/* SPDX-License-Identifier: Apache-2.0 */
/* Core collapse and gamma-ray burst for the fine-cell renderer. Included once
 * by bh_voxel_bursts.c, whose noise, cell shaders and gas volume it uses.
 *
 * Solid bodies (the cut star, the two neutron stars, what is left) are small
 * fragment shaders on their own part of the screen; all gas, neutrinos and
 * jets are cells, made once in random order on a background thread while the
 * star is on screen. */
#ifndef BH_VOXEL_COLLAPSE_H
#define BH_VOXEL_COLLAPSE_H
#include "bh_neutron_star.h"

enum { L_DEBRIS, L_CORE, L_RAYS, L_JET, L_CAP, L_TAIL, C_LAYERS };
enum { P_ONION = P_WHITE + 1, P_CORE, P_RAYS, P_JET, P_CAP, P_TAIL, P_PAIR, P_HOLE, P_NEUTRON };
enum { N_SHELLS = 400000, N_CORE = 90000, N_RAYS = 40000, N_FLASH = 260000, N_JET = 190000, N_CAP = 110000, N_TAIL = 90000, N_HOST = 110000, N_POINT = 1500 };

static const float HELIUM[3] = {.96f, .88f, .58f}, CARBON[3] = {.14f, .42f, 1.f}, NEON[3] = {1.f, .34f, .52f},
                   KILO_BLUE[3] = {.30f, .52f, 1.f}, KILO_RED[3] = {1.f, .17f, .06f};

/* ---- bakes ---- */

/* The shells of the star in velocity space: outer edge of each, inside out. */
typedef struct { float edge[5]; const float *color[6]; float push; } Shells;
static const Shells SHELLS_II = {{.17f, .30f, .47f, .55f, .69f}, {IRON, SILICON, OXYGEN, CARBON, HELIUM, HYDROGEN}, 0.f};
static const Shells SHELLS_IB = {{.18f, .33f, .54f, .64f, 9.f}, {IRON, SILICON, OXYGEN, CARBON, HELIUM, HELIUM}, 0.f};
static const Shells SHELLS_IC = {{.20f, .40f, .74f, 9.f, 9.f}, {IRON, SILICON, OXYGEN, CARBON, CARBON, CARBON}, 0.f};
static const Shells SHELLS_JET = {{.22f, .42f, .74f, 9.f, 9.f}, {IRON, SILICON, OXYGEN, CARBON, CARBON, CARBON}, .34f};

static void bake_shells(float *out, uint32_t seed, int part, int from, int to, const Shells *sh) {
    Rng r = rng(seed, 3000u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float d[3], p[3];
        sphere(&r, d);
        float lobe = .74f + .60f * (fbm(d, 1.5f, seed + 111, 3) - .36f) + .16f * step3(.55f, .80f, fbm(d, 6.f, seed + 112, 3));
        lobe *= 1.f + sh->push * d[2] * d[2]; /* faster along the jets */
        float v = powf(rnd(&r), .46f), layer = v + .20f * (fbm(d, 3.3f, seed + 113, 3) - .5f);
        /* Rayleigh-Taylor fingers carry the inner shells far out. */
        layer -= .34f * v * step3(.56f, .74f, fbm(d, 4.6f, seed + 114, 3));
        for (int k = 0; k < 3; k++) p[k] = d[k] * v * lobe;
        float hold = rnd(&r);
        gather(p, 3.6f, .20f, seed + 115);
        if (hold < .42f) strand(p, 4.6f, 1.f - .02f * fabsf(gauss(&r)), seed + 116);
        else if (hold < .84f) strand(p, 8.2f, 1.f - .02f * fabsf(gauss(&r)), seed + 117);
        gather(p, 36.f, .16f, seed + 118);
        int kind = 0;
        while (kind < 5 && layer > sh->edge[kind]) kind++;
        const float *color = sh->color[kind];
        float light = (hold < .84f ? 1.f : .4f) * (.25f + 2.f * step3(.40f, .72f, fbm(p, 5.f, seed + 119, 3)));
        if (sh->push > 0.f) { /* the jets swept their way clean */
            float n = length3(p), side = hypotf(p[0], p[1]);
            if (n > .05f && side < .16f * n) light *= .15f;
        }
        float tint[3], w = .20f * rnd(&r);
        for (int k = 0; k < 3; k++) tint[k] = color[k] + w * (1.f - color[k]);
        light *= .55f + 1.5f * powf(rnd(&r), 8.f) + .5f * rnd(&r);
        cell(out, i, p, .5f + 1.2f * rnd(&r) * rnd(&r), tint, light, rnd(&r));
    }
}
static void bake_ii(float *o, uint32_t s, int p, int a, int b) { bake_shells(o, s, p, a, b, &SHELLS_II); }
static void bake_ib(float *o, uint32_t s, int p, int a, int b) { bake_shells(o, s, p, a, b, &SHELLS_IB); }
static void bake_ic(float *o, uint32_t s, int p, int a, int b) { bake_shells(o, s, p, a, b, &SHELLS_IC); }
static void bake_jetted(float *o, uint32_t s, int p, int a, int b) { bake_shells(o, s, p, a, b, &SHELLS_JET); }

/* Merger ejecta: red and thick around the orbital plane, blue and thin toward
 * the poles. */
static void bake_kilonova(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3100u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float d[3], p[3];
        sphere(&r, d);
        float up = fabsf(d[2]) + .30f * (fbm(d, 3.f, seed + 131, 3) - .5f), v = powf(rnd(&r), .55f);
        int blue = up > .50f;
        if (!blue && rnd(&r) < .5f) { d[2] *= .5f; unit3(d); }
        float reach = (blue ? .78f : .92f) + .55f * (fbm(d, 2.1f, seed + 132, 3) - .4f);
        for (int k = 0; k < 3; k++) p[k] = d[k] * v * reach;
        float hold = rnd(&r);
        gather(p, 3.8f, .2f, seed + 133);
        if (hold < .8f) strand(p, hold < .4f ? 4.4f : 8.f, 1.f - .02f * fabsf(gauss(&r)), seed + (hold < .4f ? 134u : 135u));
        gather(p, 34.f, .16f, seed + 136);
        const float *color = blue ? KILO_BLUE : KILO_RED;
        float tint[3], w = .18f * rnd(&r), light = .3f + 1.9f * step3(.40f, .72f, fbm(p, 5.f, seed + 137, 3));
        for (int k = 0; k < 3; k++) tint[k] = color[k] + w * (1.f - color[k]);
        cell(out, i, p, .5f + 1.2f * rnd(&r) * rnd(&r), tint, light * (.55f + 1.5f * powf(rnd(&r), 8.f) + .5f * rnd(&r)), rnd(&r));
    }
}

/* The bubble behind the shock: rising plumes of heated gas in a unit ball. */
static void bake_core(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3200u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float d[3], p[3], rim = rnd(&r) < .34f ? 1.f : 0.f;
        sphere(&r, d);
        float n = rim > 0.f ? .985f + .012f * gauss(&r) : cbrtf(rnd(&r)) * .97f;
        for (int k = 0; k < 3; k++) p[k] = d[k] * n;
        gather(p, 2.6f, .16f, seed + 141);
        if (rnd(&r) < .8f) strand(p, 3.4f, .97f, seed + 142);
        gather(p, 17.f, .18f, seed + 143);
        n = length3(p);
        float hot = step3(1.05f, .15f, n), c[3] = {1.f, .34f + .52f * hot, .12f + .90f * hot};
        if (rim > 0.f) { c[0] = .62f; c[1] = .74f; c[2] = 1.f; }
        cell(out, i, p, .6f + rnd(&r) * rnd(&r), c, (.4f + 1.5f * step3(.4f, .7f, fbm(p, 4.f, seed + 144, 3))) * (.5f + rnd(&r)), rnd(&r));
    }
}

/* Straight ways out of (or into) the center: direction and size. */
static void bake_rays(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3300u + (uint32_t)part);
    static const float white[3] = {1.f, 1.f, 1.f};
    for (int i = from; i < to; i++) {
        float d[3];
        sphere(&r, d);
        cell(out, i, d, .6f + .8f * rnd(&r), white, .4f + 1.4f * powf(rnd(&r), 3.f), rnd(&r));
    }
}

/* A jet: p0 = place along it, angle, place across (sign: which jet), size.
 * Filaments wind around the axis and are swept along. */
static void bake_jet(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3400u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float s = rnd(&r), a = 6.2831853f * rnd(&r), b = sqrtf(rnd(&r)), u = rnd(&r);
        if (u < .62f) b = .80f + .16f * rnd(&r) * rnd(&r) + .02f * gauss(&r); /* the wall */
        float q[3] = {2.2f * b * cosf(a), 2.2f * b * sinf(a), 5.f * s};
        if (u < .85f) strand(q, 1.15f, .96f, seed + 151);
        gather(q, 5.f, .18f, seed + 152);
        a = atan2f(q[1], q[0]); b = hypotf(q[0], q[1]) / 2.2f; s = q[2] / 5.f;
        s -= floorf(s);
        float hot = step3(.9f, .1f, b), c[3] = {.36f + .55f * hot, .48f + .46f * hot, 1.f};
        float *v = out + 8 * i, light = (.35f + 1.5f * step3(.42f, .7f, noise_at(q, 2.4f, seed + 153))) * (.5f + rnd(&r)) * (1.f + 1.6f * hot);
        v[0] = s; v[1] = a; v[2] = (b + .02f) * (rnd(&r) < .5f ? -1.f : 1.f); v[3] = .5f + 1.1f * rnd(&r) * rnd(&r);
        for (int k = 0; k < 3; k++) v[4 + k] = c[k] * light;
        v[7] = rnd(&r);
    }
}

/* The front that the jet drives into the gas around: p0 = place from the axis
 * to the edge, angle, depth (sign: which jet), size. */
static void bake_cap(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3500u + (uint32_t)part);
    static const float white[3] = {1.f, 1.f, 1.f};
    for (int i = from; i < to; i++) {
        float a = 6.2831853f * rnd(&r), u = sqrtf(rnd(&r)), edge = rnd(&r);
        if (edge < .45f) u = 1.f - .13f * rnd(&r) * rnd(&r); /* bright limb */
        float q[3] = {u * cosf(a), u * sinf(a), .5f * rnd(&r)};
        strand(q, 3.2f, .9f, seed + 161); gather(q, 14.f, .18f, seed + 162);
        a = atan2f(q[1], q[0]); u = fminf(hypotf(q[0], q[1]), 1.15f);
        float *v = out + 8 * i;
        cell(out, i, q, .5f + 1.1f * rnd(&r) * rnd(&r), white, (.3f + 1.6f * step3(.42f, .7f, noise_at(q, 6.f, seed + 163))) * (.5f + rnd(&r)) * (.35f + .9f * u * u), rnd(&r));
        v[0] = u; v[1] = a; v[2] = (.02f + powf(rnd(&r), 2.5f)) * (rnd(&r) < .5f ? -1.f : 1.f);
    }
}

/* Tidal tails: p0 = place along, two offsets across, size; phase < .5 = first arm. */
static void bake_tail(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3600u + (uint32_t)part);
    for (int i = from; i < to; i++) {
        float s = powf(rnd(&r), .8f), arm = rnd(&r), q[3] = {6.f * s, .8f * gauss(&r), .8f * gauss(&r)};
        q[0] += arm < .5f ? 0.f : 40.f;
        thread(q, .8f, .9f, seed + 171); thread(q, 1.7f, .8f, seed + 172); gather(q, 7.f, .16f, seed + 173);
        q[0] -= arm < .5f ? 0.f : 40.f;
        float c[3] = {.62f + .38f * s, .72f - .34f * s, 1.f - .72f * s}, p[3] = {q[0] / 6.f, q[1], q[2]};
        cell(out, i, p, .6f + rnd(&r) * rnd(&r), c, (.4f + 1.4f * step3(.4f, .72f, noise_at(q, 2.6f, seed + 174))) * (.4f + rnd(&r)) * (1.2f - .8f * s), arm);
    }
}

/* The distant galaxy of "grb-far", placed so that the burst is at the center:
 * a small irregular one with bright star-forming regions for a long burst, a
 * smooth one with the burst well off its middle for a short one. */
static void bake_host(float *out, uint32_t seed, int part, int from, int to, int brief) {
    Rng r = rng(seed, 3700u + (uint32_t)part);
    static const float knot[4][3] = {{0.f, 0.f, 0.f}, {.52f, -.10f, .06f}, {.20f, .46f, -.02f}, {.64f, .34f, .03f}};
    for (int i = from; i < to; i++) {
        float p[3], c[3], u = rnd(&r), light, size = .6f + .8f * rnd(&r);
        if (brief) {
            float d[3];
            sphere(&r, d);
            float n = powf(rnd(&r), 2.2f);
            p[0] = d[0] * n * 1.1f - .80f; p[1] = d[1] * n * .80f - .42f; p[2] = d[2] * n * .42f;
            c[0] = 1.f; c[1] = .80f; c[2] = .56f;
            light = .25f + .9f * (1.f - n) * (1.f - n) + .4f * rnd(&r);
        } else if (u < .16f) {
            const float *at = knot[(int)(rnd(&r) * 3.999f)];
            for (int k = 0; k < 3; k++) p[k] = at[k] + .045f * gauss(&r);
            c[0] = .62f; c[1] = .76f; c[2] = 1.f;
            light = .35f + .9f * rnd(&r) * rnd(&r);
        } else {
            float a = 6.2831853f * rnd(&r), n = powf(rnd(&r), .8f);
            p[0] = .30f + n * cosf(a); p[1] = .16f + n * .66f * sinf(a); p[2] = .07f * gauss(&r);
            gather(p, 4.f, .30f, seed + 181);
            gather(p, 14.f, .20f, seed + 182);
            float young = step3(.45f, .70f, fbm(p, 3.f, seed + 183, 3));
            c[0] = .90f - .35f * young; c[1] = .72f + .04f * young; c[2] = .66f + .34f * young;
            light = (.15f + .9f * step3(.38f, .72f, fbm(p, 6.f, seed + 184, 3))) * (1.15f - n);
        }
        cell(out, i, p, size, c, light, rnd(&r));
    }
}
static void bake_host_long(float *o, uint32_t s, int p, int a, int b) { bake_host(o, s, p, a, b, 0); }
static void bake_host_short(float *o, uint32_t s, int p, int a, int b) { bake_host(o, s, p, a, b, 1); }
/* The source: a small ball of cells that reads as a point, tinted when drawn. */
static void bake_point(float *out, uint32_t seed, int part, int from, int to) {
    Rng r = rng(seed, 3800u + (uint32_t)part);
    static const float white[3] = {1.f, 1.f, 1.f};
    for (int i = from; i < to; i++) {
        float d[3], p[3];
        sphere(&r, d);
        float n = rnd(&r) * rnd(&r);
        for (int k = 0; k < 3; k++) p[k] = d[k] * n;
        cell(out, i, p, .8f + .6f * rnd(&r), white, .6f + .8f * rnd(&r), rnd(&r));
    }
}

/* ---- the background thread ---- */

typedef void Bake(float *, uint32_t, int, int, int);
typedef struct { Bake *bake; int count; } LayerPlan;
struct BvbJob {
    pthread_t thread;
    pthread_mutex_t lock;
    int threaded, stop, done; /* layers finished; C_LAYERS + 1 = volume too, -1 = failed */
    uint32_t seed;
    LayerPlan plan[C_LAYERS];
    float *cells[C_LAYERS];
    unsigned char *gas;
};

static void bvc_plan(const BhSceneCfg *cfg, LayerPlan plan[C_LAYERS]) {
    memset(plan, 0, sizeof(LayerPlan) * C_LAYERS);
    plan[L_RAYS] = (LayerPlan){bake_rays, N_RAYS};
    if (cfg->scene == BH_SC_GRB_FAR) {
        plan[L_DEBRIS] = (LayerPlan){bhcl_kind(cfg) == BHCL_SHORT ? bake_host_short : bake_host_long, N_HOST};
        plan[L_JET] = (LayerPlan){bake_jet, N_JET / 8};
        plan[L_TAIL] = (LayerPlan){bake_point, N_POINT};
        return;
    }
    if (cfg->scene == BH_SC_COLLAPSE) {
        int type = bhcl_type(cfg);
        plan[L_DEBRIS] = (LayerPlan){type == BHCL_II ? bake_ii : type == BHCL_IB ? bake_ib : bake_ic, N_SHELLS};
        plan[L_CORE] = (LayerPlan){bake_core, N_CORE};
        return;
    }
    int brief = bhcl_kind(cfg) == BHCL_SHORT;
    plan[L_DEBRIS] = (LayerPlan){brief ? bake_kilonova : bake_jetted, N_FLASH};
    plan[L_JET] = (LayerPlan){bake_jet, N_JET};
    plan[L_CAP] = (LayerPlan){bake_cap, N_CAP};
    if (brief) plan[L_TAIL] = (LayerPlan){bake_tail, N_TAIL};
}
static int job_stopped(struct BvbJob *j) {
    pthread_mutex_lock(&j->lock);
    int stop = j->stop;
    pthread_mutex_unlock(&j->lock);
    return stop;
}
static void job_report(struct BvbJob *j, int done) {
    pthread_mutex_lock(&j->lock);
    j->done = done;
    pthread_mutex_unlock(&j->lock);
}
static int job_state(struct BvbJob *j) {
    pthread_mutex_lock(&j->lock);
    int done = j->done;
    pthread_mutex_unlock(&j->lock);
    return done;
}
/* The layers needed first are made first. */
static const unsigned char C_ORDER[C_LAYERS] = {L_RAYS, L_CORE, L_TAIL, L_JET, L_CAP, L_DEBRIS};
static void *job_run(void *arg) {
    struct BvbJob *j = arg;
    enum { SLICES = 64 }; /* the parts have their own random streams */
    for (int i = 0; i < C_LAYERS; i++) {
        const LayerPlan *p = &j->plan[C_ORDER[i]];
        if (p->bake) {
            float *cells = malloc(sizeof(float) * 8 * (size_t)p->count);
            if (!cells) { job_report(j, -1); return NULL; }
            for (int k = 0; k < SLICES; k++) {
                if (job_stopped(j)) { free(cells); job_report(j, -1); return NULL; }
                p->bake(cells, j->seed, k, (int)((long)p->count * k / SLICES), (int)((long)p->count * (k + 1) / SLICES));
            }
            j->cells[C_ORDER[i]] = cells;
        }
        job_report(j, i + 1);
    }
    j->gas = volume_bytes(j->cells[L_DEBRIS], j->plan[L_DEBRIS].count);
    job_report(j, j->gas ? C_LAYERS + 1 : -1);
    return NULL;
}
static void bvc_end(BhVoxelBursts *v) {
    struct BvbJob *j = v->job;
    if (!j) return;
    if (j->threaded) {
        pthread_mutex_lock(&j->lock);
        j->stop = 1;
        pthread_mutex_unlock(&j->lock);
        pthread_join(j->thread, NULL);
    }
    pthread_mutex_destroy(&j->lock);
    for (int i = 0; i < C_LAYERS; i++) free(j->cells[i]);
    free(j->gas);
    free(j);
    v->job = NULL;
}
static int bvc_start(BhVoxelBursts *v, const BhSceneCfg *cfg) {
    struct BvbJob *j = calloc(1, sizeof *j);
    if (!j) return -1;
    if (pthread_mutex_init(&j->lock, NULL)) { free(j); return -1; }
    v->job = j;
    j->seed = cfg->seed;
    bvc_plan(cfg, j->plan);
    j->threaded = !pthread_create(&j->thread, NULL, job_run, j);
    if (!j->threaded) job_run(j);
    return 0;
}
/* Takes finished cells to the GPU, one layer a frame. */
static int bvc_collect(BhVoxelBursts *v) {
    struct BvbJob *j = v->job;
    if (!j) return 0;
    if (v->whole && j->threaded) { pthread_join(j->thread, NULL); j->threaded = 0; }
    int done = job_state(j);
    if (done < 0) return -1;
    for (int i = 0; i < C_LAYERS && i < done; i++) {
        int layer = C_ORDER[i];
        if (!j->cells[layer] || v->count[layer]) continue;
        /* The debris also becomes the volume; it is read there until then. */
        if (layer == L_DEBRIS && done <= C_LAYERS) continue;
        v->count[layer] = j->plan[layer].count;
        if (upload(v, layer, j->cells[layer])) return -1;
        free(j->cells[layer]);
        j->cells[layer] = NULL;
        if (!v->whole) return 0;
    }
    if (done <= C_LAYERS) return 0;
    if (!(v->volume = volume_texture(j->gas))) return -1;
    bvc_end(v);
    return 0;
}

/* ---- shaders ---- */

/* The star with its near side cut away by one flat plane, x = C, that sweeps in
 * from the surface to the center as the cut opens (u_onion.x goes 0..BHCL_WEDGE):
 * the ray meets the surface, the face of the cut, or the core that stands free
 * of it. One plane gives one round face. A wedge of two faces would meet on the
 * axis and put a V-shaped notch at the poles of the star and of every shell. No
 * marching. */
static const char FS_ONION[] =
"uniform vec4 u_onion;\n"   /* how far the cut is open (0..0.96), opacity, surface heat, shock radius */
"uniform vec4 u_core;\n"    /* core radius, its heat, infall, bubble heat */
"uniform vec4 u_layer[7];\n" /* color and outer radius, inside out */
"uniform vec4 u_skin;\n"    /* surface color, size of its cells */
"uniform float u_mask;\n"   /* a test's: the cut faces flat red, their outline plain */
"in vec2 v_uv;out vec4 o;\n"
"vec2 n2(vec3 q){return textureLod(u_noise,q,0.).rg;}\n"
"vec3 blaze(float r,vec3 x){\n" /* gas behind the shock */
" vec2 a=n2(x*(.42/max(u_onion.w,.03))+vec3(0.,0.,u_time*.03)),b=n2(x*(1.1/max(u_onion.w,.03))-vec3(0.,0.,u_time*.045)+a.r*.3);\n"
" float w=.25+2.2*a.g*b.g,h=clamp(1.-r/max(u_onion.w,1e-3),0.,1.);\n"
" return mix(vec3(1.,.30,.08),vec3(.72,.82,1.),clamp(.75*h+.9*(b.g-.45),0.,1.))*w*(.35+.65*u_core.w);}\n"
"void main(){\n"
" vec2 p=(v_uv*2.-1.-u_proj.zw)/u_proj.xy;vec3 d=normalize(u_view*vec3(p,1.)),a=u_cam/u_ball.w;\n"
" float m=-dot(a,d),q2=dot(a,a)-m*m;o=vec4(0.);\n"
" if(q2>=1.){\n"
"  if(m>0.){float e=sqrt(q2)-1.;vec3 y=a+d*m;float f=n2(y*.7+vec3(0.,0.,u_time*.01)).g;\n"
/* The glow follows what is left of the star: none rings the part cut away. */
"   float C=cos(clamp(u_onion.x/.96,0.,1.)*1.5707963),left=1.-smoothstep(C,C+.3,y.x)*clamp(u_onion.x*5.,0.,1.);\n"
"   o=vec4(u_skin.rgb*u_gain*u_onion.y*(.20*exp(-e*22.)*(.3+1.6*f)+.05*exp(-e*6.))*(1.-smoothstep(.5,.95,e))*(1.+1.5*u_onion.z)*left,0.);}\n"
"  return;}\n"
" float h=sqrt(1.-q2),t0=max(m-h,0.),t1=m+h;if(t1<=0.)return;\n"
" vec3 x=a+d*t0;float C=cos(clamp(u_onion.x/.96,0.,1.)*1.5707963);\n"
" vec3 c=vec3(0.);\n"
" bool open=u_onion.x>.004&&x.x>C;\n"
" if(!open){\n" /* the surface */
"  float mu=clamp(-dot(x,d),0.,1.);vec3 f=vec3(0.,0.,u_time*.006);\n"
"  vec2 a1=n2(x*u_skin.w+f),a2=n2(x*u_skin.w*2.9-f*1.7+a1.r*.22),a3=n2(x*u_skin.w*7.+f);\n"
"  float cells=.6*a1.r+.4*a2.r,lane=.5*a2.g+.5*a3.g;\n"
"  float b=(.20+.80*pow(mu,.6))*(.08+4.2*pow(cells,2.4))*(1.42-1.25*lane);\n"
"  c=u_skin.rgb*b;c=mix(c,c*c*1.3,.35);\n"
"  c=mix(c,vec3(.66,.80,1.)*(.35+.8*lane)*(.4+.6*mu),u_onion.z*.85);\n"
/* Cut open, the far half shows at grazing angles beside the face: its limb
 * takes the glow's light, so it reads as the star's rim, not as a dark sliver. */
"  c+=u_skin.rgb*(.22*(1.-C)*smoothstep(.75,1.,q2)*(1.+1.5*u_onion.z));\n"
" }else{\n"
"  float tw=1e3;vec3 N=vec3(1.,0.,0.);if(d.x<0.)tw=(C-a.x)/d.x;\n"
"  float rc=u_core.x,k2=q2,tc=1e3;if(k2<rc*rc&&m>0.)tc=m-sqrt(rc*rc-k2);\n"
"  if(tc<min(tw,t1)){\n" /* the core */
"   x=a+d*tc;vec3 y=x/rc;float mu=clamp(-dot(y,d),0.,1.);vec2 g=n2(y*.55+vec3(0.,0.,u_time*.02)),g2=n2(y*1.7+g.r*.3);\n"
"   vec3 cool=u_layer[0].rgb*(.08+1.5*g.g*g2.g+.3*pow(1.-mu,3.));\n"
"   c=mix(cool,vec3(.74,.84,1.)*(.30+.55*g2.g),u_core.y);\n"
"  }else if(tw<t1){\n" /* a face of the cut */
"   x=a+d*tw;float r=length(x);\n"
"   if(u_mask>.5){o=vec4(40.,0.,0.,u_onion.y);return;}\n"
"   vec2 g=n2(x*.9+vec3(0.,0.,u_time*.006)),g2=n2(x*2.6-vec3(0.,0.,u_time*.011)+g.r*.25);\n"
"   float rr=min(r*(1.+.07*(g.r-.5)+.035*(g2.r-.5)),.999);\n"
"   vec3 tint=u_layer[6].rgb;float inner=0.,fire=0.;\n"
"   for(int i=6;i>=0;i--){float R=u_layer[i].w;if(R<=0.)continue;if(rr<R)tint=u_layer[i].rgb;}\n"
"   for(int i=0;i<6;i++){float R=u_layer[i].w;if(R<=0.||R>.985)continue;float z=(rr-R)/(.009+.014*R);fire+=exp(-z*z)*(.5+1.3*g2.g);}\n"
/* Hotter toward the middle; convection rolls; the burning lies on the seams. */
"   float depth=1.-smoothstep(0.,1.,r),roll=.22+1.9*g.g*g2.g;\n"
"   c=tint*(.25+.75*tint)*(.028+.22*roll*roll)*(.45+.9*depth);\n"
"   c+=(tint*.6+vec3(.34,.22,.13))*fire*(.13+.20*depth);\n"
"   c+=vec3(.55,.62,.9)*.009/(r+.03)*(.4+1.4*u_core.y);\n" /* lit by the core */
"   if(u_core.z>0.&&r<.55){\n" /* the inner shells rain in */
"    vec3 y=x/max(r,1e-3);float s=n2(y*1.9+vec3(0.,0.,r*1.4+u_time*.16)).g;\n"
"    c*=1.+u_core.z*(1.-smoothstep(.12,.55,r))*(3.*s*s-.6);}\n"
"   float S=u_onion.w*(1.+.16*(g.r-.5)+.07*(g2.r-.5));\n"
"   if(S>0.){float in_=(1.-smoothstep(S*.93,S,r));c=mix(c,blaze(r,x)*.62,in_);\n"
"    float z=(r-S)/(.008+.035*S);c+=vec3(.70,.82,1.)*exp(-z*z)*.60;}\n"
"   c*=.82+.18*abs(dot(N,d));\n"
/* Past the face's edge: the limb's glow carries on inward, as faint there as
 * it is just outside, so no dark line lies between the two. */
"  }else{vec3 y=a+d*m;float f=n2(y*.7+vec3(0.,0.,u_time*.01)).g;\n"
"   o=vec4(u_skin.rgb*u_gain*u_onion.y*(.20*(.3+1.6*f)+.05)*(1.+1.5*u_onion.z)*(1.-smoothstep(C,C+.3,y.x)),0.);return;}\n"
" }\n"
" o=vec4(c*u_gain*u_onion.y,u_onion.y);}\n";

/* Cells of the heated bubble. Those inside the uncut part stay hidden. */
static const char VS_CORE[] =
"uniform vec4 u_onion,u_core;\n"
"void main(){\n"
" vec3 q=a_p0.xyz;float slow=u_time*.55+a_p1.w*6.2831853;\n"
" q+=.045*vec3(sin(slow+q.y*7.),sin(slow*.8+q.z*7.+2.),sin(slow*.9+q.x*7.+4.));\n"
" vec3 P=q*u_onion.w;\n"
" if(u_onion.y>.02&&P.x<cos(clamp(u_onion.x/.96,0.,1.)*1.5707963)){hide();return;}\n"
" if(dot(q,q)*u_onion.w*u_onion.w<u_core.x*u_core.x){hide();return;}\n"
" put(P,a_p0.w*.017*u_onion.w,a_p1.rgb*u_look.y*(.6+.4*sin(slow*1.7)));}\n";

/* Neutrinos on their way out, or gas on its way in. */
static const char VS_RAYS[] =
"uniform vec4 u_ray;\n"     /* inner radius, outer radius, turns a second (negative = inward), light */
"uniform vec4 u_onion;\n"
"uniform vec4 u_skin;\n"    /* color, size */
"void main(){\n"
" float s=fract(a_p1.w+u_time*abs(u_ray.z));if(u_ray.z<0.)s=1.-s*s;\n"
" vec3 P=a_p0.xyz*mix(u_ray.x,u_ray.y,s);\n"
" if(u_ray.z<0.&&u_onion.y>.02&&P.x<cos(clamp(u_onion.x/.96,0.,1.)*1.5707963)){hide();return;}\n"
" float w=smoothstep(0.,.12,s)*(1.-smoothstep(.75,1.,s));\n"
" put(P,u_skin.w*a_p0.w,u_skin.rgb*(a_p1.r*w*u_ray.w));}\n";

static const char VS_JET[] =
"uniform vec4 u_jet;\n"     /* length, tangent of the half angle, light of the near and the far jet */
BH_JET_KNOTS_GLSL
"void main(){\n"
" float s=fract(a_p0.x+u_time*.085),side=a_p0.z<0.?-1.:1.,b=abs(a_p0.z);\n"
" float z=s*u_jet.x,a=a_p0.y+2.6*log(s+.03)*side+.10*u_time;\n"
" float r=u_jet.x*u_jet.y*b*pow(s,.80)*(1.+.10*sin(s*17.+a_p0.y));\n"
" vec3 P=vec3(r*cos(a),r*sin(a),side*z);\n"
/* Shells of the engine run along the jet; the light of any one place swells
 * and fades by a third, less than once in two seconds. */
" float shell=.72+.22*min(jk_train(u_time-s/.085,2.4,side>0.?0x9e3779b9u:0x3c6ef372u).x,2.5);\n"
" float w=smoothstep(.0,.04,s)*(1.-smoothstep(.90,1.,s))*(1.15-.55*s);\n"
" vec3 c=mix(a_p1.rgb,u_tone.rgb*dot(a_p1.rgb,vec3(.35,.35,.3)),u_tone.a);\n"
" float close=length(P-u_cam)/u_jet.x;\n"
" put(P,a_p0.w*u_look.w*u_jet.x*(.45+.75*s),c*(w*shell*(side*u_cam.z>=0.?u_jet.z:u_jet.w)*smoothstep(.25,.8,close)));}\n";

/* The shock front at the head of each jet. */
static const char VS_CAP[] =
"uniform vec4 u_jet;\n"
"uniform vec4 u_cap;\n"     /* half angle, light, color mix, thickness */
"void main(){\n"
" float side=a_p0.z<0.?-1.:1.,deep=abs(a_p0.z),th=u_cap.x*a_p0.x;\n"
" float slow=u_time*.35+a_p1.w*6.2831853,a=a_p0.y+.03*sin(slow);\n"
" float r=u_jet.x*(1.-.30*a_p0.x*a_p0.x*min(u_cap.x*2.,1.)-u_cap.w*deep)*(1.+.012*sin(slow*1.3+9.*a_p0.x));\n"
" vec3 P=vec3(r*sin(th)*cos(a),r*sin(th)*sin(a),side*r*cos(th));\n"
" vec3 c=mix(u_tone.rgb,vec3(1.),.35*(1.-deep)*a_p1.r*.3);\n"
" float near=length(P-u_cam)/u_jet.x;\n"
" put(P,a_p0.w*u_look.w*u_jet.x,c*(a_p1.r*u_cap.y*(1.-.75*deep)*(side*u_cam.z>=0.?1.:u_cap.z)*smoothstep(.25,.8,near)));}\n";

static const char VS_TAIL[] =
"uniform vec4 u_tail;\n"    /* start radius, length grown, angle, light */
"void main(){\n"
" float s=a_p0.x*u_tail.y,arm=a_p1.w<.5?0.:3.14159265;\n"
" float r=u_tail.x+9.*s*s+3.4*s,a=u_tail.z+arm-3.6*s/(1.+.55*s),w=.16+.55*s;\n"
" vec3 P=vec3((r+a_p0.y*w)*cos(a),(r+a_p0.y*w)*sin(a),a_p0.z*w*.6);\n"
" put(P,a_p0.w*(.020+.030*s),a_p1.rgb*(u_tail.w*(1.-smoothstep(.75,1.25,a_p0.x))));}\n";

/* Two neutron stars that stretch, touch and melt into one. */
static const char FS_PAIR[] =
"uniform vec4 u_pair;\n"    /* half separation x and y, softness, size */
"uniform vec4 u_burn;\n"
"in vec2 v_uv;out vec4 o;\n"
"float body(vec3 x){float a=length(x-vec3(u_pair.xy,0.))-u_pair.w,b=length(x+vec3(u_pair.xy,0.))-u_pair.w;\n"
" float k=max(u_pair.z,.01)*u_pair.w,h=clamp(.5+.5*(b-a)/k,0.,1.);return mix(b,a,h)-k*h*(1.-h);}\n"
"void main(){\n"
" vec2 p=(v_uv*2.-1.-u_proj.zw)/u_proj.xy;vec3 d=normalize(u_view*vec3(p,1.)),a=u_cam;\n"
" float R=length(u_pair.xy)+u_pair.w*1.6,m=-dot(a,d),q2=dot(a,a)-m*m;o=vec4(0.);\n"
" if(m<0.||q2>R*R)return;\n"
" float h=sqrt(R*R-q2),t=m-h,low=1e3;bool hit=false;vec3 x=a;\n"
" for(int i=0;i<34;i++){x=a+d*t;float s=body(x);low=min(low,s);if(s<.006){hit=true;break;}t+=s*.92;if(t>m+h)break;}\n"
" vec3 c=vec3(0.);\n"
" if(hit){\n"
"  vec2 e=vec2(.02,0.);vec3 N=normalize(vec3(body(x+e.xyy)-body(x-e.xyy),body(x+e.yxy)-body(x-e.yxy),body(x+e.yyx)-body(x-e.yyx)));\n"
"  float mu=clamp(-dot(N,d),0.,1.);float side=dot(x.xy,u_pair.xy)>=0.?1.:-1.;vec3 y=x-side*vec3(u_pair.xy,0.);\n"
"  float an=.8*u_time*side,cs=cos(an),sn=sin(an);y.xy=mat2(cs,-sn,sn,cs)*y.xy;\n"
"  float g=textureLod(u_noise,y*.33+.2,0.).g,g2=textureLod(u_noise,y*.95+g*.2,0.).g;\n"
"  float touch=exp(-dot(x,x)*.9)*u_burn.x;\n"
"  c=vec3(.42,.58,1.)*(.10+1.5*g*g2+.35*pow(1.-mu,2.))*(.35+.65*mu);\n"
"  c+=mix(vec3(1.,.55,.25),vec3(.85,.90,1.),touch)*(touch*(.4+.9*g2)+.30*u_burn.x*g2);\n"
"  o=vec4(c*u_gain*u_burn.w,1.);\n"
" }else o=vec4(vec3(.40,.55,1.)*u_gain*u_burn.w*.10*exp(-low*5.)*clamp(1.-low/(.6*u_pair.w),0.,1.),0.);}\n";

/* The new black hole: light paths bent by it (Schwarzschild), a thin disk with
 * its Doppler shift. Lengths in Schwarzschild radii. */
static const char VS_BOX[] = "#version 300 es\nprecision highp float;\nuniform vec4 u_proj;\nout vec4 v_color;\n";
static const char FS_HOLE[] =
"in vec2 v_at;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"uniform vec4 u_hole;\n"    /* range, light of the disk, its edge */
"void main(){\n"
" vec3 v=normalize(u_view*vec3(v_at,1.)),p=u_cam;\n"
" float R=u_hole.z+3.,m=-dot(p,v),b2=dot(p,p)-m*m;o=vec4(0.);\n"
" if(m<0.||b2>R*R)return;\n"
" p+=v*max(0.,m-sqrt(R*R-b2));vec3 L=cross(p,v);float h2=dot(L,L),T=1.;vec3 c=vec3(0.);\n"
" for(int i=0;i<110;i++){\n"
"  float r=length(p);if(r<1.02){T=0.;break;}if(r>R+.2&&dot(p,v)>0.)break;\n"
"  float dt=clamp(.10*(r-.6),.05,1.6);vec3 w=v-1.5*h2*p/(r*r*r*r*r)*dt,n=p+w*dt;\n"
"  if(p.z*n.z<0.){vec3 q=mix(p,n,p.z/(p.z-n.z));float s=length(q.xy);\n"
"   if(s>3.&&s<u_hole.z){\n"
"    float a=u_time*1.6/pow(s,1.5)*.35,cs=cos(a),sn=sin(a);vec2 y=mat2(cs,-sn,sn,cs)*q.xy;\n"
"    float g=textureLod(u_noise,vec3(y*.085,s*.21),0.).g,g2=textureLod(u_noise,vec3(y*.21+g*.12,s*.6),0.).g;\n"
"    float k=dot(vec3(-q.y,q.x,0.)/s,-normalize(w))*sqrt(.5/(s-1.)),f=sqrt(1.-1.5/s)/(1.-k);\n"
"    float edge=smoothstep(3.,3.7,s)*(1.-smoothstep(u_hole.z*.55,u_hole.z,s)),heat=pow(3.4/s,.75)*f;\n"
"    vec3 tint=mix(vec3(1.,.36,.10),vec3(.80,.88,1.),clamp(heat*1.1-.30,0.,1.));\n"
"    float e=edge*(.12+1.7*g*g2)*pow(heat,2.2)*f;c+=T*tint*e*u_hole.y;T*=1.-.55*edge*min(1.,.3+g);}}\n"
"  v=w;p=n;}\n"
" o=vec4(c*u_gain,(1.-T)*step(1e-4,1.-T));}\n";

static int bvc_programs(BhVoxelBursts *v, const BhSceneCfg *cfg) {
    int far = cfg->scene == BH_SC_GRB_FAR;
    int star = cfg->scene == BH_SC_COLLAPSE, brief = !star && !far && bhcl_kind(cfg) == BHCL_SHORT;
    int hole = !far && (!star || bhcl_type(cfg) == BHCL_IC);
    const struct { int slot, on; const char *head, *vs, *fs; } list[] = {
        {P_GAS, 1, VS_HEAD, VS_GAS, FS_CELL}, {P_VOLUME, 1, "", VS_FULL, FS_VOLUME}, {P_PASTE, 1, "", VS_FULL, FS_PASTE},
        {P_WHITE, !star, "", VS_WHITE, FS_WHITE}, {P_ONION, !brief && !far, "", VS_FULL, FS_ONION},
        {P_CORE, star, VS_HEAD, VS_CORE, FS_CELL}, {P_RAYS, 1, VS_HEAD, VS_RAYS, FS_CELL},
        {P_JET, !star, VS_HEAD, VS_JET, FS_CELL}, {P_CAP, !star && !far, VS_HEAD, VS_CAP, FS_CELL},
        {P_TAIL, brief, VS_HEAD, VS_TAIL, FS_CELL}, {P_PAIR, brief, "", VS_FULL, FS_PAIR},
    };
    for (size_t i = 0; i < sizeof list / sizeof *list; i++)
        if (list[i].on && !(v->program[list[i].slot] = build(list[i].head, list[i].vs, list[i].fs))) return -1;
    if (hole && !(v->program[P_HOLE] = link_pair((const char *[3]){VS_BOX, BNS_VS, ""}, (const char *[3]){COMMON, FS_HOLE, ""}))) return -1;
    if (!hole && !far && !(v->program[P_NEUTRON] = link_pair((const char *[3]){VS_BOX, BNS_VS, ""}, (const char *[3]){BNS_FS, "", ""}))) return -1;
    return 0;
}

/* ---- frame ---- */

static void set4(unsigned p, const char *name, float a, float b, float c, float d) {
    glUniform4f(glGetUniformLocation(p, name), a, b, c, d);
}
typedef struct { const char *name; float v[4]; } Extra;
/* points() with uniforms of its own; the share drawn follows the quality. */
static void swarm(const BhVoxelBursts *v, int program, int layer, Look *l, const Extra *extra, int extras, unsigned long *cells) {
    int n = (int)((float)v->count[layer] * l->quality);
    if (n < 1) return;
    float gain = l->gain;
    l->gain = gain * (float)v->count[layer] / (float)n;
    begin(v, program, l);
    l->gain = gain;
    for (int i = 0; i < extras; i++) glUniform4fv(glGetUniformLocation(v->program[program], extra[i].name), 1, extra[i].v);
    glBindVertexArray(v->vao[layer]);
    glDrawArrays(GL_POINTS, 0, n);
    *cells += (unsigned long)n;
}

/* A full-screen pass held to the part a ball of this radius at the center covers. */
static void solid(const BhVoxelBursts *v, const Look *l, float radius, int w, int h) {
    float range = length3(l->position), half = (float)w + (float)h;
    if (range > 1.02f * radius) half = radius / sqrtf(range * range - radius * radius) * l->proj[1] * .5f * (float)h + 2.f;
    float cx = .5f * (float)w * (1.f + l->proj[2]), cy = .5f * (float)h * (1.f + l->proj[3]);
    int x0 = (int)fmaxf(0.f, cx - half), y0 = (int)fmaxf(0.f, cy - half);
    int x1 = (int)fminf((float)w, cx + half + 1.f), y1 = (int)fminf((float)h, cy + half + 1.f);
    if (x1 <= x0 || y1 <= y0) return;
    glBindVertexArray(v->empty);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0, y0, x1 - x0, y1 - y0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    glBlendFunc(GL_ONE, GL_ONE);
}

/* Shells as drawn, inside out: far thicker than in a real star. */
static void onion(const BhVoxelBursts *v, Look *l, int type, float open, float shown, float swell, float heat, float shock,
                  float core, float core_heat, float infall, float bubble, int w, int h) {
    static const float edge[4][7] = {{1.f}, {.10f, .19f, .30f, .37f, .46f, .64f, 1.f}, {.13f, .26f, .42f, .52f, .67f, 1.f, 0.f},
                                     {.16f, .34f, .58f, .74f, 1.f, 0.f, 0.f}};
    static const float *const tint[7] = {IRON, SILICON, OXYGEN, NEON, CARBON, HELIUM, HYDROGEN};
    /* Surface: 3500 K, about 20,000 K, hotter still; and the size of its cells. */
    static const float skin[4][4] = {{.52f, .68f, 1.f, .80f}, {1.f, .36f, .11f, .34f}, {.62f, .78f, 1.f, .62f}, {.52f, .68f, 1.f, .80f}};
    float layer[28];
    for (int i = 0; i < 7; i++) {
        memcpy(layer + 4 * i, tint[i], 3 * sizeof(float));
        layer[4 * i + 3] = edge[type][i];
        /* Type 0: no element shells, one dim color. The burst scene is about
         * its jets and must not look like the core collapse scene. */
        if (!type) { layer[4 * i] = .16f; layer[4 * i + 1] = .20f; layer[4 * i + 2] = .34f; }
    }
    l->ball[3] = swell;
    begin(v, P_ONION, l);
    unsigned p = v->program[P_ONION];
    set4(p, "u_onion", open, shown, heat, shock);
    glUniform1f(glGetUniformLocation(p, "u_mask"), getenv("NCZ_BH_CUT_MASK") ? 1.f : 0.f);
    set4(p, "u_core", core, core_heat, infall, bubble);
    glUniform4fv(glGetUniformLocation(p, "u_layer"), 7, layer);
    glUniform4fv(glGetUniformLocation(p, "u_skin"), 1, skin[type]);
    solid(v, l, 2.f * swell, w, h);
}

/* What is left, at the center: range in Schwarzschild radii. */
static void relic(const BhVoxelBursts *v, Look *l, int hole, float range, float light, float disk, int w, int h) {
    float outer = 11.f, reach = hole ? outer + 3.f : 11.f, half = reach / sqrtf(fmaxf(range * range - reach * reach, 1.f));
    if (half * l->proj[1] * l->px < .7f || light <= 0.f || range <= 1.05f * reach) return;
    float at[3], n = length3(l->position), star[4];
    const float *position = l->position;
    for (int k = 0; k < 3; k++) at[k] = l->position[k] / n * range;
    memcpy(star, l->star, sizeof star);
    l->position = at;
    l->star[0] = half; l->star[1] = 2.9f / sqrtf(range * range - 2.9f * 2.9f); l->star[2] = l->star[3] = 0.f;
    glBindVertexArray(v->empty);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    float gain = l->gain;
    l->gain *= light;
    if (hole) {
        begin(v, P_HOLE, l);
        set4(v->program[P_HOLE], "u_hole", range, disk, outer, 0.f);
    } else {
        unsigned p = v->program[P_NEUTRON];
        /* The magnetic axis leans and turns with the star. */
        float a = .5f * l->time, ca = cosf(a), sa = sinf(a), ct = cosf(.6f), st = sinf(.6f);
        float basis[9] = {ct * ca, ct * sa, -st, -sa, ca, 0.f, st * ca, st * sa, ct};
        begin(v, P_NEUTRON, l);
        glUniformMatrix3fv(glGetUniformLocation(p, "u_basis"), 1, GL_FALSE, basis);
        set4(p, "u_look", l->gain, .55f, 0.f, 0.f);
        set4(p, "u_site", 0.f, .3f, .10f, l->time);
        glUniform3f(glGetUniformLocation(p, "u_cool"), .34f, .50f, 1.f);
        glUniform3f(glGetUniformLocation(p, "u_hot"), .78f, .88f, 1.f);
    }
    l->gain = gain;
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBlendFunc(GL_ONE, GL_ONE);
    l->position = position;
    memcpy(l->star, star, sizeof star);
    (void)w; (void)h;
}

static int draw_collapse(BhVoxelBursts *v, const BhSceneCfg *cfg, double ts, Look *l, int w, int h, int half_float, unsigned long *cells) {
    BhcStar s;
    int type = bhcl_type(cfg);
    bhcl_star(type, bhcl_clock(cfg, ts), &s);
    if (bh_film_whole_star) s.open = 0.;
    float t = (float)s.t;
    if (s.radius > 0. && v->volume) { /* the gas, outside in */
        float since = (float)s.since;
        l->ball[3] = (float)s.radius;
        l->look[0] = 9.f * (1.f - .95f * rise(8., 40., since));
        l->look[2] = 1.f - .96f * rise(5., 28., since);
        /* The gas parts in front of what is left. */
        float part = 1.f - .80f * (float)s.relic;
        l->look[1] = rise(0., 2.6, since) * (.34f + .08f * rise(8., 30., since)) * part;
        l->look[3] = .0056f - .0016f * rise(8., 24., since);
        float light = l->look[1];
        l->look[1] *= 1.f - .65f * (float)s.relic; /* less haze than filaments */
        if (volume(v, l, w, h, half_float)) return -1;
        l->look[1] = light;
        swarm(v, P_GAS, L_DEBRIS, l, NULL, 0, cells);
    }
    if (s.star > 0.) {
        onion(v, l, type, (float)s.open, (float)s.star, (float)s.swell, (float)s.heat, (float)s.shock, (float)s.core,
              (float)s.core_heat, (float)s.infall, (float)s.gain, w, h);
        l->ball[3] = 0.f;
        Extra cut = {"u_onion", {(float)s.open, (float)s.star, (float)s.heat, (float)s.shock}};
        float deep = rise(.02, BHCL_WEDGE, s.open);
        if (s.infall > 0.) {
            Extra e[3] = {cut, {"u_ray", {(float)(s.shock > .03 ? s.shock : .03), .55f, -.30f, .34f * (float)s.infall * deep}},
                          {"u_skin", {1.f, .62f, .30f, .0022f}}};
            swarm(v, P_RAYS, L_RAYS, l, e, 3, cells);
        }
        if (s.shock > 0.) {
            Extra e[2] = {cut, {"u_core", {(float)s.core, 0.f, 0.f, 0.f}}};
            l->look[1] = .34f * (.45f + .55f * (float)s.gain) * rise(BHCL_BOUNCE, BHCL_BOUNCE + 1.2, t) * (1.f - .6f * rise(38., 45., t));
            swarm(v, P_CORE, L_CORE, l, e, 2, cells);
        }
    }
    if (s.neutrinos > 0.) {
        Extra e[3] = {{"u_onion", {0.f, 0.f, 0.f, 0.f}}, {"u_ray", {.02f, 1.9f, .42f, .62f * (float)s.neutrinos}}, {"u_skin", {.55f, .95f, 1.f, .0016f}}};
        l->ball[3] = 0.f;
        swarm(v, P_RAYS, L_RAYS, l, e, 3, cells);
    }
    if (s.relic > 0.) relic(v, l, type == BHCL_IC, (float)s.relic_range, (float)s.relic, .95f, w, h);
    return 0;
}

/* A burst of light at the center, on the soft point's own shader, drawn
 * larger: a white-hot core that the glow spreads, never the whole picture. */
static void flare(BhVoxelBursts *v, Look *l, float light) {
    float px = l->px, hidden = l->star[3];
    l->px = px * fminf(3.f, 500.f / (.4f * px)); /* a point may be about 500 pixels across */
    l->white[0] = l->white[1] = l->white[2] = 0.f;
    l->white[3] = light;
    l->star[3] = 0.f;
    begin(v, P_WHITE, l);
    glBindVertexArray(v->empty);
    glDrawArrays(GL_POINTS, 0, 1);
    l->px = px;
    l->star[3] = hidden;
}

static int draw_burst(BhVoxelBursts *v, const BhSceneCfg *cfg, double ts, long k, Look *l, int w, int h, int half_float, unsigned long *cells) {
    BhcBurst s;
    bhcl_burst(cfg, bhcl_clock(cfg, ts), k, &s);
    int brief = bhcl_kind(cfg) == BHCL_SHORT;
    float inside = (float)s.inside, after = (float)(s.t - s.out), base = l->gain;
    float flash = (float)bhcl_flash(cfg, &s);
    /* The peak of the light moves down through the bands. */
    static const float band[3][3] = {{.42f, .52f, 1.f}, {1.f, .80f, .50f}, {1.f, .20f, .09f}};
    int lower = s.band < 1. ? 0 : 1;
    float mix = (float)s.band - (float)lower, tone[4];
    mix = mix > 1.f ? 1.f : mix;
    for (int i = 0; i < 3; i++) tone[i] = band[lower][i] + mix * (band[lower + 1][i] - band[lower][i]);
    tone[3] = rise(4., 20., after);
    if (s.ball > 0. && s.ball_light > 0. && v->volume) {
        l->ball[3] = (float)s.ball;
        l->look[0] = 8.f * (1.f - .9f * rise(20., 60., after));
        l->look[2] = (brief ? .55f : 1.f) * (1.f - .96f * rise(brief ? 6. : 16., brief ? 26. : 46., after));
        l->look[1] = .30f * (float)s.ball_light * (1.f - .45f * inside);
        l->look[3] = .0062f;
        /* The supernova brightens days after the burst, as the glow of the jets fades. */
        l->look[1] *= 1.f + 1.6f * (float)s.nova;
        l->look[2] = fmaxf(l->look[2], .45f * (float)s.nova);
        l->tone[0] = .95f; l->tone[1] = brief ? .16f : .30f; l->tone[2] = brief ? .05f : .10f; l->tone[3] = .9f * (float)s.red;
        if (volume(v, l, w, h, half_float)) return -1;
        swarm(v, P_GAS, L_DEBRIS, l, NULL, 0, cells);
        l->tone[3] = 0.f;
    }
    l->ball[3] = 0.f;
    if (s.star > 0.) {
        /* The star is cut open toward the scene's own camera. A tour or a
         * viewer's drag moves the camera, so the cut turns with it: from the
         * uncut side the black hole would show through the surface. The shader
         * keeps the star fixed, so the eye is turned back by the angle the
         * camera has strayed: seen from the star, it is where the script put it. */
        float away = atan2f(l->position[1], l->position[0]) - (.30f + .008f * (float)s.t);
        float ca = cosf(away), sa = sinf(away), eye[3], rows[9];
        for (int i = 0; i < 4; i++) {
            const float *from = i < 3 ? l->view + 3 * i : l->position;
            float *to = i < 3 ? rows + 3 * i : eye;
            to[0] = ca * from[0] + sa * from[1]; to[1] = ca * from[1] - sa * from[0]; to[2] = from[2];
        }
        const float *position = l->position, *view = l->view;
        l->position = eye; l->view = rows;
        onion(v, l, 0, (float)s.open, (float)s.star, (float)s.swell, .8f * rise(s.out - 4., s.out + 2., s.t), 0.f, (float)s.core,
              .15f + .85f * rise(.8, 2.5, s.t), (float)s.infall, 0.f, w, h);
        l->ball[3] = 0.f;
        if (s.infall > 0.) {
            Extra e[3] = {{"u_onion", {(float)s.open, (float)s.star, 0.f, 0.f}}, {"u_ray", {.05f, .6f, -.26f, .30f * (float)s.infall}},
                          {"u_skin", {1.f, .62f, .30f, .0022f}}};
            swarm(v, P_RAYS, L_RAYS, l, e, 3, cells);
        }
        l->position = position; l->view = view;
    }
    if (brief && s.shrink > .02) {
        float half = .5f * (float)s.sep * (float)s.shrink, turn = (float)fmod(s.turn, 2. * M_PI);
        l->burn[0] = rise(BHCL_MERGE - 1.5, BHCL_MERGE + .6, s.t); l->burn[3] = .85f * rise(0., .25, s.shrink);
        begin(v, P_PAIR, l);
        set4(v->program[P_PAIR], "u_pair", half * cosf(turn), half * sinf(turn), (float)s.melt, (float)s.shrink);
        solid(v, l, half + 1.6f * (float)s.shrink, w, h);
    }
    if (brief && s.tail_light > 0.) {
        float turn = (float)fmod(s.turn, 2. * M_PI);
        Extra e = {"u_tail", {.5f * (float)s.sep + .75f, .05f + .95f * (float)s.tail, turn, .42f * (float)s.tail_light}};
        swarm(v, P_TAIL, L_TAIL, l, &e, 1, cells);
    }
    if (brief) { /* a merged star hot enough to shine in neutrinos */
        float hot = rise(BHCL_MERGE - .2, BHCL_MERGE + 1., s.t) * (1.f - rise(BHCL_MERGE + 1.6, BHCL_MERGE + 5., s.t));
        if (hot > 0.f) {
            Extra e[3] = {{"u_onion", {0.f, 0.f, 0.f, 0.f}}, {"u_ray", {.6f, 13.f, .34f, .5f * hot}}, {"u_skin", {.55f, .95f, 1.f, .012f}}};
            swarm(v, P_RAYS, L_RAYS, l, e, 3, cells);
        }
    }
    if (s.hole > 0.) relic(v, l, 1, (float)(s.distance / s.hole), 1.f, .9f * (float)s.disk, w, h);
    l->star[3] = 2.6f * (float)s.hole; /* the hole hides the far jet behind it */
    if (s.jet > 0.) {
        /* A long burst's jets are drawn at 4 degrees, the narrow end of the
         * measured 4 to 10 (Goldstein et al. 2016). */
        float slope = tanf((brief ? BHCL_JET_DEG : 4.f) * (float)M_PI / 180.f) * (after > 0.f ? 1.f : .8f);
        float strong = (float)s.jet * (.30f + .22f * (float)s.prompt) * (1.f - .35f * inside) * (1.f + 1.8f * flash);
        /* Shocks inside the jet make its light uneven. It is told as a smooth,
         * small waver, not as flashes, and left out with flashing reduced. */
        if (!brief && after > 0.f && cfg->grb_burst != BH_BIRTH_FLASH_OFF)
            strong *= 1.f + .12f * (float)s.prompt * sinf(6.f * after) * sinf(2.3f * after);
        Extra e[2] = {{"u_jet", {(float)s.head, slope, strong, strong * (1.f - .9f * inside)}}, {"u_tone", {tone[0], tone[1], tone[2], tone[3]}}};
        l->look[3] = .0046f;
        swarm(v, P_JET, L_JET, l, e, 2, cells);
    }
    if (s.glow > 0.) {
        float quiet = cfg->grb_burst == BH_BIRTH_FLASH_OFF ? .55f : 1.f;
        Extra e[3] = {{"u_jet", {(float)s.head, 0.f, 0.f, 0.f}},
                      {"u_cap", {(float)s.spread, .46f * (float)s.glow * quiet * (1.f - .45f * inside), 1.f - .8f * inside, .10f}},
                      {"u_tone", {tone[0], tone[1], tone[2], 1.f}}};
        l->look[3] = .0050f;
        swarm(v, P_CAP, L_CAP, l, e, 3, cells);
    }
    if (flash > .004f) flare(v, l, 45.f * flash); /* one rise, one fall */
    /* The brightest explosion of them all: the flash also lights the whole
     * picture, on the same single rise and fall. */
    v->wash = flash * (v->hot ? .55f : .88f);
    float glare = (float)bhcl_glare(cfg, &s);
    if (glare > 0.f) { /* a soft point of light, at most a fifth of the picture's height */
        l->white[0] = l->white[1] = l->white[2] = 0.f; l->white[3] = 3.2f * glare;
        l->star[3] = 0.f;
        begin(v, P_WHITE, l);
        glBindVertexArray(v->empty);
        glDrawArrays(GL_POINTS, 0, 1);
    }
    l->gain = base;
    return 0;
}

/* "grb-far": the galaxy, the point of light in it, the flash and the jets. */
static int draw_far(BhVoxelBursts *v, const BhSceneCfg *cfg, double ts, long k, Look *l, unsigned long *cells) {
    BhcBurst s;
    double t = bhcl_clock(cfg, ts), after;
    bhcl_far_burst(cfg, t, k, &s, &after);
    float base = l->gain;
    l->star[3] = 0.f;
    l->look[0] = l->look[2] = 0.f; /* no shade, no heating */
    l->look[1] = .26f;
    l->look[3] = .0085f;
    l->ball[0] = l->ball[1] = l->ball[2] = 0.f; l->ball[3] = 1.f;
    l->tone[3] = 0.f;
    swarm(v, P_GAS, L_DEBRIS, l, NULL, 0, cells);
    /* The same colors for X-rays, visible light and radio as the close view. */
    static const float band[3][3] = {{.42f, .52f, 1.f}, {1.f, .80f, .50f}, {1.f, .20f, .09f}};
    int lower = s.band < 1. ? 0 : 1;
    float mix = (float)s.band - (float)lower;
    mix = mix > 1.f ? 1.f : mix;
    for (int i = 0; i < 3; i++) l->tone[i] = band[lower][i] + mix * (band[lower + 1][i] - band[lower][i]);
    float glow = (float)bhcl_far_glow(cfg, &s, after);
    if (glow > .004f) {
        l->tone[3] = 1.f;
        l->look[1] = 4.f * glow;
        l->look[3] = .014f;
        l->ball[3] = .035f + .040f * glow;
        /* put() sizes a cell by the ball's radius; keep the cells their size. */
        l->look[3] /= l->ball[3];
        swarm(v, P_GAS, L_TAIL, l, NULL, 0, cells);
    }
    float jet = after > 0. ? (float)(bhcl_step(0., 1.5, after) * (1. - bhcl_step(14., 26., after))) : 0.f;
    if (jet > 0.f) {
        Extra e[2] = {{"u_jet", {(float)(.06 + .22 * bhcl_step(0., 12., after)), .12f, .9f * jet, .9f * jet}},
                      {"u_tone", {.55f, .68f, 1.f, .5f}}};
        l->look[3] = .030f;
        swarm(v, P_JET, L_JET, l, e, 2, cells);
    }
    float flash = (float)bhcl_far_flash(cfg, after);
    if (flash > .004f) flare(v, l, 18.f * flash); /* one rise, one fall; no wash */
    l->gain = base;
    return 0;
}

static int bvc_draw(BhVoxelBursts *v, const BhSceneCfg *cfg, double ts, long k, Look *l, int w, int h, int half_float, unsigned long *cells) {
    l->star[3] = 0.f; /* nothing hides the cells */
    if (cfg->scene == BH_SC_GRB_FAR) return draw_far(v, cfg, ts, k, l, cells);
    return cfg->scene == BH_SC_COLLAPSE ? draw_collapse(v, cfg, ts, l, w, h, half_float, cells)
                                        : draw_burst(v, cfg, ts, k, l, w, h, half_float, cells);
}
#endif
