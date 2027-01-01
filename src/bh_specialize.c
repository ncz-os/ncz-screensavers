/* SPDX-License-Identifier: Apache-2.0 */
/* bh_specialize.c - see bh_specialize.h. Pure logic: no GL, no SDL.
 *
 * The source rewrite is a line scanner over assembled GLSL ES fragment
 * source. It is deliberately conservative: anything it does not fully
 * understand (arrays, samplers, structs, initialisers, non-scalar types,
 * malformed lines) is copied verbatim. The prototype this replaces was
 * spec_src.py in the 2026-12-07 evidence directory; the float literal
 * format (%.9g) and the const construction are the same, so a baked shader
 * from either path compiles to the same program. */
#include "bh_specialize.h"

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- environment --------------------------------------------------------- */

static int str_has(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    /* Case-insensitive substring (GL_RENDERER strings vary in case). */
    size_t hn = strlen(hay), nn = strlen(needle);
    if (nn == 0 || nn > hn) return 0;
    for (size_t i = 0; i + nn <= hn; i++) {
        size_t j = 0;
        while (j < nn && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) j++;
        if (j == nn) return 1;
    }
    return 0;
}

/* Remembered self-check failures, per renderer string (process-local; a
 * renderer that failed parity or speed once keeps the generic program). */
static char g_bhs_fail[4][96];
static int g_bhs_fail_n;

int bhsp_renderer_allows(const char *renderer) {
    /* The operator whitelist (NCZ_BH_RENDERER=<substring>) wins over
     * everything: the evidence measured the win on ANGLE-over-Metal, Mesa
     * and ANGLE-over-D3D11, and this extends it to any renderer the
     * operator has seen pass the self-check. */
    const char *w = getenv("NCZ_BH_RENDERER");
    if (w && *w && str_has(renderer, w)) return 1;
    /* Software rasterisers: folding the constants risks numerics and the
     * GPU is never the bottleneck, so keep the generic program. */
    static const char *const sw[] = {
        "swiftshader", "llvmpipe", "softpipe", "lavapipe",
        "microsoft basic render", "warp", NULL
    };
    for (int i = 0; sw[i]; i++)
        if (str_has(renderer, sw[i])) return 0;
    return 1; /* unknown renderer: allow (the self-check still guards it) */
}

void bhsp_renderer_fail_mark(const char *renderer) {
    if (!renderer || !*renderer || g_bhs_fail_n >= 4) return;
    for (int i = 0; i < g_bhs_fail_n; i++)
        if (!strcmp(g_bhs_fail[i], renderer)) return;
    snprintf(g_bhs_fail[g_bhs_fail_n++], sizeof g_bhs_fail[0], "%s", renderer);
}

int bhsp_renderer_failed(const char *renderer) {
    if (!renderer || !*renderer) return 0;
    for (int i = 0; i < g_bhs_fail_n; i++)
        if (!strcmp(g_bhs_fail[i], renderer)) return 1;
    return 0;
}

double bhsp_timeout(void) {
    const char *e = getenv("NCZ_BH_SPEC_TIMEOUT");
    if (e && *e) {
        char *end = NULL;
        double v = strtod(e, &end);
        if (end && end != e && v >= 0. && v < 3600.) return v;
        return 20.; /* malformed: the documented default */
    }
    return 20.;
}

/* ---- the speed gate ------------------------------------------------------- */

double bhsp_min_gain(void) {
    const char *e = getenv("NCZ_BH_SPEC_MIN_GAIN");
    double g = 0.15;
    if (e && *e) g = strtod(e, NULL);
    if (!(g >= 0.)) g = 0.; /* NaN (or negative): any speedup wins */
    if (g > 0.99) g = 0.99;
    return g;
}

int bhsp_gate_pass(double gen_ms, double var_ms, double min_gain) {
    if (!(gen_ms > 0.) || !(var_ms >= 0.)) return 0;
    if (!(min_gain >= 0.)) min_gain = 0.;
    if (min_gain > 0.99) min_gain = 0.99;
    return var_ms <= gen_ms * (1. - min_gain);
}

