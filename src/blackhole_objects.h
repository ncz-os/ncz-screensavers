/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_OBJECTS_H
#define BLACKHOLE_OBJECTS_H

#include <string.h>

#define BH_CAPTION_MAX 140

/* Measurements and model constraints are sourced in docs/BLACKHOLE-OBJECTS.md.
 * Masses, distances and point inclinations are estimates. Zero means
 * unavailable for masses, distance and redshift. A spin or
 * inclination with both endpoints zero means unavailable. */
typedef struct {
    const char *preset, *name, *type;
    double mass_msun, distance_pc, redshift;
    double spin_min, spin_max;
    double inclination_min_deg, inclination_max_deg;
    double primary_msun, secondary_msun;
    /* Engine scene the object is shown in (single, binary, merger,
     * tidal-disruption, quasar), the catalog confidence label (measured,
     * estimated, model-dependent, disputed, candidate) and the camera
     * elevation above the disk derived from the measured inclination
     * (negative: not measured, the engine chooses). */
    const char *scene, *confidence;
    double view_elevation_deg;
    /* Catalog group (stellar, supermassive, gw, exotic) and the published
     * mass range; zero where the catalog gives no bound. */
    const char *group;
    double mass_lo_msun, mass_hi_msun;
    /* "disk" (luminous thin disk), "riaf" (hot, thick, dim flow of a
     * quiescent nucleus) or "none" (dormant); jet 1 where the record has one. */
    const char *accretion;
    int jet;
    const char *catalog_id;   /* data/blackhole-objects.tsv id; facts use o-<id> */
    /* Companion star class from the record (red dwarf, orange dwarf, sun-like star, A-type star, blue giant,
     * blue supergiant, Wolf-Rayet star, red giant, red supergiant), "none" when the system has no companion
     * star, NULL when the record does not say (the engine then draws one from the seed). */
    const char *companion;
    char caption[BH_CAPTION_MAX + 1];
} bh_object;

static const bh_object bh_objects[] = {
    {
        .preset = "sagittarius-a-star", .name = "Sagittarius A*",
        .type = "Galactic nucleus", .mass_msun = 4.297e6, .distance_pc = 8277,
        .inclination_min_deg = 0, .inclination_max_deg = 70,
        .scene = "single", .confidence = "measured", .view_elevation_deg = -1,
        .group = "supermassive",
        .accretion = "riaf", .jet = 0,
        .catalog_id = "sgr-a-star",
        .caption = "The Milky Way's central black hole has approx. 4.297 million solar masses.",
    },
    {
        .preset = "m87-star", .name = "M87*", .type = "Radio galaxy nucleus",
        .mass_msun = 6.5e9, .distance_pc = 16.8e6,
        .inclination_min_deg = 17, .inclination_max_deg = 17,
        .scene = "single", .confidence = "measured", .view_elevation_deg = 73,
        .group = "supermassive",
        .accretion = "riaf", .jet = 1,
        .catalog_id = "m87-star",
        .caption = "This black hole has approx. 6.5 billion solar masses and powers a jet.",
    },
    {
        .preset = "ton-618", .name = "TON 618", .type = "Quasar",
        .mass_msun = 6.6e10, .redshift = 2.219,
        .scene = "quasar", .confidence = "disputed", .view_elevation_deg = -1,
        .group = "supermassive",
        .accretion = "disk", .jet = 1,
        .catalog_id = "ton-618",
        .caption = "Virial estimate from H-beta: approx. 66 billion solar masses.",
    },
    {
        .preset = "phoenix-a", .name = "Phoenix A", .type = "Cool-core cluster nucleus",
        .redshift = 0.596,
        .scene = "quasar", .confidence = "disputed", .view_elevation_deg = -1,
        .group = "supermassive",
        .accretion = "disk", .jet = 1,
        .catalog_id = "phoenix-a",
        .caption = "The Phoenix cluster has an active nucleus with an uncertain black hole mass.",
    },
    {
        .preset = "cygnus-x-1", .name = "Cygnus X-1", .type = "X-ray binary",
        .mass_msun = 21.2, .distance_pc = 2220,
        .spin_min = 0.9985, .spin_max = 1,
        .inclination_min_deg = 27.5, .inclination_max_deg = 27.5,
        .scene = "single", .confidence = "model-dependent", .view_elevation_deg = 62.5,
        .group = "stellar",
        .accretion = "disk", .jet = 1,
        .catalog_id = "cyg-x1", .companion = "blue supergiant",
        .caption = "An X-ray binary with a black hole of approx. 21.2 solar masses.",
    },
    {
        .preset = "gw150914", .name = "GW150914", .type = "Binary black hole merger",
        .mass_msun = 63.1, .distance_pc = 440e6, .redshift = 0.09,
        .spin_min = 0.65, .spin_max = 0.74,
        .primary_msun = 35.6, .secondary_msun = 30.6,
        .scene = "merger", .confidence = "measured", .view_elevation_deg = -1,
        .group = "gw",
        /* Vacuum illustration. The reported Fermi transient was unconfirmed
         * (Abbott et al. 2017, doi:10.3847/2041-8213/aa91c9). */
        .accretion = "none", .jet = 0,
        .catalog_id = "gw150914",
        .caption = "Waves: merger of approx. 35.6 and approx. 30.6 solar masses; "
                   "remnant approx. 63.1 solar masses.",
    },
};

