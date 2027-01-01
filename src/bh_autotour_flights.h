/* SPDX-License-Identifier: Apache-2.0 */
/* bh_autotour_flights.h - the named flight tours of the Black Hole scenes, for
 * every scene but the single black hole, which has the flight plans
 * (blackhole_flight_plans.h). Plain data, read by bh_autotour.h.
 *
 * A tour is a closed flight about the subject: whole or part turns of azimuth,
 * an optional sway that returns, and elevation and framing along four keys.
 * The subject stays centred and bha_resolve() keeps the eye outside it. */
#ifndef BH_AUTOTOUR_FLIGHTS_H
#define BH_AUTOTOUR_FLIGHTS_H

typedef struct {
    BhTourView view;      /* its name on screen */
    float dur;            /* seconds at pace 1 */
    float turns;          /* turns of azimuth in one tour */
    float sway;           /* degrees of swing left and right, back where it began */
    float elev[4];        /* degrees above the plane */
    float fill[4];        /* subject diameter / short screen side */
} BhFlightTour;

typedef struct { const BhFlightTour *tour; int count; } BhFlightSet;

#define BHA_F(name, brief, flags, dur, turns, sway, e0, e1, e2, e3, f0, f1, f2, f3) \
    {{name, brief, BHA_ORBIT, flags, 0, 0, 0, 0, -1}, dur, turns, sway, {e0, e1, e2, e3}, {f0, f1, f2, f3}}
#define BHA_FLYBY(n, b)   BHA_F(n, b, 0, 36, .5f, 0, 22, 14, 10, 16, .48f, .70f, 1.15f, .70f)
#define BHA_APPROACH(n, b) BHA_F(n, b, 0, 40, .25f, 0, 34, 26, 16, 26, .45f, .60f, 1.15f, .70f)
#define BHA_GRAND(n, b)   BHA_F(n, b, 0, 48, 1.f, 0, 18, 26, 18, 12, .65f, .72f, .65f, .58f)
#define BHA_POLAR(n, b)   BHA_F(n, b, 0, 42, .5f, 0, 14, 50, 78, 45, .66f, .75f, .70f, .80f)
#define BHA_SKIM(n, b)    BHA_F(n, b, 0, 38, .75f, 0, 5, 9, 5, 11, .75f, .90f, 1.00f, .85f)
#define BHA_JETRUN(n, b)  BHA_F(n, b, 0, 40, .4f, 0, 74, 40, 8, 40, .62f, .80f, .75f, .90f)
#define BHA_HOLD(n, b)    BHA_F(n, b, 0, 40, .12f, 0, 16, 22, 28, 22, .72f, .80f, .80f, .76f)

/* Every scene offers every kind of flight, worded for its subject: flyby,
 * orbit, approach, over, skim, a run along the axis and a slow watch. Two
 * cannot: the supernova remnant and the wormhole are seen from inside, by
 * the engine's own camera. tests/test_bh_autotour.c holds this. */
static const BhFlightTour bhf_binary[] = {
    BHA_FLYBY("Past the pair", "Flyby"), BHA_GRAND("Around the pair", "Orbit"), BHA_APPROACH("Falling in toward the pair", "Approach"),
    BHA_POLAR("Over the orbit", "Over"), BHA_SKIM("Along the orbital plane", "Skim"),
    BHA_JETRUN("Down the orbit's axis", "Axis run"), BHA_HOLD("Watching the pair", "Watch"),
};
/* An inspiral on screen lasts under a minute. At the usual 36 to 48 seconds a
 * view, one of them was the whole of it, and a high one showed the merger only
 * from above. These are short, so each inspiral is seen from several heights. */
