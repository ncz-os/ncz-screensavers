/* Black Hole quality governor: sheds effects at run time on a GPU that cannot hold the frame rate, and
 * gives them back when there is headroom. Pure logic, no GL: the renderer feeds it frame times and reads
 * back how much of each effect to keep. The render scale is the first lever and belongs to the harness
 * (dynamic resolution, floor 0.35); the governor only starts shedding once the scale is at or below
 * BHG_SCALE_BEFORE_SHED, and lets the scale go to its floor only after everything here is shed.
 *
 * Order, cheapest loss of look per millisecond first (the table is bhg_names, in one place):
 *   droplets  fine-grain droplet field of a torn giant
 *   envelope  glow round the star or planet
 *   sky       nebula extras behind the hole
 *   jet       the jet march
 *   chunks    solid fragments (they shrink away; the small plane fragments stay)
 *   surface   surface maps on the star and the fragments
 * Never shed: the victim itself, the disk, the stream, and ray steps below the floor.
 *
 * Rules: one-second windows of frame time. A window slower than BHG_SHED_MS sheds the next effect. Ten
 * seconds of windows all faster than BHG_RESTORE_MS, and ten seconds since the last change, restore one.
 * A restore that has to be taken back within BHG_REGRET_S is not tried again for BHG_LOCK_S, and the
 * wait doubles each time, up to half an hour. Each effect
 * fades over BHG_FADE_S instead of popping. */
#ifndef BH_GOVERNOR_H
#define BH_GOVERNOR_H
#include <string.h>

enum { BHG_DROPLETS, BHG_ENVELOPE, BHG_SKY, BHG_JET, BHG_CHUNKS, BHG_SURFACE, BHG_EFFECTS };
static const char *const bhg_names[BHG_EFFECTS] = {"droplets", "envelope", "sky", "jet", "chunks", "surface"};
#define BHG_SHED_MS 45.0            /* slower than about 22 fps: shed                     */
#define BHG_RESTORE_MS 27.0         /* faster than about 37 fps for ten seconds: restore  */
#define BHG_WINDOW_S 1.0
#define BHG_HEADROOM_S 10.0
#define BHG_DWELL_S 10.0
#define BHG_REGRET_S 6.0
#define BHG_LOCK_S 120.0
#define BHG_FADE_S 0.5
#define BHG_SCALE_BEFORE_SHED 0.70  /* the render scale goes this low before any effect is shed */
#define BHG_SCALE_WHILE_SHEDDING 0.55 /* and no lower than this while there is still something to shed */

typedef struct {
    int level;                 /* effects 0 .. level-1 are shed                         */
    int ceiling;               /* lowest level a restore may reach while locked         */
    double lock_until, lock_s; /* the lock doubles each time a restore is regretted   */
    double win_start, win_sum; int win_n;
    double last_change, good_since, last_restore;
    double last_t;
    double keep[BHG_EFFECTS];  /* 1 fully drawn .. 0 gone, eased                        */
    int force[BHG_EFFECTS];    /* +1 always keep, -1 always shed, 0 governed            */
    double last_window_ms;
} BhGovernor;

static void bhg_init(BhGovernor *g, int level, double now) {
    memset(g, 0, sizeof *g);
    if (level < 0) level = 0;
    if (level > BHG_EFFECTS) level = BHG_EFFECTS;
    g->level = level;
    g->win_start = g->last_change = g->good_since = g->last_t = now;
    g->last_restore = -1e9;
    g->lock_s = BHG_LOCK_S;
    for (int i = 0; i < BHG_EFFECTS; i++) g->keep[i] = i < level ? 0.0 : 1.0;
}
static int bhg_shed(const BhGovernor *g, int effect) {
    if (g->force[effect] > 0) return 0;
    if (g->force[effect] < 0) return 1;
    return effect < g->level;
}
/* The floor the render scale may reach right now. */
static double bhg_scale_floor(const BhGovernor *g, double hard_floor) {
    double f = g->level >= BHG_EFFECTS ? hard_floor : BHG_SCALE_WHILE_SHEDDING;
    return f < hard_floor ? hard_floor : f;
}
/* One frame. scale is the render scale in force. Returns +1 after a shed, -1 after a restore, else 0. */
static int bhg_frame(BhGovernor *g, double now, double dt_ms, double scale) {
    double step = now - g->last_t;
    g->last_t = now;
    if (step < 0) step = 0;
    if (step > 0.25) step = 0.25;
    for (int i = 0; i < BHG_EFFECTS; i++) {
        double want = bhg_shed(g, i) ? 0.0 : 1.0, d = step / BHG_FADE_S;
        if (g->keep[i] < want) { g->keep[i] += d; if (g->keep[i] > want) g->keep[i] = want; }
        else if (g->keep[i] > want) { g->keep[i] -= d; if (g->keep[i] < want) g->keep[i] = want; }
    }
    if (!(dt_ms > 0)) return 0;
    g->win_sum += dt_ms; g->win_n++;
    if (now - g->win_start < BHG_WINDOW_S || g->win_n < 2) return 0;
    double mean = g->win_sum / g->win_n;
    g->last_window_ms = mean;
    g->win_start = now; g->win_sum = 0; g->win_n = 0;
    if (mean > BHG_RESTORE_MS) g->good_since = now;
    if (mean > BHG_SHED_MS) {
        /* dynamic resolution goes first; while it still has room, leave the effects alone */
        if (scale > BHG_SCALE_BEFORE_SHED + 1e-6 || g->level >= BHG_EFFECTS) return 0;
        if (now - g->last_restore < BHG_REGRET_S) {
            g->ceiling = g->level + 1; g->lock_until = now + g->lock_s;
            g->last_restore = -1e9;
            g->lock_s *= 2.0;
            if (g->lock_s > 1800.0) g->lock_s = 1800.0;
        }
        g->level++;
        g->last_change = now;
        return 1;
    }
    if (now >= g->lock_until) g->ceiling = 0;
    if (g->level > g->ceiling && now - g->good_since >= BHG_HEADROOM_S && now - g->last_change >= BHG_DWELL_S) {
        g->level--;
        g->last_change = g->last_restore = now;
        g->good_since = now;
        return -1;
    }
    return 0;
}
#endif
