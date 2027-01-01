/* SPDX-License-Identifier: Apache-2.0 */
/* test_audio_phase.c - the speed mappings advance a phase; they never rescale
 * absolute time (docs/AUDIO-REACTIVITY.md, "Speed mappings advance a phase").
 *
 * The defect this pins down: an audio-driven speed written as
 * `iTime * factor` jumps the animation by (factor change) * elapsed time on
 * every change of the factor, so at t = 1000 s a 1.0 -> 1.45 beat moves
 * neonhorizon's striped sun by ~18 periods in one frame -- and the jump grows
 * for as long as the saver runs. The layer integrates (factor - 1) over the
 * same real frame delta the bus gets, and a saver animates at
 * master_time + phase.
 *
 * Part 1 drives the layer through its test clock for ten simulated minutes at
 * 60 Hz and at 144 Hz on the synthetic 120 BPM beat and checks, for every
 * speed mapping slot:
 *   - the per-frame phase increment is monotone (never negative) and inside
 *     [0, (hi - 1) * dt + epsilon];
 *   - the effective animation time moves by between dt and hi * dt per frame,
 *     so no frame moves the picture faster than the mapping's own bound.
 * Part 2 does the same arithmetic for the old product form and asserts it
 * DOES violate the bound at t = 600 s: the test would fail on the pre-fix
 * code by construction if the code still produced that expression, and it
 * documents the size of the jump the fix removes.
 * Part 3 proves the gate: audio off, intensity 0 and a saver that did not opt
 * in leave every slot at exactly 0.0f for the whole run, the phase uniform is
 * declared by every preamble, and each shader that reads it multiplies it by
 * the u_ncz_audio_on factor while no animation expression rescales absolute
 * time by an audio factor any more.
 */
#define _GNU_SOURCE /* memmem */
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

static const char *SRC_ROOT;

/* The two audio options exactly as the harness declares them (the same
 * duplicate test_audio_layer.c / test_audio_neutral.c carry). */
static const ncz_opt_def AUDIO_DEFS[] = {
    {"audio-reactive", NCZ_OPT_ENUM, "off", 0, 0, "off,system,mic", "", "NCZ_AUDIO_REACTIVE",
     "Audio reactivity", "Source for the shared audio/beat layer.", "Audio"},
    {"audio-intensity", NCZ_OPT_FLOAT, "0.5", 0, 1, "", "", "NCZ_AUDIO_INTENSITY",
     "Audio intensity", "Depth of every audio-reactive mapping.", "Audio"},
};
#define AUDIO_N (sizeof AUDIO_DEFS / sizeof AUDIO_DEFS[0])

static double g_fake_now;
static double fake_clock(void) { return g_fake_now; }

static void silence_begin(FILE **keep) {
    fflush(stderr);
    *keep = stderr;
    stderr = fopen("/dev/null", "w");
    if (!stderr) stderr = *keep;
}
static void silence_end(FILE *keep) {
    if (stderr && stderr != keep) fclose(stderr);
    stderr = keep;
}

/* Configure the layer the way a harness would: the audio options under test
 * written directly, `opt_in` as the saver's ncz_hack_audio_optin(), on the
 * fake clock. The synthetic 120 BPM beat (no capture) makes the run
 * reproducible. */
static void layer_start(const char *mode, float intensity, int opt_in) {
    ncz_audio_layer_shutdown();
    g_fake_now = 1000.0;

    const char *seed = getenv("NCZ_AUDIO_SEED");
    const char *tempo = getenv("NCZ_AUDIO_TEMPO");
    (void)seed;
    (void)tempo;

    ncz_opts o;
    ncz_opts_init(&o, AUDIO_DEFS, AUDIO_N);
    snprintf(o.val[0], NCZ_OPT_VALMAX, "%s", mode);
    o.set[0] = 1;
    snprintf(o.val[1], NCZ_OPT_VALMAX, "%g", (double)intensity);
    o.set[1] = 1;

    FILE *keep;
    silence_begin(&keep);
    ncz_audio_layer_configure_optin(&o, opt_in);
    ncz_audio_layer_set_test_clock(fake_clock);
    silence_end(keep);
    ncz_opts_free(&o);
}

