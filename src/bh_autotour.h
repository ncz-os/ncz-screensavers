/* SPDX-License-Identifier: Apache-2.0 */
/* bh_autotour.h - the autotour camera: which view, where the camera is.
 *
 * Plain C, header only: <math.h> and the view table. A renderer keeps one
 * BhTour (zero it, then bha_init), and each frame calls bha_step() with the
 * presentation clock. The result is a camera on a sphere about the subject's
 * centre (azimuth, elevation, distance), so a transition can never pass
 * through the middle: the distance is interpolated in log space between two
 * legal distances.
 *
 * Untimed sets cycle on the presentation clock: dwell, then transition. Timed
 * sets (phase >= 0) follow the scene's cycle, so event close-ups land on the
 * event.
 */
#ifndef BH_AUTOTOUR_H
#define BH_AUTOTOUR_H
#include <math.h>
#include <string.h>
#include <stdint.h>
#include "bh_autotour_views.h"
#include "bh_autotour_flights.h"

#define BHA_DWELL_S       14.0  /* at pace 1 */
#define BHA_MOVE_S        6.0   /* transition at pace 1 */
#define BHA_FADE_S        0.6   /* reduced motion: dip to black around a cut */
#define BHA_DRIFT_DEG_S   6.0   /* azimuth drift, one turn a minute: about 10 px/s at the
                                 * subject's edge on a phone, so it is seen to move */
#define BHA_DRIFT_REDUCED 0.35
/* About a pair that circles, the eye drifts this share of the drift, against
 * the orbit: a camera that goes with the orbit cancels it, and the pair seems
 * to stop, back up and start again at every change of view. */
#define BHA_COUNTER       0.5
#define BHA_IDLE_RESUME_S 45.0  /* after the last user input */
#define BHA_ELEV_MIN      3.0   /* never crosses the disk plane */
#define BHA_ELEV_MAX      80.0  /* never the gimbal pole */
#define BHA_DEG           0.017453292519943295

typedef struct {
    int enabled;          /* the option: 0 off */
    int user_off;         /* the user moved the camera */
    int reduced_motion, watch;
    double pace;          /* 0.25..4 */
    double idle_resume;   /* seconds; <= 0: only the button resumes */
    double last_input, resume_at;
    double u_az, u_el, u_zoom; /* the user's manual orbit, degrees / factor */
    double hold_az, hold_el, hold_fill, hold_off; /* the tour camera when the user took over */
    double hold_counter;
    int hold_index;
    long rounds;          /* completed passes over the set */
    int last_index;
    /* named flights (bh_autotour_flights.h); off until a host sets flying */
    int flying;           /* 1: fly them instead of the authored views */
    int chosen;           /* the viewer's tour, -1: dealt at random */
    int flight, dir;      /* the one being flown, -1: deal the next */
    uint32_t deal;        /* random state */
    double since;         /* when it began */
    double az0, offset;   /* degrees; where on its keys it began, 0..1 */
    double from_el, from_fill; /* where the one before left the camera */
    double run, stepped;  /* dying stars: degrees turned since the cut, and when last */
} BhTour;

typedef struct {
    int index;            /* view number in the set, -1: no tour */
    const BhTourView *view;
    double az, el;        /* radians; el above the plane (negative only for glances) */
    double fill;          /* target subject diameter / short side */
    double blend;         /* 0..1 transition from the previous view */
    double fade;          /* 1, lower around a reduced-motion cut */
    double caption_alpha; /* 0..1 */
    double off;           /* radians: the turn added to a scene's own camera */
    double counter;       /* radians: the only turn about a circling pair, against its orbit */
    double pass, keep_el; /* 0..1 weights of BHA_PASS and BHA_KEEP_EL across a transition */
    double progress;      /* 0..1 along the view being flown */
    double named_s;       /* seconds since this view was named */
    double zoom;          /* the viewer's own zoom, part of fill; 0: none */
} BhTourCamera;

