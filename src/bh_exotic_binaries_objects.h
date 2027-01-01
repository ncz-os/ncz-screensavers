/* SPDX-License-Identifier: Apache-2.0 */
/* The objects the exotic binary scenes show. Needs bh_object. Cygnus X-1 and
 * SS 433 share the facts of their catalog records through catalog_id. Sources:
 * bh_exotic_binaries.h, and for WR 104 Soulain et al. 2018
 * (doi:10.1051/0004-6361/201832817), for WR 140 Thomas et al. 2021
 * (doi:10.1093/mnras/stab1181). */
#ifndef BH_EXOTIC_BINARIES_OBJECTS_H
#define BH_EXOTIC_BINARIES_OBJECTS_H

static const bh_object bh_objects_binaries[] = {
    {
        .preset = "xray-binary", .name = "Cygnus X-1", .type = "X-ray binary",
        .mass_msun = 21.2, .distance_pc = 2220,
        .inclination_min_deg = 27.5, .inclination_max_deg = 27.5,
        .scene = "xray-binary", .confidence = "model-dependent", .view_elevation_deg = -1,
        .group = "stellar", .accretion = "disk", .jet = 1,
        .catalog_id = "cyg-x1", .companion = "blue supergiant",
        .caption = "A blue supergiant's focused wind feeds a black hole of approx. 21 solar masses. "
                   "The hole is drawn far too large against the star.",
    },
    {
        .preset = "precessing-jets", .name = "SS 433", .type = "Microquasar",
        .distance_pc = 5500, .mass_lo_msun = 8,
        .inclination_min_deg = 78, .inclination_max_deg = 78,
        .scene = "precessing-jets", .confidence = "disputed", .view_elevation_deg = -1,
        .group = "stellar", .accretion = "disk", .jet = 1,
        .catalog_id = "ss-433", .companion = "A-type supergiant",
        .caption = "Two jets at 26% of light speed swing around every 162 days "
                   "and draw a corkscrew. The star is drawn circling too slowly.",
    },
    {
        .preset = "colliding-winds", .name = "WR 104", .type = "Colliding-wind binary",
        .distance_pc = 2580,
        .scene = "colliding-winds", .confidence = "disputed", .view_elevation_deg = -1,
        .group = "stellar", .accretion = "none", .jet = 0,
        .catalog_id = "wr-104", .companion = "O or B star",
        .caption = "Two massive stars, no black hole. Their gas winds crash into a hot "
                   "shock front, and the dust spirals away: one turn in 241 days.",
    },
    {
        .preset = "colliding-winds-wr-140", .name = "WR 140", .type = "Colliding-wind binary",
        .distance_pc = 1518,
        .scene = "colliding-winds", .confidence = "measured", .view_elevation_deg = -1,
        .group = "stellar", .accretion = "none", .jet = 0,
        .catalog_id = "wr-140", .companion = "O star",
        .caption = "Two massive stars, no black hole. Their gas winds crash into a hot "
                   "shock front; each 7.9-year orbit adds a shell of dust.",
    },
};
#define BH_OBJECTS_BINARIES_COUNT (sizeof bh_objects_binaries / sizeof bh_objects_binaries[0])

static const struct { const char *id, *about; } bh_binaries_abouts[] = {
    {"wr-104", "Two massive stars, no black hole. Each blows a fast wind of gas; where the winds crash, "
               "a hot curved shock front forms, and the circling stars wind the dust into a pinwheel.   *   "
               "Type: colliding-wind binary, no black hole   *   Host: Sagittarius, Milky Way   *   "
               "Distance: 8.4K light years   *   Orbital period: 241.5 days   *   "
               "Dust speed: about 1,220 km/s   *   The colors stand for infrared light   *   "
               "Sources: doi:10.1086/527286; doi:10.1051/0004-6361/201832817; arXiv:1405.4803"},
    {"wr-140", "Two massive stars, no black hole. Each blows a fast wind of gas; where the winds crash, "
               "a hot curved shock front forms, and on each long orbit a new shell of dust leaves it.   *   "
               "Type: colliding-wind binary, no black hole   *   Host: Cygnus, Milky Way   *   "
               "Distance: 5.0K light years   *   Orbital period: 7.93 years   *   "
               "JWST counted at least 17 nested dust shells   *   The colors stand for infrared light   *   "
               "Sources: doi:10.1038/s41550-022-01812-x; doi:10.1093/mnras/stab1181; arXiv:1405.4803"},
};
static inline const char *bh_binaries_about(const char *id)
{
    for (size_t i = 0; i < sizeof bh_binaries_abouts / sizeof bh_binaries_abouts[0]; i++)
        if (!strcmp(bh_binaries_abouts[i].id, id)) return bh_binaries_abouts[i].about;
    return NULL;
}

#endif
