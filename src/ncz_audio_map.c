/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_map.c - see ncz_audio_map.h. Pure C, no GL, no threads. */
#include "ncz_audio_map.h"

const ncz_audio_map_def ncz_audio_maps[NCZ_AMAP__COUNT] = {
    {"bh-exposure", "blackhole_gles3",
     "0.5*onset_env + 0.5*bass", 1.00f, 1.45f, 1.0f,
     "u_exposure (disk + glow brightness)"},
    {"bh-jet", "blackhole_gles3",
     "onset_env", 1.00f, 1.60f, 1.0f,
     "u_jet_duty (jet envelope)"},
    {"fract-exposure", "fractasia_gles3",
     "bass", 1.00f, 1.35f, 1.0f,
     "u_exposure (palette pulse)"},
    {"fract-speed", "fractasia_gles3",
     "0.5*mid + 0.5*treble", 1.00f, 1.25f, 1.0f,
     "u_speed (gentle zoom breathing)"},
    {"neon-pulse", "xshadertoy_neonhorizon_gles3",
     "bass", 1.00f, 1.45f, 1.0f,
     "sun/grid pulse rate multiplier"},
    {"neon-zoom", "xshadertoy_neonhorizon_gles3",
     "onset_env", 1.00f, 1.12f, 1.0f,
     "camera zoom multiplier (breathing)"},
    {"osc-amp", "hyprsaver_oscilloscope_gles3",
     "0.5*onset_env + 0.5*bass", 1.00f, 1.60f, 1.0f,
     "u_ncz_audio trace amplitude"},
    {"rain-speed", "hyprsaver_digitalrain_gles3",
     "bass", 1.00f, 1.80f, 1.0f,
     "stream speed multiplier"},
    {"rain-bright", "hyprsaver_digitalrain_gles3",
     "0.5*bass + 0.5*onset_env", 1.00f, 1.50f, 1.0f,
     "head brightness multiplier"},
    {"aurora-band", "hyprsaver_aurora_gles3",
     "0.5*treble + 0.5*bass", 1.00f, 1.50f, 1.0f,
     "band intensity multiplier"},
    {"plasma-bright", "hyprsaver_plasma_gles3",
     "bass", 1.00f, 1.45f, 1.0f,
     "brightness multiplier"},
    {"kaleido-warp", "hyprsaver_kaleidoscope_gles3",
     "onset_env", 1.00f, 1.70f, 1.0f,
     "warp magnitude multiplier"},
};

const ncz_audio_map_def *ncz_audio_map_get(ncz_audio_map_id id) {
    if (id < 0 || id >= NCZ_AMAP__COUNT) return 0;
    return &ncz_audio_maps[id];
}

static float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

float ncz_audio_map_drive(ncz_audio_map_id id, const NczAudioSignals *s) {
    if (!s) return 0.f;
    float bass = clamp01(s->bass);
    float mid = clamp01(s->mid);
    float treble = clamp01(s->treble);
    float onset = clamp01(s->onset_env);
    switch (id) {
    case NCZ_AMAP_BH_EXPOSURE:    return clamp01(0.5f * onset + 0.5f * bass);
    case NCZ_AMAP_BH_JET:         return onset;
    case NCZ_AMAP_FRACT_EXPOSURE: return bass;
    case NCZ_AMAP_FRACT_SPEED:    return clamp01(0.5f * mid + 0.5f * treble);
    case NCZ_AMAP_NEON_PULSE:     return bass;
    case NCZ_AMAP_NEON_ZOOM:      return onset;
    case NCZ_AMAP_OSC_AMP:        return clamp01(0.5f * onset + 0.5f * bass);
    case NCZ_AMAP_RAIN_SPEED:     return bass;
    case NCZ_AMAP_RAIN_BRIGHT:    return clamp01(0.5f * bass + 0.5f * onset);
    case NCZ_AMAP_AURORA_BAND:    return clamp01(0.5f * treble + 0.5f * bass);
    case NCZ_AMAP_PLASMA_BRIGHT:  return bass;
    case NCZ_AMAP_KALEIDO_WARP:   return onset;
    default:                      return 0.f;
    }
}

float ncz_audio_map_value(ncz_audio_map_id id, const NczAudioSignals *s,
                          float intensity, int on) {
    const ncz_audio_map_def *m = ncz_audio_map_get(id);
    if (!m) return 0.f;
    if (!s || !on || intensity <= 0.f) return m->neutral;
    if (intensity > 1.f) intensity = 1.f;
    float v = m->neutral + intensity * (m->hi - m->neutral) *
                                ncz_audio_map_drive(id, s);
    if (v < m->neutral) v = m->neutral;
    if (v > m->hi) v = m->hi;
    return v;
}
