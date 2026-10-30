/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_layer.h - the framework-facing wrapper around the shared engine
 * in src/ncz_audio_bus.[ch] (docs/AUDIO-REACTIVITY.md).
 *
 * The engine is saver-agnostic; this layer owns the one bus instance a saver
 * runs, reads the global options (`audio-reactive` and the depth,
 * `audio-intensity`) and publishes the limited signals to the saver through
 * ncz_audio_map / ncz_audio_uniforms.
 *
 * ONE ENGINE PER PROCESS (docs/AUDIO-REACTIVITY.md): a bus exists only for a
 * saver that opts in. A hack opts in by defining the weak hook
 * ncz_hack_audio_optin() (ncz_harness_cfg.h) and returning 1; the harness
 * passes that to ncz_audio_layer_configure_optin(). A hack with its own beat
 * engine
 * must never opt in -- a bus with a real source starts a capture child, so
 * two buses in one process would capture twice. No saver opts in yet, so with
 * every binary in the tree the layer creates no bus at all, whatever
 * audio-reactive says.
 * When `audio-reactive` is off nothing is created either (no bus, no capture
 * thread, no per-frame work beyond the off test).
 *
 * `on` means "react": the source is not off AND the depth is > 0. Consumers
 * multiply every term they add by `on` (or use ncz_audio_map_value(), whose
 * neutral handles it), so an off build is bit-identical to the pre-audio
 * frame. The engine's always-on limiter already bounds kick/snare/drive.
 *
 * Sources (docs/AUDIO-REACTIVITY.md):
 *   off     no bus at all; savers render as before
 *   system  PipeWire output monitor; without capture support or when it is
 *           unavailable/silent the engine falls back to the virtual beat with
 *           one log line, so the values follow the virtual beat exactly as
 *           the engine documents it
 *   mic     the default microphone (same quiet fallback)
 */
#ifndef NCZ_AUDIO_LAYER_H
#define NCZ_AUDIO_LAYER_H

#include "ncz_options.h"
#include "ncz_audio_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Global option names and defaults, shared by the harness, the launcher and
 * the docs. audio-reactive also exists in the GSettings schema. */
#define NCZ_AUDIO_OPT_MODE      "audio-reactive"
#define NCZ_AUDIO_OPT_INTENSITY "audio-intensity"
#define NCZ_AUDIO_MODE_DEFAULT      "off"
#define NCZ_AUDIO_INTENSITY_DEFAULT 0.5f
#define NCZ_AUDIO_MODES         "off,system,mic"

/* "off", "system" or "mic" -> NczAudioOpts.audio (0, 1, 2); -1 when the name
 * is not a mode (the caller then keeps its default). Pure. */
int ncz_audio_layer_mode_code(const char *mode);

/* Read `audio-reactive` / `audio-intensity` from the resolved option set and
 * create the engine bus, but only when the saver opted in and the mode is not
 * off. Called once by the harness after cfg init; a second call is a no-op.
 * Does nothing at all when the mode is off (or the depth is 0), so an off run
 * never creates a bus.
 *
 * ncz_audio_layer_configure() is the backward-compatible entry point: it takes
 * no opt-in argument and behaves like the two-argument
 * ncz_audio_layer_configure_optin() with `opt_in` = 0, so an existing caller
 * that knows nothing about opting in never gets a bus. The harness calls the
 * _optin() form with the hack's ncz_hack_audio_optin() result. */
void ncz_audio_layer_configure(const ncz_opts *o);
void ncz_audio_layer_configure_optin(const ncz_opts *o, int opt_in);

/* Debugging/preview switches, read once by configure:
 *   NCZ_AUDIO_SYNTHETIC=1  keep the reaction but never capture: the virtual
 *                          beat only, so a preview is reproducible
 *   NCZ_AUDIO_SEED=<n>     virtual-beat seed (default 0x5eed5eed)
 *   NCZ_AUDIO_TEMPO=<bpm>  virtual-beat tempo, 60..180 (default: auto)
 * They are read by ncz_audio_layer_configure() through the environment of
 * the process; there is no separate entry point. */