/* ------------------------------------------------------------------ */
/* 1. Ten simulated minutes per refresh rate: bounded, monotone phase. */
/* ------------------------------------------------------------------ */

#define RUN_SECONDS 600.0

/* The upper bound of each speed mapping's factor: the excursion (hi - 1) is
 * what a phase slot may add per second at full drive. */
static const float hi_for[NCZ_AUDIO_PHASE_SLOTS] = {
    1.45f,  /* NCZ_AUDIO_PHASE_SPEED_BASS:   neon-pulse               */
    1.80f,  /* NCZ_AUDIO_PHASE_SPEED_BRIGHT: rain-speed + rain-bright  */
    1.25f,  /* NCZ_AUDIO_PHASE_SPEED_ENV:    fract-speed               */
    1.0f,   /* NCZ_AUDIO_PHASE_TIME:         a clock: dt per frame     */
};
_Static_assert(NCZ_AUDIO_PHASE_SLOTS == 4, "hi_for covers every slot");

static void check_run(double hz) {
    layer_start("system", 1.0f, 1);
    CHECK(ncz_audio_layer_on(), "%.0f Hz: the layer did not react", hz);

    double dt = 1.0 / hz;
    /* The layer's clamped step for this simulated frame: a real frame passes
     * through unchanged, and the phase uses that same step. The *delta* stays
     * a double through the subtraction and is only cast to float afterwards,
     * exactly as ncz_audio_layer_tick() does it; a float master clock would
     * quantise dt itself (1.5e-4 s at t = 1166 s).
     *
     * The clock slot integrates that same h, so `clock increment == h` is
     * the exact statement that the phase and the bus agree on elapsed time. */
    float h = (dt < (double)NCZ_AUDIO_DT_MIN) ? NCZ_AUDIO_DT_MIN
            : (dt > (double)NCZ_AUDIO_DT_MAX) ? NCZ_AUDIO_DT_MAX : (float)dt;
    long frames = (long)(RUN_SECONDS * hz);
    float prev[NCZ_AUDIO_PHASE_SLOTS] = {0.f, 0.f, 0.f, 0.f};
    int moved[NCZ_AUDIO_PHASE_SLOTS] = {0, 0, 0, 0};
    int bad_inc[NCZ_AUDIO_PHASE_SLOTS] = {0, 0, 0, 0};
    int bad_clock = 0;
    int bad_eff[NCZ_AUDIO_PHASE_SLOTS] = {0, 0, 0, 0};
    float first_bad[NCZ_AUDIO_PHASE_SLOTS] = {-1.f, -1.f, -1.f, -1.f};
    float worst_inc[NCZ_AUDIO_PHASE_SLOTS] = {0.f, 0.f, 0.f, 0.f};
    float worst_eff[NCZ_AUDIO_PHASE_SLOTS] = {0.f, 0.f, 0.f, 0.f};

    for (long i = 0; i < frames; i++) {
        g_fake_now += dt;
        ncz_audio_layer_tick();
        float now[NCZ_AUDIO_PHASE_SLOTS];
        ncz_audio_layer_phase_vec(now);
        for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++) {
            /* A float32 slot at value v can only change in multiples of its
             * own ulp, so an increment's resolution is ulp(v), not a fixed
             * epsilon: ten minutes of a 144 Hz clock accumulates to ~4 s,
             * where one ulp is 4.8e-7 s (~7e-5 of a 6.9 ms frame). Bound the
             * rounding by the slot's magnitude, never by the run length. */
            float tol = 8.f * (fabsf(now[k]) * 1.19209290e-7f);
            float inc = now[k] - prev[k];
            if (k == NCZ_AUDIO_PHASE_TIME) {
                /* The clock slot advances by exactly the clamped delta the bus
                 * got, frame for frame -- to float32 precision of the slot
                 * itself, which is what the accumulation rounds to. */
                if (inc < h - tol || inc > h + tol) bad_clock++;
            } else {
                /* A phase slot only ever adds time, and never more than its
                 * mapping's own excursion (hi - 1) can buy in one frame. */
                float cap = (hi_for[k] - 1.f) * h;
                if (inc < -tol || inc > cap + tol) {
                    if (bad_inc[k]++ == 0) first_bad[k] = (float)(i / hz);
                }
                if (inc > worst_inc[k]) worst_inc[k] = inc;
                /* The effective animation time a saver renders with,
                 * t_eff = master + phase, for a master of dt per frame. */
                float inc_e = h + inc;
                if (inc_e < h - tol || inc_e > h * hi_for[k] + tol) {
                    bad_eff[k]++;
                }
                if (inc_e > worst_eff[k]) worst_eff[k] = inc_e;
            }
            if (inc > 0.f) moved[k] = 1;
            prev[k] = now[k];
        }
    }

    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++) {
        CHECK(moved[k], "%.0f Hz: phase slot %d never moved (dead gate)", hz, k);
        CHECK(bad_inc[k] == 0,
              "%.0f Hz: slot %d left [0, (hi-1)*dt + eps] on %d frames "
              "(first at t=%.1f s, largest %.6f s)", hz, k, bad_inc[k],
              (double)first_bad[k], (double)worst_inc[k]);
        if (k != NCZ_AUDIO_PHASE_TIME)
            CHECK(bad_eff[k] == 0,
                  "%.0f Hz: slot %d moved the animation outside [dt, hi*dt] "
                  "on %d frames (worst %.6f s)", hz, k, bad_eff[k],
                  (double)worst_eff[k]);
    }
    CHECK(bad_clock == 0, "%.0f Hz: the clock slot moved off dt on %d frames",
          hz, bad_clock);
    ncz_audio_layer_shutdown();
}

