/* SPDX-License-Identifier: Apache-2.0 */
/* test_audio_neutral.c - the audio-off proof, per saver.
 *
 * Hard requirement of the savers change: with the layer off (the default), or
 * with audio-reactive on and audio-intensity 0, an opted-in saver must render
 * exactly what it rendered before the audio mapping existed. For the eight
 * savers this covers that claim at the two places the frame can move:
 *
 *   1. the CPU side, where a saver turns a bus signal into a uniform. Each
 *      audio factor has to come back as its documented neutral value (1.0 for
 *      every factor in the table) in both silent configurations. The layer is
 *      driven through its test clock so the bus is really running (virtual
 *      beat, no capture) and the factors are read exactly as the savers read
 *      them - through ncz_audio_map_value() with ncz_audio_layer_signals(),
 *      _intensity() and _on(). A full beat is simulated first, so this is not
 *      a trivially-silent engine: it proves the gate, not the stillness.
 *
 *   2. the shader side, where every audio term must be multiplied by the
 *      `u_ncz_audio_on` gate (or, for the in-house engines, fed a uniform the
 *      CPU side already neutralised). The sources are checked structurally:
 *      a shader that mentions an audio signal must gate on the flag, and the
 *      drivers must not touch the bus outside their mapping helper.
 *
 * Savers and where their factors live (docs/AUDIO-REACTIVITY.md):
 *   blackhole_gles3            src/gles3_blackhole.c      bh_audio_factors()
 *   fractasia_gles3            src/fractasia/gles3_fractasia.c
 *   xshadertoy_neonhorizon     vendor/xshadertoy/glsl/neonhorizon.glsl
 *   hyprsaver_{oscilloscope,digitalrain,aurora,plasma,kaleidoscope}
 *                              vendor/hyprsaver/shaders/<hack>.frag
 */
#define _GNU_SOURCE /* memmem */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ncz_audio_layer.h"
#include "ncz_audio_map.h"
#include "ncz_options.h"

static int fails;
#define CHECK(c, ...)                                                          \
    do {                                                                       \
        if (!(c)) {                                                            \
            fails++;                                                           \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
        }                                                                      \
    } while (0)

/* The source tree, so the structural checks read the files the build reads. */
static const char *SRC_ROOT;

static char *slurp(const char *rel) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", SRC_ROOT, rel);
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "FAIL: cannot open %s\n", path);
        fails++;
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        fails++;
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    return buf;
}

/* ------------------------------------------------------------------ */
/* 1. The CPU side: every factor is the documented neutral value.      */
/* ------------------------------------------------------------------ */

#define NEUTRAL 1.0f
#define EPS 0.0f /* exact: the map returns m->neutral itself, no arithmetic */

/* One row per mapped factor of the eight savers. The bounds mirror
 * ncz_audio_maps[] and the table in docs/AUDIO-REACTIVITY.md. */
typedef struct {
    const char *saver;
    ncz_audio_map_id id;
    float hi;
} factor_def;

static const factor_def factors[] = {
    {"blackhole_gles3", NCZ_AMAP_BH_EXPOSURE, 1.45f},
    {"blackhole_gles3", NCZ_AMAP_BH_JET, 1.60f},
    {"fractasia_gles3", NCZ_AMAP_FRACT_EXPOSURE, 1.35f},
    {"fractasia_gles3", NCZ_AMAP_FRACT_SPEED, 1.25f},
    {"xshadertoy_neonhorizon_gles3", NCZ_AMAP_NEON_PULSE, 1.45f},
    {"xshadertoy_neonhorizon_gles3", NCZ_AMAP_NEON_ZOOM, 1.12f},
    {"hyprsaver_oscilloscope_gles3", NCZ_AMAP_OSC_AMP, 1.60f},
    {"hyprsaver_digitalrain_gles3", NCZ_AMAP_RAIN_SPEED, 1.80f},
    {"hyprsaver_digitalrain_gles3", NCZ_AMAP_RAIN_BRIGHT, 1.50f},
    {"hyprsaver_aurora_gles3", NCZ_AMAP_AURORA_BAND, 1.50f},
    {"hyprsaver_plasma_gles3", NCZ_AMAP_PLASMA_BRIGHT, 1.45f},
    {"hyprsaver_kaleidoscope_gles3", NCZ_AMAP_KALEIDO_WARP, 1.40f},
};