#define BHA_MERGER_S 16.f
static const BhFlightTour bhf_merger[] = {
    BHA_F("Past the inspiral", "Flyby", 0, BHA_MERGER_S, .22f, 0, 22, 14, 10, 16, .48f, .70f, 1.15f, .70f),
    BHA_F("Around the merger", "Orbit", 0, BHA_MERGER_S, .33f, 0, 18, 26, 18, 12, .65f, .72f, .65f, .58f),
    BHA_F("Over the last orbits", "Over", 0, BHA_MERGER_S, .2f, 0, 14, 50, 60, 24, .66f, .75f, .70f, .80f),
    BHA_F("Ripples in the plane", "Skim", 0, BHA_MERGER_S, .3f, 0, 5, 9, 5, 11, .75f, .90f, 1.00f, .85f),
    BHA_F("Falling in toward the merger", "Approach", 0, BHA_MERGER_S, .1f, 0, 34, 26, 16, 26, .45f, .60f, 1.15f, .70f),
    BHA_F("Down the orbit's axis", "Axis run", 0, BHA_MERGER_S, .16f, 0, 60, 40, 8, 30, .62f, .80f, .75f, .90f),
    BHA_F("Watching them merge", "Watch", 0, BHA_MERGER_S, .05f, 0, 16, 8, 24, 12, .72f, .80f, .80f, .76f),
};
static const BhFlightTour bhf_tde[] = {
    BHA_FLYBY("Past the torn star", "Flyby"), BHA_GRAND("Around the debris", "Orbit"),
    BHA_POLAR("Over the stream", "Stream"), BHA_APPROACH("Toward the new disk", "Approach"),
    BHA_SKIM("Level with the stream", "Skim"), BHA_JETRUN("Down onto the debris", "Axis run"), BHA_HOLD("Watching the star torn apart", "Watch"),
};
static const BhFlightTour bhf_galaxy[] = {
    BHA_GRAND("Around the nucleus", "Orbit"), BHA_POLAR("Over the core", "Over"), BHA_SKIM("Through the disk plane", "Skim"),
    BHA_FLYBY("Past the galactic core", "Flyby"), BHA_APPROACH("Toward the nucleus", "Approach"), BHA_JETRUN("Down onto the nucleus", "Axis run"), BHA_HOLD("Watching the core", "Watch"),
};
static const BhFlightTour bhf_three[] = {
    BHA_FLYBY("Past the three", "Flyby"), BHA_GRAND("Around the figure eight", "Orbit"), BHA_APPROACH("In among the three", "Approach"),
    BHA_POLAR("Over the figure eight", "Over"), BHA_SKIM("Level with the dance", "Skim"),
    BHA_JETRUN("Down onto the figure eight", "Axis run"), BHA_HOLD("Watching the dance", "Watch"),
};
static const BhFlightTour bhf_quasar[] = {
    BHA_FLYBY("Past the quasar", "Flyby"), BHA_GRAND("Around the engine", "Orbit"), BHA_JETRUN("Down the jet", "Jet run"),
    BHA_APPROACH("Toward the central engine", "Approach"), BHA_SKIM("Level with the disk", "Skim"),
    BHA_POLAR("Over the accretion disk", "Over"), BHA_HOLD("Watching the engine", "Watch"),
};
static const BhFlightTour bhf_pulsar[] = {
    BHA_GRAND("Around the nebula", "Orbit"), BHA_FLYBY("Past the pulsar", "Flyby"),
    BHA_JETRUN("Down the jet", "Jet run"), BHA_POLAR("Over the striped wind", "Over"),
    BHA_APPROACH("Toward the neutron star", "Approach"), BHA_SKIM("Level with the pulsar", "Skim"), BHA_HOLD("Watching it spin", "Watch"),
};
static const BhFlightTour bhf_magnetar[] = {
    BHA_GRAND("Around the magnetar", "Orbit"), BHA_FLYBY("Past the field lines", "Flyby"),
    BHA_POLAR("Over the magnetic pole", "Pole"), BHA_APPROACH("Toward the crust", "Approach"),
    BHA_SKIM("Level with the equator", "Skim"), BHA_JETRUN("Down the magnetic axis", "Axis run"), BHA_HOLD("Watching the magnetar", "Watch"),
};
static const BhFlightTour bhf_xray[] = {
    BHA_GRAND("Around the binary", "Orbit"), BHA_FLYBY("Past the gas stream", "Flyby"), BHA_POLAR("Over the accretion", "Over"),
    BHA_APPROACH("Toward the compact object", "Approach"), BHA_SKIM("Level with the disk", "Skim"), BHA_JETRUN("Down onto the disk", "Axis run"), BHA_HOLD("Watching the stream", "Watch"),
};
static const BhFlightTour bhf_jets[] = {
    BHA_FLYBY("Past the corkscrew", "Flyby"), BHA_GRAND("Around the jets", "Orbit"),
    BHA_JETRUN("Along the corkscrew", "Jet run"), BHA_SKIM("Side on to the jets", "Side on"),
    BHA_APPROACH("Toward the jet base", "Approach"), BHA_POLAR("Over the corkscrew", "Over"), BHA_HOLD("Watching the jets turn", "Watch"),
};
static const BhFlightTour bhf_winds[] = {
    BHA_GRAND("Around the dust spiral", "Orbit"), BHA_POLAR("Over the spiral", "Over"),
    BHA_SKIM("Edge of the spiral", "Edge"), BHA_APPROACH("Toward the stars", "Approach"),
    BHA_FLYBY("Past the two stars", "Flyby"), BHA_JETRUN("Down onto the spiral", "Axis run"), BHA_HOLD("Watching the dust", "Watch"),
};
/* The remnant's own camera flies through it: these look about on the way. */
static const BhFlightTour bhf_remnant[] = {
    BHA_F("Through the shell", "Fly through", BHA_PASS, 40, 0, 0, 10, 10, 10, 10, .8f, .8f, .8f, .8f),
    BHA_F("Looking about inside", "Look about", BHA_PASS, 44, 0, 28, 10, 10, 10, 10, .8f, .8f, .8f, .8f),
    BHA_F("A circling passage", "Circling", BHA_PASS, 48, .5f, 0, 10, 10, 10, 10, .8f, .8f, .8f, .8f),
};
static const BhFlightTour bhf_type_ia[] = {
    BHA_HOLD("Inside the white dwarf", "Cutaway"), BHA_GRAND("Around the explosion", "Orbit"),
    BHA_FLYBY("Past the accretion stream", "Flyby"), BHA_POLAR("Over the ejecta", "Over"),
    BHA_APPROACH("Toward the explosion", "Approach"), BHA_SKIM("Level with the blast", "Skim"), BHA_JETRUN("Down onto the blast", "Axis run"),
};
/* Glances from inside the throat: elevation is a look up or down. */
static const BhFlightTour bhf_wormhole[] = {
    BHA_F("Straight through", "Through", 0, 36, 0, 6, 0, 0, 0, 0, .8f, .8f, .8f, .8f),
    BHA_F("Looking side to side", "Side to side", 0, 40, 0, 26, 2, -3, 2, -3, .8f, .8f, .8f, .8f),
    BHA_F("Up toward the other sky", "Other sky", 0, 40, 0, 10, 0, 12, -6, -12, .8f, .8f, .8f, .8f),
};
static const BhFlightTour bhf_birth_collapse[] = {
    BHA_HOLD("Inside the collapsing star", "Cutaway"), BHA_GRAND("Around the newborn hole", "Orbit"),
    BHA_POLAR("Over the jets", "Over"), BHA_FLYBY("Past the shock", "Flyby"),
    BHA_APPROACH("Toward the newborn hole", "Approach"), BHA_SKIM("Level with the newborn hole", "Skim"), BHA_JETRUN("Along the jet", "Axis run"),
};
static const BhFlightTour bhf_birth_neutron[] = {
    BHA_GRAND("Around the two stars", "Orbit"), BHA_POLAR("Over the collision", "Over"),
    BHA_FLYBY("Past the ejecta", "Flyby"), BHA_HOLD("Watching the merger", "Hold"),
    BHA_APPROACH("Toward the collision", "Approach"), BHA_SKIM("Level with the orbit", "Skim"), BHA_JETRUN("Down onto the ejecta", "Axis run"),
};
static const BhFlightTour bhf_collapse[] = {
    BHA_HOLD("Inside the dying star", "Cutaway"), BHA_GRAND("Around the collapse", "Orbit"),
    BHA_POLAR("Over the breakout", "Over"),
    BHA_FLYBY("Past the dying star", "Flyby"), BHA_APPROACH("Toward the core", "Approach"), BHA_SKIM("Level with the breakout", "Skim"), BHA_JETRUN("Down the axis", "Axis run"),
};
static const BhFlightTour bhf_grb[] = {
    BHA_HOLD("Inside the dying star", "Cutaway"), BHA_JETRUN("Along the jet", "Jet run"),
    BHA_GRAND("Around the burst", "Orbit"),
    BHA_FLYBY("Past the burst", "Flyby"), BHA_APPROACH("Toward the central engine", "Approach"), BHA_POLAR("Over the burst", "Over"), BHA_SKIM("Across the jet", "Skim"),
};