/* ------------------------------------------------------------------ */
/* 2. The old product form does violate the bound at t = 600 s.        */
/* ------------------------------------------------------------------ */

/* The same arithmetic the removed expressions performed:
 *   t_eff = t * factor          (neonhorizon's sun: iTime * 0.04 * apulse)
 * For a factor that steps from lo to hi at time T, the frame that carries the
 * step moves the animation by dt * lo + T * (hi - lo), not by dt .. hi * dt.
 * At T = 600 s with neonhorizon's 1.0 -> 1.45 that is ~270 s of animation in
 * one frame. */
static void test_old_form_violates(void) {
    const double T = 600.0;      /* the run has been going for ten minutes */
    const double dt = 1.0 / 60.0;
    const double lo = 1.0, hi = 1.45;
    double t_eff_before = T * lo;
    double t_eff_after = (T + dt) * hi;
    double moved = t_eff_after - t_eff_before;
    double bound = hi * dt;
    CHECK(moved > bound,
          "the old product form moved %.3f s of animation in one frame at "
          "t=%.0f s, which is inside the %.3f s bound: the regression the "
          "phase fixes would not be detected", moved, T, bound);
    /* How far the stripes travel: 0.04 * moved periods, i.e. ~18 of them. */
    double periods = 0.04 * moved;
    CHECK(periods > 10.0,
          "the old form's jump is only %.1f stripe periods", periods);
    printf("audio-phase: old form moved %.1f s (%.1f stripe periods) in one "
           "frame at t=%.0f s; bound %.3f s\n", moved, periods, T, bound);
}

/* ------------------------------------------------------------------ */
/* 3. The gate: off, intensity 0 and no opt-in keep the phase at 0.0.  */
/* ------------------------------------------------------------------ */

