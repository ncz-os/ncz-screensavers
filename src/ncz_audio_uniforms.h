/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_uniforms.h - upload the shared audio signals as GLSL uniforms
 * to any GLES3 shader-based saver (docs/AUDIO-REACTIVITY.md).
 *
 * Contract:
 *   uniform vec4  u_ncz_audio;    // (bass, mid, treble, onset_env)
 *   uniform vec2  u_ncz_beat;     // (beat_phase, bpm)
 *   uniform int   u_ncz_audio_on; // 1 while the layer reacts, else 0
 *   uniform float u_ncz_wave[64]; // mono waveform, oscilloscope only
 *   uniform vec4  u_ncz_audio_phase; // integrated audio phase, seconds:
 *                                 // (speed-bass, speed-bright, speed-env, dt)
 *
 * "Set only when the shader declares them": every location is resolved once
 * per program through the shared uniform-location cache (ncz_uniform() in
 * ncz_render.h); a shader that never references a name gets -1, and a
 * glUniform* on -1 is skipped (the compiler strips unused uniforms). With
 * audio-reactive=off the uploaded snapshot is an inactive zero, so
 * u_ncz_audio_on is 0 and every mapped value stays at its neutral.
 */
#ifndef NCZ_AUDIO_UNIFORMS_H
#define NCZ_AUDIO_UNIFORMS_H

#include <GLES3/gl32.h>

#include "ncz_audio_layer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NCZ_AUDIO_WAVE_LEN 64

/* One frame's worth of the values the upload would push for a program, with
 * no GL involved (tests/test_audio_layer.c diffs it against a neutral
 * snapshot to prove that an off layer uploads nothing that reacts). */
typedef struct {
    float audio[4];             /* bass, mid, treble, onset_env */
    float beat[2];              /* beat_phase, bpm */
    float phase[NCZ_AUDIO_PHASE_SLOTS]; /* integrated audio phase, seconds */
    int   on;                   /* u_ncz_audio_on */
    float wave[NCZ_AUDIO_WAVE_LEN];
    int   wave_len;             /* samples filled in `wave` */
} NczAudioUniforms;

/* The phase travels as one vec4, so the slot count is pinned here. */
_Static_assert(NCZ_AUDIO_PHASE_SLOTS == 4, "u_ncz_audio_phase is one vec4");

/* Fill `out` from the layer. Pure: reads the layer, touches no GL. */
void ncz_audio_uniforms_snapshot(NczAudioUniforms *out);

/* Upload the current limited bus snapshot to `prog`. Call right after
 * glUseProgram(prog). Safe to call when the layer is off.
 *
 * Locations are cached per (program, name) in the shared cache
 * (src/ncz_render.c); when its table is full the least recently used entry is
 * evicted, and a slot is always relabelled with its program and name together,
 * so an upload never uses another program's locations. */
void ncz_audio_uniforms_upload(GLuint prog);

/* Drop the per-program location cache (test hook; also valid after a context
 * loss, since locations belong to the program objects). */
void ncz_audio_uniforms_cache_reset(void);

#ifdef __cplusplus
}
#endif
#endif /* NCZ_AUDIO_UNIFORMS_H */