static double fake_clock_now = 1000.0;
static int g_last_live;
static double fake_clock(void) { return fake_clock_now; }

static void silence_end(FILE *keep) {
    if (stderr && stderr != keep) fclose(stderr);
    stderr = keep;
}

/* The two audio options exactly as the harness declares them (the harness
 * table is private; test_audio_layer.c pins this duplicate against the schema
 * and the launcher). */
static const ncz_opt_def AUDIO_DEFS[] = {
    {"audio-reactive", NCZ_OPT_ENUM, "off", 0, 0, "off,system,mic", "", "NCZ_AUDIO_REACTIVE",
     "Audio reactivity", "Source for the shared audio/beat layer.", "Audio"},
    {"audio-intensity", NCZ_OPT_FLOAT, "0.5", 0, 1, "", "", "NCZ_AUDIO_INTENSITY",
     "Audio intensity", "Depth of every audio-reactive mapping.", "Audio"},
};
#define AUDIO_N (sizeof AUDIO_DEFS / sizeof AUDIO_DEFS[0])

/* Run the layer in the given configuration and return the factor for id.
 * `mode` is the audio-reactive value; `intensity` the global depth. The layer
 * is configured opted in (all eight savers define the hook) and driven a full
 * second at 60 Hz, so a reacting configuration has a beat running. */