static void check_exact_zero(const char *what, const char *mode,
                             float intensity, int opt_in) {
    layer_start(mode, intensity, opt_in);
    int bad = 0;
    int any_nonzero = 0;
    for (int i = 0; i < 600; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
        float now[NCZ_AUDIO_PHASE_SLOTS];
        ncz_audio_layer_phase_vec(now);
        for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++) {
            if (now[k] != 0.0f) {
                bad++;
                any_nonzero = any_nonzero || (fabsf(now[k]) > 0.f);
            }
        }
    }
    CHECK(bad == 0, "%s: phase left 0.0f on %d slot-reads", what, bad);
    (void)any_nonzero;
    /* The signal itself is allowed to keep running (system at intensity 0
     * still falls back to the virtual beat); only the phase must not move. */
    ncz_audio_layer_shutdown();
}

static void test_gate_zero(void) {
    check_exact_zero("audio-reactive=off", NCZ_AUDIO_MODE_DEFAULT, 0.5f, 1);
    check_exact_zero("intensity 0 (system)", "system", 0.0f, 1);
    check_exact_zero("intensity 0 (mic)", "mic", 0.0f, 1);
    check_exact_zero("not opted in", "system", 1.0f, 0);
    /* And after a reacting run, the next shut-down run starts from zero. */
    layer_start("system", 1.0f, 1);
    for (int i = 0; i < 120; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    float v = ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS);
    CHECK(v > 0.f, "a reacting run left the phase at %g", (double)v);
    ncz_audio_layer_shutdown();
    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++)
        CHECK(ncz_audio_layer_phase(k) == 0.0f,
              "shutdown left slot %d at %g", k,
              (double)ncz_audio_layer_phase(k));
    /* Out-of-range slots read as 0, never out of bounds. */
    CHECK(ncz_audio_layer_phase(-1) == 0.0f, "slot -1 is not 0");
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SLOTS) == 0.0f,
          "slot past the end is not 0");
}

/* ------------------------------------------------------------------ */
/* 4. dynamic phase slots: a saver registers the slots it needs, the   */
/*    layer allocates exactly that, and a saver that registers nothing  */
/*    keeps the legacy four-slot behaviour.                            */
/* ------------------------------------------------------------------ */

/* Back to the initial state: no bus, no registration, the compatibility
 * table (the four canonical slots) rebuilt on the next access. */
static void reset_to_compat(void) {
    ncz_audio_layer_shutdown();
    ncz_audio_layer_phase_reset();
}

/* The compatibility path: a saver that registers nothing gets the four
 * canonical slots, in kind order, and every legacy accessor still reads
 * them. */
static void test_compat_path(void) {
    reset_to_compat();
    CHECK(ncz_audio_layer_phase_count() == NCZ_AUDIO_PHASE_SLOTS,
          "the compat path holds %d slots, not %d",
          ncz_audio_layer_phase_count(), NCZ_AUDIO_PHASE_SLOTS);
    CHECK(ncz_audio_layer_phase_registered() == 0,
          "the compat path reports a registration");
    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++)
        CHECK(ncz_audio_layer_phase_kind(k) == k,
              "the compat path slot %d has kind %d, not %d", k,
              ncz_audio_layer_phase_kind(k), k);

    /* The legacy accessors work unchanged: the slot argument is the kind,
     * exactly as it always was. */
    layer_start("system", 1.0f, 1);
    for (int i = 0; i < 120; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++)
        CHECK(ncz_audio_layer_phase(k) > 0.f,
              "the compat path left kind %d at %g", k,
              (double)ncz_audio_layer_phase(k));
    /* And the vec4 the layer uploads holds all four. */
    float v[NCZ_AUDIO_PHASE_SLOTS];
    ncz_audio_layer_phase_vec(v);
    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++)
        CHECK(v[k] > 0.f, "the compat path left component %d at %g", k,
              (double)v[k]);
    ncz_audio_layer_shutdown();
}

