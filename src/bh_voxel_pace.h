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
#define BVP_SPIKE 5          /* frames far over the budget in a row: do not wait for the window */
#define BVP_TIMED 4          /* GPU times a decision needs: some drivers void most of them */
#define BVP_HIGH_LOAD .86f   /* of the frame time: draw less */
#define BVP_AIM_LOAD .80f    /* where a cut should land */
#define BVP_LOW_LOAD .70f    /* of the frame time: room for more */
/* A television cuts sooner: a dive or a flight raises the load fast, and the
 * frames it misses on the way show. */
#define BVP_STEADY_MARGIN .08f
#define BVP_TRIM_LOW .65f    /* least share of the picture's side a fill cut leaves */
#define BVP_FIT_LEVEL .30f   /* below this, 60 costs too much of the picture */

typedef struct {
    int tier, fixed_cells;   /* the tier in use; its cells do not follow the load */
    int fps_choice;          /* 30, 60, or 0 for auto */
    float fixed_scale;       /* a chosen picture size, 0 to follow the load */
    int target;              /* frames a second aimed for */
    int limit;               /* frames a second the host shows at most, 0 = no limit */
    int heat;                /* 0 cool, 1 warm, 2 hot, 3 critical */
    int steady;              /* a hot host keeps an even 30 and sheds picture instead */
    float least;             /* least share of the cells: thin structures give up pixels first */
    float level;             /* 0 floor to 1 ceiling of the tier */
    /* the current window */
    int frames, late, timed;
    double interval_sum, gpu_sum, gpu_max;
    /* the last windows */
    double interval_ms, gpu_ms, load;
    int over, calm, wait;    /* windows in a row: too slow, with room, to sit out */
    int doubt;               /* windows late although the GPU timer saw room */
    int no_timer;            /* the timer misses work: use the intervals */
    int probe, patience;     /* the last raise was a guess; windows before the next */
    float wall;              /* the level a guess failed at, 0 = none */
    float from;              /* the level the last raise started at */
    int rises;               /* raises in a row that held, without a timer */
    double before_ms;        /* interval when the current descent began */
    float trim;              /* picture cut because fewer cells did not help */
    float shown;             /* share of the cells on screen, easing to the target */
    float cut_load, cut_cells, cut_level; /* before the last cut of cells alone */
    int spike;               /* frames far over the budget in a row */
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
    p->trim = 1.f;
}