static inline void bha_init(BhTour *t, int enabled, int watch, int reduced, double pace) {
    memset(t, 0, sizeof *t);
    t->enabled = enabled; t->watch = watch; t->reduced_motion = reduced;
    t->pace = pace > 0 ? (pace < .25 ? .25 : pace > 4 ? 4 : pace) : 1;
    t->idle_resume = BHA_IDLE_RESUME_S;
    t->u_zoom = 1; t->last_index = -1; t->resume_at = -1e9;
    t->hold_el = 20 * BHA_DEG; t->hold_fill = .7;
    t->chosen = t->flight = -1; t->dir = 1;
}
static inline double bha_ease(double x) {
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * x * (x * (x * 6 - 15) + 10);
}
/* Fly the named tours, dealt from seed. */
static inline void bha_fly_start(BhTour *t, uint32_t seed) {
    t->flying = 1; t->flight = -1; t->deal = seed ? seed : 1;
    t->az0 = 0; t->from_el = -1000;
}
/* The viewer picks tour i of the scene, or -1 for the random deal. */
static inline void bha_fly_choose(BhTour *t, int i) {
    if (t->chosen != i) { t->chosen = i; t->flight = -1; }
}
static inline double bha_random(BhTour *t) { /* 0..1 */
    uint32_t x = t->deal;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    t->deal = x;
    return (x >> 8) / 16777216.;
}
/* A smooth closed curve through four keys, u in turns of the curve. */
static inline double bha_key(const float k[4], double u) {
    double x = (u - floor(u)) * 4, f = x - floor(x);
    int i = (int)x & 3;
    double a = k[(i + 3) & 3], b = k[i], c = k[(i + 1) & 3], d = k[(i + 2) & 3];
    return b + .5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
}
/* Scenes drawn as two bodies circling the same way: a flight only counters. */
static inline int bha_scene_circles(int scene) { return scene == 1 || scene == 2 || scene == 10 || scene == 11; }
/* Seconds of a scene during which its cut star must stay framed from the
 * scene's own side (core collapse, gamma-ray burst). */
static inline double bha_scene_cut(int scene) { return scene == 17 ? 45 : scene == 18 ? 26 : 0; }
#define BHA_GLANCES 14   /* the wormhole: elevation is a look, either way */
#define BHA_THROUGH 12   /* the remnant: off turns the flown path, az the gaze */
#define BHA_DEAL_BLEND_S 6.0