double bhsp_mean(const double *xs, int n) {
    if (!xs || n <= 0) return 0.;
    double s = 0.;
    for (int i = 0; i < n; i++) s += xs[i];
    return s / (double)n;
}

double bhsp_trial_gain(double min_gain, int earlier) {
    return earlier > 0 ? min_gain / 3. : min_gain;
}

double bhsp_median(const double *xs, int n) {
    double v[BHSP_TRIAL_N];
    if (!xs || n <= 0) return 0.;
    if (n > BHSP_TRIAL_N) n = BHSP_TRIAL_N;
    for (int i = 0; i < n; i++) {
        int k = i;
        for (; k > 0 && v[k - 1] > xs[i]; k--) v[k] = v[k - 1];
        v[k] = xs[i];
    }
    return n & 1 ? v[n / 2] : .5 * (v[n / 2 - 1] + v[n / 2]);
}

/* ---- values ------------------------------------------------------------- */

void bhsp_table_init(BhspTable *t) { memset(t, 0, sizeof *t); }

void bhsp_table_free(BhspTable *t) {
    free(t->v);
    memset(t, 0, sizeof *t);
}

const BhspValue *bhsp_table_find(const BhspTable *t, const char *name) {
    if (!t || !name) return NULL;
    for (size_t i = 0; i < t->n; i++)
        if (!strcmp(t->v[i].name, name)) return &t->v[i];
    return NULL;
}

int bhsp_table_copy(BhspTable *dst, const BhspTable *src) {
    if (!dst) return 0;
    bhsp_table_free(dst);
    if (!src || !src->n) return 1;
    dst->v = malloc(src->n * sizeof *dst->v);
    if (!dst->v) return 0;
    memcpy(dst->v, src->v, src->n * sizeof *dst->v);
    dst->n = src->n;
    dst->cap = src->n;
    return 1;
}

int bhsp_table_set(BhspTable *t, const char *name, BhspKind kind, const float f[4], int n) {
    if (!t || !name || !name[0] || n < 1 || n > 4) return 0;
    BhspValue *e = (BhspValue *)bhsp_table_find(t, name);
    if (!e) {
        if (t->n == t->cap) {
            size_t cap = t->cap ? t->cap * 2 : 64;
            BhspValue *v = realloc(t->v, cap * sizeof *v);
            if (!v) return 0;
            t->v = v;
            t->cap = cap;
        }
        e = &t->v[t->n++];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", name);
    }
    e->kind = kind;
    e->n = n;
    for (int i = 0; i < n; i++) {
        float x = f[i];
        e->f[i] = x;
        e->i[i] = kind == BHSP_BOOL ? (x != 0.f) : (int32_t)llround((double)x);
    }
    return 1;
}

int bhsp_fmt_float(float x, char out[32]) {
    if (!isfinite((double)x)) return 0;
    int n = snprintf(out, 32, "%.9g", (double)x);
    if (n <= 0 || (size_t)n >= 32) return 0;
    /* GLSL ES reads a literal without '.' or an exponent as an int, and
     * `const float x = 1;` does not compile: keep it a float literal. */
    if (!strpbrk(out, ".eE")) {
        if (n + 2 >= 32) return 0;
        out[n] = '.'; out[n + 1] = '0'; out[n + 2] = 0;
    }
    return 1;
}

int bhsp_fmt_int(int32_t x, char out[32]) {
    int n = snprintf(out, 32, "%" PRId32, x);
    return n > 0 && (size_t)n < 32;
}

/* ---- the dynamic set ------------------------------------------------------ */

/* The common set: uniforms that move on every scene (the per-frame camera,
 * the clock, the exposure, the quality knobs, the audio-driven envelope and
 * the sprite-pass state). The per-scene sets are the measured dynamic
 * uniforms from RESULTS.md (2026-12-07): tidal keeps its disruption state,
 * single adds the flight camera, the orbital scenes keep the hole state,
 * galaxy-zoom keeps the zoom. Arrays (u_holes, u_shear_phase,
 * u_palette_data), samplers and structs are never baked regardless. */
