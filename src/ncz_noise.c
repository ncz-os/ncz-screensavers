/* SPDX-License-Identifier: Apache-2.0 */
#include "ncz_noise.h"
#include <math.h>
#include <string.h>
#include "ncz_noise_data.h" /* generated: ALMA curves, grey filter, levels */

#define PI 3.14159265358979323846
#define BLOCK 64

/* Base generators, each a color by definition. */
enum { WHITE, PINK, BROWN, BLUE, VIOLET };
/* Extra fixed filters that are part of the variant's color. */
enum { NONE, LP6000, LP1800, LP250, GREY, GREEN, LP2500, LP9000 };
/* What moves it. */
enum { RANDOM, SPECTRUM, POWERLAW, ORBIT };

typedef struct {
    NczNoiseInfo info;
    int base, filter, drive, curve, cabin;
    float a, b;     /* RANDOM/SPECTRUM: seconds per point; POWERLAW: PSD exponent; ORBIT: e, seconds per orbit */
    float depth_db, filter_db;
} Variant;

#define ALMA "ALMA (ESO/NAOJ/NRAO), ALMA Sounds, CC BY 4.0, modified"
static const Variant V[] = {
 {{"cosmic-microwave-hiss-white","Cosmic Microwave Hiss (white)","white","artistic","slow random drift",""},
  WHITE,NONE,RANDOM,0,0, 6,0, 2,2},
 {{"radio-sky-soft-white","Radio Sky (soft white)","soft white","data-shaped","spectrum of ALMA Sounds clip ngc6334_1",ALMA},
  WHITE,LP6000,SPECTRUM,0,0, .5f,0, 3,3},
 {{"distant-jet-dark-white","Distant Jet (dark white)","dark white","data-shaped","power-law variability, PSD slope -2 (accreting black holes above the break)",""},
  WHITE,LP1800,POWERLAW,0,0, 2,0, 4,3},
 {{"stellar-wind-pink","Stellar Wind (pink)","pink","data-shaped","Kolmogorov -5/3 turbulence spectrum (solar wind)",""},
  PINK,NONE,POWERLAW,0,0, 5.f/3,0, 5,4},
 {{"galactic-rumble-brown","Galactic Rumble (brown)","brown","data-shaped","spectrum of ALMA Sounds clip sgrB_sounds1",ALMA},
  BROWN,NONE,SPECTRUM,2,0, .5f,0, 4,3},
 {{"black-hole-depths-deep-brown","Black Hole Depths (deep brown)","deep brown","data-shaped","flicker variability, PSD slope -1 (accreting black holes below the break)",""},
  BROWN,LP250,POWERLAW,0,0, 1,0, 5,0},
 {{"plasma-shimmer-blue","Plasma Shimmer (blue)","blue","data-shaped","spectrum of ALMA Sounds clip sgrB_sounds2",ALMA},
  BLUE,NONE,SPECTRUM,3,0, .25f,0, 3,3},
 {{"corona-shimmer-violet","Corona Shimmer (violet)","violet","artistic","slow random drift",""},
  VIOLET,NONE,RANDOM,0,0, 2,0, 3,3},
 {{"intergalactic-void-grey","Intergalactic Void (grey)","grey","artistic","slow random drift",""},
  WHITE,GREY,RANDOM,0,0, 12,0, 2,0},
 {{"spiral-arm-drone-green","Spiral Arm Drone (green)","green (informal)","data-shaped","spectrum of ALMA Sounds clip ngc6334_2",ALMA},
  WHITE,GREEN,SPECTRUM,1,0, 1,0, 3,3},
 {{"binary-orbit-waves-brown","Binary Orbit Waves (brown swell)","brown","data-shaped","orbit of the star S2 (e = 0.8846), one orbit per 20 s",""},
  BROWN,LP2500,ORBIT,0,0, .8846f,20, 12,0},
 {{"colliding-winds-pink","Colliding Winds (pink swell)","pink","data-shaped","orbit of WR 140 (e = 0.8993, Thomas et al. 2021), one orbit per 24 s",""},
  PINK,LP9000,ORBIT,0,0, .8993f,24, 12,0},
 {{"starship-cabin-brown","Starship Cabin (brown fan)","brown","artistic","fan resonances, slow random drift",""},
  BROWN,NONE,RANDOM,0,1, 5,0, .7f,0},
 {{"starship-vents-pink","Starship Vents (pink fan)","pink","artistic","fan resonances, slow random drift",""},
  PINK,NONE,RANDOM,0,1, 5,0, .7f,0},
};
#define COUNT ((int)(sizeof V / sizeof V[0]))
_Static_assert(COUNT == sizeof ncz_level / sizeof ncz_level[0], "one level per variant");

int ncz_noise_count(void) { return COUNT; }
const NczNoiseInfo *ncz_noise_info(int v) { return v >= 0 && v < COUNT ? &V[v].info : 0; }