static const BhFlightTour bhf_grb_far[] = {
    BHA_GRAND("Around the far galaxy", "Orbit"), BHA_POLAR("Over the galaxy", "Over"),
    BHA_FLYBY("Past the galaxy", "Flyby"),
    BHA_APPROACH("Toward the explosion", "Approach"), BHA_SKIM("Level with the blast", "Skim"),
    BHA_JETRUN("Along the jet", "Jet run"), BHA_HOLD("Watching the engine", "Watch"),
};

#define BHA_FS(a) {a, (int)(sizeof a / sizeof a[0])}
static const BhFlightSet bha_flights[] = { /* by scene (blackhole_scenes.h) */
    {0, 0}, BHA_FS(bhf_binary), BHA_FS(bhf_merger), BHA_FS(bhf_tde), BHA_FS(bhf_galaxy), BHA_FS(bhf_three),
    BHA_FS(bhf_quasar), BHA_FS(bhf_pulsar), BHA_FS(bhf_magnetar), BHA_FS(bhf_xray), BHA_FS(bhf_jets),
    BHA_FS(bhf_winds), BHA_FS(bhf_remnant), BHA_FS(bhf_type_ia), BHA_FS(bhf_wormhole),
    BHA_FS(bhf_birth_collapse), BHA_FS(bhf_birth_neutron), BHA_FS(bhf_collapse), BHA_FS(bhf_grb),
    BHA_FS(bhf_grb_far),
};
#endif
