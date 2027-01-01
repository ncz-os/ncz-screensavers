/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_ENGINE_H
#define BH_ENGINE_H
/* Which renderer draws Black Hole: the ray marcher or the cell (voxel)
 * renderer. The setting is auto, alternate, raymarch or voxel.
 *
 *   auto      the cells on every GPU (BHE_AUTO_CELLS), unless kerr=on. On
 *             Windows and Linux the ray marcher is built beside the saver
 *             meanwhile, so that choosing it later starts at once. The ray
 *             marcher stands in only when the cells cannot be drawn.
 *   alternate takes turns on every system: ray marcher until it cannot
 *             hold BHE_SLOW_MS at its lowest
 *             quality for BHE_SLOW_FOR seconds, or until the thermal control
 *             asks for the cool renderer. Then the cells, for at least the
 *             dwell time. It returns to the ray marcher only when the
 *             machine is cool, and at a scene change where there is one.
 *             The cells must earn a frame-rate switch: when they turn out
 *             no faster than the ray marcher was in that scene on this
 *             GPU, it goes back and that scene is not switched again.
 *             When the ray marcher cannot be built, or takes too long to, the
 *             cells draw for the rest of the session in every mode
 *             (bh_engine_no_ray). The setting is not changed.
 *   raymarch  never leaves the ray marcher for frame rate. Heat still
 *             moves it to the cells while thermal protection is on.
 *   voxel     always the cells.
 *
 * Everything here is arithmetic on the numbers passed in, so the decisions
 * can be tested with simulated frame times and temperatures. */
#include "bh_thermal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef enum { BHE_AUTO, BHE_RAYMARCH, BHE_VOXEL, BHE_ALTERNATE, BHE_AUTO_CELLS } BhEngineMode;
typedef enum {
    BHE_WHY_START,   /* the ray marcher, nothing has happened */
    BHE_WHY_SETTING, /* the setting names the renderer */
    BHE_WHY_HEAT,    /* thermal protection */
    BHE_WHY_SLOW,    /* the ray marcher could not hold its frame rate */
    BHE_WHY_HELD,    /* an earlier switch is still inside its dwell */
    BHE_WHY_COOL,    /* back on the ray marcher after a switch */
    BHE_WHY_TURN,    /* the renderers take turns */
    BHE_WHY_GPU,     /* auto: the cells */
    BHE_WHY_BUILD,   /* there is no ray marcher to go to in this session */
    BHE_WHY_WAIT     /* the ray marcher is still being built beside the saver */
} BhEngineWhy;

#if defined(__APPLE__) && defined(NCZ_SDL)
#define BHE_SLOW_MS 37.      /* 27: below the 30 frames a second a Mac holds */
#else
#define BHE_SLOW_MS 50.      /* 20 frames a second */
#endif
#define BHE_FAST_MS 36.      /* 30 frames a second, with room for a paced 30 */
#define BHE_SLOW_FOR 8.      /* seconds below that, at the quality floor */
#define BHE_DWELL 120.       /* least seconds on the cells after a switch */
#define BHE_DWELL_MAX 1920.
#define BHE_COOL_FOR 60.     /* seconds at nominal before a return */
#define BHE_PINNED_FACTOR 3. /* a scene that never changes waits this much longer */
#define BHE_FORGIVE 600.     /* seconds of good ray marching that clear the strikes */
#define BHE_STRIKES_MAX 4
#define BHE_GAIN .8          /* the cells must take at most this share of the frame time */
#define BHE_GAIN_AFTER 20.   /* seconds on the cells before that is judged */
#define BHE_SCENES 32   /* one bit each in no_gain */

typedef struct {
    BhEngineMode mode;
    int voxel;          /* the cells are drawing */
    BhEngineWhy why;
    int strikes;        /* frame-rate switches not yet forgiven */
    double since;       /* time of the last switch (or of the start) */
    double slow_since;  /* start of the current slow run, -1 if none */
    double cool_since;  /* start of the current nominal run, -1 if none */
    double cool_credit; /* nominal seconds observed before a scene restart */
    double smooth_ms;   /* smoothed ray-marcher frame time */
    int scene;          /* the scene being drawn, below BHE_SCENES */
    unsigned no_gain;   /* scenes (bits) the cells did not draw faster */
    double ray_ms;      /* ray-marcher frame time at the frame-rate switch */
    double cell_ms;     /* smoothed frame time on the cells since then */
    int capable;        /* the caller rates this GPU as fast enough to take turns */
    int ray;            /* this scene was ray marched and timed */
    int fast;           /* a ray-marched scene held BHE_FAST_MS */
    int known_hot;      /* this model runs hot: auto and alternate keep the cells */
} BhEngine;

