/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_uniforms.c - see ncz_audio_uniforms.h. */
#include "ncz_audio_uniforms.h"
#include "ncz_audio_layer.h"
#include "ncz_audio_bus.h"
#include "ncz_render.h"

#include <string.h>

/* Per-program uniform locations. The five names are resolved through the
 * shared uniform-location cache (ncz_render.c), which keys an entry by
 * (program, name) and remembers an absent name as -1: one driver query per
 * program per name for the life of the program, and a table that never hands
 * out another program's location. It used to be a private fixed table here;
 * the shared cache is the same policy with one implementation and a unit test
 * (tests/test_uniform_cache.c). */
static NczUniformCache g_locs;
static int g_locs_ready;

static int audio_gl_lookup(void *ctx, unsigned int prog, const char *name) {
    (void)ctx;
    return glGetUniformLocation((GLuint)prog, name);
}

static void locs_ensure(void) {
    if (g_locs_ready) return;
    ncz_uniform_init(&g_locs, audio_gl_lookup, NULL, NULL, 0);
    g_locs_ready = 1;
}

void ncz_audio_uniforms_cache_reset(void) {
    ncz_uniform_init(&g_locs, audio_gl_lookup, NULL, NULL, 0);
    g_locs_ready = 1;
}

void ncz_audio_uniforms_snapshot(NczAudioUniforms *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    int on = ncz_audio_layer_on();
    const NczAudioSignals *s = ncz_audio_layer_signals();
    /* The four band signals are pre-scaled by the global audio-intensity so a
     * shader's naive `neutral + k*s` mapping respects the global control; the
     * engine's limiter already bounded kick/snare/drive before this snapshot.
     * Every field is zero when the layer is off, so the upload cannot change
     * the frame. */
    float k = on ? ncz_audio_layer_intensity() : 0.0f;
    if (s && on) {
        out->audio[0] = s->bass * k;
        out->audio[1] = s->mid * k;
        out->audio[2] = s->treble * k;
        out->audio[3] = s->onset_env * k;
        out->beat[0] = s->beat_phase;
        out->beat[1] = s->bpm;
    }
    /* The integrated audio phase (ncz_audio_layer.h). It is already exactly
     * zero with the layer off, intensity 0 or no opt-in, and it is not scaled
     * by the intensity here: the integral itself is (the rate it integrates
     * is), so scaling it again would double-apply the depth.
     *
     * Only the slots the saver registered carry a value: a slot nobody
     * registered reads 0.0f and is uploaded as 0.0f, so the uniform holds
     * exactly the registered slots (plus the zeros of the vec4 layout the
     * shaders read). */
    ncz_audio_layer_phase_vec(out->phase);
    if (!on)
        for (int i = 0; i < NCZ_AUDIO_PHASE_SLOTS; i++) out->phase[i] = 0.0f;
    out->on = on ? 1 : 0;
    if (on)
        out->wave_len = ncz_audio_layer_waveform(out->wave, NCZ_AUDIO_WAVE_LEN);
}

void ncz_audio_uniforms_upload(GLuint prog) {
    if (!prog) return;
    locs_ensure();
    GLint l_audio = ncz_uniform(&g_locs, prog, "u_ncz_audio");
    GLint l_beat  = ncz_uniform(&g_locs, prog, "u_ncz_beat");
    GLint l_on    = ncz_uniform(&g_locs, prog, "u_ncz_audio_on");
    GLint l_wave  = ncz_uniform(&g_locs, prog, "u_ncz_wave");
    GLint l_phase = ncz_uniform(&g_locs, prog, "u_ncz_audio_phase");
    if (l_audio < 0 && l_beat < 0 && l_on < 0 && l_wave < 0 && l_phase < 0)
        return; /* shader declares none of them */

    NczAudioUniforms u;
    ncz_audio_uniforms_snapshot(&u);
    if (l_audio >= 0)
        glUniform4f(l_audio, u.audio[0], u.audio[1], u.audio[2], u.audio[3]);
    if (l_beat >= 0)
        glUniform2f(l_beat, u.beat[0], u.beat[1]);
    if (l_on >= 0)
        glUniform1i(l_on, u.on);
    if (l_phase >= 0)
        glUniform4f(l_phase, u.phase[0], u.phase[1], u.phase[2], u.phase[3]);
    if (l_wave >= 0 && u.wave_len > 0)
        glUniform1fv(l_wave, NCZ_AUDIO_WAVE_LEN, u.wave);
}
