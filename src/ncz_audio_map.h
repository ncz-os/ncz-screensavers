/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_audio_map.h - pure, GPU-free mapping of the shared bus signals to the
 * uniform values an audio-reactive saver consumes (docs/AUDIO-REACTIVITY.md).
 *
 * The bus types come from the shared engine (src/ncz_audio_bus.h). Every
 * mapping is monotone from `neutral` (audio off, intensity 0, or no drive) up
 * to `hi` at full drive and intensity 1:
 *
 *   value = neutral + intensity * (hi - neutral) * drive(s)
 *
 * so a value always lies in [neutral, hi] and equals neutral exactly when the
 * layer is off or the intensity is 0. That is what the audio-off gate relies
 * on. Mappings are unit-tested without a GL context in tests/test_audio_map.c.
 */
#ifndef NCZ_AUDIO_MAP_H
#define NCZ_AUDIO_MAP_H

#include "ncz_audio_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NCZ_AMAP_BH_EXPOSURE = 0,   /* blackhole: disk + glow brightness   */
    NCZ_AMAP_BH_JET,            /* blackhole: jet duty envelope        */
    NCZ_AMAP_FRACT_EXPOSURE,    /* fractasia: palette pulse            */
    NCZ_AMAP_FRACT_SPEED,       /* fractasia: zoom/motion breathing    */
    NCZ_AMAP_NEON_PULSE,        /* neonhorizon: sun/grid pulse rate    */
    NCZ_AMAP_NEON_ZOOM,         /* neonhorizon: zoom breathing         */
    NCZ_AMAP_OSC_AMP,           /* oscilloscope: trace amplitude       */
    NCZ_AMAP_RAIN_SPEED,        /* digitalrain: stream speed           */
    NCZ_AMAP_RAIN_BRIGHT,       /* digitalrain: stream brightness      */
    NCZ_AMAP_AURORA_BAND,       /* aurora: band intensity              */
    NCZ_AMAP_PLASMA_BRIGHT,     /* plasma: brightness                  */
    NCZ_AMAP_KALEIDO_WARP,      /* kaleidoscope: warp magnitude        */
    NCZ_AMAP__COUNT
} ncz_audio_map_id;

typedef struct {
    const char *id;        /* stable id used in docs and tests        */
    const char *saver;     /* catalog id the mapping belongs to       */
    const char *input;     /* documented signal blend                 */
    float       lo;        /* inclusive lower bound of the output     */
    float       hi;        /* inclusive upper bound of the output     */
    float       neutral;   /* output when off or intensity == 0       */
    const char *use;       /* where the value is applied              */
} ncz_audio_map_def;

/* One row per id; NCZ_AMAP__COUNT entries. */
extern const ncz_audio_map_def ncz_audio_maps[];

const ncz_audio_map_def *ncz_audio_map_get(ncz_audio_map_id id);

/* Blend of the bus fields this mapping reads, always 0..1. Independent of the
 * global intensity: multiplying by it is the caller's (map_value's) job. */
float ncz_audio_map_drive(ncz_audio_map_id id, const NczAudioSignals *s);

/* The mapped value. `on` is ncz_audio_layer_on(); `intensity` is clamped to
 * [0,1]. Returns the neutral value when !s, !on, or intensity <= 0. */
float ncz_audio_map_value(ncz_audio_map_id id, const NczAudioSignals *s,
                          float intensity, int on);

#ifdef __cplusplus
}
#endif
#endif /* NCZ_AUDIO_MAP_H */