static const char *const COMMON[] = {
    "u_fold", "u_disk_exposure", "u_mini_light",
    "u_time", "u_resolution", "u_jitter", "u_dither",
    "u_fade", "u_fly_t", "u_camo", "u_drift",
    "u_jet", "u_jet_duty", "u_ejecta", "u_ejecta_rate", "u_ejecta_burst",
    "u_lens_boost", "u_sky_ready", "u_observer_probe", "u_touch",
    "u_max_steps", "u_lite",
    "u_exposure", "u_frost_exposure", "u_ember_exposure", "u_thermal_exposure",
    "u_noise_on", "u_delay_on",
    /* the palette changes under the running scene without a new program */
    "u_pal_a", "u_pal_b", "u_pal_mix", "u_pal_ember", "u_pal_frost", "u_temperature",
    "u_view_geom", "u_spin_axis", "u_disk_axis", "u_disk_precess",
    /* the spin table: rebaked as the view changes, and dissolved in and out */
    "u_kerr_geometry", "u_kerr_blend",
    /* sprite pass (the infall program draws it; kept here so the main
     * program never bakes them either) */
    "u_size", "u_sprite_jitter", "u_clock", "u_phase", "u_companion", "u_stream", "u_gust",
    "u_nucleus_offset", "u_cluster_points",
};
/* Each set is NULL-terminated and its count is the number of real names
 * (the sizeof/-1 idiom would silently drop the last name if a set ever lost
 * its terminator). */
static const char *const SET_SINGLE[] = {"u_radius", NULL};
#define SET_SINGLE_N 1
/* The opening hold outlasts observation. Avoid relearning and relinking
 * mid-dive when the sky fades in or the Sgr A* emission changes. Keep
 * the seed uniform so mod() in cache misses uses the same GPU arithmetic
 * as the lattice bake even for large uint32 launch seeds. */
static const char *const SET_GALAXY[] = {
    "u_zoom", "u_gal", "u_gal2", "u_galaxy_kind",
    "u_star_density", "u_nebula_amt", "u_disk_emission", "u_seed", "u_gal_eye","u_gal_off",
    /* the settings of the nucleus fade in during the dive */
    "u_closing", "u_radius", "u_bloom", "u_jet", "u_feed", "u_victim", "u_wind", NULL
};
#define SET_GALAXY_N 17
static const char *const SET_TDE[] = {"u_tde", "u_tde2", "u_tde3", "u_gw2", NULL};
#define SET_TDE_N 4
static const char *const SET_ORBITAL[] = {"u_holes", "u_gw", "u_gw2", "u_scn", "u_fx", NULL};
#define SET_ORBITAL_N 5
static const char *const SET_NONE[] = {NULL};

static int csv_has(const char *const *set, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (set[i] && !strcmp(set[i], name)) return 1;
    return 0;
}


const char *const *bhsp_dynamic_set(const char *scene, int *count) {
    /* Keyed by the engine scene names (blackhole_scenes.h: single, binary,
     * merger, tde, galaxy, three-body, quasar); the evidence-dir long names
     * are accepted as aliases. */
    static const struct { const char *name; const char *const *set; int n; } table[] = {
        {"single", SET_SINGLE, SET_SINGLE_N},
        {"galaxy", SET_GALAXY, SET_GALAXY_N},
        {"galaxy-zoom", SET_GALAXY, SET_GALAXY_N},
        {"tde", SET_TDE, SET_TDE_N},
        {"tidal-disruption", SET_TDE, SET_TDE_N},
        {"binary", SET_ORBITAL, SET_ORBITAL_N},
        {"merger", SET_ORBITAL, SET_ORBITAL_N},
        {"three-body", SET_ORBITAL, SET_ORBITAL_N},
        {"quasar", SET_NONE, 0},
        {"wormhole", SET_NONE, 0},
    };
    for (size_t i = 0; i < sizeof table / sizeof *table; i++)
        if (scene && !strcmp(scene, table[i].name)) {
            if (count) *count = table[i].n;
            return table[i].set;
        }
    if (count) *count = -1; /* unknown scene: the caller keeps everything uniform */
    return NULL;
}

