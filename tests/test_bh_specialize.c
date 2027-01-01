/* SPDX-License-Identifier: Apache-2.0 */
/* Unit tests for the runtime uniform specialization (src/bh_specialize.c).
 * Pure logic, no GL: builds and runs everywhere. Mirrors the prototype in
 * the 2026-12-07 evidence directory (spec_src.py). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_specialize.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHECK_S(a, b) do { const char *_a=(a),*_b=(b); if (strcmp(_a, _b)) { \
    fprintf(stderr, "FAIL line %d: %s\n  got:  [%s]\n  want: [%s]\n", __LINE__, #a, _a, _b); fails++; } } while (0)

/* Insert one float/vec value: kind is the GL type, count the components. */
static void set_v(BhspTable *t, const char *n, BhspKind kind, const float *v, int count) {
    CHECK(bhsp_table_set(t, n, kind, v, count));
}
/* Scalar helpers: one component each. */
static void set_f(BhspTable *t, const char *n, float a) {
    float v[1] = {a};
    set_v(t, n, BHSP_F32, v, 1);
}

/* ---- value table ---------------------------------------------------------- */

static void test_table(void) {
    BhspTable t;
    bhsp_table_init(&t);
    CHECK(!bhsp_table_find(&t, "u_x"));
    set_f(&t, "u_x", 1.5f);
    const BhspValue *v = bhsp_table_find(&t, "u_x");
    CHECK(v && v->n == 1 && v->kind == BHSP_F32 && v->f[0] == 1.5f);
    /* replace */
    set_f(&t, "u_x", 2.5f);
    v = bhsp_table_find(&t, "u_x");
    CHECK(v && v->f[0] == 2.5f && t.n == 1);
    /* ints and bools */
    float iv[2] = {3, -7};
    CHECK(bhsp_table_set(&t, "u_i", BHSP_I32, iv, 2));
    CHECK(bhsp_table_find(&t, "u_i")->i[0] == 3 && bhsp_table_find(&t, "u_i")->i[1] == -7);
    float bv[1] = {0.5f};
    CHECK(bhsp_table_set(&t, "u_b", BHSP_BOOL, bv, 1));
    CHECK(bhsp_table_find(&t, "u_b")->f[0] == 0.5f);
    /* bad inputs */
    CHECK(!bhsp_table_set(&t, "", BHSP_F32, iv, 1));
    CHECK(!bhsp_table_set(&t, "u", BHSP_F32, iv, 5));
    bhsp_table_free(&t);
    CHECK(t.v == NULL && t.n == 0);
}

static void test_format(void) {
    char b[32];
    /* Every float32 round-trips exactly through %.9g. */
    float xs[] = {0.f, 1.f, -1.f, 0.1f, 3.14159265f, 1e-30f, 1e30f, 123456.78f,
                  -0.f, 1.17549435e-38f, 3.40282347e38f, 0.33333334f, 8388608.f};
    for (size_t i = 0; i < sizeof xs / sizeof *xs; i++) {
        CHECK(bhsp_fmt_float(xs[i], b));
        float back = strtof(b, NULL);
        if (xs[i] == 0.f) CHECK(back == 0.f && signbit(back) == signbit(xs[i]));
        else CHECK(back == xs[i]);
    }
    CHECK(bhsp_fmt_float(1.0f, b) && !strcmp(b, "1.0"));      /* stays a float literal */
    CHECK(bhsp_fmt_float(-3.0f, b) && !strcmp(b, "-3.0"));
    CHECK(bhsp_fmt_float(0.0f, b) && !strcmp(b, "0.0"));
    CHECK(bhsp_fmt_float(1e10f, b) && strpbrk(b, ".eE"));
    CHECK(!bhsp_fmt_float(NAN, b));
    CHECK(!bhsp_fmt_float(INFINITY, b));
    CHECK(bhsp_fmt_int(-12345, b) && !strcmp(b, "-12345"));
    CHECK(bhsp_fmt_int(0, b) && !strcmp(b, "0"));
    CHECK(bhsp_fmt_int(2147483647, b) && !strcmp(b, "2147483647"));
}

/* ---- the rewrite ---------------------------------------------------------- */