/* The rate asked of the host. */
static inline int bv_pace_wanted(const BvPace *p)
{
    int fps = p->target;
    /* The same rates the thermal limits use (bh_heat_fps), and report. */
    int hot = p->steady ? 30 : 15;
    if (p->heat >= 2 && fps > hot) fps = hot;
    if (p->heat >= 3 && fps > 8) fps = 8;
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

/* The most cells the heat allows. A television keeps an even 30 when hot, so
 * the GPU has time over: the governor takes it back if the work needs it. */
static inline float bv_pace_heat_most(const BvPace *p)
{
    return p->heat >= 3 ? (p->steady ? .10f : .15f) : p->heat == 2 ? (p->steady ? .30f : .20f)
         : p->heat == 1 ? .6f : 1.f;
}

/* Share of the full cell budget to draw. Heat may go below a chosen tier. */
static inline float bv_pace_cells(const BvPace *p)
{
    const BvTier *t = bv_tier(p->tier);
    float cells = p->fixed_cells ? t->cells : bv_pace_mix(t->cells_low, t->cells, p->level);
    float most = bv_pace_heat_most(p);
    if (cells < p->least) cells = p->least;
    return cells < most ? cells : most;
}

/* What holds the cells where they are: "heat", "GPU" (the load), or "cap"
 * (nothing: the tier's ceiling, or the chosen one, is being drawn). */
static inline const char *bv_pace_limit(const BvPace *p, float *ceiling)
{
    float top = bv_tier(p->tier)->cells, most = bv_pace_heat_most(p);
    *ceiling = top < most ? top : most;
    if (bv_pace_cells(p) >= *ceiling) return most < top ? "heat" : p->trim < 1.f ? "GPU" : "cap";
    return "GPU";
}

/* Picture size per side for an output of w by h. */
static inline float bv_pace_scale(const BvPace *p, int w, int h)
{
    const BvTier *t = bv_tier(p->tier);
    float scale = p->fixed_scale > 0.f ? p->fixed_scale : bv_pace_mix(t->scale_low, t->scale, p->level / .6f);
    float most = p->heat >= 3 ? .5f : p->heat == 2 ? (p->steady ? .5f : .6f) : p->heat == 1 ? .8f : 1.f;
    if (scale > most) scale = most;
    if (p->fixed_scale <= 0.f) scale *= p->trim;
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

/* The share of the cells to draw in this frame, dt after the last one. The
 * cells are in a fixed random order and drawn from the start, so a small move
 * adds or drops a scatter of them; moving slowly keeps that from popping. */
static inline float bv_pace_ease(BvPace *p, double dt_ms)
{
    float want = bv_pace_cells(p);
    if (p->shown <= 0.f || p->heat >= 2) return p->shown = want;
    double s = dt_ms > 0. ? (dt_ms < 100. ? dt_ms : 100.) * .001 : 0.;
    float down = (float)(.40 * s), up = (float)(.12 * s), d = want - p->shown;
    p->shown += d < -down ? -down : d > up ? up : d;
    return p->shown;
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
    snprintf(line, size, "%d %d %.2f %d %.2f", p->tier, p->target, (double)p->level, p->no_timer, (double)p->trim);
}
static inline void bv_pace_restore(BvPace *p, const char *line)
{
    int tier, target, no_timer;
    float level, trim = 1.f;
    if (!line || sscanf(line, "%d %d %f %d %f", &tier, &target, &level, &no_timer, &trim) < 4) return;
    if (tier != p->tier || (target != 30 && target != 60) || !(level >= 0.f && level <= 1.f)) return;
    p->no_timer = no_timer != 0;
    if (trim >= BVP_TRIM_LOW && trim <= 1.f) p->trim = trim;
    if (!p->fixed_cells) p->level = level;
    if (!p->fps_choice) p->target = target;
}

/* A pause, a resize, a scene start or cells still being made: measure afresh. */
static inline void bv_pace_skip(BvPace *p)
{
    p->frames = p->late = p->timed = 0;
    p->interval_sum = p->gpu_sum = p->gpu_max = 0.;
}

/* One frame: the time since the last one, and the time the GPU spent on it
 * (negative when unknown). Returns 1 when the picture or the rate changed. */
static inline int bv_pace_frame(BvPace *p, double interval_ms, double gpu_ms)
{
    if (!(interval_ms > 0.)) return 0;
    if (interval_ms > 500.) { bv_pace_skip(p); return 0; }
    double due = 1000. / bv_pace_fps(p);
    float margin = p->steady ? BVP_STEADY_MARGIN : 0.f;
    float high = BVP_HIGH_LOAD - margin, aim = BVP_AIM_LOAD - margin;
    /* A detonation fills the screen within a few frames: a jump out of a load
     * that fitted is cut at once, and the windows below find the way back. */
    int far_over = gpu_ms > 1.15 * due && p->load > 0. && p->load <= high &&
                   !p->no_timer && !p->fixed_cells && p->level > BVP_FIT_LEVEL;
    p->spike = far_over ? p->spike + 1 : 0;
    if (p->spike >= BVP_SPIKE) {
        p->level = p->level - .2f > BVP_FIT_LEVEL ? p->level - .2f : BVP_FIT_LEVEL;
        p->shown = 0.f; /* the flash hides the step */
        if (p->probe) p->patience = p->patience < 128 ? p->patience * 2 : 256;
        p->spike = p->over = p->calm = p->probe = 0;
        p->cut_load = 0.f;
        p->wait = 1;
        bv_pace_skip(p);
        return 1;
    }
    p->frames++;
    p->interval_sum += interval_ms;
    if (interval_ms > 1.3 * due) p->late++;
    if (gpu_ms >= 0.) {
        p->timed++;
        p->gpu_sum += gpu_ms;
        if (gpu_ms > p->gpu_max) p->gpu_max = gpu_ms;
    }
    if (p->frames < BVP_WINDOW) return 0;

    p->interval_ms = p->interval_sum / p->frames;
    /* One long frame in a window is a hitch (a shader build, a turn of the
     * device, another program), not the load: it is left out of the mean. */
    p->gpu_ms = p->timed > BVP_TIMED ? (p->gpu_sum - p->gpu_max) / (p->timed - 1)
              : p->timed == BVP_TIMED ? p->gpu_sum / p->timed : -1.;
    float late = (float)p->late / (float)p->frames;
    bv_pace_skip(p);
    int timer = p->gpu_ms >= 0. && !p->no_timer;
    /* Without a timer a missed frame is the only sign of load. */
    p->load = timer ? p->gpu_ms / due : late > .1f ? p->interval_ms / due : .75;
    if (p->wait > 0) { --p->wait; return 0; }

    if (timer && p->load < high && late > .3f) {
        /* Late with an idle GPU: the timer may not see all of the work. */
        if (++p->doubt >= 6) { p->no_timer = 1; p->doubt = 0; }
    } else p->doubt = 0;

    /* Without a timer one late frame in a window is a hitch, not the load. */
    int over = p->load > high, room = timer ? p->load < BVP_LOW_LOAD - margin : late < .04f;
    p->over = over ? p->over + 1 : 0;
    p->calm = room ? p->calm + 1 : 0;
    float level = p->level;

    /* Did the last cut of cells pay? If not, the picture's pixels are the
     * bound: put the cells back and make the picture smaller instead. */
    if (p->cut_load > 0.f) {
        float expected = p->cut_load * (1.f - bv_pace_cells(p) / p->cut_cells);
        float got = p->cut_load - (float)p->load, before = p->cut_level;
        p->cut_load = 0.f;
        if (over && timer && p->fixed_scale <= 0.f && p->trim > BVP_TRIM_LOW && expected > .03f && got < .35f * expected) {
            float trim = p->trim * __builtin_sqrtf(aim / (float)p->load);
            p->trim = trim > BVP_TRIM_LOW ? trim : BVP_TRIM_LOW;
            p->level = before;
            p->over = 0;
            p->wait = 1;
            return 1;
        }
    }

    if (over) {
        p->rises = 0;
        if (p->probe) { /* the guess was wrong: wait longer before the next */
            p->patience = p->patience < 128 ? p->patience * 2 : 256;
            p->probe = 0;
            if (p->before_ms <= 0. && level > .06f) { /* where the raise began is known to hold */
                p->wall = level;
                p->level = p->from > 0.f && p->from < level ? p->from : level - .06f;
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
        if (p->least > 0.f && timer && p->fixed_scale <= 0.f && p->trim > BVP_TRIM_LOW &&
            !p->fixed_cells && bv_tier(p->tier)->cells_low +
                (bv_tier(p->tier)->cells - bv_tier(p->tier)->cells_low) * level <= p->least) {
            float trim = p->trim * __builtin_sqrtf(aim / (float)p->load);
            p->trim = trim > BVP_TRIM_LOW ? trim : BVP_TRIM_LOW;
            p->over = 0;
            p->wait = 1;
            return 1;
        }
        float step = (float)(.5 * (p->load - aim));
        /* A missed refresh overstates the load, and one slow window may be a
         * passing thing: the large steps wait for a second one. */
        float most = !timer ? .12f : p->over >= 2 ? .30f : .12f;
        step = step < .05f ? .05f : step > most ? most : step;
        /* Above .6 a level takes only cells: see next time whether it paid. */
        if (timer && level - step >= .6f && !p->fixed_cells) {
            p->cut_load = (float)p->load;
            p->cut_cells = bv_pace_cells(p);
            p->cut_level = level;
        }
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
    if (p->trim < 1.f && p->calm >= 2 && !p->heat) { /* the picture comes back first */
        p->trim = p->trim + .04f < 1.f ? p->trim + .04f : 1.f;
        p->calm = 0;
        return 1;
    }

    /* Back to 60 only with twice the work's worth of room, for a while. */
    if (!p->fps_choice && p->target == 30 && timer && !p->heat && p->load < .36 &&
        (level >= .8f || !bv_pace_adjusts(p)) && p->calm >= p->patience) {
        bv_pace_retarget(p, 60, level > .8f ? .8f : level);
        p->probe = 1;
        return 1;
    }
    if (level >= 1.f || !bv_pace_adjusts(p) || p->heat >= 2) return 0;
    /* Below the last failure it is known ground; that level itself has to wait. */
    int known = p->wall <= 0.f || level + .06f < p->wall - .01f;
    if (p->calm < (timer && known ? 2 : known ? 4 : p->patience)) return 0;
    /* With the work timed, the room says how far: the way up is as steep as
     * the way down, short of a level that is known to fail. Without one, each
     * raise that held lets the next be larger. */
    float up = timer ? (float)(.5 * (aim - p->load)) : .06f * (float)(p->rises < 2 ? p->rises + 1 : 3);
    if (!timer && known) p->rises++;
    up = up < .06f ? .06f : up > .30f ? .30f : up;
    if (p->wall > 0.f && level < p->wall - .06f && level + up > p->wall - .06f) up = p->wall - .06f - level;
    if (up < .06f) up = .06f;
    p->from = level;
    p->level = level + up < 1.f ? level + up : 1.f;
    p->calm = 0;
    p->probe = 1;
    return 1;
}
#endif
