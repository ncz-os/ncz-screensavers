/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_factengine.h - the Black Hole fact engine.
 *
 * One module decides every fact text the saver shows, for one or two screens:
 *
 *   BHF_SINGLE      one screen: the scene screen carries short facts, a few words
 *                   to a line, rotating, tied to the shot on screen (what you
 *                   are looking at now) next to general facts.
 *   BHF_DUAL_SCENE  two screens, the scene side: the object caption only.
 *   BHF_DUAL_DATA   two screens, the data side: measured values with uncertainty,
 *                   method and a confidence tag, a "what you are looking at" line
 *                   for the shot, the object's science note, a did-you-know line
 *                   and its references.
 *
 * Content comes from the engine catalog (blackhole_objects.h, the per-object data
 * columns, blackhole_facts.h) and, where it exists, the enrichment layer
 * (blackhole_enrichment_gen.h, generated from the catalog audit). Everything is
 * pure C with no GL, so the same code runs on Linux, Windows and macOS and tests
 * run headless.
 *
 * Rules the engine keeps:
 *  - every value row carries a confidence tag (measured, estimated, contested,
 *    class-typical, unverified or illustrative); a value the scene draws for the
 *    picture is labeled illustrative; a missing field is left out, never printed
 *    as a dash;
 *  - the scheduler is deterministic: the same seed and the same sequence of calls
 *    give the same facts; nothing repeats until every eligible fact of that kind
 *    has been shown; a fact is eligible when it fits the length budget of the
 *    layout and aspect ratio and belongs to the current phase.
 */
#ifndef BLACKHOLE_FACTENGINE_H
#define BLACKHOLE_FACTENGINE_H

#include <stddef.h>
#include <stdint.h>
#include "blackhole_objects.h"

typedef enum { BHF_SINGLE = 0, BHF_DUAL_SCENE = 1, BHF_DUAL_DATA = 2 } bhf_layout;
typedef enum { BHF_WIDE = 0, BHF_SQUARE = 1, BHF_PORTRAIT = 2 } bhf_aspect;

/* What the camera is doing. 0 = no flight shot (orbit or other scenes); 1..7 are
 * the flight shots in the order of bhf_shots in blackhole_flight.h. */
typedef enum {
    BHF_PH_NONE = 0, BHF_PH_DREAD, BHF_PH_EDGE, BHF_PH_WALL, BHF_PH_LOOKUP,
    BHF_PH_PLUNGE, BHF_PH_REVEAL, BHF_PH_FLYBY, BHF_PH_N
} bhf_phase;
#define BHF_PH_ALL 0xffu

typedef enum {
    BHF_K_CAPTION = 0,  /* short: shot line, object caption, summary sentence */
    BHF_K_LOOK,         /* "what you are looking at", longer, per shot */
    BHF_K_NOTE,         /* science note sentences, read in order */
    BHF_K_DYK,          /* did you know: general facts, the object's own first */
    BHF_K_REF,          /* references and notable events */
    BHF_K_N
} bhf_kind;

#define BHF_POOL_MAX 640
#define BHF_ARENA_BYTES 49152
#define BHF_VALUE_MAX 128
#define BHF_METHOD_MAX 176
#define BHF_TAG_MAX 16
#define BHF_MAX_ROWS 16
#define BHF_BLOCK_MAX 640

typedef struct {
    const char *text;
    unsigned short len;
    unsigned char kind;
    unsigned char phases;   /* bit per bhf_phase the item is valid in; BHF_PH_ALL = any */
} bhf_item;

typedef struct {
    bhf_item items[BHF_POOL_MAX];
    int n;
    int lead[BHF_K_N];      /* item index shown first for the kind, or -1 */
    char arena[BHF_ARENA_BYTES];
    size_t used;
    const bh_object *obj;           /* NULL: no catalog object (illustrative scene) */
    const void *enrich;             /* const bhe_record * or NULL */
    const void *data;               /* const bh_object_data * or NULL */
    int has_enrichment;
} bhf_pool;