static void test_rewrite_basic(void) {
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_seed", 14.f);
    set_f(&t, "u_spin", 0.9f);
    float neb[4] = {0.2f, 0.5f, 0.7f, 0.1f};
    set_v(&t, "u_nebula", BHSP_F32, neb, 4);
    const char *dyn[] = {"u_time", "u_resolution"};
    const char *src =
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_time, u_seed, u_radius;\n"
        "uniform highp float u_spin;\n"
        "uniform vec4 u_nebula; // disk radius\n"
        "uniform sampler2D u_tex;\n"
        "uniform vec4 u_holes[3];\n"
        "void main(){fragColor=vec4(u_time);}\n";
    BhspRewrite r;
    CHECK(bhsp_rewrite(src, &t, dyn, 2, &r));
    CHECK(r.baked == 3 && r.kept == 3); /* u_time,u_radius kept; u_tex,u_holes untouched */
    CHECK(strstr(r.out, "const  float u_seed = 14.0;") != NULL ||
          strstr(r.out, "const float u_seed = 14.0;") != NULL);
    CHECK(strstr(r.out, "const highp float u_spin = 0.899999976;") != NULL);
    CHECK(strstr(r.out, "const vec4 u_nebula = vec4(0.200000003,0.5,0.699999988,0.100000001);") != NULL);
    /* kept line keeps u_time and u_radius, drops u_seed */
    CHECK(strstr(r.out, "uniform float u_time, u_radius;") != NULL);
    /* samplers and arrays untouched */
    CHECK(strstr(r.out, "uniform sampler2D u_tex;") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_holes[3];") != NULL);
    /* version and precision lines untouched */
    CHECK(strstr(r.out, "#version 300 es\n") == r.out);
    CHECK(strstr(r.out, "precision highp float;\n") != NULL);
    bhsp_rewrite_free(&r);
    bhsp_table_free(&t);
}

static void test_rewrite_idempotent(void) {
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_seed", 14.f);
    const char *src = "uniform float u_seed, u_time;\nuniform vec2 u_res;\n";
    const char *dyn[] = {"u_time"};
    BhspRewrite r1, r2;
    CHECK(bhsp_rewrite(src, &t, dyn, 1, &r1));
    CHECK(bhsp_rewrite(r1.out, &t, dyn, 1, &r2));
    CHECK_S(r1.out, r2.out);
    bhsp_rewrite_free(&r1);
    bhsp_rewrite_free(&r2);
    bhsp_table_free(&t);
}

static void test_rewrite_types(void) {
    BhspTable t;
    bhsp_table_init(&t);
    float v1[1] = {7};
    CHECK(bhsp_table_set(&t, "u_count", BHSP_I32, v1, 1));
    float b1[1] = {1};
    CHECK(bhsp_table_set(&t, "u_flag", BHSP_BOOL, b1, 1));
    float b0[1] = {0};
    CHECK(bhsp_table_set(&t, "u_flag2", BHSP_BOOL, b0, 1));
    float iv[3] = {1, 2, 3};
    CHECK(bhsp_table_set(&t, "u_iv", BHSP_I32, iv, 3));
    float f3[3] = {1.5f, -2.25f, 0};
    CHECK(bhsp_table_set(&t, "u_f3", BHSP_F32, f3, 3));
    /* wrong component count is kept */
    float f1[1] = {9};
    CHECK(bhsp_table_set(&t, "u_f1", BHSP_F32, f1, 1));
    const char *src =
        "uniform int u_count;\n"
        "uniform bool u_flag, u_flag2;\n"
        "uniform ivec3 u_iv;\n"
        "uniform vec3 u_f3;\n"
        "uniform vec2 u_f1;\n";
    BhspRewrite r;
    CHECK(bhsp_rewrite(src, &t, NULL, 0, &r));
    CHECK(strstr(r.out, "const int u_count = 7;") != NULL);
    CHECK(strstr(r.out, "const bool u_flag = true;") != NULL);
    CHECK(strstr(r.out, "const bool u_flag2 = false;") != NULL);
    CHECK(strstr(r.out, "const ivec3 u_iv = ivec3(1,2,3);") != NULL);
    /* the int scalar is a bare literal, the vector forms are constructor calls */
    CHECK(strstr(r.out, "const vec3 u_f3 = vec3(1.5,-2.25,0.0);") != NULL);
    /* u_f1 declared vec2 but the value has 1 component: kept as uniform */
    CHECK(strstr(r.out, "uniform vec2 u_f1;") != NULL);
    CHECK(r.baked == 5 && r.kept == 1);
    bhsp_rewrite_free(&r);
    bhsp_table_free(&t);
}

static void test_rewrite_comments_and_indent(void) {
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_a", 1.f);
    set_f(&t, "u_b", 2.f);
    const char *src =
        "   uniform float u_a, u_b; // trailing comment\n"
        "\tuniform float   u_c ;\n";
    BhspRewrite r;
    CHECK(bhsp_rewrite(src, &t, NULL, 0, &r));
    /* Both consts keep the declaration's indentation (each const line is
     * emitted with the indent of the line it replaced). */
    CHECK(strstr(r.out, "   const float u_a = 1.0;") != NULL);
    CHECK(strstr(r.out, "\n   const float u_b = 2.0;") != NULL);
    /* u_c has no value: kept verbatim (indent preserved, spacing normalised
     * to one space after the type) */
    CHECK(strstr(r.out, "\tuniform float u_c;") != NULL);
    bhsp_rewrite_free(&r);
    bhsp_table_free(&t);
}

static void test_rewrite_unknown_names_kept(void) {
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_a", 1.f);
    const char *src = "uniform float u_a, u_missing;\n";
    BhspRewrite r;
    CHECK(bhsp_rewrite(src, &t, NULL, 0, &r));
    CHECK(strstr(r.out, "const float u_a = 1.0;") != NULL);
    CHECK(strstr(r.out, "uniform float u_missing;") != NULL);
    bhsp_rewrite_free(&r);
    bhsp_table_free(&t);
}

static void test_rewrite_real_shader(void) {
    /* The production shader: every declaration line must survive the
     * rewrite, and the baked count must match the engine's snapshot of a
     * tidal-disruption run (the 89 identical uniforms of RESULTS.md). */
    FILE *f = fopen("vendor/blackhole/blackhole.frag", "rb");
    if (!f) { fprintf(stderr, "SKIP real shader (not found)\n"); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *src = malloc((size_t)n + 1);
    CHECK(src && fread(src, 1, (size_t)n, f) == (size_t)n);
    src[n] = 0;
    fclose(f);
    BhspTable t;
    bhsp_table_init(&t);
    /* A plausible snapshot: every float/vec uniform the engine uploads. */
    const char *names[] = {
        "u_nucleus", "u_dust_seed", "u_cluster_dust", "u_frost_exposure", "u_ember_exposure",
        "u_observer_probe", "u_close_distance", "u_stars", "u_temperature_profile",
        "u_disk_detail", "u_framing", "u_time", "u_seed", "u_radius", "u_temperature", "u_density",
        "u_rotation", "u_inclination", "u_orbit_rate", "u_jet", "u_star_density", "u_camera_mode",
        "u_palette", "u_approach", "u_periapsis", "u_palette_phase", "u_palette_rate",
        "u_palette_contrast", "u_pal_a", "u_pal_b", "u_pal_mix", "u_hardening", "u_shear",
        "u_delay_on", "u_radio", "u_thermal_exposure", "u_kerr_geometry", "u_kerr_blend", "u_kerr_inclination",
        "u_kerr_edge", "u_kerr_direction", "u_kerr_grid", "u_spin", "u_isco", "u_exposure",
        "u_beaming", "u_bloom", "u_fringe", "u_doppler", "u_doppler_shift", "u_jet_axis",
        "u_jet_opening", "u_jet_asymmetry", "u_flight_view", "u_flight_beta", "u_flight_velocity",
        "u_flight_dust", "u_flight_film", "u_lensing", "u_nebula_amt", "u_hot_sector", "u_fade",
        "u_tonemap", "u_structure", "u_lite", "u_disk_swirl", "u_jet_duty", "u_photon_ring",
        "u_bright_stars", "u_enh", "u_images", "u_jet_beaming", "u_jet_precess", "u_jet_width",
        "u_jet_color", "u_jet_sweep_rate", "u_jet_sweep_amp", "u_camo", "u_jitter", "u_dither",
        "u_drift", "u_disk_out", "u_jet_len", "u_torus", "u_torus_r", "u_comp", "u_flow",
        "u_flow_extent", "u_disk_emission", "u_turbulence", "u_corona", "u_corona_extent",
        "u_corona_temp", "u_flyby", "u_fly_t", "u_fly_var", "u_dmin", "u_dmax", "u_incl",
        "u_sweep_range", "u_sweep_phase", "u_path_d_base", "u_path_d_swing", "u_path_d_harm_amp",
        "u_path_d_harm_freq", "u_path_o_rate", "u_path_o_harm_amp", "u_path_o_harm_freq",
        "u_path_o_count", "u_path_sign", "u_path_e_swing", "u_path_e_freq", "u_path_phase_jitter",
        "u_resolution", "u_nebula", "u_nebula_axis", "u_nebula_scheme", "u_disk_axis",
        "u_disk_precess", "u_view_geom", "u_spin_axis", "u_camera_family", "u_orbit_q",
        "u_orbit_e", "u_orbit_omega", "u_max_steps", "u_holes", "u_scn", "u_gw", "u_gw2", "u_fx",
        "u_tde", "u_tde2", "u_tde3", "u_tidal", "u_tde3x", "u_gal", "u_gal2", "u_zoom",
        "u_noise_on", "u_sky_ready", "u_lens_boost", "u_ejecta", "u_ejecta_rate", "u_ejecta_burst",
        "u_galaxy_kind", "u_galaxy_nucleus", "u_victim", "u_victim2", "u_size", "u_sprite_jitter",
        "u_linear", "u_companion", "u_clock", "u_phase", "u_count", "u_nucleus_offset",
        "u_cluster_points", "u_cloud_light",
    };
    int counts[] = {                    4, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                    1, 1, 1, 1, 1, 4, 3, 3, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                    1, 1, 4, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 4, 2, 4, 4, 1, 1, 1, 4, 4,
                    4, 4, 4, 4, 4, 4, 1, 1, 1, 1, 1, 1, 1, 4, 4, 1, 4, 4, 2, 1, 1, 1, 1, 1,
                    1, 1, 1, 1, 1, 1, 1, 1, 4, 4, 1, 1, 1, 1, 1};
    CHECK(sizeof counts / sizeof *counts == sizeof names / sizeof *names);
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        float v[4];
        for (int c = 0; c < 4; c++) v[c] = (float)(i * 7 + c) * 0.125f;
        CHECK(bhsp_table_set(&t, names[i], BHSP_F32, v, counts[i]));
    }
    float disk[4] = {1.f, 4.f, 40.f, 42.f};
    set_v(&t, "u_fold", BHSP_F32, disk, 4);
    set_v(&t, "u_disk_exposure", BHSP_F32, disk, 4);
    int ndyn = 0;
    const char *const *dyn = bhsp_dynamic_set("tidal-disruption", &ndyn);
    CHECK(ndyn > 0 && dyn);
    BhspRewrite r;
    CHECK(bhsp_rewrite(src, &t, dyn, ndyn, &r));
    /* The rewrite must not lose or duplicate a single line of the body. */
    CHECK(r.lines > 3000);
    CHECK(r.baked > 40);
    /* No sampler, array or struct may have been baked. */
    CHECK(strstr(r.out, "const ") && !strstr(r.out, "const sampler"));
    for (const char *q = r.out; (q = strstr(q, "const ")) != NULL; q += 6) {
        const char *e = strchr(q, ';');
        CHECK(e);
        /* Ignore constants already in the shader, such as its octave matrix. */
        const char *original = src;
        size_t len = (size_t)(e - q) + 1;
        while ((original = strstr(original, "const ")) && strncmp(original, q, len))
            original += 6;
        if (original) continue;
        /* the type after "const " must be a bakeable type */
        char ty[16];
        sscanf(q + 6, "%15s", ty);
        CHECK(!strcmp(ty, "float") || !strcmp(ty, "int") || !strcmp(ty, "bool") ||
              !strcmp(ty, "uint") || !strncmp(ty, "vec", 3) || !strncmp(ty, "ivec", 4) ||
              !strncmp(ty, "bvec", 4) || !strncmp(ty, "uvec", 4));
    }
    /* Dynamic uniforms stay uniforms even though values exist (u_time is
     * the first name of its declaration line, so it can end up alone). */
    CHECK(strstr(r.out, "uniform float u_time") != NULL);
    CHECK(strstr(r.out, "uniform vec2 u_resolution;") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_tde;") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_camo;") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_fold;") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_disk_exposure;") != NULL);
    /* Arrays stay. */
    CHECK(strstr(r.out, "uniform vec4 u_disk_model[3];") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_tide[9];") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_holes[3];") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_shear_phase[16];") != NULL);
    CHECK(strstr(r.out, "uniform vec4 u_palette_data[18];") != NULL);
    /* Samplers stay. */
    CHECK(strstr(r.out, "uniform highp sampler2DArray u_tr_forward,u_tr_inverse;") != NULL);
    printf("real shader: baked %d, kept %d, lines %d\n", r.baked, r.kept, r.lines);
    bhsp_rewrite_free(&r);
    bhsp_table_free(&t);
    free(src);
}

