/* SPDX-License-Identifier: Apache-2.0 */
/* bh_autotour_views.h - the autotour view table of the Black Hole scenes.
 *
 * Plain data: no includes beyond <stdint.h>, no GL, no engine types, so every
 * renderer (ray marcher, cells, the watch CPU renderer) reads the same rows.
 * The camera always looks at the subject's centre. The camera math is in
 * bh_autotour.h.
 *
 * Framing is by FILL, not by distance: the subject's diameter as a fraction of
 * the SHORT screen side. A renderer turns it into a distance with its own lens
 * (bh_autotour.h, bha_distance). No view is wider than BHA_MIN_FILL (normal
 * screens) or BHA_MIN_FILL_WATCH (watch).
 */
#ifndef BH_AUTOTOUR_VIEWS_H
#define BH_AUTOTOUR_VIEWS_H
#include <stdint.h>

#define BHA_MIN_FILL       0.35f
#define BHA_MIN_FILL_WATCH 0.50f

enum { BHA_WIDE, BHA_ORBIT, BHA_CLOSE, BHA_POLE, BHA_EDGE, BHA_EVENT };
enum {
    BHA_WATCH = 1,   /* in the short set of small screens */
    BHA_PASS = 2,    /* caption only: the scene's own camera flies (fly-through, deliberate dive) */
    BHA_KEEP_EL = 4  /* keep the scene's own elevation (it is the science: viewing angle) */
};

typedef struct {
    const char *caption;   /* shown on screen */
    const char *brief;     /* small screens, at most 14 characters */
    uint8_t kind, flags;
    float elev;            /* camera elevation above the disk/orbit plane, degrees, 3..80 */
    float azim;            /* azimuth offset from the tour's base azimuth, degrees */
    float fill;            /* subject diameter / short screen side, normal screens */
    float fill_watch;      /* same, watch screens */
    float phase;           /* scene-cycle phase 0..1 where this view starts; < 0: untimed */
} BhTourView;

typedef struct { const BhTourView *view; int count; } BhTourSet;

#define BHA_V(c,b,k,f,el,az,fl,fw,ph) {c,b,k,f,el,az,fl,fw,ph}
#define W BHA_WATCH
#define P BHA_PASS
#define E BHA_KEEP_EL

