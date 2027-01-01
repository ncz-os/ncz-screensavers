/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_noise.h - endless noise colors, generated live. C99, no allocation, no
 * files; render() is safe on an audio thread. Call everything for one state
 * from one thread, or lock around it. Same seed and build = same samples.
 *
 * Each variant is a color by its definition (power per Hz), with slow movement
 * on top. Pure mode turns the movement off. These are synthesized renderings:
 * space carries no audible sound, and none of this is a recording of it. */
#ifndef NCZ_NOISE_H
#define NCZ_NOISE_H
#include <stdint.h>

#define NCZ_SECTIONS 10

typedef struct {
    const char *slug, *name, *color;
    const char *label;  /* "data-shaped" or "artistic" (the movement; pure mode is the bare color) */
    const char *source; /* what drives the movement */
    const char *credit; /* show it where the sound is offered; "" if none */
} NczNoiseInfo;

typedef struct { float b0, b1, b2, a1, a2; } NczBiquad;
typedef struct { NczBiquad c; float z1, z2; } NczSection;
typedef struct {
    uint64_t rng;
    float pink[7], leak, last;
    NczSection s[NCZ_SECTIONS];
} NczChannel;
typedef struct {
    int variant, pure, sections, cabin;
    float sr, gain_now, gain_step, filter_db;
    long frame, tick;   /* frames rendered; movement points drawn */
    NczChannel ch[2];
    NczSection move[2];
    uint64_t rng;       /* movement only */
    float rows[9], from, to; /* random movement */
} NczNoise;

int ncz_noise_count(void);
const NczNoiseInfo *ncz_noise_info(int variant);
void ncz_noise_init(NczNoise *n, int variant, double sample_rate, uint64_t seed);
/* 1 = the bare color, 0 = with movement (the default). Safe between renders. */
void ncz_noise_set_pure(NczNoise *n, int pure);
/* Interleaved stereo float within -1..1, about -22 LUFS at 44.1/48 kHz. */
void ncz_noise_render(NczNoise *n, float *out, int frames);
/* The slow movement's value 0..1 at time t (seconds); for tests and meters. */
float ncz_noise_movement(NczNoise *n, double t);
#endif