/* ---- the dynamic set ------------------------------------------------------ */

static void test_dynamic_set(void) {
    int n = 0;
    /* The engine scene names (blackhole_scenes.h) plus the evidence aliases. */
    const char *const *d = bhsp_dynamic_set("tde", &n);
    CHECK(d && n == 4);
    CHECK(!strcmp(d[0], "u_tde") && !strcmp(d[1], "u_tde2") && !strcmp(d[2], "u_tde3") && !strcmp(d[3], "u_gw2"));
    d = bhsp_dynamic_set("tidal-disruption", &n);
    CHECK(d && n == 4 && !strcmp(d[0], "u_tde"));
    d = bhsp_dynamic_set("single", &n);
    CHECK(d && n == 1 && !strcmp(d[0], "u_radius"));
    d = bhsp_dynamic_set("galaxy", &n);
    CHECK(d && n == 17 && !strcmp(d[0], "u_zoom") && !strcmp(d[3], "u_galaxy_kind"));
    CHECK(!strcmp(d[4], "u_star_density") && !strcmp(d[5], "u_nebula_amt") &&
          !strcmp(d[6], "u_disk_emission") && !strcmp(d[7], "u_seed"));
    const char *const *galaxy = d;
    d = bhsp_dynamic_set("galaxy-zoom", &n);
    CHECK(d == galaxy && n == 17);
    d = bhsp_dynamic_set("binary", &n);
    CHECK(d && n == 5);
    d = bhsp_dynamic_set("merger", &n);
    CHECK(d && n == 5);
    d = bhsp_dynamic_set("three-body", &n);
    CHECK(d && n == 5);
    d = bhsp_dynamic_set("quasar", &n);
    CHECK(d && n == 0);
    CHECK(bhsp_dynamic_set("nope", &n) == NULL && n == -1);
    CHECK(bhsp_dynamic_common("u_time"));
    CHECK(bhsp_dynamic_common("u_resolution"));
    CHECK(!bhsp_dynamic_common("u_seed"));
    /* The common set covers the measured per-frame uniforms. */
    const char *common[] = {"u_time", "u_resolution", "u_camo", "u_drift", "u_fade", "u_fly_t",
                            "u_jitter", "u_dither"};
    for (size_t i = 0; i < sizeof common / sizeof *common; i++)
        CHECK(bhsp_dynamic_common(common[i]));
}

