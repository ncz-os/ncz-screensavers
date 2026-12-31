/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_VOXEL_PACE_H
#define BH_VOXEL_PACE_H
/* How much the cell renderer draws, and how often.
 *
 * A quality tier bounds the share of the cell budget, the picture size and
 * so the memory. Inside those bounds one number, the level, follows the
 * measured frame load: first cells go, then resolution. The frame rate is 60
 * or a steady 30; auto starts at 60 and settles at 30 when 60 would take too
 * much of the picture.
 *
 * Everything here is arithmetic on the numbers passed in, so the decisions
 * can be tested with simulated GPUs. */
#include <stdio.h>
#include <string.h>

enum { BVQ_AUTO, BVQ_LOW, BVQ_MEDIUM, BVQ_HIGH };

typedef struct {
    float cells_low, cells;  /* share of the full cell budget: floor, ceiling */
    float scale_low, scale;  /* picture size per side: floor, ceiling */
    long pixels;             /* largest picture, in pixels */
} BvTier;

static inline const BvTier *bv_tier(int tier)
{
    static const BvTier tiers[] = {
        {.12f, .25f, .50f, .75f, 1920L * 1080L},
        {.12f, .55f, .50f, 1.f, 2560L * 1440L},
        {.12f, 1.f, .50f, 1.f, 3840L * 2160L},
    };
    return &tiers[tier < BVQ_LOW ? BVQ_HIGH - 1 : tier > BVQ_HIGH ? BVQ_HIGH - 1 : tier - 1];
}

#define BVP_WINDOW 30        /* frames per decision */
#define BVP_TIMED 4          /* GPU times a decision needs: some drivers void most of them */
#define BVP_HIGH_LOAD .86f   /* of the frame time: draw less */
#define BVP_LOW_LOAD .62f    /* of the frame time: room for more */
#define BVP_FIT_LEVEL .30f   /* below this, 60 costs too much of the picture */

typedef struct {
    int tier, fixed_cells;   /* the tier in use; its cells do not follow the load */
    int fps_choice;          /* 30, 60, or 0 for auto */
    float fixed_scale;       /* a chosen picture size, 0 to follow the load */
    int target;              /* frames a second aimed for */
    int limit;               /* frames a second the host shows at most, 0 = no limit */
    int heat;                /* 0 cool, 1 warm, 2 hot, 3 critical */
    float level;             /* 0 floor to 1 ceiling of the tier */
    /* the current window */
    int frames, late, timed;
    double interval_sum, gpu_sum;
    /* the last windows */
    double interval_ms, gpu_ms, load;
    int over, calm, wait;    /* windows in a row: too slow, with room, to sit out */
    int doubt;               /* windows late although the GPU timer saw room */
    int no_timer;            /* the timer misses work: use the intervals */
    int probe, patience;     /* the last raise was a guess; windows before the next */
    float wall;              /* the level a guess failed at, 0 = none */
    double before_ms;        /* interval when the current descent began */
} BvPace;

/* quality, fps and resolution are the settings (0 = auto; fps 30 or 60;
 * resolution in percent). capable: 0 weak GPU, 1 middle, 2 strong. */
static inline void bv_pace_init(BvPace *p, int quality, int fps, int resolution, int capable)
{
    memset(p, 0, sizeof *p);
    p->fixed_cells = quality >= BVQ_LOW && quality <= BVQ_HIGH;
    p->tier = p->fixed_cells ? quality : capable < 1 ? BVQ_MEDIUM : BVQ_HIGH;
    p->fps_choice = fps == 30 || fps == 60 ? fps : 0;
    p->fixed_scale = resolution >= 25 && resolution <= 100 ? (float)resolution / 100.f : 0.f;
    p->target = p->fps_choice ? p->fps_choice : 60;
    p->level = p->fixed_cells ? 1.f : capable < 1 ? .4f : capable < 2 ? .5f : 1.f;
    p->patience = 8;
}