/* A saver that registers slots gets exactly those: the layer holds
 * exactly `count` of them, in registration order, and the kinds it did
 * not register stay at 0. */
static void test_registration(void) {
    reset_to_compat();
    const char *names[] = {
        NCZ_AUDIO_PHASE_NAME_SPEED_BASS,
        NCZ_AUDIO_PHASE_NAME_TIME,
    };
    int n = ncz_audio_layer_phase_register(2, names);
    CHECK(n == 2, "the registration returned %d, not 2", n);
    CHECK(ncz_audio_layer_phase_count() == 2,
          "the layer holds %d slots, not the registered 2",
          ncz_audio_layer_phase_count());
    CHECK(ncz_audio_layer_phase_registered() == 1,
          "the layer does not report the registration");
    CHECK(ncz_audio_layer_phase_kind(0) == NCZ_AUDIO_PHASE_SPEED_BASS,
          "the first registered slot has kind %d",
          ncz_audio_layer_phase_kind(0));
    CHECK(ncz_audio_layer_phase_kind(1) == NCZ_AUDIO_PHASE_TIME,
          "the second registered slot has kind %d",
          ncz_audio_layer_phase_kind(1));
    CHECK(ncz_audio_layer_phase_kind(-1) == -1, "slot -1 has a kind");
    CHECK(ncz_audio_layer_phase_kind(2) == -1, "slot past the end has a kind");

    /* Only the registered slots move: the layer integrates the table it
     * was given, not the four canonical ones. */
    layer_start("system", 1.0f, 1);
    for (int i = 0; i < 120; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS) > 0.f,
          "the registered bass slot did not move (%g)",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS));
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_TIME) > 0.f,
          "the registered clock slot did not move (%g)",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_TIME));
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BRIGHT) == 0.f,
          "an unregistered kind moved to %g",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BRIGHT));
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_ENV) == 0.f,
          "an unregistered kind moved to %g",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_ENV));

    /* The uploaded vec4 keeps its documented layout (one component per
     * kind), so an unregistered kind uploads as 0. */
    float v[NCZ_AUDIO_PHASE_SLOTS];
    ncz_audio_layer_phase_vec(v);
    CHECK(v[NCZ_AUDIO_PHASE_SPEED_BASS] > 0.f,
          "the vec4 lost the registered bass component (%g)",
          (double)v[NCZ_AUDIO_PHASE_SPEED_BASS]);
    CHECK(v[NCZ_AUDIO_PHASE_TIME] > 0.f,
          "the vec4 lost the registered clock component (%g)",
          (double)v[NCZ_AUDIO_PHASE_TIME]);
    CHECK(v[NCZ_AUDIO_PHASE_SPEED_BRIGHT] == 0.f,
          "the vec4 carries an unregistered component (%g)",
          (double)v[NCZ_AUDIO_PHASE_SPEED_BRIGHT]);
    CHECK(v[NCZ_AUDIO_PHASE_SPEED_ENV] == 0.f,
          "the vec4 carries an unregistered component (%g)",
          (double)v[NCZ_AUDIO_PHASE_SPEED_ENV]);

    /* The registration-order accessor sees the same values. */
    CHECK(ncz_audio_layer_phase_at(0) ==
              ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS),
          "the registration-order accessor disagrees with the kind accessor");
    CHECK(ncz_audio_layer_phase_at(1) == ncz_audio_layer_phase(NCZ_AUDIO_PHASE_TIME),
          "the registration-order accessor disagrees with the kind accessor");
    CHECK(ncz_audio_layer_phase_at(-1) == 0.f, "slot -1 has a value");
    CHECK(ncz_audio_layer_phase_at(2) == 0.f, "slot past the end has a value");

    ncz_audio_layer_shutdown();
}

/* A refused registration changes nothing: the layer keeps the slots it
 * had and the caller gets -1. */