static const BhTourView bha_single[] = {
    BHA_V("The accretion disk", "Disk", BHA_WIDE, W, 18, 0, .62f, .80f, -1),
    BHA_V("Orbit", "Orbit", BHA_ORBIT, 0, 11, 70, .78f, .90f, -1),
    BHA_V("Close pass", "Close", BHA_CLOSE, W, 9, 150, 1.20f, 1.30f, -1),
    BHA_V("Over the pole", "Pole", BHA_POLE, W, 76, 210, .70f, .85f, -1),
    BHA_V("Edge on", "Edge on", BHA_EDGE, W, 3.5f, 290, .72f, .88f, -1),
};
static const BhTourView bha_binary[] = {
    BHA_V("The pair", "The pair", BHA_WIDE, W, 28, 0, .65f, .82f, -1),
    BHA_V("Orbit with the pair", "Orbit", BHA_ORBIT, 0, 16, 80, .78f, .90f, -1),
    BHA_V("Close pass", "Close", BHA_CLOSE, W, 12, 160, 1.05f, 1.15f, -1),
    BHA_V("Above the orbit", "From above", BHA_POLE, W, 76, 220, .66f, .82f, -1),
    BHA_V("In the orbital plane", "Edge on", BHA_EDGE, 0, 5, 300, .72f, .86f, -1),
};
static const BhTourView bha_merger[] = {
    BHA_V("Inspiral", "Inspiral", BHA_WIDE, W, 30, 0, .65f, .82f, 0.00f),
    BHA_V("Above the orbit", "From above", BHA_POLE, 0, 74, 50, .68f, .82f, 0.18f),
    BHA_V("In the orbital plane", "Edge on", BHA_EDGE, 0, 6, 120, .74f, .86f, 0.36f),
    BHA_V("Last orbits", "Last orbits", BHA_CLOSE, W, 22, 180, .95f, 1.05f, 0.54f),
    BHA_V("The holes merge", "Merger", BHA_EVENT, W, 38, 210, 1.00f, 1.10f, 0.66f),
    BHA_V("Ringdown and the remnant", "Ringdown", BHA_ORBIT, W, 16, 280, .80f, .92f, 0.80f),
};
static const BhTourView bha_tde[] = {
    BHA_V("A star falls in", "Star", BHA_WIDE, W, 55, 0, .65f, .82f, 0.00f),
    BHA_V("Tidal disruption", "Torn apart", BHA_EVENT, W, 42, 40, 1.00f, 1.10f, 0.06f),
    BHA_V("The debris stream", "Stream", BHA_POLE, W, 74, 100, .72f, .85f, 0.20f),
    BHA_V("The stream returns", "Fallback", BHA_ORBIT, 0, 22, 170, .80f, .92f, 0.38f),
    BHA_V("A new disk forms", "New disk", BHA_CLOSE, W, 14, 240, 1.05f, 1.15f, 0.62f),
    BHA_V("Edge on", "Edge on", BHA_EDGE, 0, 5, 300, .74f, .88f, 0.82f),
};
static const BhTourView bha_galaxy[] = {
    BHA_V("Dive to the nucleus", "The dive", BHA_WIDE, W|P, 30, 0, .80f, .90f, 0.00f),
    BHA_V("The nucleus", "Nucleus", BHA_ORBIT, W, 18, 30, .80f, .90f, 0.42f),
    BHA_V("Above the core", "From above", BHA_POLE, 0, 60, 90, .70f, .85f, 0.62f),
    BHA_V("Close to the hole", "Close", BHA_CLOSE, W, 10, 150, 1.05f, 1.15f, 0.80f),
};
static const BhTourView bha_three[] = {
    BHA_V("Three black holes", "Three", BHA_WIDE, W, 36, 0, .68f, .84f, -1),
    BHA_V("The figure eight", "Figure 8", BHA_POLE, W, 76, 40, .72f, .86f, -1),
    BHA_V("Close pass", "Close", BHA_CLOSE, W, 18, 130, 1.00f, 1.10f, -1),
    BHA_V("In the orbital plane", "Edge on", BHA_EDGE, 0, 6, 220, .74f, .88f, -1),
    BHA_V("Orbit", "Orbit", BHA_ORBIT, 0, 24, 300, .80f, .90f, -1),
};
static const BhTourView bha_quasar[] = {
    BHA_V("The quasar", "Quasar", BHA_WIDE, W, 12, 0, .65f, .82f, -1),
    BHA_V("Jets, side on", "Jets", BHA_EDGE, W, 5, 80, .70f, .84f, -1),
    BHA_V("Down the jet", "Down the jet", BHA_POLE, 0, 68, 150, .72f, .86f, -1),
    BHA_V("The central engine", "Engine", BHA_CLOSE, W, 14, 230, 1.20f, 1.30f, -1),
    BHA_V("Orbit", "Orbit", BHA_ORBIT, 0, 24, 300, .80f, .90f, -1),
};
/* The compact objects, binaries and bursts have their own authored camera
 * distance (a dive, or one that keeps an expanding event in frame); fill is
 * applied against that framing. */