/* The remaining catalog objects, generated by tools/bh_objects_gen.py from
 * data/blackhole-objects.tsv. Needs bh_object above. */
#include "blackhole_objects_gen.h"
#include "bh_exotic_binaries_objects.h"
#include "bh_exotic_bursts_objects.h"

static inline const bh_object *bh_object_find(const char *preset)
{
    for (size_t i = 0; i < sizeof bh_objects / sizeof bh_objects[0]; i++)
        if (!strcmp(bh_objects[i].preset, preset))
            return &bh_objects[i];
    for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++)
        if (!strcmp(bh_objects_gen[i].preset, preset))
            return &bh_objects_gen[i];
    for (size_t i = 0; i < BH_OBJECTS_BINARIES_COUNT; i++)
        if (!strcmp(bh_objects_binaries[i].preset, preset))
            return &bh_objects_binaries[i];
    for (size_t i = 0; i < sizeof bh_objects_bursts / sizeof bh_objects_bursts[0]; i++)
        if (!strcmp(bh_objects_bursts[i].preset, preset))
            return &bh_objects_bursts[i];
    return NULL;
}

/* Scenes with no black hole on screen: nothing about shadows, disks or bent
 * light around a hole applies to them. */
static inline int bh_object_no_hole(const bh_object *o)
{
    static const char *const scenes[] = {"pulsar", "magnetar", "colliding-winds",
                                         "supernova-remnant", "type-ia", "wormhole"};
    for (size_t i = 0; o && o->scene && i < sizeof scenes / sizeof scenes[0]; i++)
        if (!strcmp(o->scene, scenes[i])) return 1;
    return 0;
}

/* A positive fitted disk spin selects the prograde ISCO. A GW remnant
 * spin is not evidence for the orientation of either progenitor disk. */
static inline int bh_object_prograde(const bh_object *o)
{
    return o && o->spin_min > 0 && o->group && strcmp(o->group, "gw") != 0;
}

/* The exotic group also includes two supermassive binary candidates. */
static inline int bh_object_nuclear_mass(const bh_object *o)
{
    return o && o->group && (!strcmp(o->group, "supermassive") ||
           (!strcmp(o->group, "exotic") && o->scene && !strcmp(o->scene, "binary")));
}

/* Only the dedicated zoom chooses a central mass by galaxy name. */
static inline const bh_object *bh_galaxy_nucleus(const char *name)
{
    if (!strcmp(name, "sgra")) return bh_object_find("sagittarius-a-star");
    if (!strcmp(name, "m87")) return bh_object_find("m87-star");
    if (!strcmp(name, "cygnus-a") || !strcmp(name, "3c-273") ||
        !strcmp(name, "centaurus-a") || !strcmp(name, "ton-618"))
        return bh_object_find(name);
    return NULL;
}

