/* SPDX-License-Identifier: Apache-2.0 */
/* bh_traveler.h - "The Traveler", the Credits page's film: a slow montage of
 * scenes drawn live by the cell renderer, then the credits over a quasar.
 *
 * This header is the film itself (what is on screen at a given second of the
 * music) and needs no GPU. bh_traveler.c draws the pass over the engine's
 * picture: framing, color grade, dissolve, stars and the sextant craft. The
 * words are the host's own text.
 *
 * The host owns the clock (the music's), starts the scene each cue names, and
 * tells the engine the film's time before every frame. */
#ifndef BH_TRAVELER_H
#define BH_TRAVELER_H
#include <math.h>

#define BHT_FILM_LENGTH 171.9
#define BHT_FILM_DISSOLVE 4.8
#define BHT_FILM_ROLL_FROM 60.0 /* the credits roll between these */
#define BHT_FILM_ROLL_TO 164.0
#define BHT_FILM_TITLE_AT 163.6
#define BHT_FILM_BAR (4. * 60. / 92.) /* the music's bar, seconds */

/* Color grades: a ramp over the picture's brightness. */
enum { BHT_GRADE_NONE, BHT_GRADE_GOLD, BHT_GRADE_MAGENTA, BHT_GRADE_ICE, BHT_GRADES };
typedef struct {
    unsigned char stop[5][3];
    float amount;
} BhtGrade;
static inline const BhtGrade *bht_grade(int i) {
    static const BhtGrade g[BHT_GRADES] = {
        {{{0}}, 0.f},
        {{{0, 0, 0}, {84, 30, 0}, {205, 118, 8}, {255, 204, 66}, {255, 248, 214}}, .92f},
        {{{0, 0, 0}, {38, 4, 76}, {140, 24, 176}, {250, 74, 178}, {255, 220, 246}}, .86f},
        {{{0, 0, 0}, {10, 22, 60}, {60, 112, 200}, {176, 214, 255}, {255, 255, 255}}, .55f},
    };
    return &g[i > 0 && i < BHT_GRADES ? i : 0];
}

typedef struct {
    int bar;             /* the music bar the scene arrives on */
    const char *scene, *name;
    const char *options; /* "--name=value" lines besides the common ones */
    unsigned seed;
    double start_time;   /* the scene's clock at its first frame */
    float zoom0, zoom1;  /* slow push (rising) or pull back */
    int grade;
    int whole_star;      /* core collapse without its cutaway */
} BhtCue;

/* The options of every cue: cells only, and none of the engine's own text. */
#define BHT_FILM_COMMON                                                              \
    "--render=voxel\n--randomize=off\n--palette=kipthorne\n--telemetry=false\n"      \
    "--facts=false\n--caption=off\n--hud-style=off\n--promo=false\n"                 \
    "--scale-reference=false\n"

#define BHT_FILM_CUES 5
static inline const BhtCue *bht_cue(int i) {
    static const BhtCue cues[BHT_FILM_CUES] = {
        {0, "core-collapse", "Massive star", "--speed=0.2\n", 7, 0.8, 1.22f, 1.0f, BHT_GRADE_GOLD, 1},
        {6, "colliding-winds", "Colliding winds", "--preset=colliding-winds\n--speed=0.6\n", 7, 12., 1.14f, 0.98f,
         BHT_GRADE_NONE, 0},
        {12, "core-collapse", "Core collapse", "--speed=0.9\n", 7, 41., 1.0f, 1.14f, BHT_GRADE_MAGENTA, 1},
        {18, "supernova-remnant", "Supernova remnant", "--speed=0.6\n", 11, 10., 1.0f, 1.16f, BHT_GRADE_NONE, 0},
        {24, "quasar", "",
         "--speed=0.5\n--jet-length=100\n--distance-min=45\n--distance-max=45\n--inclination=14\n", 7, 10., 1.12f,
         1.0f, BHT_GRADE_NONE, 0},
    };
    return &cues[i < 0 ? 0 : i >= BHT_FILM_CUES ? BHT_FILM_CUES - 1 : i];
}

static inline double bht_ease(double x) {
    x = x < 0. ? 0. : x > 1. ? 1. : x;
    return x * x * (3. - 2. * x);
}

/* The second a cue starts: half a dissolve before its bar. */
static inline double bht_cue_start(int i) {
    double at = bht_cue(i)->bar * BHT_FILM_BAR - BHT_FILM_DISSOLVE / 2.;
    return i <= 0 || at < 0. ? 0. : at;
}

static inline int bht_cue_at(double t) {
    int i = 0;
    while (i + 1 < BHT_FILM_CUES && t >= bht_cue_start(i + 1)) ++i;
    return i;
}

/* 0 at a cue's first moment (the old scene), 1 once the dissolve is over. */
static inline double bht_dissolve(double t) {
    int i = bht_cue_at(t);
    return i ? bht_ease((t - bht_cue_start(i)) / BHT_FILM_DISSOLVE) : 1.;
}