/* The rate asked of the host. */
static inline int bv_pace_wanted(const BvPace *p)
{
    int fps = p->target;
    if (p->heat >= 2 && fps > 30) fps = 30;
    if (p->heat >= 3 && fps > 15) fps = 15;
    return fps;
}

/* The rate the frames are really due at. */
static inline int bv_pace_fps(const BvPace *p)
{
    int fps = bv_pace_wanted(p);
    if (p->limit > 0 && p->limit < fps) fps = p->limit;
    return fps;
}

static inline float bv_pace_mix(float a, float b, float t) { return a + (b - a) * (t < 0.f ? 0.f : t > 1.f ? 1.f : t); }

/* Share of the full cell budget to draw. Heat may go below a chosen tier. */
static inline float bv_pace_cells(const BvPace *p)
{
    const BvTier *t = bv_tier(p->tier);
    float cells = p->fixed_cells ? t->cells : bv_pace_mix(t->cells_low, t->cells, p->level);
    float most = p->heat >= 3 ? .15f : p->heat == 2 ? .20f : p->heat == 1 ? .6f : 1.f;
    return cells < most ? cells : most;
}

/* Picture size per side for an output of w by h. */
static inline float bv_pace_scale(const BvPace *p, int w, int h)
{
    const BvTier *t = bv_tier(p->tier);
    float scale = p->fixed_scale > 0.f ? p->fixed_scale : bv_pace_mix(t->scale_low, t->scale, p->level / .6f);
    float most = p->heat >= 3 ? .5f : p->heat == 2 ? .6f : p->heat == 1 ? .8f : 1.f;
    if (scale > most) scale = most;
    /* The memory bound holds for a chosen size too. */
    float pixels = (float)w * (float)h * scale * scale;
    if (pixels > (float)t->pixels) scale *= __builtin_sqrtf((float)t->pixels / pixels);
    return scale;
}

/* The largest cells share and scale this session can ask for. */
static inline void bv_pace_bounds(const BvPace *p, float *cells, float *scale, long *pixels)
{
    const BvTier *t = bv_tier(p->tier);
    *cells = t->cells;
    *scale = p->fixed_scale > 0.f ? p->fixed_scale : t->scale;
    *pixels = t->pixels;
}

static inline int bv_pace_adjusts(const BvPace *p) { return !p->fixed_cells || p->fixed_scale <= 0.f; }

static inline void bv_pace_retarget(BvPace *p, int fps, float level)
{
    p->target = fps;
    p->level = level;
    p->over = p->calm = p->doubt = p->probe = 0;
    p->wait = 2;
    p->before_ms = 0.;
    p->wall = 0.f;
}

/* What the next run should start from: a scene change is a new process. */
static inline void bv_pace_save(const BvPace *p, char *line, size_t size)
{
    snprintf(line, size, "%d %d %.2f %d", p->tier, p->target, (double)p->level, p->no_timer);
}
static inline void bv_pace_restore(BvPace *p, const char *line)
{
    int tier, target, no_timer;
    float level;
    if (!line || sscanf(line, "%d %d %f %d", &tier, &target, &level, &no_timer) != 4) return;
    if (tier != p->tier || (target != 30 && target != 60) || !(level >= 0.f && level <= 1.f)) return;
    p->no_timer = no_timer != 0;
    if (!p->fixed_cells) p->level = level;
    if (!p->fps_choice) p->target = target;
}

/* A pause, a resize, a scene start or cells still being made: measure afresh. */
static inline void bv_pace_skip(BvPace *p)
{
    p->frames = p->late = p->timed = 0;
    p->interval_sum = p->gpu_sum = 0.;
}

/* One frame: the time since the last one, and the time the GPU spent on it
 * (negative when unknown). Returns 1 when the picture or the rate changed. */
