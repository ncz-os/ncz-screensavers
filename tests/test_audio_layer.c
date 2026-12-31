/* SPDX-License-Identifier: Apache-2.0 */
/* The shared audio layer: no-audio fallback, quiet degradation and the
 * agreement of every place the global options are declared
 * (docs/AUDIO-REACTIVITY.md).
 *
 *   1. audio-reactive=off (the default) creates no engine and no capture, the
 *      per-frame tick does nothing, every mapping is exactly its neutral and
 *      the uniform snapshot is all zero: an audio-off run uploads nothing that
 *      could change the frame;
 *   2. intensity 0 is identical to off, whatever the source says;
 *   3. audio-reactive=system with capture unavailable (this build has no
 *      capture, or the host has no PipeWire) falls back quietly: one log line
 *      at configure, no crash, and the values follow the virtual beat exactly
 *      as the engine documents it (the same seed gives the same signals);
 *   4. with capture unavailable the waveform is the synthetic trace, still
 *      bounded and still moving;
 *   5. the option names, defaults, choices and ranges agree across the
 *      GSettings schema, the harness generic options and the launcher;
 *   6. an unknown mode is off.
 *
 * The test is its own process: the layer is process-global state, and the
 * environment-variable paths are exercised through child processes of this
 * same binary (argv[1] = "child-off" / "child-system").
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ncz_audio_bus.h"
#include "ncz_audio_layer.h"
#include "ncz_audio_map.h"
#include "ncz_audio_uniforms.h"
#include "ncz_options.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- a copy of the harness generic option table --------------------------
 * The harness keeps its generic options private, so the test declares the two
 * audio rows exactly as src/ncz_harness_cfg.c does and pins them against the
 * schema and the launcher (part 5 checks the three sources agree; a drift in
 * the harness table itself is caught by the build of the real harness and by
 *     this duplicate: keep them identical). */
static const ncz_opt_def AUDIO_DEFS[] = {
    {"audio-reactive", NCZ_OPT_ENUM, "off", 0, 0, "off,system,mic", "", "NCZ_AUDIO_REACTIVE",
     "Audio reactivity", "Source for the shared audio/beat layer.", "Audio"},
    {"audio-intensity", NCZ_OPT_FLOAT, "0.5", 0, 1, "", "", "NCZ_AUDIO_INTENSITY",
     "Audio intensity", "Depth of every audio-reactive mapping.", "Audio"},
};
#define AUDIO_N (sizeof AUDIO_DEFS / sizeof AUDIO_DEFS[0])

/* ---- helpers ------------------------------------------------------------ */

static int snapshot_is_neutral(const NczAudioUniforms *u) {
    for (int i = 0; i < 4; i++)
        if (u->audio[i] != 0.f) return 0;
    if (u->on != 0) return 0;
    for (int i = 0; i < NCZ_AUDIO_WAVE_LEN; i++)
        if (u->wave[i] < -1.f || u->wave[i] > 1.f) return 0;
    return 1;
}

static int snapshot_eq(const NczAudioUniforms *a, const NczAudioUniforms *b) {
    return !memcmp(a, b, sizeof *a);
}

static int all_maps_neutral(int on) {
    const NczAudioSignals *s = ncz_audio_layer_signals();
    for (int id = 0; id < NCZ_AMAP__COUNT; id++) {
        const ncz_audio_map_def *m = ncz_audio_map_get((ncz_audio_map_id)id);
        float v = ncz_audio_map_value((ncz_audio_map_id)id, s,
                                      ncz_audio_layer_intensity(), on);
        if (fabsf(v - m->neutral) > 1e-6f) return 0;
    }
    return 1;
}

/* Everything the environment could leak in from the caller is cleared, so the
 * test's own settings are the only source. */
static void clear_env(void) {
    unsetenv("NCZ_AUDIO_REACTIVE");
    unsetenv("NCZ_AUDIO_INTENSITY");
    unsetenv("NCZ_AUDIO_SYNTHETIC");
    unsetenv("NCZ_AUDIO_SEED");
    unsetenv("NCZ_AUDIO_TEMPO");
}

static void silence_stderr_begin(FILE **keep) {
    fflush(stderr);
    *keep = stderr;
    stderr = fopen("/dev/null", "w");
    if (!stderr) stderr = *keep;
}
static void silence_stderr_end(FILE *keep) {
    if (stderr && stderr != keep) fclose(stderr);
    stderr = keep;
}

/* Count the "[audio]" log lines a child wrote. Exactly one is expected, and
 * it must state the capture state: the off path says "off"; the reacting
 * path names capture=<status>. A line that says neither is not counted, so a
 * silent or duplicated configure is caught. */
static int count_audio_lines(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[1024];
    int n = 0;
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "[audio]")) {
            if (strstr(line, "capture=") || strstr(line, "layer off"))
                n++;
        }
    }
    fclose(f);
    return n;
}

/* ---- frame time --------------------------------------------------------- */
/* A simulated clock: the layer reads it instead of CLOCK_MONOTONIC, so a
 * display refresh rate can be simulated without sleeping. */
