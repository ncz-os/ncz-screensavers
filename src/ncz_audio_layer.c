/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_layer.c - see ncz_audio_layer.h. */
#define _POSIX_C_SOURCE 200809L
#include "ncz_audio_layer.h"
#ifdef NCZ_SDL
#include "ncz_platform.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static NczAudioBus *g_bus;
static int          g_on;
static float        g_intensity;
static int          g_audio;
static double       g_last;
static int          g_configured;
static int          g_owned;
static ncz_audio_clock_fn g_test_clock;  /* NULL: CLOCK_MONOTONIC */

/* Audio phase, integrated once per frame (docs/AUDIO-REACTIVITY.md, "Speed
 * mappings advance a phase"). Each slot accumulates an audio *rate* over the
 * same real frame delta the bus gets, so an audio-driven speed changes how
 * fast the picture moves, never where it is: a factor change moves the
 * derivative, not the position.
 *
 * The slots are dynamic: a saver registers the ones it needs (count + name)
 * and the layer holds exactly that many. Each registered slot names the
 * signal that drives it:
 *
 *   speed_bass    INT 0.45 * bass dt                neon-pulse
 *   speed_bright  INT 0.80 * bass dt                digitalrain
 *   speed_env     INT 0.25 * (0.5 mid + 0.5 treble) dt
 *                                               fractasia
 *   time          INT dt (seconds the bus has been reacting)
 *
 * where bass, mid and treble are the bus signals already scaled by the global
 * intensity, and each coefficient is the mapping's excursion (factor - 1), so
 * a slot's derivative never exceeds (hi - 1). See phase_step(). A slot stays
 * exactly 0.0 while the layer is off, at intensity 0 or for a saver that did
 * not opt in: nothing is integrated without a bus. A saver that registers no
 * slots gets the compatibility set (the four canonical slots), and one that
 * registers a subset gets exactly that subset integrated and uploaded. */
static int          g_phase_on;   /* 1 while a bus exists and integrates */

/* One phase slot of the layer's table: the name the saver registered it
 * under and the kind that says which signal drives it. The table is
 * allocated dynamically and holds exactly the slots a saver registered
 * (the four canonical ones on the compatibility path).
 *
 * The `name` field holds a canonical name (one of the
 * NCZ_AUDIO_PHASE_NAME_* constants), which is at most 12 characters
 * long, so it always fits the 32-byte field: the copy below never
 * truncates and never overflows. */
typedef struct {
    char  name[32];
    int   kind;    /* NCZ_AUDIO_PHASE_SPEED_BASS .. NCZ_AUDIO_PHASE_TIME */
    float value;   /* the integrated phase, seconds */
} NczAudioPhaseSlot;

/* The slot table: `g_slots` is NULL until the layer is configured (or
 * until a saver registers), and holds exactly `g_slot_count` entries. */
static NczAudioPhaseSlot *g_slots;
static int                g_slot_count;
/* 1 once a saver registered its own slots (the compatibility path keeps
 * the four canonical ones and leaves this 0). */
static int                g_slot_registered;
/* 1 once a frame has been integrated: the slot table is then fixed and a
 * registration is refused. */
static int                g_phase_started;

/* The kind behind a canonical slot name, or -1 for a name the layer does
 * not know. Pure. */
static int phase_kind_for_name(const char *name) {
    if (!name) return -1;
    if (!strcmp(name, NCZ_AUDIO_PHASE_NAME_SPEED_BASS))   return NCZ_AUDIO_PHASE_SPEED_BASS;
    if (!strcmp(name, NCZ_AUDIO_PHASE_NAME_SPEED_BRIGHT)) return NCZ_AUDIO_PHASE_SPEED_BRIGHT;
    if (!strcmp(name, NCZ_AUDIO_PHASE_NAME_SPEED_ENV))    return NCZ_AUDIO_PHASE_SPEED_ENV;
    if (!strcmp(name, NCZ_AUDIO_PHASE_NAME_TIME))         return NCZ_AUDIO_PHASE_TIME;
    return -1;
}