/* Only use d/c as a local approximation. Cosmological luminosity and
 * angular diameter distances cannot be converted to lookback times this way. */
static inline int bh_object_local_distance(const bh_object *o)
{
    return o && o->confidence && o->distance_pc > 0 && o->distance_pc < 3e7 && o->redshift == 0;
}

/* Keep historical presets searchable, but do not rotate the disputed LB-1
 * stellar pair into the automatic black hole display. */
static inline int bh_object_rotates(const bh_object *o, const char *scene)
{
    return o->scene && !strcmp(o->scene, scene) &&
           !(o->catalog_id && !strcmp(o->catalog_id, "lb-1"));
}

/* Rotating objects of a scene, narrowed to those with or without jets (-1: all). */
static inline int bh_object_picked(const bh_object *o, const char *scene, int jet)
{
    return bh_object_rotates(o, scene) && (jet < 0 || !o->jet == !jet);
}

/* A catalog object for a scene that was started without a preset: every eligible
 * object whose engine scene matches, picked by the launch seed, so each launch
 * names the object it depicts. NULL when the catalog has none for the scene
 * (galaxy-zoom, three-body).
 *
 * Only about one quasar in ten is radio-loud, the kind with powerful jets
 * (Ivezic et al. 2002, AJ 124, 2364: 8 percent), but the jets are what tells a
 * quasar from a plain black hole on screen, so an automatic quasar is always
 * one whose record has jets. A jetless one is shown when asked for by name.
 */
static inline const bh_object *bh_object_for_scene(const char *scene, unsigned seed)
{
    size_t n = 0, nh = sizeof bh_objects / sizeof bh_objects[0];
    unsigned h = (seed * 2654435761u) >> 8;
    int jet = -1; /* any */
    if (!strcmp(scene, "quasar")) jet = 1;
    for (size_t i = 0; i < sizeof bh_objects_bursts / sizeof bh_objects_bursts[0]; i++)
        if (!strcmp(bh_objects_bursts[i].scene, scene)) return &bh_objects_bursts[i];
    for (size_t i = 0; i < nh; i++)
        if (bh_object_picked(&bh_objects[i], scene, jet)) n++;
    for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++)
        if (bh_object_picked(&bh_objects_gen[i], scene, jet)) n++;
    for (size_t i = 0; i < BH_OBJECTS_BINARIES_COUNT; i++)
        if (bh_object_picked(&bh_objects_binaries[i], scene, jet)) n++;
    if (!n) return NULL;
    size_t k = (size_t)h % n;
    for (size_t i = 0; i < nh; i++)
        if (bh_object_picked(&bh_objects[i], scene, jet) && !k--) return &bh_objects[i];
    for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++)
        if (bh_object_picked(&bh_objects_gen[i], scene, jet) && !k--) return &bh_objects_gen[i];
    for (size_t i = 0; i < BH_OBJECTS_BINARIES_COUNT; i++)
        if (bh_object_picked(&bh_objects_binaries[i], scene, jet) && !k--) return &bh_objects_binaries[i];
    return NULL;
}

/* The marquee text for an object (bh_object_abouts in the generated header),
 * or NULL. */
static inline const char *bh_object_about(const bh_object *object)
{
    if (!object || !object->catalog_id) return NULL;
    if (bh_bursts_about(object)) return bh_bursts_about(object);
    for (size_t i = 0; i < BH_OBJECT_ABOUT_COUNT; i++)
        if (!strcmp(bh_object_abouts[i].id, object->catalog_id))
            return bh_object_abouts[i].about;
    return bh_binaries_about(object->catalog_id);
}

static inline int bh_caption_visible(const bh_object *object, const char *mode,
                                     double elapsed_seconds)
{
    return object && (!strcmp(mode, "always") ||
           (!strcmp(mode, "auto") && elapsed_seconds >= 0 && elapsed_seconds < 12));
}

#endif