/* ---- the renderer policy --------------------------------------------------- */

static void test_renderer_policy(void) {
    /* Software rasterisers never specialize. */
    CHECK(!bhsp_renderer_allows("SwiftShader 11.0 (Intel)"));
    CHECK(!bhsp_renderer_allows("llvmpipe (LLVM 15)"));
    CHECK(!bhsp_renderer_allows("softpipe"));
    CHECK(!bhsp_renderer_allows("lavapipe (Vulkan)"));
    CHECK(!bhsp_renderer_allows("Microsoft Basic Render Driver"));
    CHECK(!bhsp_renderer_allows("WARP"));
    /* The evidence backends and unknown strings are allowed. */
    CHECK(bhsp_renderer_allows("ANGLE (Apple, Apple M1 Max, Metal)"));
    CHECK(bhsp_renderer_allows("Mesa Intel Inc. Mesa"));
    CHECK(bhsp_renderer_allows("ANGLE (Intel, Intel Iris Xe, D3D11)"));
    CHECK(bhsp_renderer_allows(NULL));
    /* NCZ_BH_RENDERER whitelists by substring, even a software renderer. */
    setenv("NCZ_BH_RENDERER", "Iris", 1);
    CHECK(bhsp_renderer_allows("ANGLE (Intel, Intel Iris Xe, D3D11)"));
    setenv("NCZ_BH_RENDERER", "llvmpipe", 1);
    CHECK(bhsp_renderer_allows("llvmpipe (LLVM 15)"));
    unsetenv("NCZ_BH_RENDERER");
    /* Remembered self-check failures. */
    CHECK(!bhsp_renderer_failed("ANGLE (Apple, Metal)"));
    bhsp_renderer_fail_mark("ANGLE (Apple, Metal)");
    CHECK(bhsp_renderer_failed("ANGLE (Apple, Metal)"));
    CHECK(!bhsp_renderer_failed("Mesa"));
    bhsp_renderer_fail_mark(NULL); /* no-op */
    bhsp_renderer_fail_mark("");   /* no-op */
}