/* The canonical name of a kind ("" for an unknown kind). */
static const char *phase_name_for_kind(int kind) {
    switch (kind) {
        case NCZ_AUDIO_PHASE_SPEED_BASS:   return NCZ_AUDIO_PHASE_NAME_SPEED_BASS;
        case NCZ_AUDIO_PHASE_SPEED_BRIGHT: return NCZ_AUDIO_PHASE_NAME_SPEED_BRIGHT;
        case NCZ_AUDIO_PHASE_SPEED_ENV:    return NCZ_AUDIO_PHASE_NAME_SPEED_ENV;
        case NCZ_AUDIO_PHASE_TIME:         return NCZ_AUDIO_PHASE_NAME_TIME;
        default: return "";
    }
}

/* Allocate a table of exactly `count` slots, all zeroed. Returns NULL on
 * failure (the caller keeps the old table). */
static NczAudioPhaseSlot *phase_table_new(int count) {
    if (count <= 0) return NULL;
    NczAudioPhaseSlot *t = (NczAudioPhaseSlot *)calloc((size_t)count, sizeof *t);
    return t;
}

/* The compatibility table: the four canonical slots, in kind order, so the
 * legacy indices (NCZ_AUDIO_PHASE_SPEED_BASS = 0 .. TIME = 3) keep their
 * meaning. This is what a saver that registers nothing gets. */
static void phase_table_reset(void) {
    free(g_slots);
    g_slots = phase_table_new(NCZ_AUDIO_PHASE_SLOTS);
    g_slot_count = g_slots ? NCZ_AUDIO_PHASE_SLOTS : 0;
    if (!g_slots) return;
    for (int i = 0; i < NCZ_AUDIO_PHASE_SLOTS; i++) {
        snprintf(g_slots[i].name, sizeof g_slots[i].name, "%s",
                 phase_name_for_kind(i));
        g_slots[i].kind  = i;
        g_slots[i].value = 0.f;
    }
    g_slot_registered = 0;
}

/* The compatibility path: a saver that registers nothing gets the four
 * canonical slots, so every legacy accessor and the vec4 layout keep their
 * documented meaning. The table is built on first use, so the accessors
 * answer the same before and after the layer is configured. */
static void phase_ensure_table(void) {
    if (!g_slots) phase_table_reset();
}

/* The index of the slot with kind `kind`, or -1 when the saver did not
 * register it. The kind is the slot's identity: the legacy accessor takes
 * a kind (NCZ_AUDIO_PHASE_SPEED_ENV) and the uniform vec4 places each
 * slot at its kind's component, so a saver that registers a subset keeps
 * the documented vec4 layout (x = bass, y = bright, z = env, w = time). */
static int phase_index_of_kind(int kind) {
    for (int i = 0; i < g_slot_count; i++)
        if (g_slots[i].kind == kind) return i;
    return -1;
}

/* Zero every slot's value (the shape of the table is kept). */
static void phase_values_clear(void) {
    for (int i = 0; i < g_slot_count; i++) g_slots[i].value = 0.f;
}

/* The names of the current table as a kind list, for the idempotence check
 * below: a saver whose init runs twice (a reshape) asks for the same slots
 * again, and that must not be an error. */
static int phase_same_kinds(const int *kinds, int count) {
    if (count != g_slot_count) return 0;
    for (int i = 0; i < count; i++)
        if (g_slots[i].kind != kinds[i]) return 0;
    return 1;
}

