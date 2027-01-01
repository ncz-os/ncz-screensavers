/* SPDX-License-Identifier: Apache-2.0 */
/* bh_maneuver.h - what a flying camera is doing, in one word, from its own
 * motion. Every host shows the same word for the same flight. The camera is
 * given by its distance from the center (any unit), its angle round the axis of
 * the disk, its height above the disk plane, both in radians, and how far it
 * looks away from the center. Only changes are used, never invented speeds. */
#ifndef BH_MANEUVER_H
#define BH_MANEUVER_H

#include <math.h>

typedef enum {
    BH_MAN_HOLD = 0,
    BH_MAN_CLOSE,       /* the distance is falling */
    BH_MAN_AWAY,        /* the distance is growing */
    BH_MAN_ORBIT_LEFT,  /* round the axis, clockwise seen from above */
    BH_MAN_ORBIT_RIGHT, /* the other way: toward the viewer's right */
    BH_MAN_CLIMB,       /* farther from the disk plane */
    BH_MAN_DIVE,        /* nearer the disk plane */
    BH_MAN_TURN,        /* the look is coming round to the center */
    BH_MAN_COUNT
} BhManeuverKind;

#define BH_MAN_SMOOTH_S 0.8 /* the rates are averaged over about this long */
#define BH_MAN_STAY_S 2.0   /* a word stays at least this long */
#define BH_MAN_GAP_S 1.0    /* samples farther apart than this start over */

typedef struct {
    int started;
    double t, range, az, el, aim; /* the last sample */
    double r_range, r_az, r_el, r_aim; /* smoothed rates per second */
    double since;
    BhManeuverKind kind;
} BhManeuver;

/* How strongly the motion says this word; 1 is enough to say it. */
static inline double bh_maneuver_score(const BhManeuver *m, BhManeuverKind k) {
    switch (k) {
    case BH_MAN_CLOSE: return -m->r_range / 0.012; /* 1.2 percent a second */
    case BH_MAN_AWAY: return m->r_range / 0.012;
    case BH_MAN_ORBIT_LEFT: return -m->r_az / 0.035; /* 2 degrees a second */
    case BH_MAN_ORBIT_RIGHT: return m->r_az / 0.035;
    case BH_MAN_CLIMB: return m->r_el / 0.018; /* 1 degree a second */
    case BH_MAN_DIVE: return -m->r_el / 0.018;
    case BH_MAN_TURN: return -m->r_aim / 0.05;
    default: return 0.;
    }
}

/* One sample at time t, seconds; returns the word to show. A sample that goes
 * back in time or comes after a gap starts over at "holding". */
static inline BhManeuverKind bh_maneuver_step(BhManeuver *m, double t, double range,
                                              double az, double el, double aim) {
    double dt = t - m->t;
    if (!m->started || dt < 0. || dt > BH_MAN_GAP_S || !(range > 0.)) {
        BhManeuver fresh = {0};
        *m = fresh;
        m->started = range > 0.;
        m->t = t; m->range = range; m->az = az; m->el = el; m->aim = aim;
        m->since = t - BH_MAN_STAY_S; /* the first word need not wait */
        return BH_MAN_HOLD;
    }
    if (dt < 1e-4) return m->kind;
    double a = 1. - exp(-dt / BH_MAN_SMOOTH_S);
    m->r_range += a * ((range - m->range) / m->range / dt - m->r_range);
    m->r_az += a * (remainder(az - m->az, 6.283185307179586) / dt - m->r_az);
    m->r_el += a * ((fabs(el) - fabs(m->el)) / dt - m->r_el);
    m->r_aim += a * ((aim - m->aim) / dt - m->r_aim);
    m->t = t; m->range = range; m->az = az; m->el = el; m->aim = aim;

    BhManeuverKind best = BH_MAN_HOLD;
    double top = 1.;
    for (int k = BH_MAN_CLOSE; k < BH_MAN_COUNT; ++k) {
        double s = bh_maneuver_score(m, (BhManeuverKind)k);
        if (s >= top) { top = s; best = (BhManeuverKind)k; }
    }
    /* Keep the word while its motion goes on and nothing clearly outdoes it. */
    double now = bh_maneuver_score(m, m->kind);
    int keep = m->kind != BH_MAN_HOLD && now >= .6 && (best == BH_MAN_HOLD || top < now * 1.5);
    if (best != m->kind && !keep && t - m->since >= BH_MAN_STAY_S) {
        m->kind = best;
        m->since = t;
    }
    return m->kind;
}

#endif