int bhsp_dynamic_common(const char *name) {
    return csv_has(COMMON, (int)(sizeof COMMON / sizeof *COMMON), name);
}

static uint64_t bhsp_fnv(uint64_t h, const void *d, size_t n) {
    const unsigned char *b = (const unsigned char *)d;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}
static uint64_t bhsp_fnv_str(uint64_t h, const char *s) {
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
    return h;
}

/* ---- the variant cache hash ----------------------------------------------- */

uint64_t bhsp_hash(const BhspTable *vals, const char *extra) {
    uint64_t h = 1469598103934665603ull;
    if (vals)
        for (size_t k = 0; k < vals->n; k++) {
            const BhspValue *v = &vals->v[k];
            h = bhsp_fnv_str(h, v->name);
            uint8_t kind = (uint8_t)v->kind;
            h = bhsp_fnv(h, &kind, 1);
            uint8_t n = (uint8_t)v->n;
            h = bhsp_fnv(h, &n, 1);
            for (int c = 0; c < v->n; c++) {
                uint32_t bits;
                memcpy(&bits, &v->f[c], 4);
                h = bhsp_fnv(h, &bits, 4);
            }
        }
    if (extra) h = bhsp_fnv_str(h, extra);
    return h;
}

/* ---- the rewrite --------------------------------------------------------- */

static int is_ident_char(int c) { return isalnum(c) || c == '_'; }

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return p;
}

static int read_ident(const char **p, char *out, size_t cap) {
    const char *s = *p;
    if (!is_ident_char((unsigned char)s[0])) return 0;
    size_t n = 0;
    while (is_ident_char((unsigned char)s[0]) && n + 1 < cap) out[n++] = *s++;
    out[n] = 0;
    *p = s;
    return n > 0;
}

static const char *skip_ws_len(const char *p, size_t n) {
    size_t i = 0;
    while (i < n && (p[i] == ' ' || p[i] == '\t' || p[i] == '\r')) i++;
    return p + i;
}

/* A declaration line starts with `uniform` followed by a non-identifier. */
static int decl_prefix(const char *line, const char **p) {
    const char *s = skip_ws(line);
    if (strncmp(s, "uniform", 7) != 0) return 0;
    s += 7;
    if (is_ident_char((unsigned char)*s)) return 0;
    *p = s;
    return 1;
}

static int type_is_bakeable(const char *ty) {
    static const char *const ok[] = {
        "float", "int", "bool", "uint",
        "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4",
        "uvec2", "uvec3", "uvec4", "bvec2", "bvec3", "bvec4", NULL
    };
    for (int i = 0; ok[i]; i++)
        if (!strcmp(ty, ok[i])) return 1;
    return 0;
}

static int type_components(const char *ty) {
    size_t n = strlen(ty);
    if (n >= 4 && !strncmp(ty, "vec", 3)) return ty[3] - '0';
    if (n >= 5 && !strncmp(ty, "ivec", 4)) return ty[4] - '0';
    if (n >= 5 && !strncmp(ty, "uvec", 4)) return ty[4] - '0';
    if (n >= 5 && !strncmp(ty, "bvec", 4)) return ty[4] - '0';
    return 1;
}

static int type_is_bool(const char *ty) {
    return !strcmp(ty, "bool") || !strncmp(ty, "bvec", 4);
}

void bhsp_rewrite_free(BhspRewrite *r) {
    if (!r) return;
    free(r->out);
    free(r->decls);
    memset(r, 0, sizeof *r);
}

