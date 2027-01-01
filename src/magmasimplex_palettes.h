/* SPDX-License-Identifier: Apache-2.0 */
/* magmasimplex_palettes.h - every liquid/wax pairing magmasimplex knows, with
 * provenance, plus a generator for coherent new pairs. Pure C (no GL), so the
 * randomize test can check them headless. See docs/MAGMASIMPLEX-60S.md. */
#ifndef MAGMASIMPLEX_PALETTES_H
#define MAGMASIMPLEX_PALETTES_H
#include <stdint.h>

enum {
    MS_PAL_CLEAR = 1,        /* untinted liquid: lit by the bulb, the wax carries the colour */
    MS_PAL_MIST = 2,         /* hazy liquid ("Champagne Mist", "Blue Mist") */
    MS_PAL_GLITTER_SILVER = 4,
    MS_PAL_GLITTER_GOLD = 8,
    MS_PAL_GLITTER_RAINBOW = 16,
    MS_PAL_SRGB = 32,        /* colours below are sRGB 0..255 as sampled, converted at lookup */
    MS_PAL_DARK = 64,        /* keep the liquid dark: not normalised to full intensity (dye fields) */
};

typedef struct {
    const char *id;      /* option value, e.g. "code-06", "way-07", "yellow-on-pink" */
    const char *label;   /* "clear/coral-red" (liquid/wax) */
    const char *era;     /* 1960s, 1970s, 1980s, 1990s, modern */
    const char *source;  /* the table header in the .c file */
    float liquid[3], wax[3], secondary[3]; /* secondary all zero: derived from wax */
    unsigned flags;
} MsPaletteDef;

/* A palette ready for the renderer: linear colours, glitter kind, flags. */
typedef struct {
    float liquid[3], wax[3], secondary[3], bulb[3];
    int clear, mist, glitter; /* glitter: 0 none, 1 silver, 2 gold, 3 rainbow */
    char id[32];
} MsPalette;

int ms_palette_count(void);
const MsPaletteDef *ms_palette_def(int i);
int ms_palette_find(const char *id);   /* -1 if unknown; removed ids still resolve */
/* The flecks of a removed id that its replacement lacks (0: nothing to add). */
int ms_palette_alias_glitter(const char *id);
int ms_palette_alias_count(void);
const char *ms_palette_alias(int i);   /* the removed id */
/* Linear, renderer-ready palette for table entry i. */
void ms_palette_get(int i, MsPalette *out);
/* A generated pair. family: 0 vintage (warm, 1960s-leaning), 1 modern neon.
 * Always passes ms_palette_readable. */
void ms_palette_generate(uint32_t *rng, int family, MsPalette *out);
/* Readability rule, in OKLab on the rendered colors: the wax stands off the
 * liquid, the set is not grey or muddy, the inks are not both near white, and
 * a dark liquid has one bright ink. */
int ms_palette_readable(const MsPalette *p);
/* Linear RGB to OKLab. */
void ms_palette_oklab(const float rgb[3], float lab[3]);
/* How far apart two palettes look (OKLab; liquid, and the two inks in either
 * order). Table entries are at least MS_PALETTE_MIN_DISTANCE apart. */
#define MS_PALETTE_MIN_DISTANCE 0.11f
float ms_palette_distance(const MsPalette *a, const MsPalette *b);
/* Comma-separated list of every id (for the option's choices), "auto" and
 * the generators first. */
extern const char ms_palette_choices_str[];
const char *ms_palette_choices(void);

#endif