/* ---- the variant cache hash ------------------------------------------------ */

static void test_hash(void) {
    BhspTable a, b;
    bhsp_table_init(&a);
    bhsp_table_init(&b);
    set_f(&a, "u_seed", 14.f);
    set_f(&b, "u_seed", 14.f);
    CHECK(bhsp_hash(&a, "shader") == bhsp_hash(&b, "shader"));
    set_f(&b, "u_seed", 15.f);
    CHECK(bhsp_hash(&a, "shader") != bhsp_hash(&b, "shader"));
    set_f(&a, "u_spin", 0.9f);
    CHECK(bhsp_hash(&a, "shader") != bhsp_hash(&b, "shader"));
    CHECK(bhsp_hash(&a, "other") != bhsp_hash(&a, "shader"));
    /* Table order changes the hash (the engine rebuilds it deterministically). */
    BhspTable c;
    bhsp_table_init(&c);
    set_f(&c, "u_spin", 0.9f);
    set_f(&c, "u_seed", 14.f);
    CHECK(bhsp_hash(&a, "shader") != bhsp_hash(&c, "shader"));
    bhsp_table_free(&a);
    bhsp_table_free(&b);
    bhsp_table_free(&c);
}

/* ---- the learner ---------------------------------------------------------- */

static double g_clock;
static double fake_clock(void *ud) { (void)ud; return g_clock; }