static const BhTourView bha_pulsar[] = {
    BHA_V("The pulsar wind nebula", "Nebula", BHA_WIDE, W, 27, 0, .80f, .90f, 0.00f),
    BHA_V("Torus and jets", "Torus", BHA_ORBIT, W, 18, 40, .80f, .90f, 0.22f),
    BHA_V("The striped wind", "Wind", BHA_ORBIT, 0, 45, 90, .80f, .90f, 0.45f),
    BHA_V("Lighthouse beams", "Beams", BHA_CLOSE, W, 16, 150, .90f, 1.05f, 0.66f),
};
static const BhTourView bha_magnetar[] = {
    BHA_V("The magnetar", "Magnetar", BHA_WIDE, W, 22, 0, .75f, .88f, 0.00f),
    BHA_V("Twisted field lines", "Field lines", BHA_EDGE, W, 6, 70, .80f, .92f, 0.20f),
    BHA_V("The giant flare", "Flare", BHA_EVENT, W, 24, 130, .85f, .95f, 0.42f),
    BHA_V("From the pole", "Pole", BHA_POLE, 0, 70, 200, .80f, .90f, 0.72f),
};
static const BhTourView bha_xray[] = {
    BHA_V("Star and black hole", "The pair", BHA_WIDE, W, 24, 0, .80f, .90f, -1),
    BHA_V("Orbit", "Orbit", BHA_ORBIT, 0, 14, 35, .85f, .95f, -1),
    BHA_V("The gas stream", "Stream", BHA_CLOSE, W, 30, -35, 1.00f, 1.10f, -1),
    BHA_V("From above", "From above", BHA_POLE, W, 72, 15, .80f, .90f, -1),
};
static const BhTourView bha_jets[] = {
    BHA_V("The corkscrew jets", "Corkscrew", BHA_WIDE, W, 15, 0, .80f, .90f, -1),
    BHA_V("Side on", "Side on", BHA_EDGE, 0, 5, 30, .85f, .95f, -1),
    BHA_V("Close to the source", "Source", BHA_CLOSE, W, 22, -30, 1.05f, 1.15f, -1),
    BHA_V("Along the axis", "Axis", BHA_ORBIT, W, 45, 60, .80f, .90f, -1),
};
static const BhTourView bha_winds[] = {
    BHA_V("Two winds, one dust spiral", "Spiral", BHA_WIDE, W, 55, 0, .80f, .90f, -1),
    BHA_V("From above", "From above", BHA_POLE, W, 78, 60, .80f, .90f, -1),
    BHA_V("The dust from the side", "Side on", BHA_EDGE, 0, 14, 140, .90f, 1.00f, -1),
    BHA_V("Where the winds crash", "Shock", BHA_CLOSE, W, 36, 220, 1.05f, 1.15f, -1),
};
static const BhTourView bha_remnant[] = {
    BHA_V("Approaching the remnant", "Approach", BHA_WIDE, W|P, 20, 0, .80f, .90f, 0.00f),
    BHA_V("Through the glowing shell", "The shell", BHA_EVENT, W|P, 10, 0, .90f, 1.00f, 0.30f),
    BHA_V("Inside the remnant", "Inside", BHA_CLOSE, W|P, 0, 0, 1.00f, 1.10f, 0.58f),
};
static const BhTourView bha_type_ia[] = {
    BHA_V("A white dwarf feeds", "Feeding", BHA_WIDE, W, 22, 0, .80f, .90f, 0.00f),
    BHA_V("The accretion stream", "Stream", BHA_CLOSE, W, 34, 45, .95f, 1.05f, 0.14f),
    BHA_V("Detonation", "Detonation", BHA_EVENT, W, 20, 80, .85f, .95f, 0.30f),
    BHA_V("The ejecta expand", "Ejecta", BHA_ORBIT, W, 12, 140, .80f, .90f, 0.55f),
    BHA_V("From above", "From above", BHA_POLE, 0, 68, 200, .80f, .90f, 0.78f),
};
static const BhTourView bha_wormhole[] = { /* azim/elev are glance offsets */
    BHA_V("Toward the throat", "Throat ahead", BHA_WIDE, W, 0, 0, .80f, .90f, 0.00f),
    BHA_V("A sideways glance", "Glance", BHA_ORBIT, 0, 14, 24, .80f, .90f, 0.20f),
    BHA_V("Through the throat", "Through", BHA_EVENT, W, 0, 0, 1.00f, 1.10f, 0.42f),
    BHA_V("The other sky", "Other sky", BHA_ORBIT, W, -12, -24, .80f, .90f, 0.64f),
};
static const BhTourView bha_birth_collapse[] = {
    BHA_V("A massive star", "Star", BHA_WIDE, W, 24, 0, .75f, .88f, 0.00f),
    BHA_V("The core collapses", "Collapse", BHA_CLOSE, W, 14, 45, .95f, 1.05f, 0.14f),
    BHA_V("Jets break out", "Jets", BHA_EDGE, W, 6, 90, .80f, .92f, 0.32f),
    BHA_V("The supernova", "Supernova", BHA_EVENT, W, 30, 150, .80f, .90f, 0.52f),
    BHA_V("A black hole is left", "Black hole", BHA_ORBIT, W, 16, 220, .90f, 1.00f, 0.74f),
};
static const BhTourView bha_birth_neutron[] = {
    BHA_V("Two neutron stars", "Two stars", BHA_WIDE, W, 30, 0, .75f, .88f, 0.00f),
    BHA_V("Last orbits", "Last orbits", BHA_CLOSE, W, 40, 50, .95f, 1.05f, 0.18f),
    BHA_V("They merge", "Merger", BHA_EVENT, W, 24, 90, .95f, 1.05f, 0.30f),
    BHA_V("Jets", "Jets", BHA_EDGE, W, 7, 150, .80f, .92f, 0.42f),
    BHA_V("The kilonova", "Kilonova", BHA_POLE, W, 66, 220, .75f, .88f, 0.60f),
    BHA_V("A black hole is left", "Black hole", BHA_ORBIT, W, 18, 290, .90f, 1.00f, 0.80f),
};
/* The star is shown with a wedge cut out, facing the scene's own camera: until
 * the shock is out, turning around it would show only the uncut outside. */