static inline int bv_pace_frame(BvPace *p, double interval_ms, double gpu_ms)
{
    if (!(interval_ms > 0.)) return 0;
    if (interval_ms > 500.) { bv_pace_skip(p); return 0; }
    double due = 1000. / bv_pace_fps(p);
    p->frames++;
    p->interval_sum += interval_ms;
    if (interval_ms > 1.3 * due) p->late++;
    if (gpu_ms >= 0.) { p->timed++; p->gpu_sum += gpu_ms; }
    if (p->frames < BVP_WINDOW) return 0;

    p->interval_ms = p->interval_sum / p->frames;
    p->gpu_ms = p->timed >= BVP_TIMED ? p->gpu_sum / p->timed : -1.;
    float late = (float)p->late / (float)p->frames;
    bv_pace_skip(p);
    int timer = p->gpu_ms >= 0. && !p->no_timer;
    /* Without a timer a missed frame is the only sign of load. */
    p->load = timer ? p->gpu_ms / due : late > .1f ? p->interval_ms / due : .75;
    if (p->wait > 0) { --p->wait; return 0; }

    if (timer && p->load < BVP_HIGH_LOAD && late > .3f) {
        /* Late with an idle GPU: the timer may not see all of the work. */
        if (++p->doubt >= 6) { p->no_timer = 1; p->doubt = 0; }
    } else p->doubt = 0;

    int over = p->load > BVP_HIGH_LOAD, room = timer ? p->load < BVP_LOW_LOAD : late < .02f;
    p->over = over ? p->over + 1 : 0;
    p->calm = room ? p->calm + 1 : 0;
    float level = p->level;

    if (over) {
        if (p->probe) { /* the guess was wrong: wait longer before the next */
            p->patience = p->patience < 128 ? p->patience * 2 : 256;
            p->probe = 0;
            if (p->before_ms <= 0. && level > .06f) { /* one step back is known to hold */
                p->wall = level;
                p->level = level - .06f;
                p->wait = 1;
                return 1;
            }
        }
        if (p->before_ms <= 0.) p->before_ms = p->interval_ms;
        if (!p->fps_choice && p->target == 60 && p->over >= 2 &&
            (level <= BVP_FIT_LEVEL || !bv_pace_adjusts(p))) {
            bv_pace_retarget(p, 30, level < .5f ? .5f : level);
            return 1;
        }
        if (!bv_pace_adjusts(p)) return 0;
        if (level <= 0.f) {
            /* Everything was given up and nothing got faster: the display or
             * the CPU sets this pace, so put the picture back. */
            if (!timer && p->interval_ms > .9 * p->before_ms) {
                p->level = .6f; p->wait = 120; p->before_ms = 0.;
                return 1;
            }
            return 0;
        }
        float step = (float)(.5 * (p->load - .74));
        float most = timer ? .30f : .12f; /* a missed refresh overstates the load */
        step = step < .05f ? .05f : step > most ? most : step;
        p->level = level - step > 0.f ? level - step : 0.f;
        p->wait = 1;
        return 1;
    }
    p->before_ms = 0.;
    if (p->probe && p->calm >= 4) {
        p->probe = 0;
        if (level >= p->wall) { p->patience = 8; p->wall = 0.f; }
    }
    if (!room) return 0;

    /* Back to 60 only with twice the work's worth of room, for a while. */
    if (!p->fps_choice && p->target == 30 && timer && !p->heat && p->load < .36 &&
        (level >= .8f || !bv_pace_adjusts(p)) && p->calm >= 2 * p->patience) {
        bv_pace_retarget(p, 60, level > .8f ? .8f : level);
        p->probe = 1;
        return 1;
    }
    if (level >= 1.f || !bv_pace_adjusts(p) || p->heat >= 2) return 0;
    /* Below the last failure it is known ground; that level itself has to wait. */
    int known = p->wall <= 0.f || level + .06f < p->wall - .01f;
    if (p->calm < (timer && known ? 2 : known ? 8 : p->patience)) return 0;
    p->level = level + .06f < 1.f ? level + .06f : 1.f;
    p->calm = 0;
    p->probe = 1;
    return 1;
}
#endif