/* Frame-time rule for ncz_audio_layer_tick(): the engine advances by the real
 * wall-clock time between frames, so the beat runs at the same tempo on a
 * 60 Hz and on a 144 Hz display.
 *   NCZ_AUDIO_DT_MIN   when the clock did not advance (dt <= 0, or below this
 *                      floor, e.g. a coarse clock), the tick advances by this
 *                      much so the virtual clock never stalls at t=0
 *   NCZ_AUDIO_DT_MAX   a larger gap (a slow EGL init, a suspend, a debugger
 *                      stop) advances by at most this much, so the engine does
 *                      not jump. The engine clamps to the same bound. */
#define NCZ_AUDIO_DT_MIN 0.001f  /* 1 ms */
#define NCZ_AUDIO_DT_MAX 0.25f   /* 250 ms */

/* Advance the bus by the wall-clock delta since the previous call. Called
 * once per frame from the harness main loop; a cheap no-op when off. */
void ncz_audio_layer_tick(void);

/* Who advances the bus. A saver that reads the layer from its own frame loop
 * calls ncz_audio_layer_set_owned(1) right after its (opted-in) configure, so
 * the harness does not advance the same bus a second time per frame. Without
 * a bus the flag changes nothing: tick() is a no-op. */
int  ncz_audio_layer_owned(void);
void ncz_audio_layer_set_owned(int owned);

/* The same, with an explicit delta in seconds. Negative and NaN deltas count
 * as "the clock did not advance". Used by the tests to drive a simulated
 * display refresh rate without sleeping; the harness uses ncz_audio_layer_tick. */
void ncz_audio_layer_tick_dt(float dt);

/* Replace the time source (monotonic seconds). NULL restores the default
 * CLOCK_MONOTONIC reading. For tests. */
typedef double (*ncz_audio_clock_fn)(void);
void ncz_audio_layer_set_test_clock(ncz_audio_clock_fn fn);

/* ------------------------------------------------------------------------
 * Audio phase: how much *extra* time the audio has bought a speed mapping.
 *
 * A speed mapping must change a rate, never rescale absolute time. Writing
 * `iTime * factor` makes every change of the factor jump the animation by
 * (factor change) * elapsed time, and the jump grows for as long as the saver
 * runs (at t = 1000 s a 1.0 -> 1.45 beat moves a striped sun by ~18 periods
 * in one frame). The layer therefore integrates, once per frame and with the
 * same clamped delta the bus gets:
 *
 *   phase = INT (factor(t) - neutral) dt
 *
 * and a saver writes `master_time + phase`, which is exactly the master
 * expression when the phase is 0 (x + 0.0 == x). The factor is the mapping's
 * own [neutral, hi] range times its drive (so phase is 0 whenever the mapping
 * is at its neutral). Audio off, intensity 0 or a saver that did not opt in
 * keeps every slot at exactly 0.0f.
 *
 *   NCZ_AUDIO_PHASE_SPEED_BASS    neon-pulse:   INT 0.45 * bass dt
 *                                 (neonhorizon: iTime + 0.45 * phase.x * aon)
 *   NCZ_AUDIO_PHASE_SPEED_BRIGHT  digitalrain:  INT 0.80 * bass dt
 *                                 (matrix.frag: u_time + phase.y * aon)
 *   NCZ_AUDIO_PHASE_SPEED_ENV     fractasia:    INT 0.25 * (0.5 mid + 0.5
 *                                 treble) dt; the saver adds it to the u_time
 *                                 it uploads and leaves u_speed alone
 *   NCZ_AUDIO_PHASE_TIME          INT dt while reacting (the saver-side
 *                                 master time moves only with this, so its
 *                                 arithmetic is exact)
 *
 * Each slot's rate is exactly the excursion (mapping - 1) its saver's factor
 * declares, so no frame can move the animation by more than that factor's
 * own upper bound times dt.
 * ------------------------------------------------------------------------ */
enum {
    NCZ_AUDIO_PHASE_SPEED_BASS = 0,
    NCZ_AUDIO_PHASE_SPEED_BRIGHT,
    NCZ_AUDIO_PHASE_SPEED_ENV,
    NCZ_AUDIO_PHASE_TIME,
    NCZ_AUDIO_PHASE_SLOTS
};

/* The canonical phase slot names a saver registers. A name says which
 * signal drives the slot: the layer integrates that slot's rate from the
 * matching bus signal (see the table above). The names are the slot
 * identities; the kind behind each name is the layer's business, so a
 * saver never hard-codes a rate. */