static uint64_t next(uint64_t *s) /* xorshift64* */
{
    *s ^= *s >> 12; *s ^= *s << 25; *s ^= *s >> 27;
    return *s * 2685821657736338717ULL;
}
static float uniform(uint64_t *s) { return (float)(int32_t)(next(s) >> 32) * (1.f / 2147483648.f); }

/* RBJ cookbook biquads. kind: 0 low-pass, 1 high-pass, 2 peak, 3 low shelf, 4 high shelf, 5 band-pass */
static NczBiquad design(int kind, double f, double db, double q, double sr)
{
    if (f > .45 * sr) f = .45 * sr;
    double w = 2 * PI * f / sr, cs = cos(w), al = sin(w) / (2 * q), A = pow(10, db / 40), r = 2 * sqrt(A) * al;
    double b0, b1, b2, a0, a1, a2;
    switch (kind) {
    case 0: b0 = b2 = (1 - cs) / 2; b1 = 1 - cs; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
    case 1: b0 = b2 = (1 + cs) / 2; b1 = -(1 + cs); a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
    case 2: b0 = 1 + al * A; b1 = a1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a2 = 1 - al / A; break;
    case 3: b0 = A * ((A + 1) - (A - 1) * cs + r); b1 = 2 * A * ((A - 1) - (A + 1) * cs);
            b2 = A * ((A + 1) - (A - 1) * cs - r); a0 = (A + 1) + (A - 1) * cs + r;
            a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - r; break;
    case 4: b0 = A * ((A + 1) + (A - 1) * cs + r); b1 = -2 * A * ((A - 1) + (A + 1) * cs);
            b2 = A * ((A + 1) + (A - 1) * cs - r); a0 = (A + 1) - (A - 1) * cs + r;
            a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - r; break;
    default: b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
    }
    NczBiquad c = {(float)(b0 / a0), (float)(b1 / a0), (float)(b2 / a0), (float)(a1 / a0), (float)(a2 / a0)};
    return c;
}
static float run(NczSection *s, float x)
{
    float y = s->c.b0 * x + s->z1;
    s->z1 = s->c.b1 * x - s->c.a1 * y + s->z2;
    s->z2 = s->c.b2 * x - s->c.a2 * y;
    return y;
}

static void add(NczNoise *n, NczBiquad c)
{
    n->ch[0].s[n->sections].c = n->ch[1].s[n->sections].c = c;
    n->sections++;
}

/* Movement, 0..1. Random drives are called with rising t. */
float ncz_noise_movement(NczNoise *n, double t)
{
    const Variant *v = &V[n->variant];
    if (v->drive == ORBIT) { /* speed on a Kepler orbit, log scale */
        double e = v->a, M = 2 * PI * (fmod(t, v->b) / v->b) - PI, E = M + (M < 0 ? -e : e) * .85;
        for (int i = 0; i < 12; i++) E -= (E - e * sin(E) - M) / (1 - e * cos(E));
        double r = 1 - e * cos(E), lo = sqrt(2 / (1 + e) - 1), hi = sqrt(2 / (1 - e) - 1);
        return (float)(log(sqrt(2 / r - 1) / lo) / log(hi / lo));
    }
    if (v->drive == SPECTRUM) { /* along a measured spectrum and back */
        double at = fmod(t / v->a, 2 * (NCZ_CURVE - 1));
        if (at > NCZ_CURVE - 1) at = 2 * (NCZ_CURVE - 1) - at;
        int i = (int)at;
        if (i >= NCZ_CURVE - 1) i = NCZ_CURVE - 2;
        float u = (float)(at - i);
        return ncz_curve[v->curve][i] * (1 - u) + ncz_curve[v->curve][i + 1] * u;
    }
    /* RANDOM: a new point every a seconds. POWERLAW: octave-spaced rows
     * (row k holds for 0.1 * 2^k s) weighted for PSD ~ f^-a. */
    double step = v->drive == RANDOM ? v->a : .1;
    long tick = (long)(t / step) + 1;
    while (n->tick < tick) {
        n->from = n->to;
        if (v->drive == RANDOM) {
            n->to = .5f + .5f * uniform(&n->rng);
        } else {
            float sum = 0, norm = 0;
            for (int k = 0; k < 9; k++) {
                float w = powf(2.f, k * (v->a - 1) / 2);
                if (n->tick % (1L << k) == 0) n->rows[k] = uniform(&n->rng);
                sum += w * n->rows[k];
                norm += w * w;
            }
            float y = .5f + .5f * sum / sqrtf(norm);
            n->to = y < 0 ? 0 : y > 1 ? 1 : y;
        }
        n->tick++;
    }
    float u = (float)(t / step - (tick - 1));
    if (v->drive == RANDOM) u = u * u * (3 - 2 * u);
    return n->from * (1 - u) + n->to * u;
}