int ncz_audio_layer_phase_register(int count, const char *const *names) {
    if (!names || count < 1 || count > NCZ_AUDIO_PHASE_MAX_SLOTS) {
        fprintf(stderr, "[audio] phase: bad slot count %d\n", count);
        return -1;
    }
    /* Resolve every name first, so a bad request changes nothing. */
    int kinds[NCZ_AUDIO_PHASE_MAX_SLOTS];
    for (int i = 0; i < count; i++) {
        int k = phase_kind_for_name(names[i]);
        if (k < 0) {
            fprintf(stderr, "[audio] phase: unknown slot name\n");
            return -1;
        }
        for (int j = 0; j < i; j++) {
            if (kinds[j] == k) {
                fprintf(stderr, "[audio] phase: duplicate slot name\n");
                return -1;
            }
        }
        kinds[i] = k;
    }
    phase_ensure_table();
    /* The table is fixed once a frame has been integrated: a later
     * registration would change what the shaders have already been fed.
     * Asking for exactly the same slots again is not a change (a saver
     * whose init runs twice, e.g. after a reshape), so it is allowed and
     * leaves the integrated values alone. */
    if (g_phase_started) {
        if (phase_same_kinds(kinds, count)) return count;
        fprintf(stderr, "[audio] phase: too late to register slots\n");
        return -1;
    }
    NczAudioPhaseSlot *t = phase_table_new(count);
    if (!t) {
        fprintf(stderr, "[audio] phase: out of memory\n");
        return -1;
    }
    for (int i = 0; i < count; i++) {
        /* The name is one of the NCZ_AUDIO_PHASE_NAME_* constants, so it
         * always fits the 32-byte field: no truncation, no overflow. */
        snprintf(t[i].name, sizeof t[i].name, "%s", names[i]);
        t[i].kind  = kinds[i];
        t[i].value = 0.f;
    }
    free(g_slots);
    g_slots           = t;
    g_slot_count      = count;
    g_slot_registered = 1;
    return count;
}

void ncz_audio_layer_phase_reset(void) {
    /* Dropping the registration is a change of the table, so it is refused
     * once the layer has integrated a frame (the shaders have already been
     * fed the old layout). */
    if (g_phase_started) {
        fprintf(stderr, "[audio] phase: too late to reset the slots\n");
        return;
    }
    phase_table_reset();
}

int ncz_audio_layer_phase_count(void) {
    phase_ensure_table();
    return g_slot_count;
}int ncz_audio_layer_phase_registered(void) {
    phase_ensure_table();
    return g_slot_registered;
}

int ncz_audio_layer_phase_kind(int index) {
    phase_ensure_table();
    if (index < 0 || index >= g_slot_count) return -1;
    return g_slots[index].kind;
}

/* The value of the i-th slot, in registration order. */
float ncz_audio_layer_phase_at(int index) {
    phase_ensure_table();
    if (index < 0 || index >= g_slot_count) return 0.f;
    return g_slots[index].value;
}