static inline void bha_fly(BhTour *t, int scene, double now, double scene_s, double cycle_s, BhTourCamera *c) {
    const BhFlightSet *s = &bha_flights[scene];
    const BhFlightTour *f = t->flight >= 0 && t->flight < s->count ? &s->tour[t->flight] : 0;
    double dur = f ? f->dur / t->pace : 0;
    if (!f || now - t->since >= dur || now < t->since) {
        double start = now;
        if (f && now >= t->since) {
            double u = 1 + t->offset;
            t->rounds++;
            t->az0 = remainder(t->az0 + t->dir * f->turns * 360, 360.);
            t->from_el = bha_key(f->elev, u); t->from_fill = bha_key(f->fill, u);
            if (now - t->since < dur + 1) start = t->since + dur;
        } else {
            t->az0 = 360 * bha_random(t);
            t->from_el = -1000;
        }
        int next = t->chosen;
        if (next < 0 || next >= s->count) {
            next = (int)(bha_random(t) * s->count);
            if (next == t->flight && s->count > 1) next = (next + 1) % s->count;
        }
        t->flight = next; t->since = start;
        t->dir = bha_random(t) < .5 ? -1 : 1;
        t->offset = bha_random(t);
        f = &s->tour[next];
        /* A slow tour turns the way the scene's own camera does, so the two
         * never cancel; so does one that follows a cut star. */
        if (f->turns < .25f || bha_scene_cut(scene) > 0) t->dir = 1;
        if (bha_scene_circles(scene)) t->dir = -1; /* against the orbit, never with it */
        dur = f->dur / t->pace;
    }
    double into = now - t->since, u = into / dur;
    double blend = t->from_el > -999 ? bha_ease(into / BHA_DEAL_BLEND_S) : 1;
    double el = bha_key(f->elev, u + t->offset), fill = bha_key(f->fill, u + t->offset);
    if (blend < 1) { el = t->from_el + (el - t->from_el) * blend; fill = t->from_fill + (fill - t->from_fill) * blend; }
    double az = t->az0 + t->dir * (f->turns * 360 * u + f->sway * sin(6.283185307179586 * u));
    /* a tour that stays on one side still breathes in and out */
    if (f->turns < .25f) { double s2 = sin(3.141592653589793 * u); fill -= .07 * s2 * s2; }
    double keep = 0;
    double cut = bha_scene_cut(scene);
    if (cut > 0 && cycle_s > 0) {
        /* Cross slowly from one side of the scene's own camera to the other
         * while the star is cut, then set off, gathering speed over 8 s. */
        double ts = fmod(scene_s, cycle_s), d = ts - cut;
        double w = bha_ease(d / 8), step = now - t->stepped;
        if (d <= 0) t->run = 0;
        else if (step > 0) t->run += t->dir * w * f->turns * 360 / (f->dur / t->pace) * fmin(step, .5);
        az = 26 * fmin(ts / cut, 1.) - 13 + t->run;
        double held = .74 + .055 * cos(6.283185307179586 * ts / 14); /* breathing out from the scene's distance */
        fill = held + (fill - held) * w;
        keep = 1 - w;
    } else if (scene == BHA_GLANCES) {
        az = t->dir * f->sway * sin(6.283185307179586 * u);
    }
    t->stepped = now;
    double low = scene == BHA_GLANCES ? -20 : BHA_ELEV_MIN, high = scene == BHA_GLANCES ? 20 : BHA_ELEV_MAX;
    el = fmax(low, fmin(high, el));
    c->index = t->flight; c->view = &f->view; c->blend = blend;
    c->az = c->off = c->counter = remainder(az, 360.) * BHA_DEG;
    c->el = el * BHA_DEG;
    if (scene == BHA_THROUGH) {
        double swing = sin(6.283185307179586 * u);
        c->az = t->dir * f->sway * swing * BHA_DEG;
        c->off = c->counter = remainder(t->az0 + t->dir * f->turns * 360 * u, 360.) * BHA_DEG;
    }
    c->fill = fmax(.42, fmin(1.3, fill));
    c->pass = (f->view.flags & BHA_PASS) != 0; c->keep_el = keep;
    c->named_s = into;
    c->progress = fmax(0., fmin(1., u));
    c->caption_alpha = bha_ease(into / .8) * bha_ease((dur - into) / .8);
}
/* The user dragged or pinched: the tour stops and the camera follows. */
static inline void bha_user_input(BhTour *t, double now, double daz_deg, double del_deg, double zoom) {
    t->user_off = 1; t->last_input = now;
    t->u_az = remainder(t->u_az + daz_deg, 360.);
    t->u_el = fmax(-160., fmin(160., t->u_el + del_deg));
    if (zoom > 0) t->u_zoom = fmax(.4, fmin(2.5, t->u_zoom * zoom));
}
/* The "tour" button: back to the tour now, easing from the user's camera. */
static inline void bha_resume(BhTour *t, double now) {
    if (t->user_off) t->resume_at = now;
    t->user_off = 0;
}
static inline int bha_touring(const BhTour *t) { return t->enabled && !t->user_off; }

/* The k-th view (wrapping, k may be negative) of the set this screen uses. */
static inline int bha_nth(const BhTourSet *s, int watch, long k) {
    int n = 0;
    for (int i = 0; i < s->count; i++) if (!watch || (s->view[i].flags & BHA_WATCH)) n++;
    if (!n) return 0;
    long want = ((k % n) + n) % n;
    for (int i = 0; i < s->count; i++)
        if (!watch || (s->view[i].flags & BHA_WATCH)) { if (!want) return i; want--; }
    return 0;
}

/* The user's offsets, weight w, applied to a camera and held inside the legal
 * range: the elevation never reaches the plane or the pole, and no zoom goes
 * wider than the screen's smallest fill. */
static inline void bha_apply_user(const BhTour *t, double w, BhTourCamera *c) {
    if (w > 0) {
        c->az += t->u_az * w * BHA_DEG;
        c->off += t->u_az * w * BHA_DEG;
        c->counter += t->u_az * w * BHA_DEG;
        c->keep_el *= 1 - w;
        c->pass *= 1 - w;
        double el = c->el + t->u_el * w * BHA_DEG;
        c->el = fmax(BHA_ELEV_MIN * BHA_DEG, fmin(BHA_ELEV_MAX * BHA_DEG, el));
        c->zoom = pow(t->u_zoom, w);
        c->fill *= c->zoom;
    }
    double least = t->watch ? BHA_MIN_FILL_WATCH : BHA_MIN_FILL;
    if (c->fill < least) c->fill = least;
}