#define NCZ_AUDIO_PHASE_NAME_SPEED_BASS   "speed_bass"
#define NCZ_AUDIO_PHASE_NAME_SPEED_BRIGHT "speed_bright"
#define NCZ_AUDIO_PHASE_NAME_SPEED_ENV    "speed_env"
#define NCZ_AUDIO_PHASE_NAME_TIME         "time"

/* How many slots one registration may ask for. The layer allocates
 * exactly the number of slots a saver registers, and never more. */
#define NCZ_AUDIO_PHASE_MAX_SLOTS NCZ_AUDIO_PHASE_SLOTS

/* Register the phase slots this saver needs, before the layer integrates
 * its first frame (the harness calls it from the weak
 * ncz_hack_audio_phase_slots() hook, before it configures the layer).
 *
 * `names` holds `count` slot names, each one of the canonical names
 * above, and no name twice. The layer then holds exactly `count` slots
 * and integrates only those: a slot nobody registered stays at 0.0f and
 * is not uploaded.
 *
 * Returns the number of registered slots, or -1 when the request is
 * refused: a count outside 1..NCZ_AUDIO_PHASE_MAX_SLOTS (too many slots),
 * a name that is not canonical, or a duplicate name. A refused request
 * changes nothing.
 *
 * Registering the same set twice is not a change and returns the count
 * again (a saver whose init runs twice asks for the same slots); a
 * *different* set after the layer has integrated a frame is refused, since
 * the shaders have already been fed the old layout.
 *
 * A saver that registers nothing keeps the legacy behaviour: the layer
 * holds the four canonical slots and every legacy accessor below works
 * unchanged. That is the compatibility path. */
int ncz_audio_layer_phase_register(int count, const char *const *names);

/* Drop any registration and go back to the compatibility path (the four
 * canonical slots). A saver that changes its slots at runtime calls this
 * before it registers the new set; the tests use it to reach the
 * compatibility path from a registered state. */
void ncz_audio_layer_phase_reset(void);

/* How many phase slots the layer holds: the registered count, or the four
 * canonical slots on the compatibility path. */
int ncz_audio_layer_phase_count(void);

/* 1 when the saver registered its own slots, 0 on the compatibility path
 * (where the layer holds the four canonical slots). */
int ncz_audio_layer_phase_registered(void);

/* The kind (NCZ_AUDIO_PHASE_*) of the i-th slot of the table, in
 * registration order, or -1 when i is out of range. */
int ncz_audio_layer_phase_kind(int index);

/* The value of the i-th slot of the table, in registration order (0 when
 * i is out of range). */
float ncz_audio_layer_phase_at(int index);

/* One slot of the audio phase, in seconds (0 when nothing reacts, and 0
 * for a slot the saver did not register). The argument is the slot's
 * kind (NCZ_AUDIO_PHASE_SPEED_ENV), as it always was. */
float ncz_audio_layer_phase(int slot);
/* All slots, as the vec4 the layer uploads (NCZ_AUDIO_PHASE_SLOTS
 * entries; a slot that is not registered reads 0). */
void  ncz_audio_layer_phase_vec(float out[NCZ_AUDIO_PHASE_SLOTS]);

/* Limited signals; all-zero when the layer is off (never NULL). */
const NczAudioSignals *ncz_audio_layer_signals(void);

/* 1 when savers should react (source not off and depth > 0). */
int   ncz_audio_layer_on(void);
/* Global audio-intensity, 0..1. */
float ncz_audio_layer_intensity(void);
/* The configured source as a NczAudioOpts.audio code (0 off). */
int   ncz_audio_layer_audio(void);
/* 1 when a real audio capture is currently feeding the bus. */
int   ncz_audio_layer_audio_live(void);
/* 1 when a bus exists (i.e. the layer is not off). */
int   ncz_audio_layer_active(void);
/* Capture status for logs: "off", "system via parec", "system (not built)".. */
const char *ncz_audio_layer_status(void);

/* Up to n waveform samples, oldest first. Uses the live PCM window when
 * capture is running, else a synthetic trace driven by the virtual beat so
 * the oscilloscope still has a signal. Returns the number written. */
int ncz_audio_layer_waveform(float *out, int n);

void ncz_audio_layer_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif /* NCZ_AUDIO_LAYER_H */