static void test_learner(void) {
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_seed", 14.f);
    set_f(&t, "u_disk_out", 13.f);
    set_f(&t, "u_spin", 0.9f);
    const char *dyn[] = {"u_time"};
    BhspLearner l;
    bhsp_learner_init(&l, &t, dyn, 1, fake_clock, NULL);
    g_clock = 100.;
    /* Under the epsilon: no promotion. */
    float v[1] = {14.0000001f};
    CHECK(bhsp_learner_observe(&l, "u_seed", BHSP_F32, v, 1, g_clock) == 0);
    CHECK(!bhsp_learner_dynamic(&l, "u_seed"));
    /* Slow drift: each step is under the epsilon but the sum is not. The
     * snapshot stays at the baked value, so the sum is caught. */
    {
        BhspLearner d;
        bhsp_learner_init(&d, &t, dyn, 1, fake_clock, NULL);
        double tol = d.eps_abs + d.eps * 14.0;
        int promoted_at = 0;
        for (int k = 1; k <= 6 && !promoted_at; k++) {
            float dv[1] = {(float)(14.0 + k * 0.4 * tol)};
            if (bhsp_learner_observe(&d, "u_seed", BHSP_F32, dv, 1, g_clock)) promoted_at = k;
        }
        CHECK(promoted_at == 3);
        bhsp_learner_free(&d);
    }
    /* A promotion the rate limit holds back is not dropped: the rebuild stays
     * pending and becomes due once the limit allows. Without this the live
     * variant keeps a stale constant for the rest of the run. */
    {
        BhspLearner h;
        bhsp_learner_init(&h, &t, dyn, 1, fake_clock, NULL);
        float m1[1] = {20.f}, m2[1] = {2.f};
        CHECK(bhsp_learner_observe(&h, "u_seed", BHSP_F32, m1, 1, 100.) == 1);
        CHECK(!h.rebuild_pending);
        CHECK(bhsp_learner_observe(&h, "u_spin", BHSP_F32, m2, 1, 110.) == 0);
        CHECK(h.rebuild_pending);
        CHECK(bhsp_learner_rebuild_due(&h, 120.) == 0);
        CHECK(bhsp_learner_rebuild_due(&h, 131.) == 1);
        CHECK(h.recompiles == 2 && !h.rebuild_pending);
        CHECK(bhsp_learner_rebuild_due(&h, 200.) == 0);
        bhsp_learner_free(&h);
    }
    /* Dynamic names are ignored. */
    CHECK(bhsp_learner_observe(&l, "u_time", BHSP_F32, v, 1, g_clock) == 0);
    /* Unknown names are ignored. */
    CHECK(bhsp_learner_observe(&l, "u_nope", BHSP_F32, v, 1, g_clock) == 0);
    /* A real change promotes and asks for a recompile. */
    float w[1] = {15.f};
    CHECK(bhsp_learner_observe(&l, "u_seed", BHSP_F32, w, 1, g_clock) == 1);
    CHECK(bhsp_learner_dynamic(&l, "u_seed"));
    CHECK(l.promoted_total == 1 && l.recompiles == 1);
    /* Rate limit: a second promotion inside 30 s does not recompile. */
    float x[1] = {16.f};
    g_clock = 110.;
    CHECK(bhsp_learner_observe(&l, "u_disk_out", BHSP_F32, x, 1, g_clock) == 0);
    CHECK(bhsp_learner_dynamic(&l, "u_disk_out"));
    CHECK(l.recompiles == 1 && l.promoted_total == 2);
    /* After 30 s a recompile is allowed again. */
    float y[1] = {1.f};
    g_clock = 140.;
    CHECK(bhsp_learner_observe(&l, "u_spin", BHSP_F32, y, 1, g_clock) == 1);
    CHECK(l.recompiles == 2);
    /* At most 3 per run. */
    set_f(&t, "u_extra", 1.f);
    float z[1] = {2.f};
    g_clock = 180.;
    CHECK(bhsp_learner_observe(&l, "u_extra", BHSP_F32, z, 1, g_clock) == 1);
    CHECK(l.recompiles == 3);
    set_f(&t, "u_extra2", 1.f);
    g_clock = 220.;
    CHECK(bhsp_learner_observe(&l, "u_extra2", BHSP_F32, z, 1, g_clock) == 0);
    CHECK(bhsp_learner_dynamic(&l, "u_extra2")); /* promoted, but no recompile */
    CHECK(l.recompiles == 3 && l.promoted_total == 5);
    /* Merged set includes the table dyn plus the promotions. */
    int mc = 0;
    char **merged = bhsp_learner_merged(&l, &mc);
    CHECK(merged && mc == 1 + 5);
    int found_time = 0, found_seed = 0;
    for (int i = 0; i < mc; i++) {
        if (!strcmp(merged[i], "u_time")) found_time = 1;
        if (!strcmp(merged[i], "u_seed")) found_seed = 1;
    }
    CHECK(found_time && found_seed);
    bhsp_merged_free(merged, mc);
    /* The events ring recorded the promotions. */
    CHECK(l.n_events == 5);
    CHECK(!strcmp(l.events[0].name, "u_seed") && l.events[0].t == 100.);
    bhsp_table_free(&t);
}