static void test_registration_refused(void) {
    reset_to_compat();
    const char *two[] = {NCZ_AUDIO_PHASE_NAME_SPEED_BASS,
                         NCZ_AUDIO_PHASE_NAME_TIME};
    CHECK(ncz_audio_layer_phase_register(2, two) == 2, "the setup failed");

    /* Too many slots: the count is bounded. */
    const char *many[NCZ_AUDIO_PHASE_MAX_SLOTS + 1];
    for (int i = 0; i <= NCZ_AUDIO_PHASE_MAX_SLOTS; i++)
        many[i] = NCZ_AUDIO_PHASE_NAME_TIME;
    CHECK(ncz_audio_layer_phase_register(NCZ_AUDIO_PHASE_MAX_SLOTS + 1, many) == -1,
          "an over-full registration was accepted");
    CHECK(ncz_audio_layer_phase_count() == 2,
          "a refused registration changed the slot count to %d",
          ncz_audio_layer_phase_count());

    /* Zero slots and no name list are refused too. */
    CHECK(ncz_audio_layer_phase_register(0, two) == -1,
          "a zero-slot registration was accepted");
    CHECK(ncz_audio_layer_phase_register(2, NULL) == -1,
          "a registration without names was accepted");
    CHECK(ncz_audio_layer_phase_count() == 2,
          "a refused registration changed the slot count to %d",
          ncz_audio_layer_phase_count());

    /* An unknown name is refused. */
    const char *unknown[] = {"speed_quux"};
    CHECK(ncz_audio_layer_phase_register(1, unknown) == -1,
          "an unknown slot name was accepted");
    /* A duplicate name is refused. */
    const char *dup[] = {NCZ_AUDIO_PHASE_NAME_TIME, NCZ_AUDIO_PHASE_NAME_TIME};
    CHECK(ncz_audio_layer_phase_register(2, dup) == -1,
          "a duplicate slot name was accepted");
    /* A NULL name is refused. */
    const char *nullname[] = {NULL};
    CHECK(ncz_audio_layer_phase_register(1, nullname) == -1,
          "a NULL slot name was accepted");
    CHECK(ncz_audio_layer_phase_count() == 2,
          "a refused registration changed the slot count to %d",
          ncz_audio_layer_phase_count());

    /* The layer still works with the slots it has. */
    layer_start("system", 1.0f, 1);
    for (int i = 0; i < 60; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS) > 0.f,
          "the layer stopped integrating after a refused registration");
    ncz_audio_layer_shutdown();
}

/* The slot table is fixed once the layer has integrated a frame: a later
 * registration with a different set is refused, and the same set again is
 * accepted (a saver whose init runs twice asks for the same slots). */
static void test_registration_after_start(void) {
    reset_to_compat();
    const char *two[] = {NCZ_AUDIO_PHASE_NAME_SPEED_BASS,
                         NCZ_AUDIO_PHASE_NAME_TIME};
    CHECK(ncz_audio_layer_phase_register(2, two) == 2, "the setup failed");
    layer_start("system", 1.0f, 1);
    ncz_audio_layer_tick();

    /* The same set again: not a change, so it is accepted. */
    CHECK(ncz_audio_layer_phase_register(2, two) == 2,
          "the same registration was refused after the first frame");
    /* A different set: refused, and the table is untouched. */
    const char *other[] = {NCZ_AUDIO_PHASE_NAME_SPEED_ENV};
    CHECK(ncz_audio_layer_phase_register(1, other) == -1,
          "a late registration with a different set was accepted");
    CHECK(ncz_audio_layer_phase_count() == 2,
          "a refused late registration changed the slot count to %d",
          ncz_audio_layer_phase_count());
    CHECK(ncz_audio_layer_phase_kind(0) == NCZ_AUDIO_PHASE_SPEED_BASS,
          "a refused late registration changed the first slot's kind");
    ncz_audio_layer_shutdown();
}