typedef struct { char *p; size_t n, cap; int oom; } Buf;
static void buf_init(Buf *b) { memset(b, 0, sizeof *b); }
static int buf_add(Buf *b, const char *s, size_t n) {
    if (b->oom) return 0;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + n + 1) cap *= 2;
        char *p = realloc(b->p, cap);
        if (!p) { b->oom = 1; return 0; }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
    return 1;
}
static int buf_adds(Buf *b, const char *s) { return buf_add(b, s, strlen(s)); }

/* One declaration line. Returns 1 when the line was consumed (a const list
 * or a kept uniform line was emitted), 0 when it must be copied verbatim. */
static int rewrite_line(const char *l, const BhspTable *vals, const char *const *dyn, int dyn_count,
                        Buf *buf, BhspDecl *decls, int *n_decls) {
    const char *kw = NULL;
    if (!decl_prefix(l, &kw)) return 0;
    const char *s = skip_ws(kw);
    char pq[16] = "";
    /* Optional precision qualifier (highp/mediump/lowp) before the type. */
    if (!strncmp(s, "highp", 5) || !strncmp(s, "mediump", 7) || !strncmp(s, "lowp", 4)) {
        size_t plen = strcspn(s, " \t\r");
        const char *after = skip_ws(s + plen);
        /* The qualifier names the precision OF THE TYPE that follows: the
         * token after it must be a type keyword, not an identifier (a bare
         * name would be a different declaration). Peek without consuming. */
        char next[16];
        const char *q = after;
        size_t nn = 0;
        while (is_ident_char((unsigned char)q[nn]) && nn + 1 < sizeof next) { next[nn] = q[nn]; nn++; }
        next[nn] = 0;
        /* "highp float ..." qualifies the type; "highp u_spin ..." would be
         * a (different) precision-qualified name declaration: only take the
         * qualifier when the next token is a type keyword. */
        if (type_is_bakeable(next)) {
            if (plen < sizeof pq) { memcpy(pq, s, plen); pq[plen] = 0; s = after; }
        }
    }
    char ty[16] = "";
    if (!read_ident(&s, ty, sizeof ty)) return 0;
    if (!type_is_bakeable(ty)) return 0;
    /* Comma list of names; any `[` (array) rejects the whole line. */
    char names[8][64];
    int n_names = 0, truncated = 0, array = 0;
    for (;;) {
        s = skip_ws(s);
        char nm[64];
        if (!read_ident(&s, nm, sizeof nm)) return 0;
        const char *q = skip_ws(s);
        if (*q == '[') array = 1;
        if (n_names < 8) snprintf(names[n_names++], 64, "%s", nm);
        else truncated = 1;
        s = q;
        if (*s == ',') { s++; continue; }
        break;
    }
    s = skip_ws(s);
    if (*s != ';' || array || truncated) return 0;
    const char *tail = s + 1; /* everything after the ';' (comment, spaces) */

    /* Classify each name. */
    int keep[8], n_keep = 0;
    char cons[8][192];
    int n_cons = 0;
    int want[8];
    for (int i = 0; i < n_names; i++) want[i] = 0;
    for (int i = 0; i < n_names; i++) {
        int in_dyn = (dyn && csv_has(dyn, dyn_count, names[i])) || bhsp_dynamic_common(names[i]);
        const BhspValue *val = bhsp_table_find(vals, names[i]);
        want[i] = !in_dyn && val && val->n == type_components(ty);
        if (!want[i] && n_keep < 8) keep[n_keep++] = i;
    }
    for (int i = 0; i < n_names; i++) {
        if (!want[i]) continue;
        const BhspValue *val = bhsp_table_find(vals, names[i]);
        int isbool = type_is_bool(ty);
        /* int/uint are the integer scalars; every other bakeable type here
         * (float, vecN, bool, bvecN, ivecN, uvecN) formats float literals. */
        int isint = !strcmp(ty, "int") || !strcmp(ty, "uint") || !strncmp(ty, "ivec", 4) || !strncmp(ty, "uvec", 4);
        char lit[192];
        size_t at = 0;
        int ok = 1;
        lit[0] = 0;
        for (int c = 0; c < val->n && ok; c++) {
            char comp[32];
            if (isbool) snprintf(comp, sizeof comp, "%s", val->f[c] != 0.f ? "true" : "false");
            else if (isint) {
                int32_t iv = val->kind == BHSP_I32 ? val->i[c] : (int32_t)llround((double)val->f[c]);
                if (!bhsp_fmt_int(iv, comp)) ok = 0;
            } else {
                float fv = val->kind == BHSP_I32 ? (float)val->i[c] : val->f[c];
                if (!bhsp_fmt_float(fv, comp)) ok = 0;
            }
            if (!ok) break;
            int w = snprintf(lit + at, sizeof lit - at, "%s%s", at ? "," : "", comp);
            if (w <= 0 || (size_t)w >= sizeof lit - at) { ok = 0; break; }
            at += (size_t)w;
        }
        if (!ok) { if (n_keep < 8) keep[n_keep++] = i; continue; }
        /* Scalars (float, int, bool) take a bare literal; every vector form
         * is a constructor call, typed or not. */
        if (val->n == 1)
            snprintf(cons[n_cons], sizeof cons[n_cons], "const %s%s%s %s = %s;",
                     pq, *pq ? " " : "", ty, names[i], lit);
        else
            snprintf(cons[n_cons], sizeof cons[n_cons], "const %s%s%s %s = %s(%s);",
                     pq, *pq ? " " : "", ty, names[i], ty, lit);
        n_cons++;
    }
    /* Emit: kept uniform declaration first (when any), then the consts.
     * Every emitted line carries the indentation of the declaration line it
     * replaces, so the output stays column-aligned with the source. */
    size_t ind = (size_t)(skip_ws(l) - l);
    Buf line;
    buf_init(&line);
    if (n_keep) {
        if (ind) buf_add(&line, l, ind);
        buf_adds(&line, "uniform ");
        if (*pq) { buf_adds(&line, pq); buf_adds(&line, " "); }
        buf_adds(&line, ty);
        for (int i = 0; i < n_keep; i++) {
            buf_adds(&line, i ? ", " : " ");
            buf_adds(&line, names[keep[i]]);
        }
        buf_adds(&line, ";");
        buf_adds(&line, *tail ? tail : "");
        buf_adds(&line, "\n");
    }
    if (!buf_add(buf, line.p, line.n)) { free(line.p); return 0; }
    free(line.p);
    for (int i = 0; i < n_cons; i++) {
        if (ind && !buf_add(buf, l, ind)) return 0;
        if (!buf_adds(buf, cons[i]) || !buf_adds(buf, "\n")) return 0;
    }
    /* Record the declaration for tests and diagnostics. */
    if (*n_decls < BHSP_DECL_MAX) {
        BhspDecl *d = &decls[*n_decls];
        memset(d, 0, sizeof *d);
        d->line = 0; /* filled by the caller */
        snprintf(d->type, sizeof d->type, "%s", ty);
        snprintf(d->pq, sizeof d->pq, "%s", pq);
        d->is_array = array;
        d->has_sampler = 0;
        d->n_names = n_names;
        for (int i = 0; i < n_names; i++) snprintf(d->names[i], 64, "%s", names[i]);
        (*n_decls)++;
    }
    return 1;
}