/* What the scene resolved for this launch (all optional). */
typedef struct {
    double mass_msun; int mass_illustrative;
    int has_spin; float spin; const char *spin_basis;   /* "set", "est", "drawn" or "" */
    int has_view; float view_deg;
    const char *accretion; int jet;                      /* jet: 1, 0 or -1 unknown */
} bhf_scene_info;

typedef struct { char label[24]; char value[BHF_VALUE_MAX]; char tag[BHF_TAG_MAX]; char method[BHF_METHOD_MAX]; } bhf_row;

typedef struct { char head[32]; char text[BHF_BLOCK_MAX]; } bhf_block;

/* Length budgets in characters, and how long a fact stays up, per layout and aspect. */
typedef struct {
    int caption_chars, look_chars, note_chars, dyk_chars, ref_chars, method_chars;
    double caption_s, look_s, note_s, dyk_s, ref_s;
} bhf_budget;

typedef struct {
    uint32_t seed;
    uint32_t rng[BHF_K_N];
    uint64_t used[BHF_K_N][(BHF_POOL_MAX + 63) / 64];
    int cursor[BHF_K_N];            /* BHF_K_NOTE reads in order */
    long slot[BHF_K_N];
    int phase[BHF_K_N], cur[BHF_K_N], max_chars[BHF_K_N];
    int started[BHF_K_N];
    char page[BHF_K_N][BHF_BLOCK_MAX];   /* the held page of the note and reference blocks */
} bhf_sched;

bhf_aspect bhf_aspect_of(int w, int h);
bhf_budget bhf_budget_for(bhf_layout layout, bhf_aspect aspect);
/* "dread approach 9s" or "plunge departure 4s" -> phase; anything else, BHF_PH_NONE. */
bhf_phase bhf_phase_of(const char *shot);
const char *bhf_phase_name(bhf_phase p);
/* Confidence tag for a catalog confidence label (measured, estimated, model-dependent,
 * disputed, candidate; anything else is "unverified"). */
const char *bhf_tag_for_confidence(const char *confidence);

/* Look up the catalog extras of an object by its catalog id. */
const void *bhf_enrichment_for(const bh_object *o);
const void *bhf_data_for(const bh_object *o);

/* Build the fact pool for an object (NULL: the illustrative scene). */
void bhf_pool_build(bhf_pool *p, const bh_object *o);

void bhf_sched_init(bhf_sched *s, uint32_t seed);
/* The next eligible item of the kind, or -1 when nothing fits max_chars in this
 * phase. Marks it shown; when every eligible item has been shown the kind starts
 * over (the item just shown is not repeated straight away). */
int bhf_pick(bhf_sched *s, const bhf_pool *p, bhf_kind kind, bhf_phase phase, int max_chars);
/* Same, but holds one item for a slot of wall time: calls with the same slot and
 * phase return the same item; a new slot or phase picks again. */
int bhf_pick_slot(bhf_sched *s, const bhf_pool *p, bhf_kind kind, long slot, bhf_phase phase, int max_chars);
/* The caller could not place the item (too wide for the surface): count it as shown. */
void bhf_reject(bhf_sched *s, bhf_kind kind, int idx);

/* Value rows with confidence tags for the data panel, in reading order. Returns the
 * row count. method_chars clips the method text (0 = no method). */
int bhf_rows(const bhf_pool *p, const bhf_scene_info *si, int method_chars, bhf_row *out, int max);
/* "value [tag] - method" for one row, into out. */
void bhf_row_text(const bhf_row *r, char *out, size_t n);

/* The text blocks of the data screen for panel time t: what you are looking at, the
 * science note and a fourth line that alternates between did you know and references (so a
 * panel too small for all of them still shows every kind in turn). Returns the block count (0..3). */
int bhf_data_blocks(bhf_sched *s, const bhf_pool *p, bhf_aspect aspect, bhf_phase phase, double t, bhf_block *out, int max);

#endif