static float factor_under(const char *mode, float intensity, ncz_audio_map_id id) {
    ncz_audio_layer_shutdown();
    fake_clock_now = 1000.0;

    ncz_opts o;
    ncz_opts_init(&o, AUDIO_DEFS, AUDIO_N);
    /* The option sources are the config/env that happen to surround the test;
     * the value under test is written directly so nothing leaks in. */
    snprintf(o.val[0], NCZ_OPT_VALMAX, "%s", mode);
    o.set[0] = 1;
    snprintf(o.val[1], NCZ_OPT_VALMAX, "%g", (double)intensity);
    o.set[1] = 1;

    FILE *keep = stderr;
    fflush(stderr);
    stderr = fopen("/dev/null", "w");
    if (!stderr) stderr = keep;
    ncz_audio_layer_configure_optin(&o, 1);
    ncz_audio_layer_set_test_clock(fake_clock);
    silence_end(keep);

    /* Drive a full second of the engine at 60 Hz so the bus is not merely
     * freshly created: the virtual beat has advanced and every band signal
     * has had a chance to move. */
    keep = stderr;
    fflush(stderr);
    stderr = fopen("/dev/null", "w");
    if (!stderr) stderr = keep;
    for (int i = 0; i < 60; i++) {
        fake_clock_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    silence_end(keep);

    const NczAudioSignals *s = ncz_audio_layer_signals();
    int live = ncz_audio_layer_on();
    float v = ncz_audio_map_value(id, s, ncz_audio_layer_intensity(), live);
    g_last_live = live;
    ncz_audio_layer_set_test_clock(NULL);
    ncz_opts_free(&o);
    return v;
}

static void test_neutral_factors(void) {
    for (size_t i = 0; i < sizeof factors / sizeof factors[0]; i++) {
        const factor_def *f = &factors[i];
        const char *idname = ncz_audio_map_get(f->id)->id;
        /* off (the default): no engine at all. */
        float off = factor_under(NCZ_AUDIO_MODE_DEFAULT, 0.5f, f->id);
        CHECK(fabsf(off - NEUTRAL) <= EPS,
              "%s/%s: audio-reactive=off gave %g, want %g", f->saver, idname,
              (double)off, (double)NEUTRAL);
        CHECK(!g_last_live, "%s/%s: engine live with audio off",
              f->saver, idname);

        /* system + intensity 0: the engine may exist, the depth is 0, and the
         * documented contract is that this is identical to off. */
        float zero = factor_under("system", 0.0f, f->id);
        CHECK(fabsf(zero - NEUTRAL) <= EPS,
              "%s/%s: intensity 0 gave %g, want %g", f->saver, idname,
              (double)zero, (double)NEUTRAL);
        CHECK(fabsf(zero - off) <= EPS,
              "%s/%s: intensity 0 (%g) differs from off (%g)", f->saver,
              idname, (double)zero, (double)off);

        /* mic too: the source must not matter at depth 0. */
        float mic0 = factor_under("mic", 0.0f, f->id);
        CHECK(fabsf(mic0 - NEUTRAL) <= EPS,
              "%s/%s: mic + intensity 0 gave %g, want %g", f->saver, idname,
              (double)mic0, (double)NEUTRAL);

        /* The other direction, so the gate above is not passing by accident:
         * at full depth the same factor has to leave neutral. (Virtual beat,
         * so no capture device is needed.) */
        float hi = factor_under("system", 1.0f, f->id);
        CHECK(hi >= NEUTRAL && hi <= f->hi + 1e-5f,
              "%s/%s: full drive gave %g outside [%g, %g]", f->saver, idname,
              (double)hi, (double)NEUTRAL, (double)f->hi);
        CHECK(hi > NEUTRAL,
              "%s/%s: full drive gave the neutral value %g (gate looks dead)",
              f->saver, idname, (double)hi);
    }
    ncz_audio_layer_shutdown();
}

/* ------------------------------------------------------------------ */
/* 2. The shader side: every audio term is gated on u_ncz_audio_on.    */
/* ------------------------------------------------------------------ */

/* Count non-comment occurrences of `needle` in `src`. */
static int count_code(const char *src, const char *needle) {
    int n = 0;
    size_t L = strlen(needle);
    for (const char *p = strstr(src, needle); p; p = strstr(p + 1, needle)) {
        /* Walk back to the start of the line: a line whose code begins the
         * comment (or is entirely a comment) does not count. */
        const char *ls = p;
        while (ls > src && ls[-1] != '\n') ls--;
        const char *c = ls;
        while (c < p && (*c == ' ' || *c == '\t')) c++;
        if (c + 1 < p && c[0] == '/' && c[1] == '/') continue;
        n++;
    }
    (void)L;
    return n;
}

/* The vendored shaders each carry their own gate: a shader that reads any
 * component of u_ncz_audio or a sample of u_ncz_wave must also read
 * u_ncz_audio_on and mix the audio term in under it. That is what makes an
 * audio-off frame the pre-audio frame. */
static void check_gated_shader(const char *path) {
    char *s = slurp(path);
    if (!s) return;
    int uses_audio = count_code(s, "u_ncz_audio.") + count_code(s, "u_ncz_wave[") +
                     count_code(s, "u_ncz_audio_phase");
    int uses_on = count_code(s, "u_ncz_audio_on");
    int gated = strstr(s, "float(u_ncz_audio_on)") != NULL ||
                strstr(s, "float u_ncz_audio_on") != NULL;
    CHECK(uses_audio > 0, "%s: declares the bus but never applies a signal",
          path);
    CHECK(uses_on > 0 && gated, "%s: applies audio without reading the gate "
          "u_ncz_audio_on", path);
    /* The gate has to reach the arithmetic: the factors are multiplied by the
     * on factor (or mixed with it), never added regardless of it. */
    CHECK(strstr(s, "* aon") != NULL || strstr(s, "*aon") != NULL ||
              strstr(s, "aon)") != NULL,
          "%s: no audio term is multiplied by the on factor", path);
    /* The integrated phase (ncz_audio_layer.h, "Speed mappings advance a
     * phase") is a time offset: a shader that reads it must read it under the
     * same gate, so an audio-off frame adds exactly 0.0 to its time. */
    int phase_uses = count_code(s, "u_ncz_audio_phase");
    if (phase_uses > 0) {
        int phase_gated = 0;
        for (const char *q = strstr(s, "u_ncz_audio_phase"); q;
             q = strstr(q + 1, "u_ncz_audio_phase")) {
            const char *ls = q;
            while (ls > s && ls[-1] != '\n') ls--;
            const char *c = ls;
            while (c < q && (*c == ' ' || *c == '\t')) c++;
            if (c + 1 < q && c[0] == '/' && c[1] == '/') continue;
            const char *e = strchr(q, ';');
            size_t len = e ? (size_t)(e - ls) : strlen(ls);
            if (memmem(ls, len, "aon", 3)) { phase_gated++; continue; }
            CHECK(0, "%s: applies u_ncz_audio_phase without the on factor",
                  path);
        }
        CHECK(phase_gated > 0, "%s: reads u_ncz_audio_phase but never applies "
              "it under the gate", path);
    }
    free(s);
}

/* The in-house drivers do not read the bus in the shader at all: the fragment
 * shaders declare the names for the shared contract, while the driver maps the
 * signal and uploads an ordinary saver uniform (u_exposure, u_speed, ...) that
 * is neutral when the layer is off. So a driver must reach the bus only through
 * ncz_audio_map_value(): that is the one path the limiter and the intensity
 * gate sit on. */
static void check_driver_uses_map(const char *path) {
    char *s = slurp(path);
    if (!s) return;
    int direct = count_code(s, "ncz_audio_layer_signals()");
    int mapped = count_code(s, "ncz_audio_map_value(");
    CHECK(mapped > 0, "%s: maps no audio factor", path);
    CHECK(direct <= mapped,
          "%s: reads the bus (%d signals() calls) outside the mapping (%d)",
          path, direct, mapped);
    /* Nothing may reach the bus by another route. */
    CHECK(count_code(s, "ncz_audio_layer_waveform(") == 0,
          "%s: reads the waveform outside the layer", path);
    free(s);
}

/* An opted-in binary must define the hook, or the harness never creates a bus
 * for it and capture would be silently ignored. */
static void check_optin_hook(const char *path) {
    char *s = slurp(path);
    if (!s) return;
    CHECK(strstr(s, "int ncz_hack_audio_optin(void)") != NULL,
          "%s: does not define ncz_hack_audio_optin()", path);
    free(s);
}

static void test_shaders_gated(void) {
    /* Black Hole is not in this list on purpose: its shader never reads the
     * bus, the driver maps it onto u_exposure/u_jet_duty (checked below). */
    static const char *shaders[] = {
        "vendor/xshadertoy/glsl/neonhorizon.glsl",
        "vendor/hyprsaver/shaders/oscilloscope.frag",
        "vendor/hyprsaver/shaders/matrix.frag",
        "vendor/hyprsaver/shaders/aurora.frag",
        "vendor/hyprsaver/shaders/plasma.frag",
        "vendor/hyprsaver/shaders/kaleidoscope.frag",
    };
    for (size_t i = 0; i < sizeof shaders / sizeof shaders[0]; i++)
        check_gated_shader(shaders[i]);
}

static void test_drivers(void) {
    static const char *drivers[] = {
        "src/gles3_blackhole.c",
        "src/fractasia/gles3_fractasia.c",
    };
    for (size_t i = 0; i < sizeof drivers / sizeof drivers[0]; i++) {
        check_driver_uses_map(drivers[i]);
        check_optin_hook(drivers[i]);
    }
    /* The two families whose per-hack opt-in rides a -D define. */
    check_optin_hook("src/gles3_hyprsaver.c");
    check_optin_hook("src/gles3_xshadertoy.c");
}

/* fractasia's preamble is generated at build time from fractasia_data.c, so a
 * shader written against it needs the names declared there too. */
static void test_fractasia_preamble(void) {
    char *s = slurp("src/fractasia/fractasia_data.c");
    if (!s) return;
    CHECK(strstr(s, "u_ncz_audio_on") != NULL,
          "fractasia preamble does not declare u_ncz_audio_on");
    CHECK(strstr(s, "u_ncz_audio") != NULL,
          "fractasia preamble does not declare u_ncz_audio");
    free(s);
}

/* The shadertoy preamble is the same story for every hack in that family. */
static void test_xst_preamble(void) {
    char *s = slurp("src/xst_core.c");
    if (!s) return;
    CHECK(strstr(s, "u_ncz_audio_on") != NULL,
          "xst preamble does not declare u_ncz_audio_on");
    CHECK(strstr(s, "u_ncz_audio") != NULL,
          "xst preamble does not declare u_ncz_audio");
    free(s);
}

int main(int argc, char **argv) {
    SRC_ROOT = getenv("NCZ_SRC_ROOT");
    if (!SRC_ROOT || !*SRC_ROOT) {
        SRC_ROOT = (argc > 1) ? argv[1] : ".";
    }
    test_neutral_factors();
    test_shaders_gated();
    test_drivers();
    test_fractasia_preamble();
    test_xst_preamble();
    if (fails) {
        fprintf(stderr, "audio-neutral: %d failure(s)\n", fails);
        return 1;
    }
    printf("audio-neutral: all eight savers neutral with audio off and at "
           "intensity 0\n");
    return 0;
}