static const BhTourView bha_collapse[] = {
    BHA_V("Inside a massive star", "Star", BHA_WIDE, W|P, 19, 0, .80f, .90f, 0.00f),
    BHA_V("The core collapses", "Collapse", BHA_CLOSE, W|P, 22, 40, .80f, .90f, 0.18f),
    BHA_V("The shock moves out", "Shock", BHA_EVENT, W|P, 14, 90, .80f, .90f, 0.38f),
    BHA_V("The supernova", "Supernova", BHA_ORBIT, W|P, 30, 160, .80f, .90f, 0.66f),
};
static const BhTourView bha_grb[] = {
    BHA_V("The burst's engine", "Engine", BHA_WIDE, W|E, 0, 0, .80f, .90f, 0.00f),
    BHA_V("Jets", "Jets", BHA_EVENT, W|E, 0, 40, .90f, 1.00f, 0.26f),
    BHA_V("Around the jet axis", "Jet axis", BHA_ORBIT, W|E, 0, 110, .85f, .95f, 0.45f),
    BHA_V("The afterglow", "Afterglow", BHA_ORBIT, E, 0, 200, .80f, .90f, 0.70f),
};
static const BhTourView bha_grb_far[] = {
    BHA_V("A distant galaxy", "Galaxy", BHA_WIDE, W, 30, 0, .80f, .90f, 0.00f),
    BHA_V("The flash", "Flash", BHA_EVENT, W, 24, 30, .90f, 1.00f, 0.10f),
    BHA_V("The fading glow", "Afterglow", BHA_ORBIT, W, 36, 100, .85f, .95f, 0.50f),
};
#undef W
#undef P
#undef E

/* Indexed by the scene number of blackhole_scenes.h (BH_SC_*). */
#define BHA_SET(a) {a, (int)(sizeof a / sizeof a[0])}
static const BhTourSet bha_sets[] = {
    BHA_SET(bha_single), BHA_SET(bha_binary), BHA_SET(bha_merger), BHA_SET(bha_tde),
    BHA_SET(bha_galaxy), BHA_SET(bha_three), BHA_SET(bha_quasar), BHA_SET(bha_pulsar),
    BHA_SET(bha_magnetar), BHA_SET(bha_xray), BHA_SET(bha_jets), BHA_SET(bha_winds),
    BHA_SET(bha_remnant), BHA_SET(bha_type_ia), BHA_SET(bha_wormhole),
    BHA_SET(bha_birth_collapse), BHA_SET(bha_birth_neutron), BHA_SET(bha_collapse),
    BHA_SET(bha_grb), BHA_SET(bha_grb_far),
};
#define BHA_SET_COUNT ((int)(sizeof bha_sets / sizeof bha_sets[0]))

#endif
