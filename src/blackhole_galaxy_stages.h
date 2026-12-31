/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_GALAXY_STAGES_H
#define BLACKHOLE_GALAXY_STAGES_H

#include <stdio.h>
#include <string.h>
#include <stddef.h>

/* The galaxy-zoom dive, as a nested sequence of stages keyed on the zoom
 * progress (u_zoom.z: 0 at the outer disk, 1 at the hole) and the nucleus
 * class. Radii in the bake are artistically compressed but keep the observed
 * ordering; the facts carry the measured numbers. Pure data: the scene names
 * the stage, the data panel prints its fact. Sources are cited by paper or
 * catalog name only. */

typedef struct { const char *name; const char *fact; } BhGalaxyStage;

/* Row order: quiescent Milky-Way-like (Sgr A*), generic active disk,
 * radio elliptical (M87-like). Column order: outer disk -> shadow. */
static const BhGalaxyStage bhgs_stages[3][6] = {
 {
  {"galaxy disk",
   "A barred spiral like the Milky Way: old yellow stars in the bulge, blue arms with pink star-forming knots and dark dust lanes."},
  {"bar + CMZ",
   "The bar feeds the Central Molecular Zone. Its densest gas forms a twisted ring about 200 pc across with star-forming knots like Sgr B2. (Molinari et al. 2011)"},
  {"CND torus",
   "Inside it sits the circumnuclear disk, a clumpy molecular torus spanning roughly 1.5 to 7 pc around the center. (Genzel et al. 2010)"},
  {"minispiral",
   "Three ionized streams - the northern arm, eastern arm and bar - form the minispiral Sgr A West within the central parsec. (Ekers et al. 1983)"},
  {"S-stars",
   "Old red stars crowd the nuclear cluster; young hot S-stars race around the center. S2 passes about 120 AU out at 7,650 km/s. (GRAVITY Collaboration 2018)"},
  {"Sgr A* ring",
   "Sgr A*, 4.297 million solar masses, is a starved hot flow: a thick ring about 52 microarcsec across, brighter on one side, with a dark shadow. No bright disk, no jet. (EHT 2022)"},
 },
 {
  {"galaxy disk",
   "A disk galaxy: old yellow bulge stars, blue spiral arms, pink HII knots and dark dust lanes."},
  {"bulge + arms",
   "The bulge glows with old red stars while the arms stay blue and knotted with star formation."},
  {"nuclear cluster",
   "A dense nuclear star cluster of mostly old red stars takes over from the smooth bulge."},
  {"cluster core",
   "The cluster core resolves into individual stars around the central black hole."},
  {"cluster core",
   "Stars orbit fast and close around the central black hole."},
  {"shadow",
   "The black hole shadow: a dark center ringed by lensed light from the hot flow."},
 },
 {
  {"galaxy disk",
   "A giant elliptical: smooth old red starlight, almost no cold gas, and a relativistic jet from the active nucleus."},
  {"dust + core",
   "Dust lanes and cold gas survive right up to the nucleus, feeding it; star-forming knots sit close to the core. (ALMA cold-gas surveys)"},
  {"cold gas knots",
   "Cold gas and star-forming knots persist near the core while the jet base brightens; the disk is not carved into a cavity. (ALMA)"},
  {"jet base",
   "A relativistic jet launches from the core and stays bright as the zoom closes on it. (M87 jet, EHT 2019)"},
  {"M87 core",
   "M87*, 6.5 billion solar masses, powers a bright compact core and a kiloparsec-scale jet."},
  {"M87* ring",
   "The EHT ring of M87* is about 42 microarcsec across and brighter to the south, around a dark shadow. (EHT 2019)"},
 },
};

/* Stage column for a zoom progress in [0,1]. Monotone: deeper never goes back. */
static inline int bhgs_index(double nearv)
{
    if (nearv < 0.15) return 0;
    if (nearv < 0.38) return 1;
    if (nearv < 0.60) return 2;
    if (nearv < 0.80) return 3;
    if (nearv < 0.93) return 4;
    return 5;
}

/* nucleus: 1 quiescent (Sgr A*), 0 generic, -1 radio elliptical (M87). */
static inline const BhGalaxyStage *bhgs_stage(double nearv, int nucleus)
{
    int row = nucleus > 0 ? 0 : nucleus < 0 ? 2 : 1;
    return &bhgs_stages[row][bhgs_index(nearv)];
}

/* Look a stage up by its plain stage name. Returns the first match across
 * all rows. Names are at most 15 bytes so they fit the telemetry phase
 * field; the datapanel uses this to resolve st->shot. */
static inline const BhGalaxyStage *bhgs_by_name(const char *name)
{
    if (!name || !name[0]) return 0;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 6; c++)
            if (!strcmp(bhgs_stages[r][c].name, name)) return &bhgs_stages[r][c];
    return 0;
}

/* Format a row-qualified key into out (e.g. "sgra:5:Sgr A* ring").
 * Returns 1 on success, 0 if the stage is NULL or the buffer is too small.
 * The caller must check the return value and fall back to stage->name if 0. */
static inline int bhgs_format_key(char *out, size_t n, const BhGalaxyStage *stage,
                                  int nucleus)
{
    if (!out || !stage || !stage->name || n == 0) return 0;
    int row = nucleus > 0 ? 0 : nucleus < 0 ? 2 : 1;
    int column = -1;
    for (int c = 0; c < 6; c++)
        if (&bhgs_stages[row][c] == stage) { column = c; break; }
    if (column < 0) return 0;
    const char *family = nucleus > 0 ? "sgra" : nucleus < 0 ? "m87" : "galaxy";
    int written = snprintf(out, n, "%s:%d:%s", family, column, stage->name);
    return written > 0 && (size_t)written < n;
}

/* Parse a row-qualified key of the form "family:column:name" back to its
 * exact stage. Takes an explicit length klen (e.g. strlen(key)) so no
 * out-of-bounds read can occur on truncated or malformed input.
 * Returns 0 for malformed, truncated, or unknown keys. */
static inline const BhGalaxyStage *bhgs_parse_key(const char *key, size_t klen, int *column)
{
    if (!key || klen == 0) return 0;
    static const struct { const char *prefix; size_t plen; int row; } fams[] = {
        {"sgra", 4, 0}, {"galaxy", 6, 1}, {"m87", 3, 2},
    };
    int row = -1;
    size_t name_off = 0;
    for (size_t i = 0; i < sizeof fams / sizeof fams[0]; i++) {
        /* Require prefix + ':' + at least one more character. */
        if (klen > fams[i].plen + 1 &&
            !strncmp(key, fams[i].prefix, fams[i].plen) &&
            key[fams[i].plen] == ':') {
            row = fams[i].row;
            name_off = fams[i].plen + 1;
            break;
        }
    }
    if (row < 0) return 0;
    /* After "family:" we need at least digit + ':' (2 chars). */
    if (klen <= name_off + 2) return 0;
    char d = key[name_off];
    if (d < '0' || d > '5' || key[name_off + 1] != ':') return 0;
    int expected = d - '0';
    /* name_off+2 points past the colon; name occupies the remaining klen bytes.
     * Use bounded strncmp so we never read past the caller-supplied length. */
    size_t name_len = klen - name_off - 2;
    const char *name = key + name_off + 2;
    if (name_len == 0) return 0;
    for (int c = 0; c < 6; c++)
        if (c == expected &&
            strlen(bhgs_stages[row][c].name) == name_len &&
            !strncmp(bhgs_stages[row][c].name, name, name_len)) {
            if (column) *column = c;
            return &bhgs_stages[row][c];
        }
    return 0;
}

#endif