/* Re-init: a fresh run after a shutdown keeps the registered slots and
 * starts the phase from zero again. */
static void test_reinit(void) {
    reset_to_compat();
    const char *three[] = {NCZ_AUDIO_PHASE_NAME_SPEED_BASS,
                           NCZ_AUDIO_PHASE_NAME_SPEED_BRIGHT,
                           NCZ_AUDIO_PHASE_NAME_TIME};
    CHECK(ncz_audio_layer_phase_register(3, three) == 3, "the setup failed");

    layer_start("system", 1.0f, 1);
    for (int i = 0; i < 120; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    float first = ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS);
    CHECK(first > 0.f, "the first run did not move the phase (%g)", (double)first);
    ncz_audio_layer_shutdown();

    /* A shutdown leaves the phase at zero but keeps the slots: what slots
     * a saver needs is the saver's own declaration. */
    CHECK(ncz_audio_layer_phase_count() == 3,
          "a shutdown changed the slot count to %d",
          ncz_audio_layer_phase_count());
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS) == 0.f,
          "a shutdown left the phase at %g",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS));

    /* The next run starts from zero and moves again. */
    layer_start("system", 1.0f, 1);
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS) == 0.f,
          "the re-init started at %g instead of zero",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS));
    CHECK(ncz_audio_layer_phase_count() == 3,
          "the re-init holds %d slots, not 3",
          ncz_audio_layer_phase_count());
    for (int i = 0; i < 120; i++) {
        g_fake_now += 1.0 / 60.0;
        ncz_audio_layer_tick();
    }
    CHECK(ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS) > 0.f,
          "the re-init did not move the phase (%g)",
          (double)ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_BASS));
    ncz_audio_layer_shutdown();
}

/* The phase uniform reaches the shaders only through u_ncz_audio_on: every
 * source that reads u_ncz_audio_phase must gate it on the flag (the term is
 * multiplied by a factor that is 0 when the layer is off). */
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

/* A copy of `src` with C/GLSL comments removed, so a structural check cannot
 * be fooled by a comment that quotes the code it replaced (and so a comment
 * that mentions a form is not mistaken for a use of it). */
static char *strip_comments(const char *src) {
    size_t n = strlen(src);
    char *out = malloc(n + 1);
    if (!out) { fails++; return NULL; }
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') i++;
            if (i < n) out[o++] = '\n';
        } else if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) i++;
            i++;                       /* step onto the '/' */
            out[o++] = ' ';
        } else if (src[i] == '"') {    /* keep strings verbatim: C sources
                                        * embed GLSL in them */
            out[o++] = src[i];
            for (i++; i < n; i++) {
                out[o++] = src[i];
                if (src[i] == '\\' && i + 1 < n) { out[o++] = src[++i]; continue; }
                if (src[i] == '"') break;
            }
        } else {
            out[o++] = src[i];
        }
    }
    out[o] = 0;
    return out;
}