int bhsp_rewrite(const char *src, const BhspTable *vals, const char *const *dyn,
                int dyn_count, BhspRewrite *out) {
    if (!src || !out) return 0;
    memset(out, 0, sizeof *out);
    Buf buf;
    buf_init(&buf);
    BhspDecl *decls = calloc(BHSP_DECL_MAX, sizeof *decls);
    if (!decls) { free(buf.p); return 0; }
    int n_decls = 0;
    const char *p = src;
    size_t line = 1;
    int fail = 0;
    for (;;) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char stackbuf[2048];
        int whole = len < sizeof stackbuf;
        char *l = whole ? stackbuf : malloc(len + 1);
        if (!l) { fail = 1; break; }
        memcpy(l, p, len);
        l[len] = 0;
        if (!rewrite_line(l, vals, dyn, dyn_count, &buf, decls, &n_decls)) {
            /* Verbatim copy. The copied text is the line content WITHOUT
             * the newline, so add one back (except after the last line,
             * which may have none). */
            if (!buf_add(&buf, l, len)) fail = 1;
            else if (nl) { if (!buf_adds(&buf, "\n")) fail = 1; }
        }
        if (n_decls) decls[n_decls - 1].line = (size_t)line;
        if (!whole) free(l);
        if (fail) break;
        line++;
        if (!nl) break;
        p = nl + 1;
    }
    if (fail) { free(decls); free(buf.p); return 0; }
    out->out = buf.p;
    out->out_len = buf.n;
    out->lines = (int)line;
    out->decls = decls;
    out->n_decls = n_decls;
    /* Tally the output: const lines and kept uniform lines. */
    for (const char *q = out->out; *q;) {
        const char *e = strchr(q, '\n');
        size_t n = e ? (size_t)(e - q) : strlen(q);
        const char *s = skip_ws_len(q, n);
        if ((size_t)(s - q) < n && !strncmp(s, "const ", 6)) out->baked++;
        else if ((size_t)(s - q) < n && !strncmp(s, "uniform ", 8)) out->kept++;
        if (!e) break;
        q = e + 1;
    }
    return 1;
}

