/* SPDX-License-Identifier: Apache-2.0 */
/* What the burst scenes and the wormhole show. Needs bh_object. These are not
 * black holes and have no record in the catalog, so they stay out of its
 * counts. Sources: bh_exotic_bursts.h. */
#ifndef BH_EXOTIC_BURSTS_OBJECTS_H
#define BH_EXOTIC_BURSTS_OBJECTS_H

static const bh_object bh_objects_bursts[] = {
    {
        .preset = "supernova-remnant", .catalog_id = "cassiopeia-a", .name = "Cassiopeia A", .type = "Supernova remnant",
        .distance_pc = 3400, .scene = "supernova-remnant", .confidence = "model-dependent",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Gas of a star that blew up about 350 years ago. Green is oxygen, "
                   "red sulfur, gold silicon, violet iron.",
    },
    {
        .preset = "type-ia", .catalog_id = "type-ia", .name = "Type Ia supernova", .type = "Thermonuclear supernova",
        .scene = "type-ia", .confidence = "model-dependent",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "donor star",
        .caption = "Model: a white dwarf takes gas from a star until it detonates. "
                   "In the model the star survives; none is confirmed.",
    },
    {
        .preset = "wormhole", .catalog_id = "wormhole", .name = "Wormhole (hypothetical)", .type = "Theoretical, not observed",
        .scene = "wormhole", .confidence = "hypothetical",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Theory only: no wormhole has ever been observed. "
                   "The sphere shows the sky at the other end.",
    },
    {
        .preset = "core-collapse", .catalog_id = "core-collapse", .name = "Core collapse supernova", .type = "Supernova, Type II, Ib or Ic",
        .scene = "core-collapse", .confidence = "model-dependent",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Model: the iron core of a massive star falls in, bounces, and "
                   "neutrinos drive the star apart. Colors stand for elements.",
    },
    {
        .preset = "grb", .catalog_id = "grb", .name = "Gamma-ray burst", .type = "Jets, likely from a new black hole",
        .scene = "grb", .confidence = "model-dependent",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Model: two narrow jets leave what is likely a new black hole. "
                   "Seen from the side, a jet is far fainter.",
    },
    {
        .preset = "grb-far", .catalog_id = "grb-far", .name = "Burst from Afar", .type = "Gamma-ray burst, seen from far away",
        .scene = "grb-far", .confidence = "model-dependent",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Model: a gamma-ray flash in a distant galaxy, then a fading "
                   "glow. The jets are drawn far too large.",
    },
    {
        .preset = "grb-221009a", .catalog_id = "grb-221009a", .name = "GRB 221009A", .type = "Long gamma-ray burst",
        .scene = "grb", .confidence = "measured",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "The brightest burst on record, October 9, 2022, about once "
                   "in 10,000 years. We were inside its narrow jet.",
    },
    {
        .preset = "grb-170817a", .catalog_id = "grb-170817a", .name = "GRB 170817A", .type = "Short burst, neutron star merger",
        .distance_pc = 40000000, .scene = "grb", .confidence = "measured",
        .view_elevation_deg = -1, .group = "exotic", .accretion = "none", .companion = "none",
        .caption = "Two neutron stars merged. Gravitational waves came first, "
                   "gamma rays 1.7 seconds later, then a kilonova.",
    },
};

/* The marquee texts, in the order of the objects. */
static const char *const bh_abouts_bursts[] = {
    "a supernova remnant 11,000 light-years away, the gas of a massive star that blew up about 350 years ago as "
    "seen from Earth. Colors stand for elements: green oxygen, red sulfur, gold silicon, violet iron; the blue rim "
    "is the outer shock. The view flies in through the shell as it expands.",
    "a model of the thermonuclear explosion that made much of the iron around us. A white dwarf takes gas from its "
    "companion until carbon ignites and the whole star detonates. In this model the companion is stripped and "
    "scorched but survives; no survivor has been confirmed. Some real events may instead be two white dwarfs merging.",
    "a theoretical shortcut between two places, allowed on paper by general relativity but never observed. It "
    "would need matter with negative energy to stay open. The sphere is the throat: it shows the sky at the other "
    "end, bent by the curved space around it.",
    "a model of how a massive star ends. Shells of heavier and heavier elements surround an iron core the size of the "
    "Earth. The core falls in within a second and bounces, the shock stalls, and neutrinos push it on until the star "
    "flies apart. Type II still has its hydrogen, Ib lost it, Ic lost its helium too. A neutron star or a black hole "
    "is left. The shells are drawn much too thick, and one color stands for each element.",
    "a model of the brightest explosions known. Long bursts are thought to come from stripped stars whose core collapses "
    "to a black hole, or possibly to a magnetar; short ones from two neutron stars that merge. Two jets, a few degrees wide, carry the gamma rays, so nearly all "
    "bursts miss us. The glow that follows fades from X-rays through visible light to radio: blue, gold and red here. "
    "Sizes and colors are artistic.",
    "a model of a gamma-ray burst as observers see it: a short flash in a distant galaxy, then a glow that fades "
    "from X-rays through visible light to radio. A telescope sees only a point; the jets are drawn far too large. "
    "Often such a burst may mark the birth of a black hole, but not always.",
    "the brightest gamma-ray burst ever recorded, on October 9, 2022. Its light took 1.9 billion years to reach us, "
    "and a burst this bright comes about once in 10,000 years. We looked into a jet less than two degrees wide. The "
    "Webb telescope later found its supernova. The animation illustrates the event. The redshift was measured. "
    "Light travel time, recurrence and jet angle are inferred.",
    "the first burst ever tied to gravitational waves: two neutron stars merged on August 17, 2017 in the galaxy "
    "NGC 4993, 130 million light-years away. We saw the jet from about 20 degrees to the side, 100 to a million times "
    "fainter than other bursts. Its kilonova turned from blue to red in days, and the glow of the jet peaked after "
    "155 days. The animation illustrates the event. The gamma-ray delay, distance and afterglow peak were "
    "measured. The viewing angle is inferred.",
};
static inline const char *bh_bursts_about(const bh_object *object)
{
    for (size_t i = 0; i < sizeof bh_objects_bursts / sizeof bh_objects_bursts[0]; i++)
        if (object == &bh_objects_bursts[i]) return bh_abouts_bursts[i];
    return NULL;
}
#endif