static double g_fake_now;
static double fake_clock(void) { return g_fake_now; }

/* A layer reacting off the virtual beat (capture is unavailable in this
 * test build, so `system` is the virtual beat with no capture child), on the
 * fake clock. The seed/tempo environment is set by the caller. */
static void beat_layer_start(void) {
    FILE *keep;
    g_fake_now = 0.0;
    silence_stderr_begin(&keep);
    /* These tests drive the bus themselves, so the layer is configured as an
     * opted-in saver would be (otherwise there is no bus to drive). */
    ncz_audio_layer_configure_optin(NULL, 1);
    ncz_audio_layer_set_test_clock(fake_clock);
    silence_stderr_end(keep);
}

/* Count beats as the beat phase wrapping 1 -> 0: one wrap is one beat, at
 * any refresh rate and regardless of the limiter's slow attack. */
static int count_beats(int frames, double hz) {
    int beats = 0;
    float prev = 1.f;
    for (int i = 0; i < frames; i++) {
        g_fake_now += 1.0 / hz;
        ncz_audio_layer_tick();
        float ph = ncz_audio_layer_signals()->beat_phase;
        if (ph < prev) beats++;
        prev = ph;
    }
    return beats;
}

/* The same through the explicit-delta entry point (no clock read). */
static int count_beats_dt(int frames, float dt) {
    int beats = 0;
    float prev = 1.f;
    for (int i = 0; i < frames; i++) {
        ncz_audio_layer_tick_dt(dt);
        float ph = ncz_audio_layer_signals()->beat_phase;
        if (ph < prev) beats++;
        prev = ph;
    }
    return beats;
}

/* Simulate `seconds` of a display running at `hz` onto the virtual beat and
 * return the tempo the beat count implies, plus the bus's own tempo. */
static float beats_bpm(double hz, double seconds, float *bus_bpm) {
    beat_layer_start();
    int beats = count_beats((int)(seconds * hz + 0.5), hz);
    *bus_bpm = ncz_audio_layer_signals()->bpm;
    ncz_audio_layer_shutdown();
    return (float)(beats / seconds * 60.0);
}

/* ---- child modes -------------------------------------------------------- */

/* Runs the layer from the environment alone, exactly like a harness started
 * without the generic options, and reports through the exit code. */