/* ---- the drift learner ---------------------------------------------------- */

void bhsp_learner_init(BhspLearner *l, BhspTable *vals, const char *const *dyn, int dyn_count,
                      double (*clock)(void *ud), void *ud) {
    memset(l, 0, sizeof *l);
    bhsp_learner_retarget(l, vals, dyn, dyn_count);
    l->eps = BHSP_EPS_REL;
    l->eps_abs = 1e-5;
    l->last_recompile = -1.;
    l->clock = clock;
    l->ud = ud;
}

/* Re-point the learner at a new baked snapshot and dynamic set after a
 * (re)build. Borrowed pointers only; promotions and the rate limiter carry
 * over, and adopted storage is untouched. NULL-tolerant. */
void bhsp_learner_retarget(BhspLearner *l, BhspTable *vals, const char *const *dyn, int dyn_count) {
    if (!l) return;
    l->vals = vals;
    l->dyn = dyn;
    l->dyn_count = dyn_count;
}

/* Adopt an owned merged set as the dynamic set, freeing the previously
 * adopted one. Borrowed sets (init/retarget) are never freed. NULL names is
 * a no-op; a NULL learner is ignored. */
/* Adopt an owned merged set as the dynamic set, freeing the previously
 * adopted one. Borrowed sets (init/retarget) are never freed. NULL names is
 * a no-op; a NULL learner is ignored. */
void bhsp_learner_adopt(BhspLearner *l, char **names, int count) {
    if (!l || !names) return;
    bhsp_merged_free(l->owned_dyn, l->owned_count);
    l->owned_dyn = names;
    l->owned_count = count;
    l->dyn = (const char *const *)names;
    l->dyn_count = count;
}

void bhsp_learner_free(BhspLearner *l) {
    if (!l) return;
    bhsp_merged_free(l->owned_dyn, l->owned_count);
    l->owned_dyn = NULL;
    l->owned_count = 0;
    l->vals = NULL;
    l->dyn = NULL;
    l->dyn_count = 0;
}

/* The snapshot's stored components as doubles, in the kind's domain: F32
 * stores the float, I32/BOOL store the integer/boolean value. */
static double learner_old_component(const BhspValue *v, int c) {
    return v->kind == BHSP_F32 ? (double)v->f[c] : (double)v->i[c];
}

int bhsp_learner_dynamic(const BhspLearner *l, const char *name) {
    for (int i = 0; i < l->n_promoted; i++)
        if (!strcmp(l->promoted[i], name)) return 1;
    return 0;
}