static double mono_now(void) {
#ifdef NCZ_SDL
    return ncz_now();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static double clock_now(void) { return g_test_clock ? g_test_clock() : mono_now(); }

static float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

int ncz_audio_layer_mode_code(const char *mode) {
    if (!mode) return -1;
    if (!strcmp(mode, "off")) return 0;
    if (!strcmp(mode, "system")) return 1;
    if (!strcmp(mode, "mic")) return 2;
    return -1;
}

static NczAudioBus *create_bus(int audio, float dynamics) {
    NczAudioOpts opts;
    memset(&opts, 0, sizeof opts);
    opts.dynamics = dynamics;
    opts.tempo = 0; /* auto: the engine draws 96..132 BPM */
    opts.audio = audio;

    uint32_t seed = 0x5eed5eedu;
    const char *se = getenv("NCZ_AUDIO_SEED");
    if (se && *se) seed = (uint32_t)strtoul(se, NULL, 0);
    const char *tp = getenv("NCZ_AUDIO_TEMPO");
    if (tp && *tp) {
        int bpm = atoi(tp);
        if (bpm >= 60 && bpm <= 180) opts.tempo = bpm;
    }
    return ncz_audio_bus_create(seed, &opts);
}

void ncz_audio_layer_configure(const ncz_opts *o) {
    /* Backward-compatible form: an old caller has no opt-in to declare, and a
     * saver must opt in before the layer ever creates a bus, so this form
     * never creates one. */
    ncz_audio_layer_configure_optin(o, 0);
}

void ncz_audio_layer_configure_optin(const ncz_opts *o, int opt_in) {
    if (g_configured) return; /* configure once per process */
    g_configured = 1;

    char mode[32] = NCZ_AUDIO_MODE_DEFAULT;
    float intensity = NCZ_AUDIO_INTENSITY_DEFAULT;
    if (o) {
        snprintf(mode, sizeof mode, "%s", ncz_opts_get(o, NCZ_AUDIO_OPT_MODE));
        intensity = (float)ncz_opts_get_float(o, NCZ_AUDIO_OPT_INTENSITY);
    } else {
        const char *e = getenv("NCZ_AUDIO_REACTIVE");
        snprintf(mode, sizeof mode, "%s", (e && *e) ? e : NCZ_AUDIO_MODE_DEFAULT);
        const char *iv = getenv("NCZ_AUDIO_INTENSITY");
        intensity = (iv && *iv) ? (float)atof(iv) : NCZ_AUDIO_INTENSITY_DEFAULT;
    }
    g_intensity = clamp01(intensity);

    /* An unknown mode is "off": the harness validates the option, this is the
     * belt-and-braces path for a raw environment variable. */
#ifdef NCZ_SDL
    int audio = 0;
    if (ncz_audio_layer_mode_code(mode) > 0)
        fprintf(stderr, "[audio] capture unavailable in the SDL backend\n");
#else
    int audio = ncz_audio_layer_mode_code(mode);
#endif
    int mode_off = (audio <= 0);
    if (mode_off) audio = 0;

    /* NCZ_AUDIO_SYNTHETIC=1 keeps the reaction but forces the virtual beat:
     * no capture, so a preview works without music and is reproducible. */
    const char *syn = getenv("NCZ_AUDIO_SYNTHETIC");
    if (syn && *syn && atoi(syn) != 0) audio = 0;

    g_audio = audio;
    g_on = (!mode_off && g_intensity > 0.f) ? 1 : 0;

    /* Off (or intensity 0) creates no engine at all: no bus, no capture
     * thread, and tick() returns immediately. That is the audio-off gate. */
    if (!g_on) {
        fprintf(stderr, "[audio] layer off (mode=%s intensity=%.2f)\n",
                mode, g_intensity);
        return;
    }

    /* One engine per process: a bus exists only for a saver that opted in.
     * A hack with its own beat engine never does (it would get two buses and,
     * with a real source, two capture children), and no saver opts in yet, so
     * the layer creates no bus for any binary in the tree. */
    if (!opt_in) {
        fprintf(stderr, "[audio] layer: this saver does not opt in; no engine "
                        "(mode=%s intensity=%.2f)\n", mode, g_intensity);
        g_on = 0;
        g_audio = 0;
        return;
    }

    /* depth is the single global control: the engine's dynamics and the
     * layer's on/off both come from it, so 0 would already be neutral. */
    g_bus = create_bus(audio, g_intensity);
    g_last = clock_now();
    /* The slot table is fixed from here on: a saver that registered its
     * own slots keeps them (the harness registers them before it
     * configures the layer), and a saver that registered none gets the
     * compatibility table (the four canonical slots). Either way the
     * values start at zero. */
    phase_ensure_table();
    phase_values_clear();
    g_phase_started = 0;
    g_phase_on = 1;
    if (!g_bus) {
        fprintf(stderr, "[audio] layer: no engine; savers stay at their neutral\n");
        g_on = 0;
        return;
    }
    fprintf(stderr, "[audio] layer source=%s intensity=%.2f capture=%s\n",
            audio == 1 ? "system" : audio == 2 ? "mic" : "virtual beat",
            g_intensity, ncz_audio_bus_status(g_bus));
}

/* Turn an elapsed time in seconds into the engine's step. A frame is clocked,
 * not counted: whatever the display refresh rate, the beat advances at real
 * time. The only substitutions are the two documented bounds -- a clock that
 * did not advance, and a gap far longer than any frame (see the header). */
static float layer_dt(float dt) {
    if (!(dt == dt) || dt < NCZ_AUDIO_DT_MIN) return NCZ_AUDIO_DT_MIN;
    if (dt > NCZ_AUDIO_DT_MAX) return NCZ_AUDIO_DT_MAX;
    return dt;
}

/* Advance the audio phase by one frame. `h` is the same clamped delta the bus
 * just consumed, so the phase and the beat always agree on how much time
 * passed. Each slot integrates an audio-driven *rate*, never a raw signal:
 * the factor is added as (neutral + depth * drive) - neutral, so the phase
 * only ever accumulates the difference the audio makes. The integrated rate
 * is the mapping's own excursion (factor - 1), which is already in
 * [0, hi - 1], so a frame can never move the picture by more than hi * dt
 * and the integral tracks the factor in both directions (it grows while the
 * beat pushes and shrinks back toward the master time when it lets go).
 * Nothing here runs without a bus, and with the raw rates at zero every slot
 * stays exactly 0.0f (the arithmetic below is exact at zero). */

static void phase_step(float h) {
    if (!g_bus || !g_phase_on) return;
    /* The table is fixed from the first integrated frame on: a later
     * registration would change what the shaders have already been fed. */
    g_phase_started = 1;
    const NczAudioSignals *s = ncz_audio_layer_signals();
    if (!s) return;
    /* The blend each speed mapping is built from (ncz_audio_map.c), with the
     * global intensity applied the way ncz_audio_map_value() applies it. */
    float k = ncz_audio_layer_intensity();
    float bass = clamp01(s->bass) * k;
    float mid  = clamp01(s->mid) * k;
    float treb = clamp01(s->treble) * k;
    /* The excursion (factor - 1) of each speed mapping, as the shaders and
     * gles3_fractasia.c write it:
     *   0.45  * bass                            neon-pulse   (factor 1 + 0.45 b)
     *   0.80  * bass                            rain-speed   (factor 1 + 0.80 b)
     *   0.25  * (0.5 mid + 0.5 treb)            fract-speed  (factor 1 + 0.25 m)
     * so each slot's derivative matches the bound the shader's own factor
     * declares: a frame can never move the picture by more than hi * dt. */
    float raw[3] = {
        0.45f * bass,
        0.80f * bass,
        0.25f * clamp01(0.5f * mid + 0.5f * treb),
    };
    /* Only the registered slots are integrated: a slot the saver did not
     * ask for is not even in the table, so it stays at 0.0f forever. */
    for (int i = 0; i < g_slot_count; i++) {
        NczAudioPhaseSlot *sl = &g_slots[i];
        switch (sl->kind) {
            case NCZ_AUDIO_PHASE_SPEED_BASS:
            case NCZ_AUDIO_PHASE_SPEED_BRIGHT:
            case NCZ_AUDIO_PHASE_SPEED_ENV:
                sl->value += raw[sl->kind] * h;
                break;
            case NCZ_AUDIO_PHASE_TIME:
                /* The clock slot is the master time itself: a saver can
                 * render with `phase.w + slot` and get exactly dt per frame,
                 * whatever the master clock's own resolution. */
                sl->value += h;
                break;
            default:
                break;   /* an unknown kind never integrates */
        }
    }
}

void ncz_audio_layer_tick_dt(float dt) {
    /* The frame loop has started: the slot table is fixed from here on, so a
     * late registration cannot change what the shaders have been fed. */
    if (g_configured) g_phase_started = 1;
    if (!g_bus || g_owned) return;
    float h = layer_dt(dt);
    ncz_audio_bus_update(g_bus, h);
    phase_step(h);
}

int  ncz_audio_layer_owned(void) { return g_owned; }
void ncz_audio_layer_set_owned(int owned) { g_owned = owned ? 1 : 0; }

void ncz_audio_layer_tick(void) {
    /* The frame loop has started: the slot table is fixed from here on, so a
     * late registration cannot change what the shaders have been fed. */
    if (g_configured) g_phase_started = 1;
    if (!g_bus || g_owned) return;
    double now = clock_now();
    float dt = (float)(now - g_last);
    g_last = now;
    /* The monotonic clock can resolve two ticks to the same instant (a coarse
     * clock, two ticks in one loop), and a sub-millisecond step keeps the
     * virtual beat pinned at t=0 forever: no kick is ever scheduled and every
     * onset-driven mapping stays at its neutral. So a zero (or tiny) delta
     * becomes NCZ_AUDIO_DT_MIN, not a whole 60 Hz frame; a real frame passes
     * through unchanged, so 120/144 Hz displays are not sped up. A long gap
     * (EGL init, suspend) is capped at NCZ_AUDIO_DT_MAX instead of jumping
     * the engine. */
    float h = layer_dt(dt);
    ncz_audio_bus_update(g_bus, h);
    phase_step(h);
}

/* Test hook: let a test drive the bus from its own simulated frame loop. A
 * saver that advances the bus itself uses ncz_audio_layer_set_owned() below;
 * both only matter when there is a bus, and both are reset by shutdown(). */
void ncz_audio_layer_set_test_clock(ncz_audio_clock_fn fn) {
    g_test_clock = fn;
    /* Keep the next tick from seeing the switch itself as elapsed time. */
    g_last = clock_now();
}

const NczAudioSignals *ncz_audio_layer_signals(void) {
    return ncz_audio_bus_signals(g_bus);
}

/* The legacy accessor: `slot` is a kind (NCZ_AUDIO_PHASE_SPEED_BASS ..
 * NCZ_AUDIO_PHASE_TIME), exactly as before. The value is the one of the
 * registered slot with that kind; a kind the saver did not register reads
 * 0.0f, and an out-of-range kind reads 0.0f. */
float ncz_audio_layer_phase(int slot) {
    if (slot < 0 || slot >= NCZ_AUDIO_PHASE_SLOTS) return 0.f;
    int i = phase_index_of_kind(slot);
    if (i < 0) return 0.f;
    return g_slots[i].value;
}

/* The whole table as the layer uploads it: one component per kind, in
 * kind order, so the vec4 the shaders read keeps its documented layout
 * (x = speed-bass, y = speed-bright, z = speed-env, w = time). A kind the
 * saver did not register is 0.0f: only the registered slots are sent. */
void ncz_audio_layer_phase_vec(float out[NCZ_AUDIO_PHASE_SLOTS]) {
    if (!out) return;
    for (int k = 0; k < NCZ_AUDIO_PHASE_SLOTS; k++) out[k] = 0.f;
    for (int i = 0; i < g_slot_count; i++) {
        int k = g_slots[i].kind;
        if (k < 0 || k >= NCZ_AUDIO_PHASE_SLOTS) continue;
        out[k] = g_slots[i].value;
    }
}

int   ncz_audio_layer_on(void) { return g_on; }
float ncz_audio_layer_intensity(void) { return g_intensity; }
int   ncz_audio_layer_audio(void) { return g_bus ? g_audio : 0; }
int   ncz_audio_layer_audio_live(void) { return g_bus ? ncz_audio_bus_audio_live(g_bus) : 0; }
int   ncz_audio_layer_active(void) { return g_bus ? 1 : 0; }
const char *ncz_audio_layer_status(void) {
    return g_bus ? ncz_audio_bus_status(g_bus) : "off";
}

int ncz_audio_layer_waveform(float *out, int n) {
    if (!out || n <= 0) return 0;
    int got = g_bus ? ncz_audio_bus_waveform(g_bus, out, n) : 0;
    if (got > 0) return got;
    /* No capture: a synthetic trace driven by the virtual beat, so the
     * oscilloscope still draws a moving signal while the layer reacts. */
    const NczAudioSignals *s = ncz_audio_layer_signals();
    float drive = s ? clamp01(s->drive) : 0.f;
    float phase = s ? s->beat_phase : 0.f;
    float amp = (0.20f + 0.80f * drive) * clamp01(g_intensity);
    for (int i = 0; i < n; i++) {
        float x = (n > 1) ? (float)i / (float)(n - 1) : 0.f;
        float v = 0.60f * sinf(2.f * (float)M_PI * (3.f * x + phase))
                + 0.30f * sinf(2.f * (float)M_PI * (7.f * x + phase * 1.31f) + 1.0f)
                + 0.10f * sinf(2.f * (float)M_PI * (11.f * x + phase * 0.7f) + 2.0f);
        out[i] = v * amp;
        if (out[i] < -1.f) out[i] = -1.f;
        if (out[i] > 1.f) out[i] = 1.f;
    }
    return n;
}

void ncz_audio_layer_shutdown(void) {
    if (g_bus) {
        ncz_audio_bus_destroy(g_bus);
        g_bus = NULL;
    }
    g_on = 0;
    g_audio = 0;
    g_last = 0.0;
    g_configured = 0;
    g_test_clock = NULL;
    g_owned = 0;
    /* The bus is gone, so nothing integrates any more: the phase starts
     * from zero again. The slot table itself stays: what slots a saver
     * needs is the saver's own declaration, not the bus's state, so a
     * re-init of the layer keeps the same slots (and a saver that
     * registers again with the same names is accepted). */
    phase_values_clear();
    g_phase_started = 0;
    g_phase_on = 0;
}