static inline const char *bh_engine_why(BhEngineWhy why)
{
    static const char *const names[] = {"start", "setting", "heat", "frame rate", "dwell", "cool", "alternate", "default", "no ray marcher", "ray marcher not ready"};
    return names[why];
}

static inline const char *bh_engine_mode_name(BhEngineMode mode)
{
    static const char *const names[] = {"auto", "raymarch", "voxel", "alternate", "auto"};
    return names[mode];
}

static inline BhEngineMode bh_engine_mode(const char *name)
{
    if (name && !strcmp(name, "raymarch")) return BHE_RAYMARCH;
    if (name && (!strcmp(name, "voxel") || !strcmp(name, "voxel-lensed"))) return BHE_VOXEL;
    if (name && !strcmp(name, "alternate")) return BHE_ALTERNATE;
    return BHE_AUTO;
}

/* What auto means here (docs/BLACKHOLE-ENGINE-DEFAULTS.md): a named engine
 * wins, then ray-traced spin (kerr=on), which only the ray marcher has, then
 * the cells. */
static inline BhEngineMode bh_engine_mode_for(BhEngineMode mode, int kerr_on)
{
    if (mode != BHE_AUTO) return mode;
    return kerr_on ? BHE_RAYMARCH : BHE_AUTO_CELLS;
}

/* Modes that never leave the cells. */
static inline int bh_engine_only_cells(BhEngineMode mode)
{
    return mode == BHE_VOXEL || mode == BHE_AUTO_CELLS;
}

/* The ray marcher could not be built here: the cells for the rest of the session. */
static inline void bh_engine_no_ray(BhEngine *e, double now)
{
    e->voxel = 1;
    e->why = BHE_WHY_BUILD;
    e->since = now;
    e->slow_since = e->cool_since = -1.;
    e->cool_credit = 0.;
    e->ray = e->fast = 0;
}

/* The ray marcher is being built beside the saver: the cells now, and the next
 * process decides again. */
static inline void bh_engine_wait_ray(BhEngine *e, double now)
{
    bh_engine_no_ray(e, now);
    e->why = BHE_WHY_WAIT;
}

static inline int bh_engine_has_no_ray(const BhEngine *e)
{
    return e->voxel && (e->why == BHE_WHY_BUILD || e->why == BHE_WHY_WAIT);
}

/* Seconds the cells are kept after a switch: doubled by every strike after the first. */
static inline double bh_engine_dwell(const BhEngine *e)
{
    double dwell = BHE_DWELL;
    for (int i = 1; i < e->strikes && dwell < BHE_DWELL_MAX; ++i) dwell *= 2.;
    return dwell < BHE_DWELL_MAX ? dwell : BHE_DWELL_MAX;
}

/* Start, or start again after a scene change. carried is the state the last
 * process left (bh_engine_save), or NULL. age is the time since it was
 * saved. A carried switch is honored while its dwell lasts or the machine is
 * not cool; otherwise a new scene starts on the ray marcher. */
static inline void bh_engine_start(BhEngine *e, BhEngineMode mode, const BhEngine *carried,
                                   double age, BhHeat level, int known_hot, double now)
{
    memset(e, 0, sizeof *e);
    e->mode = mode;
    /* Waiting for a build says nothing about the next process. */
    if (carried && carried->why == BHE_WHY_WAIT) carried = NULL;
    e->since = now;
    e->slow_since = e->cool_since = -1.;
    if (bh_engine_only_cells(mode)) {
        e->voxel = 1;
        e->why = mode == BHE_VOXEL ? BHE_WHY_SETTING : BHE_WHY_GPU;
        return;
    }
    if (carried) { e->strikes = carried->strikes; e->no_gain = carried->no_gain; }
    if (carried && bh_engine_has_no_ray(carried)) {
        bh_engine_no_ray(e, now - carried->since - age);
        return;
    }
    e->known_hot = known_hot && mode != BHE_RAYMARCH;
    if (e->known_hot) { e->voxel = 1; e->why = BHE_WHY_HEAT; return; }
    if (carried && mode != BHE_RAYMARCH && (level == BHT_NOMINAL || level == BHT_UNKNOWN)) {
        e->fast = carried->fast && !carried->strikes;
        if (carried->voxel && carried->why == BHE_WHY_TURN) { e->why = BHE_WHY_TURN; return; }
        if (!carried->voxel && carried->ray && (e->fast || mode == BHE_ALTERNATE)) {
            e->voxel = 1; e->why = BHE_WHY_TURN; return;
        }
    }
    if (!carried || !carried->voxel || carried->why == BHE_WHY_SETTING || carried->why == BHE_WHY_GPU) return;
    if (mode == BHE_RAYMARCH && carried->why != BHE_WHY_HEAT) return;
    double spent = carried->since + age; /* seconds on the cells so far */
    int heat = carried->why == BHE_WHY_HEAT;
    int cool = level == BHT_NOMINAL || (!heat && level == BHT_UNKNOWN);
    /* A rotation must not waive the cool run. Only carry time actually
     * observed at nominal, never time spent between processes. */
    if (heat && cool && carried->cool_credit >= 0.) {
        e->cool_credit = carried->cool_credit;
        e->cool_since = now;
    }
    if (!cool || spent < (heat ? BHE_DWELL : bh_engine_dwell(carried)) ||
        (heat && carried->cool_credit >= 0. && e->cool_credit < BHE_COOL_FOR)) {
        e->voxel = 1;
        e->why = BHE_WHY_HELD;
        e->since = now - spent;
        if (carried->why == BHE_WHY_HEAT) e->why = BHE_WHY_HEAT;
    } else {
        e->why = BHE_WHY_COOL;
    }
}