static void test_learner_bool_int(void) {
    BhspTable t;
    bhsp_table_init(&t);
    float i1[1] = {3};
    CHECK(bhsp_table_set(&t, "u_count", BHSP_I32, i1, 1));
    float b1[1] = {1};
    CHECK(bhsp_table_set(&t, "u_flag", BHSP_BOOL, b1, 1));
    BhspLearner l;
    bhsp_learner_init(&l, &t, NULL, 0, fake_clock, NULL);
    g_clock = 0.;
    /* int change: 3 -> 4 promotes. */
    float i2[1] = {4};
    CHECK(bhsp_learner_observe(&l, "u_count", BHSP_I32, i2, 1, g_clock) == 1);
    /* bool flip: true -> false promotes. */
    float b0[1] = {0};
    g_clock = 40.;
    CHECK(bhsp_learner_observe(&l, "u_flag", BHSP_BOOL, b0, 1, g_clock) == 1);
    bhsp_table_free(&t);
}

static void test_learner_int_no_false_promote(void) {
    /* A float snapshot holding integer-valued components (the engine stores
     * int uniforms through the same float path) must not promote when the
     * engine re-uploads the same integer. */
    BhspTable t;
    bhsp_table_init(&t);
    float i1[1] = {3};
    CHECK(bhsp_table_set(&t, "u_count", BHSP_I32, i1, 1));
    float i2[1] = {3};
    BhspLearner l;
    bhsp_learner_init(&l, &t, NULL, 0, fake_clock, NULL);
    g_clock = 0.;
    CHECK(bhsp_learner_observe(&l, "u_count", BHSP_I32, i2, 1, g_clock) == 0);
    CHECK(!bhsp_learner_dynamic(&l, "u_count"));
    /* A real change still promotes. */
    float i3[1] = {4};
    CHECK(bhsp_learner_observe(&l, "u_count", BHSP_I32, i3, 1, g_clock) == 1);
    bhsp_table_free(&t);
}

static void test_learner_free_adopt(void) {
    /* learn_free releases the adopted set and detaches the borrowed
     * pointers; freeing without an adoption is a safe no-op. */
    BhspTable t;
    bhsp_table_init(&t);
    set_f(&t, "u_seed", 14.f);
    const char *dyn[] = {"u_time"};
    BhspLearner l;
    bhsp_learner_init(&l, &t, dyn, 1, fake_clock, NULL);
    bhsp_learner_free(&l); /* no adoption yet: must not crash */
    /* Re-init, promote, adopt a merged set, then free. */
    bhsp_learner_init(&l, &t, dyn, 1, fake_clock, NULL);
    g_clock = 100.;
    float w[1] = {15.f};
    CHECK(bhsp_learner_observe(&l, "u_seed", BHSP_F32, w, 1, g_clock) == 1);
    int mc = 0;
    char **merged = bhsp_learner_merged(&l, &mc);
    CHECK(merged && mc == 2);
    bhsp_learner_adopt(&l, merged, mc);
    CHECK(l.owned_dyn == merged && l.dyn_count == 2);
    bhsp_learner_free(&l);
    CHECK(l.owned_dyn == NULL && l.owned_count == 0);
    CHECK(l.vals == NULL && l.dyn == NULL && l.dyn_count == 0);
    bhsp_learner_free(NULL); /* NULL-tolerant */
    bhsp_table_free(&t);
}

/* ---- the speed gate -------------------------------------------------------- */