static int child_env_mode(int expect_off) {
    ncz_audio_layer_configure_optin(NULL, 1);
    ncz_audio_layer_tick();
    NczAudioUniforms u;
    ncz_audio_uniforms_snapshot(&u);
    int ok;
    if (expect_off) {
        ok = !ncz_audio_layer_on() && !ncz_audio_layer_active() &&
             snapshot_is_neutral(&u) && all_maps_neutral(0);
    } else {
        /* system, capture unavailable: reacts off the virtual beat. */
        ok = ncz_audio_layer_on() && ncz_audio_layer_active() &&
             !ncz_audio_layer_audio_live() && u.on == 1 &&
             ncz_audio_layer_audio() == 1;
    }
    ncz_audio_layer_shutdown();
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "child-off")) return child_env_mode(1);
    if (argc > 1 && !strcmp(argv[1], "child-system")) return child_env_mode(0);

    /* Source root for the tree-reading checks below (3e, 5), from the
     * environment rather than argv: this binary re-executes itself as
     * `test_audio_layer child-off`, and an argv[1] source root would be taken
     * for a mode name there. meson passes it as
     * test(..., env: ['NCZ_SOURCE_ROOT=' + meson.project_source_root()]). */
    const char *src_root = getenv("NCZ_SOURCE_ROOT");
    if (src_root && !src_root[0]) src_root = NULL;

    char self[4096];
    ssize_t sn = readlink("/proc/self/exe", self, sizeof self - 1);
    if (sn > 0) self[sn] = 0; else snprintf(self, sizeof self, "test_audio_layer");

    /* ---------------------------------------------------------------- */
    /* 1. off: no engine, no capture, neutral values, cheap tick         */
    /* ---------------------------------------------------------------- */
    {
        FILE *keep;
        clear_env();
        silence_stderr_begin(&keep);
        ncz_opts o;
        ncz_opts_init(&o, AUDIO_DEFS, AUDIO_N);
        ncz_audio_layer_configure(&o);
        NczAudioUniforms u;
        ncz_audio_uniforms_snapshot(&u);
        int on = ncz_audio_layer_on();
        int active = ncz_audio_layer_active();
        const NczAudioSignals *s = ncz_audio_layer_signals();
        int sig_zero = s && s->bass == 0.f && s->mid == 0.f && s->treble == 0.f &&
                       s->onset_env == 0.f && s->drive == 0.f && s->active == 0;
        int live = ncz_audio_layer_audio_live();
        for (int i = 0; i < 100; i++) ncz_audio_layer_tick();
        NczAudioUniforms u2;
        ncz_audio_uniforms_snapshot(&u2);
        int neutral = all_maps_neutral(0);
        const char *status = ncz_audio_layer_status();
        silence_stderr_end(keep);

        CHECK(on == 0);
        CHECK(active == 0);            /* no bus: no engine, no capture thread */
        CHECK(live == 0);
        CHECK(sig_zero);               /* never NULL, all-zero */
        CHECK(snapshot_is_neutral(&u));
        CHECK(snapshot_eq(&u, &u2));   /* ticking changed nothing */
        CHECK(neutral);
        CHECK(!strcmp(status, "off"));
        CHECK(!strcmp(ncz_opts_get(&o, NCZ_AUDIO_OPT_MODE), "off"));
        CHECK(ncz_opts_get_float(&o, NCZ_AUDIO_OPT_INTENSITY) == NCZ_AUDIO_INTENSITY_DEFAULT);

        /* The uniform snapshot of an off layer is the same as the one a shader
         * would get with no layer at all: zeros and on=0. */
        NczAudioUniforms zero;
        memset(&zero, 0, sizeof zero);
        CHECK(snapshot_eq(&u, &zero));

        ncz_audio_layer_shutdown();
        ncz_opts_free(&o);
    }

    /* ---------------------------------------------------------------- */
    /* 2. intensity 0 is off, whatever the source, and an unknown mode   */
    /*    is off as well.                                                */
    /* ---------------------------------------------------------------- */
    {
        const char *modes[] = {"system", "mic"};
        for (size_t k = 0; k < sizeof modes / sizeof modes[0]; k++) {
            FILE *keep;
            clear_env();
            silence_stderr_begin(&keep);
            ncz_opts o;
            ncz_opts_init(&o, AUDIO_DEFS, AUDIO_N);
            char arg[64];
            snprintf(arg, sizeof arg, "--audio-reactive=%s", modes[k]);
            char *av[] = {"test_audio_layer", arg, "--audio-intensity=0", NULL};
            /* argc counts argv[0] and the two real options; the NULL is only
             * the sentinel and is not counted (ncz_opts_apply_argv walks
             * i = 1 .. argc-1, so both options must be inside argc). */
            int flags = ncz_opts_apply_argv(&o, 3, av, "test_audio_layer");
            ncz_audio_layer_configure(&o);
            ncz_audio_layer_tick();
            NczAudioUniforms u;
            ncz_audio_uniforms_snapshot(&u);
            int on = ncz_audio_layer_on();
            int active = ncz_audio_layer_active();
            int neutral = all_maps_neutral(0);
            silence_stderr_end(keep);
            CHECK(flags == 0);
            CHECK(on == 0);
            CHECK(active == 0);
            CHECK(neutral);
            CHECK(!u.on);
            CHECK(snapshot_is_neutral(&u));
            CHECK(ncz_audio_layer_intensity() == 0.f);
            ncz_audio_layer_shutdown();
            ncz_opts_free(&o);
        }

        clear_env();
        setenv("NCZ_AUDIO_REACTIVE", "loud", 1);
        FILE *keep;
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure(NULL);
        silence_stderr_end(keep);
        CHECK(!ncz_audio_layer_on());
        CHECK(!ncz_audio_layer_active());
        ncz_audio_layer_shutdown();
        clear_env();
        CHECK(ncz_audio_layer_mode_code("off") == 0);
        CHECK(ncz_audio_layer_mode_code("system") == 1);
        CHECK(ncz_audio_layer_mode_code("mic") == 2);
        CHECK(ncz_audio_layer_mode_code("") == -1);
        CHECK(ncz_audio_layer_mode_code(NULL) == -1);
    }

    /* ---------------------------------------------------------------- */
    /* 3. system with capture unavailable: quiet fallback, virtual beat   */
    /* ---------------------------------------------------------------- */
    {
        FILE *keep;
        clear_env();
        setenv("NCZ_AUDIO_REACTIVE", "system", 1);
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure_optin(NULL, 1);  /* an opted-in saver */
        int on = ncz_audio_layer_on();
        int active = ncz_audio_layer_active();
        int live = ncz_audio_layer_audio_live();
        int audio = ncz_audio_layer_audio();
        char status[128];
        snprintf(status, sizeof status, "%s", ncz_audio_layer_status());
        silence_stderr_end(keep);

        CHECK(on == 1);        /* reacts */
        CHECK(active == 1);    /* the engine bus exists (virtual beat) */
        CHECK(live == 0);      /* but no capture is feeding it */
        CHECK(audio == 1);     /* the source is still "system" */
        CHECK(!strcmp(status, "system (not built)") ||
              strstr(status, "unavailable") != NULL);
        /* One log line at configure, and no crash over a few hundred frames. */
        enum { FRAMES = 240 };
        for (int i = 0; i < FRAMES; i++) ncz_audio_layer_tick();

        const NczAudioSignals *s = ncz_audio_layer_signals();
        CHECK(s != NULL);
        CHECK(s->active == 1);
        CHECK(s->audio_live == 0);
        CHECK(s->bpm >= 60.f && s->bpm <= 180.f);   /* the limiter's tempo cap */
        CHECK(s->bass >= 0.f && s->bass <= 1.f);
        CHECK(s->mid >= 0.f && s->mid <= 1.f);
        CHECK(s->treble >= 0.f && s->treble <= 1.f);
        CHECK(s->onset_env >= 0.f && s->onset_env <= 1.f);
        CHECK(s->beat_phase >= 0.f && s->beat_phase < 1.f);
        CHECK(isfinite(s->drive) && s->drive >= 0.f && s->drive <= 1.f);

        /* The values follow the virtual beat: within the mapping bounds and
         * no longer pinned at neutral (the bus synthesised moving bands).
         * Four seconds is one bar of the virtual pattern, so every mapping
         * has seen its band and, for the onset-driven ones, a kick; the
         * snapshot is taken at the strongest frame of that span so the test
         * does not hinge on the exact frame a kick lands. */
        int moved = 0;
        for (int id = 0; id < NCZ_AMAP__COUNT; id++) {
            const ncz_audio_map_def *m = ncz_audio_map_get((ncz_audio_map_id)id);
            float best = m->neutral;
            for (int i = 0; i < 240; i++) {
                ncz_audio_layer_tick();
                float v = ncz_audio_map_value((ncz_audio_map_id)id,
                                              ncz_audio_layer_signals(),
                                              ncz_audio_layer_intensity(), 1);
                CHECK(v >= m->neutral - 1e-6f);
                CHECK(v <= m->hi + 1e-6f);
                if (v > best) best = v;
            }
            if (best > m->neutral + 1e-6f) moved++;
        }
        CHECK(moved == NCZ_AMAP__COUNT);
        s = ncz_audio_layer_signals();

        /* The uniforms carry the reaction, scaled by the default depth. */
        NczAudioUniforms u;
        ncz_audio_uniforms_snapshot(&u);
        CHECK(u.on == 1);
        CHECK(fabsf(u.audio[0] - s->bass * NCZ_AUDIO_INTENSITY_DEFAULT) < 1e-5f);
        CHECK(u.beat[0] == s->beat_phase);
        CHECK(u.beat[1] == s->bpm);

        /* The synthetic waveform: no capture, still a bounded moving trace. */
        float w[NCZ_AUDIO_WAVE_LEN], w2[NCZ_AUDIO_WAVE_LEN];
        int n = ncz_audio_layer_waveform(w, NCZ_AUDIO_WAVE_LEN);
        CHECK(n == NCZ_AUDIO_WAVE_LEN);
        for (int i = 0; i < n; i++) CHECK(isfinite(w[i]) && w[i] >= -1.f && w[i] <= 1.f);
        for (int i = 0; i < 20; i++) ncz_audio_layer_tick();
        CHECK(ncz_audio_layer_waveform(w2, NCZ_AUDIO_WAVE_LEN) == NCZ_AUDIO_WAVE_LEN);
        CHECK(memcmp(w, w2, sizeof w) != 0);
        CHECK(u.wave_len == NCZ_AUDIO_WAVE_LEN);

        ncz_audio_layer_shutdown();
        CHECK(!ncz_audio_layer_active());
        CHECK(!ncz_audio_layer_on());
        NczAudioUniforms after;
        ncz_audio_uniforms_snapshot(&after);
        CHECK(snapshot_is_neutral(&after));
        clear_env();
    }

    /* ---------------------------------------------------------------- */
    /* 3b. determinism: the same seed gives the same virtual-beat timeline,  */
    /*     so a preview is reproducible.  (Same code path as the magmasimplex */
    /*     beat adapter: one ncz_audio_bus per layer.)                      */
    /* ---------------------------------------------------------------- */
    {
        float a[NCZ_AUDIO_WAVE_LEN], b[NCZ_AUDIO_WAVE_LEN];
        clear_env();
        setenv("NCZ_AUDIO_SYNTHETIC", "1", 1);
        setenv("NCZ_AUDIO_SEED", "1234", 1);
        FILE *keep;
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure_optin(NULL, 1);
        for (int i = 0; i < 60; i++) ncz_audio_layer_tick();
        ncz_audio_layer_waveform(a, NCZ_AUDIO_WAVE_LEN);
        float bpm_a = ncz_audio_layer_signals()->bpm;
        ncz_audio_layer_shutdown();
        ncz_audio_layer_configure_optin(NULL, 1);
        for (int i = 0; i < 60; i++) ncz_audio_layer_tick();
        ncz_audio_layer_waveform(b, NCZ_AUDIO_WAVE_LEN);
        float bpm_b = ncz_audio_layer_signals()->bpm;
        silence_stderr_end(keep);
        CHECK(!memcmp(a, b, sizeof a));
        CHECK(bpm_a == bpm_b);
        ncz_audio_layer_shutdown();
        clear_env();
    }

    /* ---------------------------------------------------------------- */
    /* ---------------------------------------------------------------- */
    /* 3c. frame time: the engine advances by the real elapsed time, so a    */
    /*     144 Hz display runs the beat at the same tempo as 60 Hz (the     */
    /*     tick used to floor every delta at 1/60 s, which ran a 144 Hz     */
    /*     frame loop 2.4x fast), a zero delta still advances, and a long   */
    /*     gap is clamped instead of jumping the engine.                    */
    /* ---------------------------------------------------------------- */
    {
        clear_env();
        setenv("NCZ_AUDIO_SYNTHETIC", "1", 1);
        setenv("NCZ_AUDIO_REACTIVE", "system", 1);  /* capture unavailable */
        setenv("NCZ_AUDIO_SEED", "4242", 1);        /* no NCZ_AUDIO_TEMPO */

        /* The same simulated 10 s of wall time at three refresh rates. The
         * format is the measurement itself: one beat phase wrap per beat, so
         * a loop that advances the engine by more (or less) beat time per
         * second of wall time shows up directly in the tempo. */
        float b60 = 0, b120 = 0, b144 = 0;
        float m60 = beats_bpm(60.0, 10.0, &b60);
        float m120 = beats_bpm(120.0, 10.0, &b120);
        float m144 = beats_bpm(144.0, 10.0, &b144);
        fprintf(stderr, "  frame time: 60 Hz %.2f BPM, 120 Hz %.2f, 144 Hz %.2f"
                " (bus %.2f)\n", m60, m120, m144, b60);
        CHECK(m60 >= 96.f && m60 <= 132.f);           /* the auto tempo range */
        CHECK(fabsf(m144 - m60) <= 0.02f * m60);      /* the 2 % requirement */
        CHECK(fabsf(m120 - m60) <= 0.02f * m60);
        CHECK(fabsf(m144 - b144) <= 0.02f * b144);
        CHECK(b120 == b60 && b144 == b60);            /* same seed, same tempo */

        /* The explicit-delta entry point agrees: a caller that already has a
         * frame time cannot lose it to a floor. */
        beat_layer_start();
        int beats_dt = count_beats_dt(60 * 10, 1.f / 60.f);
        float bpm_dt = ncz_audio_layer_signals()->bpm;
        ncz_audio_layer_shutdown();
        CHECK(fabsf((float)beats_dt / 10.f * 60.f - b60) <= 0.02f * b60);
        CHECK(bpm_dt == b60);

        /* A clock that does not advance still moves the beat: the tick falls
         * back to the 1 ms floor instead of pinning the engine at t=0, so the
         * phase creeps forward at 1 ms per tick (a 1/60 s floor would creep
         * 16.7x faster). Compared on the phase itself, not on wraps: at
         * ~120 BPM 2 s is only four beats. */
        beat_layer_start();
        g_fake_now = 0.0;
        ncz_audio_layer_tick();
        float ph_a = ncz_audio_layer_signals()->beat_phase;
        int wraps = 0;
        float prev_ph = ph_a;
        for (int i = 0; i < 2000; i++) {
            ncz_audio_layer_tick(); /* dt == 0 */
            float ph = ncz_audio_layer_signals()->beat_phase;
            if (ph < prev_ph) wraps++;
            prev_ph = ph;
        }
        float ph_b = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_shutdown();
        /* 2000 x 1 ms = 2 s of beat time, 2 s at ~120 BPM = ~4 beats. A 1/60 s
         * floor would advance 33 s of beat time, i.e. ~66 beats. */
        {
            float adv = ph_b - ph_a;
            if (adv < 0.f) adv += 1.f;
            float beats = (float)wraps + adv;
            CHECK(beats > 2.f && beats < 6.f);
        }

        /* A negative or NaN delta is the same "no time passed" case. */
        beat_layer_start();
        ncz_audio_layer_tick_dt(0.f);
        float ph_n0 = ncz_audio_layer_signals()->beat_phase;
        wraps = 0;
        prev_ph = ph_n0;
        for (int i = 0; i < 2000; i++) {
            ncz_audio_layer_tick_dt(i & 1 ? -0.05f : NAN);
            float ph = ncz_audio_layer_signals()->beat_phase;
            if (ph < prev_ph) wraps++;
            prev_ph = ph;
        }
        float ph_n1 = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_shutdown();
        {
            float adv = ph_n1 - ph_n0;
            if (adv < 0.f) adv += 1.f;
            float beats = (float)wraps + adv;
            CHECK(beats > 2.f && beats < 6.f);
        }

        /* A long gap (slow EGL init, suspend, a debugger stop) advances by
         * the clamp: 5 s in one tick is at most 0.25 s of beat time, so the
         * beat advances by at most a quarter of a beat. The unbounded path
         * would have advanced more than a whole beat. */
        beat_layer_start();
        float p0 = ncz_audio_layer_signals()->beat_phase;
        g_fake_now += 5.0;
        ncz_audio_layer_tick();
        float p1 = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_shutdown();
        float d = p1 - p0;
        if (d < 0.f) d += 1.f;   /* one wrap at most: 0.25 s < one beat */
        CHECK(d <= 0.25f * 132.f / 60.f + 0.01f);

        /* The explicit entry point uses the same clamp. */
        beat_layer_start();
        ncz_audio_layer_tick_dt(5.0f);
        float q = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_shutdown();
        CHECK(q <= 0.25f * 132.f / 60.f + 0.01f);

        /* The documented bounds: a floor below any real frame (> 240 Hz) so
         * the floor never stretches a frame, and the engine's own clamp. */
        CHECK(NCZ_AUDIO_DT_MIN > 0.f && NCZ_AUDIO_DT_MIN < 1.0f / 240.0f);
        CHECK(NCZ_AUDIO_DT_MAX == 0.25f);
        CHECK(NCZ_AUDIO_DT_MIN < NCZ_AUDIO_DT_MAX);

        /* A restarted layer gets a fresh clock baseline: the fake clock was
         * far in the future, and the new layer must not see that as a gap. */
        beat_layer_start();
        ncz_audio_layer_shutdown();
        clear_env();
        setenv("NCZ_AUDIO_SYNTHETIC", "1", 1);
        setenv("NCZ_AUDIO_REACTIVE", "system", 1);
        beat_layer_start();
        g_fake_now = 1e6;               /* the injected clock is gone ... */
        ncz_audio_layer_tick();         /* ... so this tick must not see it */
        beat_layer_start();             /* re-inject from 0 */
        float r0 = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_tick_dt(1.f / 240.f);
        float r1 = ncz_audio_layer_signals()->beat_phase;
        ncz_audio_layer_shutdown();
        CHECK(r1 > r0);                 /* a real 240 Hz frame, no floor */
        clear_env();
    }

    /* ---------------------------------------------------------------- */
    /* 3d. one engine per process: the layer creates a bus only when the    */
    /*     saver opts in, and the one-argument configure() is the           */
    /*     backward-compatible form that never opts in. A saver that does   */
    /*     not opt in (every saver today, magmasimplex included, because it */
    /*     runs its own beat bus) gets no engine at all, so the layer can   */
    /*     never start a second capture beside it.                          */
    /* ---------------------------------------------------------------- */
    {
        clear_env();
        setenv("NCZ_AUDIO_SYNTHETIC", "1", 1);
        setenv("NCZ_AUDIO_REACTIVE", "system", 1);  /* capture unavailable */

        /* The old two-parameter-free signature compiles and is harmless: no
         * opt-in means no bus, whatever audio-reactive says. */
        FILE *keep;
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure(NULL);
        int active_old = ncz_audio_layer_active();
        int on_old = ncz_audio_layer_on();
        silence_stderr_end(keep);
        CHECK(active_old == 0);   /* no bus: nothing to capture with */
        CHECK(on_old == 0);       /* and nothing to drive shaders with */
        ncz_audio_layer_shutdown();

        /* opt_in = 0 is the same thing through the explicit form. */
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure_optin(NULL, 0);
        int active_no = ncz_audio_layer_active();
        silence_stderr_end(keep);
        CHECK(active_no == 0);
        ncz_audio_layer_shutdown();

        /* An opted-in saver does get the bus. */
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure_optin(NULL, 1);
        int active_yes = ncz_audio_layer_active();
        int on_yes = ncz_audio_layer_on();
        int live_yes = ncz_audio_layer_audio_live();
        silence_stderr_end(keep);
        CHECK(active_yes == 1);   /* exactly one engine for this process */
        CHECK(on_yes == 1);
        CHECK(live_yes == 0);     /* capture is not built into this test */

        /* Off stays off even when the saver opts in: the opt-in is a
         * precondition, not a switch. */
        ncz_audio_layer_shutdown();
        clear_env();
        setenv("NCZ_AUDIO_REACTIVE", "off", 1);
        silence_stderr_begin(&keep);
        ncz_audio_layer_configure_optin(NULL, 1);
        int active_off = ncz_audio_layer_active();
        silence_stderr_end(keep);
        CHECK(active_off == 0);
        ncz_audio_layer_shutdown();
        clear_env();
    }

    /* ---------------------------------------------------------------- */
    /* 3e. the opt-in plumbing: the harness hook is weak and only the      */
    /*     layer's opt-in entry point creates a bus. No saver defines the  */
    /*     hook yet, so no shipped binary can create a second engine       */
    /*     beside magmasimplex's own.                                      */
    /*                                                                     */
    /*     The source tree is looked up in the build dir (the run dir, and */
    /*     the parents of a build/ subdir), then in the source root read from */
    /*     NCZ_SOURCE_ROOT (argv[1] clashed with the child argv[1] modes). */
    /*     Without that last root the tree is simply not visible when the   */
    /*     build dir is not inside the source tree.                         */
    /* ---------------------------------------------------------------- */
    {
        static const char *roots[] = {"../", "../../", "./"};
        char harness[1024] = "";
        for (size_t k = 0; k < sizeof roots / sizeof roots[0]; k++) {
            char p[640];
            snprintf(p, sizeof p, "%ssrc/gles3_harness.c", roots[k]);
            if (!harness[0] && access(p, R_OK) == 0) snprintf(harness, sizeof harness, "%s", p);
        }
        if (!harness[0] && src_root) {
            char p[640];
            snprintf(p, sizeof p, "%s/src/gles3_harness.c", src_root);
            if (access(p, R_OK) == 0) snprintf(harness, sizeof harness, "%s", p);
        }
        if (!harness[0]) {
            char cwd[4096] = "?";
            if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, "?");
            fprintf(stderr, "FAIL: cannot find src/gles3_harness.c from %s\n", cwd);
            fails++;
        } else {
            /* The harness call site: the weak hook decides the opt-in. */
            char cmd[2400];
            snprintf(cmd, sizeof cmd,
                     "grep -c 'ncz_audio_layer_configure_optin(ncz_harness_opts()' '%s'; "
                     "grep -c 'ncz_hack_audio_optin ? (ncz_hack_audio_optin' '%s'; "
                     /* a definition, not the weak extern in the header: the harness
             * must never define the optin itself (savers do, per design) */
                     "grep -cE 'int[[:space:]]+ncz_hack_audio_optin\\(void\\)[[:space:]]*[{]' "
                     "'%s'",
                     harness, harness, harness);
            char out[256] = "";
            FILE *p = popen(cmd, "r");
            if (p) {
                size_t got = fread(out, 1, sizeof out - 1, p);
                out[got] = 0;
                pclose(p);
            }
            int call_site = -1, weak_test = -1, definers = -1;
            sscanf(out, "%d %d %d", &call_site, &weak_test, &definers);
            CHECK(call_site == 1);   /* one configure, with the opt-in */
            CHECK(weak_test == 1);   /* and it is guarded by the weak symbol */
            CHECK(definers == 0);    /* the harness never defines the optin */
        }
    }

    /* ---------------------------------------------------------------- */
    /* 4. environment-only runs (the harness without --options): the child  */
    /*    process proves both the off and the system paths end to end.      */
    /* ---------------------------------------------------------------- */
    {
        char off_log[] = "/tmp/ncz_audio_off_XXXXXX";
        int fd = mkstemp(off_log);
        CHECK(fd >= 0);
        if (fd >= 0) close(fd);
        char cmd[6000];
        snprintf(cmd, sizeof cmd,
                 "env -u NCZ_AUDIO_REACTIVE -u NCZ_AUDIO_INTENSITY -u NCZ_AUDIO_SYNTHETIC "
                 "'%s' child-off 2>'%s'; echo $?", self, off_log);
        FILE *p = popen(cmd, "r");
        int rc = -1;
        if (p) {
            char out[32] = "";
            if (fgets(out, sizeof out, p)) rc = atoi(out);
            pclose(p);
        }
        CHECK(rc == 0);
        int lines = count_audio_lines(off_log);
        CHECK(lines == 1);   /* one line, and it says nothing about capture */
        unlink(off_log);

        char sys_log[] = "/tmp/ncz_audio_sys_XXXXXX";
        fd = mkstemp(sys_log);
        CHECK(fd >= 0);
        if (fd >= 0) close(fd);
        snprintf(cmd, sizeof cmd,
                 "env -u NCZ_AUDIO_SYNTHETIC -u NCZ_AUDIO_SEED NCZ_AUDIO_REACTIVE=system "
                 "'%s' child-system 2>'%s'; echo $?", self, sys_log);
        p = popen(cmd, "r");
        rc = -1;
        if (p) {
            char out[32] = "";
            if (fgets(out, sizeof out, p)) rc = atoi(out);
            pclose(p);
        }
        CHECK(rc == 0);
        lines = count_audio_lines(sys_log);
        CHECK(lines == 1);   /* the one configure line, naming the capture state */
        unlink(sys_log);
    }

    /* ---------------------------------------------------------------- */
    /* 5. the schema, the harness options and the launcher agree.        */
    /*    Both files are read from the source tree next to the build.    */
    /* ---------------------------------------------------------------- */
    {
        static const char *roots[] = {"../", "../../", "./"};
        char schema[1024] = "", launcher[1024] = "";
        for (size_t k = 0; k < sizeof roots / sizeof roots[0]; k++) {
            char p[640];
            snprintf(p, sizeof p, "%sconfig/dev.ncz.screensaver.gschema.xml", roots[k]);
            if (!schema[0] && access(p, R_OK) == 0) snprintf(schema, sizeof schema, "%s", p);
            snprintf(p, sizeof p, "%slauncher/ncz-screensaver", roots[k]);
            if (!launcher[0] && access(p, R_OK) == 0) snprintf(launcher, sizeof launcher, "%s", p);
        }
        /* Fall back to the source root meson passes as argv[1] (see 3e). */
        if (src_root) {
            char p[640];
            if (!schema[0]) {
                snprintf(p, sizeof p, "%s/config/dev.ncz.screensaver.gschema.xml", src_root);
                if (access(p, R_OK) == 0) snprintf(schema, sizeof schema, "%s", p);
            }
            if (!launcher[0]) {
                snprintf(p, sizeof p, "%s/launcher/ncz-screensaver", src_root);
                if (access(p, R_OK) == 0) snprintf(launcher, sizeof launcher, "%s", p);
            }
        }
        if (!schema[0] || !launcher[0]) {
            char cwd[4096] = "?";
            if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, "?");
            fprintf(stderr, "FAIL: cannot find the schema or the launcher from %s\n",
                    cwd);
            fails++;
        } else {
            char cmd[2400];  /* two awk programs + the schema path twice */
            /* The schema keys: name, type, default and, for the enum, choices. */
            char sc[8192] = "";
            FILE *p = NULL;
            snprintf(cmd, sizeof cmd,
                     "awk '/<key name=\"audio-reactive\"/,/..key>/' '%s'; "
                     "awk '/<key name=\"audio-intensity\"/,/..key>/' '%s'",
                     schema, schema);
            p = popen(cmd, "r");
            if (p) {
                size_t got = fread(sc, 1, sizeof sc - 1, p);
                sc[got] = 0;
                pclose(p);
            }
            CHECK(strstr(sc, "type=\"s\"") != NULL);
            CHECK(strstr(sc, "<default>'off'</default>") != NULL);
            CHECK(strstr(sc, "<choice value=\"off\"/>") != NULL);
            CHECK(strstr(sc, "<choice value=\"system\"/>") != NULL);
            CHECK(strstr(sc, "<choice value=\"mic\"/>") != NULL);
            CHECK(strstr(sc, "type=\"d\"") != NULL);
            CHECK(strstr(sc, "<default>0.5</default>") != NULL);
            CHECK(strstr(sc, "<range min=\"0.0\" max=\"1.0\"/>") != NULL);

            /* The launcher: same defaults, same mode list, same env names. */
            char lc[8192] = "";
            snprintf(cmd, sizeof cmd,
                     "grep -E 'audio-reactive|audio-intensity|AUDIO_MODES|NCZ_AUDIO_' '%s'",
                     launcher);
            p = popen(cmd, "r");
            if (p) {
                size_t got = fread(lc, 1, sizeof lc - 1, p);
                lc[got] = 0;
                pclose(p);
            }
            CHECK(strstr(lc, "\"audio-reactive\": \"off\"") != NULL);
            CHECK(strstr(lc, "\"audio-intensity\": 0.5") != NULL);
            CHECK(strstr(lc, "AUDIO_MODES = (\"off\", \"system\", \"mic\")") != NULL);
            CHECK(strstr(lc, "NCZ_AUDIO_REACTIVE") != NULL);
            CHECK(strstr(lc, "NCZ_AUDIO_INTENSITY") != NULL);
        }

        /* The harness table (this file's copy of it) and the layer's own
         * names must all be the same strings. */
        CHECK(!strcmp(AUDIO_DEFS[0].name, NCZ_AUDIO_OPT_MODE));
        CHECK(!strcmp(AUDIO_DEFS[1].name, NCZ_AUDIO_OPT_INTENSITY));
        CHECK(!strcmp(AUDIO_DEFS[0].def, NCZ_AUDIO_MODE_DEFAULT));
        CHECK(!strcmp(AUDIO_DEFS[0].choices, NCZ_AUDIO_MODES));
        CHECK(!strcmp(AUDIO_DEFS[0].env_alias, "NCZ_AUDIO_REACTIVE"));
        CHECK(!strcmp(AUDIO_DEFS[1].env_alias, "NCZ_AUDIO_INTENSITY"));
        CHECK(fabs(atof(AUDIO_DEFS[1].def) - (double)NCZ_AUDIO_INTENSITY_DEFAULT) < 1e-9);
        CHECK(AUDIO_DEFS[1].min == 0.0 && AUDIO_DEFS[1].max == 1.0);
        /* Every mode the layer accepts is one of the declared choices. */
        {
            const char *choices = strdup(NCZ_AUDIO_MODES);
            CHECK(choices != NULL);
            if (choices) {
                char *save = NULL;
                int n = 0;
                for (char *t = strtok_r((char *)choices, ",", &save); t;
                     t = strtok_r(NULL, ",", &save)) {
                    CHECK(ncz_audio_layer_mode_code(t) >= 0);
                    n++;
                }
                CHECK(n == 3);
                free((void *)choices);
            }
        }
        CHECK(ncz_audio_layer_mode_code("off") == 0);
        CHECK(ncz_audio_layer_mode_code("system") == 1);
        CHECK(ncz_audio_layer_mode_code("mic") == 2);
        /* The harness validates the same range the schema does. */
        ncz_opts o;
        ncz_opts_init(&o, AUDIO_DEFS, AUDIO_N);
        char out[NCZ_OPT_VALMAX];
        CHECK(ncz_opt_validate(&AUDIO_DEFS[1], "0.5", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[1], "0", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[1], "1", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[1], "1.5", out, sizeof out, NULL, 0) != 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[1], "-0.1", out, sizeof out, NULL, 0) != 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[0], "mic", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(&AUDIO_DEFS[0], "loud", out, sizeof out, NULL, 0) != 0);
        ncz_opts_free(&o);
    }

    if (fails) { fprintf(stderr, "%d check(s) failed\n", fails); return 1; }
    printf("audio_layer: all checks passed\n");
    return 0;
}
