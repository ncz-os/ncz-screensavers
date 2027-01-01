/* SPDX-License-Identifier: Apache-2.0 */
/* --kerr=auto in a live run: is the spin table worth it now? Arithmetic only,
 * so it can be tested. The ray marcher always has the program that can read
 * the table; this decides when a table is baked and how much of the picture
 * comes from it. */
#ifndef BH_KERR_AUTO_H
#define BH_KERR_AUTO_H
#include <math.h>

/* The least sideways shift of the shadow that is worth a table, in pixels of
 * the drawn picture. */
#define BHKA_LEAST_SHIFT_PX 2.0
/* The view is still when it stays this close to where it was for this long:
 * under 0.1 degrees a second, so a table then serves for ten seconds or more. */
#define BHKA_STILL_ANGLE (0.2 * 3.14159265358979323846 / 180.0)
#define BHKA_STILL_RADIUS 0.004
#define BHKA_STILL_SECONDS 2.0
/* Frame time against the budget of the frame rate asked for. */
#define BHKA_START_LOAD 1.20
#define BHKA_STOP_LOAD 1.35
#define BHKA_SLOW_SECONDS 3.0
#define BHKA_COOLDOWN 60.0
#define BHKA_MOST_DROPS 2
#define BHKA_FADE_IN 0.75
#define BHKA_FADE_OUT 0.4
/* Longer than this between two calls: another engine drew, or the device
 * stalled. Start again without the table, which is the safe side. */
#define BHKA_GAP 0.5

typedef enum {
    BHKA_SETTLING, /* no observer yet, or the view moved lately */
    BHKA_SMALL,    /* the spin would not be seen */
    BHKA_HOT,      /* the device is warm */
    BHKA_SLOW,     /* frames are over budget */
    BHKA_OFF,      /* too slow twice: not again this launch */
    BHKA_BAKING,   /* wanted; the table is not there yet */
    BHKA_ON
} BhKerrWhy;

typedef struct {
    double now;          /* seconds */
    double radius;       /* observer radius in M; 0: not known yet */
    double theta;        /* angle from the spin axis, radians */
    double spin;         /* 0..1 */
    double shadow_px;    /* diameter of the shadow without spin, drawn pixels */
    double target_ms;    /* the frame budget */
    int hot;             /* thermal level warm or above */
    int turned;          /* the viewer moved the view since the last call */
    int have_table;      /* the baked table fits radius and theta */
} BhKerrIn;

typedef struct {
    double last, frame_ms, mix;
    double anchor_radius, anchor_theta, anchor_at, slow_at, blocked_until;
    int drops;
    BhKerrWhy why;
} BhKerrAuto;

/* The spin moves the shadow about 2 a sin(theta) M sideways; without spin it
 * is 2 sqrt(27) M wide. */
static inline double bhka_shift_px(double spin, double theta, double shadow_px)
{
    return fabs(spin * sin(theta)) * shadow_px / sqrt(27.0);
}

/* Diameter of the shadow without spin for an observer at radius M, in units of
 * the picture's gnomonic plane. */
static inline double bhka_shadow_width(double radius)
{
    if (radius <= 3.0) return 0.0;
    double sine = sqrt(27.0 * (1.0 - 2.0 / radius)) / radius;
    if (sine > 0.999999) sine = 0.999999;
    return 2.0 * sine / sqrt(1.0 - sine * sine);
}

/* One frame. Returns 1 when a table should be baked for this view now. */
static inline int bhka_step(BhKerrAuto *k, const BhKerrIn *in)
{
    double dt = k->last > 0.0 ? in->now - k->last : 0.0;
    k->last = in->now;
    if (dt < 0.0 || dt > BHKA_GAP) {
        k->mix = 0.0;
        k->frame_ms = 0.0;
        k->anchor_radius = 0.0;
        k->slow_at = 0.0;
        dt = 0.0;
    }
    if (dt > 0.0)
        k->frame_ms = k->frame_ms > 0.0 ? k->frame_ms + 0.05 * (dt * 1000.0 - k->frame_ms) : dt * 1000.0;

    if (in->radius > 0.0 &&
        (k->anchor_radius <= 0.0 || in->turned ||
         fabs(in->radius / k->anchor_radius - 1.0) > BHKA_STILL_RADIUS ||
         fabs(in->theta - k->anchor_theta) > BHKA_STILL_ANGLE)) {
        k->anchor_radius = in->radius;
        k->anchor_theta = in->theta;
        k->anchor_at = in->now;
    }
    int still = k->anchor_radius > 0.0 && in->now - k->anchor_at >= BHKA_STILL_SECONDS && !in->turned;

    /* Slow with the table on the screen: give it up, and after that for longer. */
    int slow_now = k->mix > 0.0 && k->frame_ms > BHKA_STOP_LOAD * in->target_ms;
    if (!slow_now) k->slow_at = 0.0;
    else if (k->slow_at <= 0.0) k->slow_at = in->now;
    else if (in->now - k->slow_at >= BHKA_SLOW_SECONDS && in->now >= k->blocked_until) {
        k->drops++;
        k->blocked_until = in->now + BHKA_COOLDOWN;
        k->slow_at = 0.0;
    }

    int keep = 0, bake = 0;
    if (k->drops >= BHKA_MOST_DROPS) k->why = BHKA_OFF;
    else if (in->hot) k->why = BHKA_HOT;
    else if (in->now < k->blocked_until) k->why = BHKA_SLOW;
    else if (in->radius <= 0.0 || in->turned) k->why = BHKA_SETTLING;
    /* A picture already from the table stays a little below the start size. */
    else if (bhka_shift_px(in->spin, in->theta, in->shadow_px) <
             (k->mix > 0.0 ? 0.75 : 1.0) * BHKA_LEAST_SHIFT_PX) k->why = BHKA_SMALL;
    else if (in->have_table && (k->mix > 0.0 || still)) {
        if (k->mix <= 0.0 && k->frame_ms > BHKA_START_LOAD * in->target_ms) k->why = BHKA_SLOW;
        else { k->why = BHKA_ON; keep = 1; }
    } else if (!still) k->why = BHKA_SETTLING;
    else if (k->frame_ms > BHKA_START_LOAD * in->target_ms) k->why = BHKA_SLOW;
    else { k->why = BHKA_BAKING; bake = 1; }

    if (keep) k->mix = fmin(1.0, k->mix + dt / BHKA_FADE_IN);
    else k->mix = fmax(0.0, k->mix - dt / BHKA_FADE_OUT);
    return bake;
}

static inline const char *bhka_name(BhKerrWhy why)
{
    static const char *const names[] = {"waiting for a still view", "shadow too small to show spin",
        "off while warm", "off while frames are slow", "off: too slow on this device",
        "preparing the spin table", "spin table on"};
    return names[why];
}
#endif