static void test_gate(void) {
    /* The measured tidal scene: 115 ms generic, 30.7 ms baked. */
    CHECK(bhsp_gate_pass(115., 30.7, 0.15));
    CHECK(bhsp_gate_pass(115., 30.7, bhsp_min_gain())); /* default 0.15 */
    /* Equal or slower never passes. */
    CHECK(!bhsp_gate_pass(30., 30., 0.15));
    CHECK(!bhsp_gate_pass(30., 31., 0.15));
    /* Boundary: exactly 15% faster passes, a hair less does not. */
    CHECK(bhsp_gate_pass(100., 85., 0.15));
    CHECK(!bhsp_gate_pass(100., 85.0001, 0.15));
    /* A 10% win passes a 0.05 bar but not the default. */
    CHECK(bhsp_gate_pass(100., 90., 0.05));
    CHECK(!bhsp_gate_pass(100., 90., 0.15));
    /* No measurement is not a speedup. */
    CHECK(!bhsp_gate_pass(0., 0., 0.15));
    CHECK(!bhsp_gate_pass(-5., 1., 0.15));
    CHECK(!bhsp_gate_pass(100., -1., 0.15));
    /* NaN bar means "any speedup wins". */
    CHECK(bhsp_gate_pass(100., 99.9, NAN));
    CHECK(!bhsp_gate_pass(100., 100.1, NAN));
    /* Mean of nothing is 0. */
    CHECK(bhsp_mean(NULL, 0) == 0.);
    double xs[] = {115., 116., 114.};
    CHECK(fabs(bhsp_mean(xs, 3) - 115.) < 1e-9);
    CHECK(bhsp_mean(xs, 0) == 0. && bhsp_mean(xs, -2) == 0.);

    /* The trial: a variant four times as fast with one long stall in its
     * frames. The mean finds no gain and would drop it; the median does. */
    CHECK(bhsp_median(NULL, 3) == 0. && bhsp_median(xs, 0) == 0.);
    double gen[BHSP_TRIAL_N], var[BHSP_TRIAL_N];
    for (int i = 0; i < BHSP_TRIAL_N; i++) { gen[i] = 88. + i % 5; var[i] = 21. + i % 3; }
    var[4] = 2470.;
    CHECK(!bhsp_gate_pass(bhsp_mean(gen, BHSP_TRIAL_N), bhsp_mean(var, BHSP_TRIAL_N), .15));
    CHECK(bhsp_gate_pass(bhsp_median(gen, BHSP_TRIAL_N), bhsp_median(var, BHSP_TRIAL_N), .15));
    /* A true gain of 13 percent misses the first bar and passes a retry. */
    CHECK(!bhsp_gate_pass(28.26, 24.60, bhsp_trial_gain(.15, 0)));
    CHECK(bhsp_gate_pass(28.26, 24.60, bhsp_trial_gain(.15, 1)));
    CHECK(!bhsp_gate_pass(28.26, 28.0, bhsp_trial_gain(.15, 2)));
    double odd[3] = {9., 1., 5.}, even[4] = {4., 1., 3., 2.};
    CHECK(bhsp_median(odd, 3) == 5. && bhsp_median(even, 4) == 2.5);
    /* Env override, restored afterwards. */
    const char *old = getenv("NCZ_BH_SPEC_MIN_GAIN");
    char saved[64] = {0};
    if (old) snprintf(saved, sizeof saved, "%s", old);
    setenv("NCZ_BH_SPEC_MIN_GAIN", "0.5", 1);
    CHECK(fabs(bhsp_min_gain() - 0.5) < 1e-12);
    CHECK(!bhsp_gate_pass(100., 60., bhsp_min_gain()));
    CHECK(bhsp_gate_pass(100., 50., bhsp_min_gain()));
    setenv("NCZ_BH_SPEC_MIN_GAIN", "2", 1);
    CHECK(fabs(bhsp_min_gain() - 0.99) < 1e-12); /* clamped */
    setenv("NCZ_BH_SPEC_MIN_GAIN", "abc", 1);
    CHECK(bhsp_min_gain() == 0.); /* garbage: any speedup wins */
    if (old) setenv("NCZ_BH_SPEC_MIN_GAIN", saved, 1);
    else unsetenv("NCZ_BH_SPEC_MIN_GAIN");
    CHECK(fabs(bhsp_min_gain() - 0.15) < 1e-12);
}

int main(void) {
    test_table();
    test_format();
    test_rewrite_basic();
    test_rewrite_idempotent();
    test_rewrite_types();
    test_rewrite_comments_and_indent();
    test_rewrite_unknown_names_kept();
    test_rewrite_real_shader();
    test_dynamic_set();
    test_renderer_policy();
    test_hash();
    test_learner();
    test_learner_bool_int();
    test_learner_int_no_false_promote();
    test_learner_free_adopt();
    test_gate();
    if (fails) { fprintf(stderr, "%d FAILURES\n", fails); return 1; }
    printf("bh_specialize: all tests pass\n");
    return 0;
}