static inline float bht_zoom(int i, double t) {
    const BhtCue *c = bht_cue(i);
    double from = bht_cue_start(i), to = i + 1 < BHT_FILM_CUES ? bht_cue_start(i + 1) + BHT_FILM_DISSOLVE
                                                               : BHT_FILM_LENGTH;
    double u = (t - from) / (to - from);
    u = u < 0. ? 0. : u > 1. ? 1. : u;
    return (float)(c->zoom0 * pow(c->zoom1 / c->zoom0, u));
}

/* How far the picture has moved aside for the words, 0..1. It stays aside to
 * the end: the closing lines must not cross the core or the jets. */
static inline float bht_aside(double t) { return (float)bht_ease((t - BHT_FILM_ROLL_FROM + 3.) / 6.); }

/* Where the picture's middle goes, in screen fractions, y down. Upright
 * screens put the object in the top 40%, wide ones to the right of the words. */
static inline void bht_shift(double t, int portrait, float *x, float *y) {
    float a = bht_aside(t);
    *x = portrait ? 0.f : .25f * a;
    *y = portrait ? -.28f * a : 0.f;
}

/* Black at the two ends, 0..1 of the picture left. */
static inline float bht_fade(double t) {
    double f = fmin(t / 3., (BHT_FILM_LENGTH - t) / 3.);
    return (float)(f < 0. ? 0. : f > 1. ? 1. : f);
}

typedef struct {
    float x, y;   /* screen fractions, y down */
    float length; /* in units of the screen's shorter side */
    float yaw, pitch, roll, alpha;
    float behind; /* 0..1: how much bright gas hides it */
} BhtShip;

/* The craft at second t; 0 when it is not on screen. */
static inline int bht_ship(double t, int portrait, BhtShip *s) {
    static const struct {
        double from, to;
        float wide[4], tall[4]; /* x0, y0, x1, y1 */
        float l0, l1, heading;
        int behind;
    } f[] = {
        {2., 17., {-.20f, .92f, .73f, .37f}, {-.30f, .85f, .72f, .28f}, .86f, .28f, -.6f, 0},
        {19., 31., {1.11f, .86f, .26f, .26f}, {1.30f, .80f, .22f, .20f}, .58f, .18f, -2.45f, 0},
        {33., 50., {.88f, .33f, .20f, .69f}, {.86f, .24f, .14f, .66f}, .24f, .72f, -2.5f, 1},
        {51., 61., {-.19f, .28f, .78f, .75f}, {-.30f, .22f, .74f, .74f}, .66f, .22f, -.55f, 1},
        {68., 165., {.66f, .92f, .95f, .12f}, {.18f, .38f, .88f, .05f}, .52f, .008f, -.75f, 0},
    };
    for (unsigned i = 0; i < sizeof f / sizeof *f; ++i) {
        if (t < f[i].from || t > f[i].to) continue;
        float u = (float)((t - f[i].from) / (f[i].to - f[i].from));
        const float *p = portrait ? f[i].tall : f[i].wide;
        s->x = p[0] + (p[2] - p[0]) * u;
        s->y = p[1] + (p[3] - p[1]) * u - .055f * sinf(3.14159265f * u);
        s->length = f[i].l0 * powf(f[i].l1 / f[i].l0, u);
        s->yaw = f[i].heading + .35f * u;
        s->pitch = .3f - .2f * u;
        s->roll = -.4f + .8f * u;
        s->alpha = fminf(1.f, fminf(u * 6.f, (1.f - u) * 6.f));
        s->behind = f[i].behind ? 1.f - (float)bht_ease((u - .4) / .25) : 0.f;
        return 1;
    }
    return 0;
}

/* ---- the pass (bh_traveler.c), on the engine's GL thread ---------------- */

/* The last picture of the scene before, as bh_film_grab gave it. */
typedef struct {
    const unsigned char *rgba; /* NULL: none */
    int width, height;
    unsigned serial; /* changes with the pixels */
} BhtSnapshot;

/* The cell renderer asks: draw the collapsing star closed, without its
 * cutaway. Set by the engine from the cue on screen. */
extern int bh_film_whole_star;

/* Links the pass's programs, ahead of its first frame. A build with a shader
 * library made ahead calls this at every start, so that every recorded run
 * holds them. 0 when they cannot be linked. */
int bh_film_prepare(void);
/* Draws the film's second t over the w x h picture in the bound framebuffer. */
void bh_film_draw(double t, int w, int h, const BhtSnapshot *old);
/* The bound framebuffer's w x h picture, for the next scene's dissolve. Call
 * it on a frame before bh_film_draw. Free the result; NULL on failure. */
unsigned char *bh_film_grab(int w, int h);
/* The GL context is going away, or has gone. */
void bh_film_free(void);

/* ---- the engine's side (gles3_blackhole.c), on the same thread ---------- */

/* The film's time for the frames that follow; negative: no film (the default).
 * old is kept by reference while the film runs. */
void ncz_bh_film(double t, const BhtSnapshot *old);
/* Keep the next frame's scene picture, before the film's pass. */
void ncz_bh_film_keep(void);
/* That picture, once: free it. NULL until there is one. */
unsigned char *ncz_bh_film_take(int *width, int *height);

#endif