static void check_phase_gated(const char *path, int fractasia) {
    char *s = slurp(path);
    if (!s) return;
    if (fractasia) {
        /* The in-house driver integrates on the CPU and adds the slot to the
         * time it uploads; the shaders themselves never read the phase. */
        CHECK(strstr(s, "ncz_audio_layer_phase(NCZ_AUDIO_PHASE_SPEED_ENV)") !=
                  NULL,
              "%s: does not add its integrated speed phase", path);
        CHECK(strstr(s, "FS->speed * aspeed") == NULL,
              "%s: still rescales u_speed by the audio factor", path);
        CHECK(strstr(s, "glUniform1f(s->locs.u_speed, FS->speed)") != NULL,
              "%s: u_speed is not the master speed", path);
        free(s);
        return;
    }
    /* A shader saver: it reads the uniform, gates every use on u_ncz_audio_on,
     * and no animation expression rescales absolute time by an audio factor.
     * Only code is inspected: a comment may quote the old form. */
    char *code = strip_comments(s);
    free(s);
    if (!code) return;
    CHECK(strstr(code, "u_ncz_audio_phase") != NULL,
          "%s: never reads u_ncz_audio_phase", path);
    /* Every use must be multiplied by the on factor, so the term is exactly
     * 0 when the layer is off (and the off frame is the pre-audio one). */
    int uses = 0;
    for (const char *q = strstr(code, "u_ncz_audio_phase"); q;
         q = strstr(q + 1, "u_ncz_audio_phase")) {
        const char *eol = strchr(q, ';');
        const char *bol = q;
        while (bol > code && bol[-1] != '\n' && bol[-1] != ';') bol--;
        size_t len = eol ? (size_t)(eol - bol) : strlen(bol);
        CHECK(memmem(bol, len, "aon", 3) != NULL,
              "%s: an ungated use of u_ncz_audio_phase (not multiplied by the "
              "on factor)", path);
        uses++;
    }
    CHECK(uses > 0, "%s: no use of the phase outside a comment", path);
    CHECK(strstr(code, "u_ncz_audio_on") != NULL,
          "%s: uses the phase without the on flag", path);
    /* ...and the animating time is master + phase, never master * factor:
     * the three expressions the defect was written as must be gone. */
    CHECK(strstr(code, "iTime * 0.04 * apulse") == NULL,
          "%s: still rescales iTime by the pulse factor", path);
    CHECK(strstr(code, "iTime * speed * 0.30 * apulse") == NULL,
          "%s: still rescales the grid scroll by the pulse factor", path);
    CHECK(strstr(code, "* rain_spd") == NULL,
          "%s: still rescales u_time by the rain factor", path);
    free(code);
}

static void test_shaders(void) {
    static const char *paths[] = {
        "vendor/xshadertoy/glsl/neonhorizon.glsl",
        "vendor/hyprsaver/shaders/matrix.frag",
    };
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++)
        check_phase_gated(paths[i], 0);

    /* fractasia applies the phase on the CPU side: the time it uploads is
     * t + phase, and u_speed is no longer rescaled by the audio. */
    check_phase_gated("src/fractasia/gles3_fractasia.c", 1);

    /* The uniform is declared by every preamble a saver compiles against. */
    static const char *decls[] = {
        "src/fractasia/fractasia_data.c",
        "src/xst_core.c",
        "src/hyprsaver_prepare.h",
    };
    for (size_t i = 0; i < sizeof decls / sizeof decls[0]; i++) {
        char *d = slurp(decls[i]);
        if (!d) continue;
        CHECK(strstr(d, "u_ncz_audio_phase") != NULL,
              "%s: does not declare the phase uniform", decls[i]);
        free(d);
    }
}

int main(int argc, char **argv) {
    SRC_ROOT = getenv("NCZ_SRC_ROOT");
    if (!SRC_ROOT || !*SRC_ROOT)
        SRC_ROOT = (argc > 1) ? argv[1] : ".";

    setenv("NCZ_AUDIO_SYNTHETIC", "1", 1);
    setenv("NCZ_AUDIO_TEMPO", "120", 1);
    setenv("NCZ_AUDIO_SEED", "305419896", 1); /* 0x12345678 */

    test_old_form_violates();
    check_run(60.0);
    check_run(144.0);
    test_gate_zero();
    test_compat_path();
    test_registration();
    test_registration_refused();
    test_registration_after_start();
    test_reinit();
    test_shaders();

    ncz_audio_layer_shutdown();
    if (fails) {
        fprintf(stderr, "audio-phase: %d failure(s)\n", fails);
        return 1;
    }
    printf("audio-phase: speed mappings integrate a bounded, monotone phase "
           "at 60 Hz and 144 Hz for ten minutes, and stay at 0.0 with the "
           "layer off\n");
    return 0;
}