/* Where, in the cycle (0..1), the move to the k-th view of this screen begins:
 * early enough to arrive on the view's phase. The first view opens the cycle. */
static inline double bha_start(const BhTour *t, const BhTourSet *s, long k, double cycle_s) {
    int n = 0;
    for (int i = 0; i < s->count; i++)
        if (!t->watch || (s->view[i].flags & BHA_WATCH)) n++;
    k %= n; if (k < 0) k += n;
    double at = s->view[bha_nth(s, t->watch, k)].phase;
    if (k == 0) return at;
    double gap = (at - s->view[bha_nth(s, t->watch, k - 1)].phase) * cycle_s;
    double lead = t->reduced_motion ? BHA_FADE_S : BHA_MOVE_S / t->pace;
    return at - fmin(lead, .6 * gap) / cycle_s;
}

/* now: presentation seconds. cycle_s/scene_s: the scene's cycle length and its
 * time (cycle_s <= 0: none). Returns 0 (index -1) when there is no tour. While
 * the user holds the camera it returns 1 with their camera and no caption. */
static inline int bha_step(BhTour *t, int scene, double now, double scene_s, double cycle_s,
                           BhTourCamera *c) {
    memset(c, 0, sizeof *c);
    c->index = -1; c->fade = 1;
    if (!t->enabled || scene < 0 || scene >= BHA_SET_COUNT) return 0;
    const BhTourSet *s = &bha_sets[scene];
    double move = BHA_MOVE_S / t->pace;
    if (t->user_off) {
        if (t->idle_resume > 0 && now - t->last_input >= t->idle_resume) bha_resume(t, now);
        else {
            const BhFlightSet *fs = &bha_flights[scene];
            if (t->flying && !t->watch && !t->reduced_motion && fs->count) {
                c->index = t->hold_index < fs->count ? t->hold_index : 0;
                c->view = &fs->tour[c->index].view;
            } else {
                c->index = t->hold_index < s->count ? t->hold_index : 0;
                c->view = &s->view[c->index];
            }
            c->az = t->hold_az; c->el = t->hold_el; c->fill = t->hold_fill; c->blend = 1;
            c->off = t->hold_off;
            c->counter = t->hold_counter;
            bha_apply_user(t, 1, c);
            return 1;
        }
    }
    if (t->flying && !t->watch && !t->reduced_motion && bha_flights[scene].count) {
        bha_fly(t, scene, now, scene_s, cycle_s, c);
        double w = 1 - bha_ease((now - t->resume_at) / (BHA_MOVE_S / t->pace));
        bha_apply_user(t, w, c);
        t->hold_az = c->az; t->hold_el = c->el; t->hold_fill = c->fill; t->hold_off = c->off;
        t->hold_counter = c->counter; t->hold_index = c->index;
        if (w <= 0) { t->u_az = t->u_el = 0; t->u_zoom = 1; }
        return 1;
    }
    int timed = s->view[0].phase >= 0 && cycle_s > 0;
    int cur, prev;
    double into, len, plen; /* seconds into this view, its length, the previous one's */
    if (timed) {
        double ph = fmod(scene_s, cycle_s); if (ph < 0) ph += cycle_s;
        ph /= cycle_s;
        long n = 0, k = -1; /* views of this screen whose move has started */
        for (int i = 0; i < s->count; i++) {
            if (t->watch && !(s->view[i].flags & BHA_WATCH)) continue;
            if (ph >= bha_start(t, s, n, cycle_s)) k = n;
            n++;
        }
        if (k < 0) k = n - 1;
        cur = bha_nth(s, t->watch, k);
        /* the first view opens with the cycle: the scene itself cuts there */
        prev = k > 0 ? bha_nth(s, t->watch, k - 1) : cur;
        double start = bha_start(t, s, k, cycle_s);
        double end = k + 1 >= n ? 1. : bha_start(t, s, k + 1, cycle_s);
        into = (ph - start) * cycle_s;
        if (into < 0) into += cycle_s;
        len = (end - start) * cycle_s;
        plen = k > 0 ? (start - bha_start(t, s, k - 1, cycle_s)) * cycle_s : 0;
        /* the move ends on the view's own phase, so the event finds the camera there */
        double lead = (s->view[cur].phase - start) * cycle_s;
        if (lead > 0) move = lead;
        else if (move > len * .6) move = len * .6;
    } else {
        len = (BHA_DWELL_S + BHA_MOVE_S) / t->pace;
        double since = now < 0 ? 0 : now;
        long k = (long)floor(since / len);
        into = since - (double)k * len;
        cur = bha_nth(s, t->watch, k);
        prev = k > 0 ? bha_nth(s, t->watch, k - 1) : cur; /* opens on the first view */
        plen = k > 0 ? len : 0;
    }
    if (cur < t->last_index) t->rounds++;
    t->last_index = cur;
    const BhTourView *a = &s->view[prev], *b = &s->view[cur];
    double e = bha_ease(into / move);
    if (t->reduced_motion) {
        /* no flying: cut in the middle of a short dip to black */
        c->fade = into < 2 * BHA_FADE_S && prev != cur ? fmin(1., fabs(into - BHA_FADE_S) / BHA_FADE_S) : 1;
        e = into >= BHA_FADE_S ? 1 : 0;
    }
    double drift = (t->reduced_motion ? BHA_DRIFT_REDUCED : BHA_DRIFT_DEG_S) * now * t->pace;
    double fa = t->watch ? a->fill_watch : a->fill, fb = t->watch ? b->fill_watch : b->fill;
    c->index = cur; c->view = b;
    c->blend = e;
    c->az = (remainder(drift, 360.) + a->azim + remainder((double)b->azim - a->azim, 360.) * e) * BHA_DEG;
    c->el = (a->elev + (b->elev - a->elev) * e) * BHA_DEG;
    /* For cameras of the scene's own: the turn added to theirs. It runs
     * steadily through every view, never winding back, on top of each view's
     * own angle. */
    double rate = (t->reduced_motion ? BHA_DRIFT_REDUCED : BHA_DRIFT_DEG_S) * t->pace;
    double oa = a->flags & BHA_PASS ? 0 : a->azim, ob = b->flags & BHA_PASS ? 0 : b->azim;
    c->off = (remainder(rate * now, 360.) + oa + remainder(ob - oa, 360.) * e) * BHA_DEG;
    c->counter = remainder(-BHA_COUNTER * drift, 360.) * BHA_DEG;
    double pa = (a->flags & BHA_PASS) != 0, pb = (b->flags & BHA_PASS) != 0;
    double ka = (a->flags & BHA_KEEP_EL) != 0, kb = (b->flags & BHA_KEEP_EL) != 0;
    c->pass = pa + (pb - pa) * e; c->keep_el = ka + (kb - ka) * e;
    c->fill = exp(log(fa) + (log(fb) - log(fa)) * e);
    double named = into - (t->reduced_motion ? BHA_FADE_S : move * .5);
    c->named_s = named > 0 ? named : 0;
    c->caption_alpha = bha_ease(named / .8) * bha_ease((len - into) / .8);
    double w = 1 - bha_ease((now - t->resume_at) / (BHA_MOVE_S / t->pace));
    bha_apply_user(t, w, c);
    /* what a user who takes over now would start from */
    t->hold_az = c->az; t->hold_el = c->el; t->hold_fill = c->fill; t->hold_off = c->off;
    t->hold_counter = c->counter; t->hold_index = cur;
    if (w <= 0) { t->u_az = t->u_el = 0; t->u_zoom = 1; }
    return 1;
}

/* The distance that makes a subject of radius R fill `fill` of the short side.
 * half_tan: tan of half the vertical field of view; aspect: width / height.
 * For a camera whose half_tan is already measured on the short side pass
 * aspect 1. */
static inline double bha_distance(double radius, double fill, double half_tan, double aspect) {
    double shortside = aspect < 1 ? aspect : 1;
    return radius / (fill * half_tan * shortside);
}
/* The fraction of the short side a subject covers from distance d. */
static inline double bha_fraction(double radius, double d, double half_tan, double aspect) {
    double shortside = aspect < 1 ? aspect : 1;
    return radius / (d * half_tan * shortside);
}
#endif