/* Whether a frame-rate switch may still help in the current scene. */
static inline int bh_engine_gains(const BhEngine *e)
{
    return e->scene < 0 || e->scene >= BHE_SCENES || !(e->no_gain >> e->scene & 1u);
}

/* One frame on the cells. After a frame-rate switch it measures them against
 * the ray marcher they replaced, in the same scene. Returns 1 on the frame
 * that finds no gain. */
static inline int bh_engine_cells(BhEngine *e, double now, double frame_ms)
{
    if (!e->voxel || e->why != BHE_WHY_SLOW || e->ray_ms <= 0. || frame_ms <= 0.) return 0;
    double sample = frame_ms < 4. * BHE_SLOW_MS ? frame_ms : 4. * BHE_SLOW_MS;
    e->cell_ms = e->cell_ms > 0. ? e->cell_ms + .1 * (sample - e->cell_ms) : sample;
    if (now - e->since < BHE_GAIN_AFTER || !bh_engine_gains(e)) return 0;
    if (e->cell_ms <= BHE_GAIN * e->ray_ms) return 0;
    if (e->scene >= 0 && e->scene < BHE_SCENES) e->no_gain |= 1u << e->scene;
    return 1;
}

/* One ray-marched frame. at_floor: the quality controller has nothing left
 * to give. heat: the thermal control asks for the cells (sustained heat with
 * thermal protection on). Returns 1 on a switch or a promotion to heat. */
static inline int bh_engine_frame(BhEngine *e, double now, double frame_ms, int at_floor, int heat)
{
    if (bh_engine_only_cells(e->mode) || bh_engine_has_no_ray(e)) return 0;
    /* Sustained heat supersedes a speed trial or carried dwell. A repeated
     * thermal poll must not restart the dwell. */
    if (heat && (!e->voxel || e->why != BHE_WHY_HEAT)) {
        e->voxel = 1; e->why = BHE_WHY_HEAT; e->since = now;
        e->ray = e->fast = 0;
        e->cool_since = e->slow_since = -1.;
        e->cool_credit = 0.;
        return 1;
    }
    if (e->voxel || e->mode == BHE_RAYMARCH || frame_ms <= 0.) return 0;
    e->ray = 1;
    /* One long frame must not decide anything: smooth, and bound the sample. */
    double sample = frame_ms < 4. * BHE_SLOW_MS ? frame_ms : 4. * BHE_SLOW_MS;
    e->smooth_ms = e->smooth_ms > 0. ? e->smooth_ms + .1 * (sample - e->smooth_ms) : sample;
    if (e->strikes && now - e->since >= BHE_FORGIVE && e->slow_since < 0.) e->strikes = 0;
    if (!at_floor || e->smooth_ms <= BHE_SLOW_MS || !bh_engine_gains(e)) {
        e->slow_since = -1.;
        return 0;
    }
    if (e->slow_since < 0.) e->slow_since = now;
    if (now - e->slow_since < BHE_SLOW_FOR) return 0;
    e->voxel = 1; e->why = BHE_WHY_SLOW; e->since = now; e->slow_since = -1.;
    e->ray = e->fast = 0;
    e->ray_ms = e->smooth_ms; e->cell_ms = 0.;
    if (e->strikes < BHE_STRIKES_MAX) ++e->strikes;
    return 1;
}