int bhsp_learner_observe(BhspLearner *l, const char *name, BhspKind kind, const float *value,
                        int n, double now) {
    if (!l || !name || !value || n < 1 || n > 4) return 0;
    const BhspValue *old = bhsp_table_find(l->vals, name);
    if (!old || old->n != n) return 0;
    if ((l->dyn && csv_has(l->dyn, l->dyn_count, name)) || bhsp_dynamic_common(name) ||
        bhsp_learner_dynamic(l, name))
        return 0;
    /* Compare componentwise against the snapshot, in the kind's domain:
     * F32 values are floats, I32/BOOL values are the integer/boolean the
     * snapshot stored. */
    int moved = 0;
    for (int i = 0; i < n; i++) {
        double a = learner_old_component(old, i);
        double b = kind == BHSP_F32 ? (double)value[i]
                                   : (double)(kind == BHSP_BOOL ? (value[i] != 0.f)
                                                               : (int32_t)llround((double)value[i]));
        if (fabs(b - a) > l->eps_abs + l->eps * fabs(a)) { moved = 1; break; }
    }
    /* Under the epsilon: nothing to do. The snapshot stays at the baked value
     * on purpose, so a slow drift that adds up past the epsilon is promoted
     * instead of being tracked step by step. */
    if (!moved) return 0;
    if (l->n_promoted < BHSP_LEARN_MAX) snprintf(l->promoted[l->n_promoted++], 64, "%s", name);
    l->promoted_total++;
    l->rebuild_pending = 1;
    if (l->n_events < (int)(sizeof l->events / sizeof *l->events)) {
        snprintf(l->events[l->n_events].name, 64, "%s", name);
        l->events[l->n_events].t = now;
        l->n_events++;
    }
    /* Rate limit: at most one recompile attempt per 30 s, at most 3 per
     * scene run. Beyond that the promotion still stands (the uniform stays
     * dynamic for the rest of the run); only the recompile is skipped. */
    if (l->recompiles >= BH_SPEC_RECOMPILE_MAX) return 0;
    if (l->last_recompile >= 0. && now - l->last_recompile < BH_SPEC_RECOMPILE_MIN_S) return 0;
    l->recompiles++;
    l->last_recompile = now;
    l->rebuild_pending = 0;
    return 1;
}

int bhsp_learner_rebuild_due(BhspLearner *l, double now) {
    if (!l || !l->rebuild_pending) return 0;
    if (l->recompiles >= BH_SPEC_RECOMPILE_MAX) return 0;
    if (l->last_recompile >= 0. && now - l->last_recompile < BH_SPEC_RECOMPILE_MIN_S) return 0;
    l->recompiles++;
    l->last_recompile = now;
    l->rebuild_pending = 0;
    return 1;
}

char **bhsp_learner_merged(const BhspLearner *l, int *count) {
    if (!l) { if (count) *count = 0; return NULL; }
    int base = l->dyn ? l->dyn_count : 0;
    int total = base + l->n_promoted;
    char **out = calloc((size_t)(total > 0 ? total : 1), sizeof *out);
    if (!out) { if (count) *count = 0; return NULL; }
    int k = 0;
    for (int i = 0; i < base; i++) {
        out[k] = malloc(strlen(l->dyn[i]) + 1);
        if (!out[k]) { bhsp_merged_free(out, k); if (count) *count = 0; return NULL; }
        strcpy(out[k], l->dyn[i]);
        k++;
    }
    for (int i = 0; i < l->n_promoted; i++) {
        out[k] = malloc(strlen(l->promoted[i]) + 1);
        if (!out[k]) { bhsp_merged_free(out, k); if (count) *count = 0; return NULL; }
        strcpy(out[k], l->promoted[i]);
        k++;
    }
    if (count) *count = k;
    return out;
}

void bhsp_merged_free(char **names, int count) {
    if (!names) return;
    for (int i = 0; i < count; i++) free(names[i]);
    free(names);
}