void ncz_noise_init(NczNoise *n, int variant, double sr, uint64_t seed)
{
    memset(n, 0, sizeof *n);
    n->variant = variant >= 0 && variant < COUNT ? variant : 0;
    n->sr = (float)sr;
    const Variant *v = &V[n->variant];
    uint64_t s = seed * 0x9E3779B97F4A7C15ULL + 1;
    n->ch[0].rng = next(&s) | 1;
    n->ch[1].rng = next(&s) | 1;
    n->rng = next(&s) | 1;
    add(n, design(1, 20, 0, .707, sr)); /* DC and rumble below hearing */
    switch (v->filter) {
    case LP6000: add(n, design(0, 6000, 0, .5, sr)); break;
    case LP1800: add(n, design(0, 1800, 0, .707, sr)); break;
    case LP250:  add(n, design(0, 250, 0, .5, sr)); break;
    case LP2500: add(n, design(0, 2500, 0, .5, sr)); break;
    case LP9000: add(n, design(0, 9000, 0, .5, sr)); break;
    case GREEN:  add(n, design(5, 500, 0, .7, sr)); break;
    case GREY:
        for (int i = 0; i < (int)(sizeof ncz_grey / sizeof ncz_grey[0]); i++)
            add(n, design((int)ncz_grey[i][0], ncz_grey[i][1], ncz_grey[i][2], ncz_grey[i][3], sr));
        break;
    default: break;
    }
    if (v->cabin) { /* last, so pure mode can leave them out */
        /* in pairs about 566 Hz, so the overall slope stays */
        add(n, design(2, 141, 4, 6, sr));
        add(n, design(2, 2263, 4, 6, sr));
        add(n, design(2, 283, 3, 6, sr));
        add(n, design(2, 1131, 3, 6, sr));
        n->cabin = 4;
    }
    n->from = n->to = .5f;
    n->move[0].c = n->move[1].c = design(2, 1000, 0, 1, sr);
    n->gain_now = ncz_level[n->variant][1];
}

void ncz_noise_set_pure(NczNoise *n, int pure) { n->pure = pure != 0; }

static float color(NczChannel *c, int base, float leak)
{
    float w = uniform(&c->rng), x = w;
    if (base == PINK || base == BLUE) { /* Paul Kellet's -3 dB/octave filter */
        float *b = c->pink;
        b[0] = .99886f * b[0] + w * .0555179f; b[1] = .99332f * b[1] + w * .0750759f;
        b[2] = .96900f * b[2] + w * .1538520f; b[3] = .86650f * b[3] + w * .3104856f;
        b[4] = .55000f * b[4] + w * .5329522f; b[5] = -.7616f * b[5] - w * .0168980f;
        x = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * .5362f) * .2f;
        b[6] = w * .115926f;
    }
    if (base == BROWN) { c->leak = leak * c->leak + w * .05f; return c->leak; } /* integral of white */
    if (base == BLUE || base == VIOLET) { float d = x - c->last; c->last = x; return d; } /* derivative */
    return x;
}

/* Every BLOCK frames: where the movement is, the gain to ramp to and the sweep. */
static void steer(NczNoise *n)
{
    const Variant *v = &V[n->variant];
    double t = n->frame / (double)n->sr;
    float target = ncz_level[n->variant][0], db = 0;
    if (!n->pure) {
        float m = ncz_noise_movement(n, t);
        target = ncz_level[n->variant][1] * powf(10.f, v->depth_db * (m - .5f) / 20);
        db = v->filter_db * (float)sin(2 * PI * t / 47); /* boost and cut alike: no lasting tilt */
        if (db != 0) n->move[0].c = n->move[1].c = design(2, 150 * pow(40, m), db, .8, n->sr);
    }
    n->filter_db = db;
    n->gain_step = (target - n->gain_now) / BLOCK;
}

void ncz_noise_render(NczNoise *n, float *out, int frames)
{
    const Variant *v = &V[n->variant];
    float leak = 1.f - (float)(2 * PI * 12 / n->sr); /* brown: integrator leaking below 12 Hz */
    for (int i = 0; i < frames; i++, out += 2, n->frame++) {
        /* Counted in frames, so the output does not depend on buffer sizes. */
        if (n->frame % BLOCK == 0) steer(n);
        n->gain_now += n->gain_step;
        int sections = n->sections - (n->pure ? n->cabin : 0);
        for (int k = 0; k < 2; k++) {
            float x = color(&n->ch[k], v->base, leak);
            for (int s = 0; s < sections; s++) x = run(&n->ch[k].s[s], x);
            if (n->filter_db != 0) x = run(&n->move[k], x);
            x *= n->gain_now;
            out[k] = x > 1 ? 1 : x < -1 ? -1 : x;
        }
    }
}