/* The measured interval includes the feed's intentional wait. Do not
 * accumulate slow time across a cap or classify a mixed-cadence frame. */
static inline int bh_engine_paced_frame(BhEngine *e, double now, double frame_ms, int at_floor,
                                        long long budget_ns, int changed)
{
    /* Match the feed controller's miss threshold for a capped feed.
     * Sustained misses even at that cadence can still switch engines. */
    double budget_ms = (double)budget_ns / 1.e6;
    if (changed || (budget_ms >= BHE_SLOW_MS && frame_ms <= 1.30 * budget_ms)) {
        e->slow_since = -1.;
        e->smooth_ms = 0.;
        return 0;
    }
    return bh_engine_frame(e, now, frame_ms, at_floor, 0);
}

/* Called about once a second while the cells draw. boundary: a scene change
 * is about to happen anyway (1), or this scene never changes (-1), or
 * neither (0). Returns 1 when the ray marcher should take the next scene (or
 * this one, when it never changes). */
static inline int bh_engine_return(BhEngine *e, double now, BhHeat level, int boundary)
{
    if (!e->voxel || e->known_hot || bh_engine_only_cells(e->mode) || bh_engine_has_no_ray(e) || e->why == BHE_WHY_SETTING || e->why == BHE_WHY_TURN) return 0;
    /* Cells that were no faster give the scene back at once. */
    if (e->why == BHE_WHY_SLOW && !bh_engine_gains(e)) return 1;
    int cool = level == BHT_NOMINAL || (e->why != BHE_WHY_HEAT && level == BHT_UNKNOWN);
    if (!cool) { e->cool_since = -1.; e->cool_credit = 0.; return 0; }
    if (e->cool_since < 0.) e->cool_since = now;
    double dwell = e->why == BHE_WHY_SLOW || e->why == BHE_WHY_HELD ? bh_engine_dwell(e) : BHE_DWELL;
    if (boundary < 0) dwell *= BHE_PINNED_FACTOR;
    else if (!boundary) return 0;
    if (now - e->since < dwell) return 0;
    if (e->why == BHE_WHY_HEAT && now - e->cool_since + e->cool_credit < BHE_COOL_FOR) return 0;
    return 1;
}

/* Whether this scene, or one before it, showed a fast system. */
static inline int bh_engine_fast(const BhEngine *e)
{
    return !e->strikes && (e->fast || (e->capable && !e->voxel && e->ray &&
                                       e->smooth_ms > 0. && e->smooth_ms <= BHE_FAST_MS));
}

/* The state as one line, for the next process: environment or a session file. */
static inline void bh_engine_save(const BhEngine *e, double now, char *text, size_t size)
{
    double cool = e->cool_since < 0. ? 0. : now - e->cool_since + e->cool_credit;
    int seconds = cool >= BHE_COOL_FOR ? (int)BHE_COOL_FOR : cool > 0. ? (int)cool : 0;
    snprintf(text, size, "%d %d %d %.0f %u %d %d", e->voxel, (int)e->why, e->strikes,
             now - e->since, e->no_gain, seconds, (e->ray && !e->voxel) + 2 * bh_engine_fast(e));
}

/* Reads what bh_engine_save wrote. since holds the seconds already spent. An
 * empty line is the mark older versions left: a heat switch, just made. */
static inline int bh_engine_load(BhEngine *e, const char *text)
{
    int voxel = 0, why = 0, strikes = 0;
    unsigned no_gain = 0;
    double spent = 0.;
    memset(e, 0, sizeof *e);
    if (!text) return 0;
    if (!text[strspn(text, " \t\r\n")]) { e->voxel = 1; e->why = BHE_WHY_HEAT; return 1; }
    int cool = -1, turns = 0;
    int n = sscanf(text, "%d %d %d %lf %u %d %d", &voxel, &why, &strikes, &spent, &no_gain, &cool, &turns);
    if (n < 4 || (voxel != 0 && voxel != 1) || why < 0 || why > BHE_WHY_WAIT ||
        strikes < 0 || !isfinite(spent) || spent < 0. || turns < 0 || turns > 3 || (n >= 6 && (cool < 0 || cool > BHE_COOL_FOR))) return 0;
    e->cool_credit = cool; /* -1 for older four/five-field records */
    e->voxel = voxel != 0;
    e->why = (BhEngineWhy)why;
    e->strikes = strikes > BHE_STRIKES_MAX ? BHE_STRIKES_MAX : strikes;
    e->since = spent;
    e->no_gain = no_gain;
    e->ray = turns & 1;
    e->fast = turns >> 1;
    return 1;
}

#endif
