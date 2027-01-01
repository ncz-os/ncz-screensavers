/* SPDX-License-Identifier: Apache-2.0 */
/* magmasimplex_palettes.c - the palette table and generator (see the header).
 *
 * Provenance, in table order (sources and method in
 * docs/research/magmasimplex-palette-sources.md, not packaged):
 *   photos        the maintainer's four reference photographs plus five
 *                 sixties pairings (linear, set by eye);
 *   footage       medians of masked pixels in frames of reference videos
 *                 (analysis only);
 *   era-pairings  pairings documented in words for lamps of the 1960s-1980s
 *                 (colours chosen to match the words);
 *   codes-1992-2004  lamp colour codes of 1992-2004, liquid/wax, colours
 *                 SAMPLED from a reference chart (median of the liquid and wax
 *                 clusters of each swatch; ids keep the code numbers). The
 *                 chart itself is not reproduced anywhere;
 *   decade-packs  the new colors named by the decade packs;
 *   era-moods     original sets after the colors of the 1970s and 1980s;
 *   magmasimplex-ways  colourways of this saver (the same values as ways[] in
 *                 gles3_magmasimplex.c, same indices, so way-N matches
 *                 colourway=N of the fluid engine).
 * No two entries look alike (ms_palette_distance) and each one reads
 * (ms_palette_readable): magma/tools/palettetest.c checks both.
 */
#include "magmasimplex_palettes.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define S MS_PAL_SRGB
#define C MS_PAL_CLEAR
#define M MS_PAL_MIST
static const MsPaletteDef PALS[] = {
    /* photos (linear) */
    {"yellow-on-pink", "pink/yellow-orange", "modern", "photos", {1.00f, 0.04f, 0.28f}, {1.00f, 0.62f, 0.05f}, {1.00f, 0.82f, 0.18f}, 0},
    {"orange-on-cyan", "pale-cyan/orange", "modern", "photos", {0.30f, 0.72f, 0.95f}, {1.00f, 0.28f, 0.02f}, {0.95f, 0.12f, 0.02f}, 0},
    {"lime-on-green", "green/pale-lime", "modern", "photos", {0.01f, 0.35f, 0.05f}, {0.55f, 1.00f, 0.02f}, {0.95f, 0.85f, 0.03f}, MS_PAL_DARK},
    {"red-on-amber", "amber/red-pink", "modern", "photos", {1.00f, 0.42f, 0.06f}, {0.95f, 0.05f, 0.22f}, {0.80f, 0.02f, 0.10f}, 0},
    {"pink-on-violet", "violet/hot-pink", "1960s", "photos", {0.35f, 0.04f, 0.80f}, {1.00f, 0.22f, 0.62f}, {1.00f, 0.55f, 0.15f}, 0},
    {"violet-on-green", "deep-green/blue-violet", "1960s", "photos", {0.02f, 0.50f, 0.22f}, {0.50f, 0.25f, 1.00f}, {0.90f, 0.25f, 0.75f}, 0},
    {"cream-on-blue", "electric-blue/cream", "1960s", "photos", {0.05f, 0.25f, 1.00f}, {1.00f, 0.90f, 0.70f}, {1.00f, 0.50f, 0.12f}, 0},
    /* footage (sRGB medians of masked pixels) */
    {"footage-red-in-amber", "amber/red-orange", "modern", "footage", {255, 165, 15}, {210, 20, 8}, {0, 0, 0}, S},
    {"footage-cyan-in-blue", "blue/cyan-white", "modern", "footage", {0, 84, 178}, {193, 210, 233}, {0, 0, 0}, S},
    {"footage-violet-in-teal", "teal/violet", "modern", "footage", {0, 105, 110}, {150, 90, 250}, {200, 150, 255}, S | MS_PAL_DARK},
    {"footage-blue-in-clear", "clear/violet-blue", "modern", "footage", {200, 200, 205}, {105, 45, 225}, {170, 200, 255}, S | C},
    /* era-pairings (documented in words) */
    {"era-60s-yellow-orange", "yellow/orange", "1960s", "era-pairings", {250, 215, 40}, {240, 90, 20}, {0, 0, 0}, S},
    {"era-60s-blue-green", "blue/green", "1960s", "era-pairings", {20, 90, 200}, {60, 200, 70}, {0, 0, 0}, S},
    {"era-60s-clear-red", "clear/red", "1960s", "era-pairings", {200, 200, 200}, {215, 45, 30}, {0, 0, 0}, S | C},
    {"era-60s-fluorescent-green-red", "fluorescent-green/red", "1960s", "era-pairings", {90, 240, 60}, {220, 30, 25}, {0, 0, 0}, S},
    {"era-60s-blue-green-yellow", "blue-green/yellow", "1960s", "era-pairings", {20, 160, 150}, {250, 215, 40}, {0, 0, 0}, S},
    {"era-60s-lavender-cream", "lavender/cream", "1960s", "era-pairings", {150, 100, 200}, {245, 230, 200}, {0, 0, 0}, S},
    {"era-60s-lavender-blue", "lavender/blue", "1960s", "era-pairings", {150, 100, 200}, {40, 70, 210}, {0, 0, 0}, S},
    {"era-60s-blue-mist-blue", "blue-mist/blue", "1960s", "era-pairings", {120, 160, 220}, {30, 60, 190}, {0, 0, 0}, S | M},
    {"era-60s-ruby-in-rose", "rose/ruby-red", "1960s", "era-pairings", {235, 120, 140}, {160, 10, 30}, {0, 0, 0}, S},
    /* further pre-1990 pairings (estimated from colour names, nothing sampled) */
    {"era-60s-red-green-mist", "green-mist/red", "1960s", "era-pairings", {90, 175, 105}, {205, 40, 45}, {0, 0, 0}, S | M},
    {"era-60s-amber-yellow", "yellow/amber", "1960s", "era-pairings", {250, 215, 90}, {225, 140, 30}, {0, 0, 0}, S},
    {"era-60s-glitter-emerald", "emerald/gold-glitter", "1960s", "era-pairings", {50, 150, 100}, {215, 175, 60}, {0, 0, 0}, S | MS_PAL_GLITTER_GOLD | MS_PAL_DARK},
    {"era-80s-gold-clear", "clear/gold", "1980s", "era-pairings", {200, 200, 200}, {225, 170, 50}, {0, 0, 0}, S | C},
    /* codes-1992-2004 (sampled from the chart; see the header note) */
    {"code-05", "orange/white", "1990s", "codes-1992-2004", {218, 113, 40}, {245, 236, 225}, {0, 0, 0}, S},
    {"code-11", "clear/neon-yellow", "1990s", "codes-1992-2004", {197, 208, 211}, {154, 204, 105}, {0, 0, 0}, S | C},
    {"code-13", "clear/blue", "1990s", "codes-1992-2004", {184, 203, 209}, {44, 78, 160}, {0, 0, 0}, S | C},
    {"code-14", "clear/pink", "1990s", "codes-1992-2004", {181, 203, 211}, {223, 18, 123}, {0, 0, 0}, S | C},
    {"code-15", "clear/orange", "1990s", "codes-1992-2004", {184, 208, 217}, {228, 117, 39}, {0, 0, 0}, S | C},
    {"code-17", "clear/teal", "1990s", "codes-1992-2004", {171, 208, 220}, {20, 146, 193}, {0, 0, 0}, S | C},
    {"code-21", "purple/royal-red", "1990s", "codes-1992-2004", {119, 76, 153}, {218, 18, 120}, {0, 0, 0}, S},
    {"code-22", "blue/purple", "1990s", "codes-1992-2004", {19, 93, 171}, {75, 45, 127}, {0, 0, 0}, S},
    {"code-25", "purple/yellow", "1990s", "codes-1992-2004", {122, 78, 158}, {244, 145, 60}, {0, 0, 0}, S},
    {"code-26", "red/white", "1990s", "codes-1992-2004", {165, 29, 33}, {245, 225, 220}, {0, 0, 0}, S},
    {"code-27", "blue/red", "1990s", "codes-1992-2004", {19, 93, 171}, {133, 42, 28}, {0, 0, 0}, S},
    {"code-29", "yellow/lime-green", "1990s", "codes-1992-2004", {229, 218, 118}, {83, 182, 72}, {0, 0, 0}, S},
    {"code-34w", "pink/silver-glitter", "1990s", "codes-1992-2004", {158, 28, 97}, {245, 225, 235}, {0, 0, 0}, S | MS_PAL_GLITTER_SILVER},
    {"code-35w", "teal/silver-glitter", "1990s", "codes-1992-2004", {20, 114, 131}, {235, 245, 245}, {0, 0, 0}, S | MS_PAL_GLITTER_SILVER},
    {"code-36w", "green/gold-glitter", "1990s", "codes-1992-2004", {36, 132, 63}, {240, 240, 220}, {0, 0, 0}, S | MS_PAL_GLITTER_GOLD},
    {"code-37w", "yellow/silver-glitter", "1990s", "codes-1992-2004", {197, 149, 45}, {245, 240, 225}, {0, 0, 0}, S | MS_PAL_GLITTER_SILVER},
    /* holiday: flower-poster sets, chosen by hand or by date, never drawn at random */
    {"halloween", "Halloween", "modern", "holiday", {70, 20, 120}, {255, 120, 10}, {140, 220, 40}, S},
    {"winter", "Winter", "modern", "holiday", {118, 128, 146}, {248, 250, 255}, {205, 212, 224}, S | MS_PAL_DARK | MS_PAL_GLITTER_SILVER},
    {"valentine", "Valentine’s", "modern", "holiday", {190, 10, 90}, {255, 150, 190}, {230, 30, 50}, S},
    {"stpatrick", "St. Patrick’s", "modern", "holiday", {0, 120, 60}, {170, 240, 60}, {250, 200, 40}, S | MS_PAL_DARK},
    {"independence", "Independence Day", "modern", "holiday", {20, 50, 170}, {220, 25, 35}, {250, 248, 245}, S},
    {"pride", "Pride", "modern", "holiday", {90, 30, 180}, {255, 220, 30}, {255, 50, 130}, S},
    {"lunarnew", "Lunar New Year", "modern", "holiday", {170, 10, 25}, {255, 190, 30}, {255, 100, 60}, S},
    {"diwali", "Diwali", "modern", "holiday", {90, 10, 110}, {255, 160, 0}, {235, 30, 140}, S},
    {"thanksgiving", "Thanksgiving", "modern", "holiday", {150, 60, 10}, {250, 170, 40}, {170, 25, 55}, S | MS_PAL_DARK},
    {"easter", "Easter", "modern", "holiday", {40, 160, 210}, {255, 235, 120}, {255, 140, 190}, S},
    {"hanukkah", "Hanukkah", "modern", "holiday", {90, 165, 240}, {240, 188, 45}, {250, 250, 252}, S},
    {"christmas", "Christmas", "modern", "holiday", {10, 100, 50}, {225, 25, 35}, {250, 200, 60}, S},
    /* light-show: dye sets for the Flowerchild view (view=butterfly), taken from the user's
     * reference footage of a 1960s overhead-projector liquid light show
     * (2026-10-05; the footage itself is not in the repository): liquid is
     * the dye field, wax and secondary the two inks dropped into it. */
    {"show-cyan-red", "cyan/red+orange", "1960s", "light-show", {0, 170, 190}, {235, 40, 20}, {255, 140, 30}, S | MS_PAL_DARK},
    {"show-royal-white", "royal-blue/white+cyan", "1960s", "light-show", {10, 50, 210}, {240, 245, 250}, {60, 200, 230}, S},
    {"show-green-blue-yellow", "green/yellow+blue", "1960s", "light-show", {20, 140, 80}, {250, 220, 40}, {30, 80, 220}, S},
    {"show-yellow-red", "yellow/dark-red+red", "1960s", "light-show", {250, 220, 30}, {150, 10, 10}, {240, 60, 30}, S},
    {"show-holo-pink-teal", "teal/pink+purple", "modern", "light-show", {20, 170, 170}, {255, 70, 170}, {120, 50, 220}, S},
    /* radial vein network: teal, yellow and pink interdigitating (view=butterfly, dendrites=veins) */
    {"show-veins", "teal/yellow+pink", "1960s", "light-show", {0, 150, 165}, {245, 220, 40}, {250, 60, 170}, S | MS_PAL_DARK},
    {"show-ember-gold", "dark-amber/gold+orange", "modern", "light-show", {60, 25, 5}, {255, 180, 40}, {240, 90, 10}, S | MS_PAL_DARK},
    {"show-neon-pulse", "electric-cyan/magenta+yellow", "modern", "light-show", {0, 220, 255}, {255, 0, 160}, {240, 255, 40}, S},
    /* the 1969 Fillmore East footage: dye splats on a white-hot dish; deep red macro */
    {"show-fillmore-splat", "white-hot/red+magenta", "1960s", "light-show", {250, 242, 225}, {225, 20, 30}, {250, 60, 150}, S},
    {"show-fillmore-red", "deep-red/pink+red", "1960s", "light-show", {130, 8, 18}, {255, 70, 110}, {190, 15, 35}, S | MS_PAL_DARK},
    /* a cooler, electronic set: electric blue field, silver and teal inks */
    /* the "Swinging London" set (moods named by the maintainer, 2026-10-05) */
    {"show-technicolor", "green/magenta+orange", "1960s", "light-show", {30, 190, 90}, {230, 30, 170}, {255, 140, 20}, S},
    {"show-ufo", "dark-violet/white+lavender", "1960s", "light-show", {40, 10, 70}, {245, 245, 255}, {170, 140, 230}, S | MS_PAL_DARK},
    {"show-middle-earth", "deep-green/teal+moss", "1960s", "light-show", {10, 60, 35}, {0, 170, 150}, {110, 160, 40}, S | MS_PAL_DARK},
    {"show-roundhouse", "ice-blue/white+violet", "1960s", "light-show", {120, 190, 255}, {250, 250, 255}, {140, 90, 230}, S},
    {"show-hapshash", "violet/orange+magenta", "1960s", "light-show", {90, 30, 170}, {255, 120, 0}, {240, 20, 140}, S},
    {"show-kaleido", "deep-blue/yellow+magenta", "1960s", "light-show", {20, 40, 190}, {255, 220, 30}, {230, 30, 150}, S},
    {"show-piper", "pale-peach/lavender+primrose", "1960s", "light-show", {255, 205, 185}, {140, 100, 235}, {255, 230, 90}, S},
    {"show-itchycoo", "park-green/gold+cream", "1960s", "light-show", {40, 150, 60}, {240, 190, 40}, {250, 240, 200}, S},
    {"show-carnaby", "hot-pink/orange+white", "1960s", "light-show", {255, 30, 140}, {255, 130, 0}, {255, 250, 245}, S},
    /* decade-packs: the colors the decade packs name (sRGB) */
    {"pack70-avocado", "avocado/harvest gold", "1970s", "decade-packs", {110,122,40}, {232,170,36}, {196,88,24}, S | MS_PAL_DARK},
    {"pack70-dusk-van", "plum/burnt orange", "1970s", "decade-packs", {62,30,74}, {238,104,40}, {250,196,92}, S | MS_PAL_DARK},
    {"pack70-mirror", "midnight/mirror silver", "1970s", "decade-packs", {18,16,52}, {200,206,224}, {214,60,160}, S | MS_PAL_DARK},
    {"pack80-neon-night", "ink/neon pink", "1980s", "decade-packs", {14,10,44}, {255,45,150}, {0,220,235}, S | MS_PAL_DARK},
    {"pack80-grid-sunset", "violet/sunset orange", "1980s", "decade-packs", {56,8,92}, {255,122,60}, {255,58,130}, S | MS_PAL_DARK},
    {"pack80-poolside", "aqua/flamingo", "1980s", "decade-packs", {96,206,200}, {255,150,170}, {255,232,150}, S},
    {"pack80-terminal", "black green/phosphor", "1980s", "decade-packs", {4,26,16}, {60,235,110}, {180,255,190}, S | MS_PAL_DARK},
    {"pack90-flannel", "forest slate/flannel red", "1990s", "decade-packs", {40,58,52}, {150,62,48}, {196,176,130}, S | MS_PAL_DARK},
    {"pack90-jewel", "petrol/violet", "1990s", "decade-packs", {16,92,120}, {132,72,190}, {200,230,236}, S | MS_PAL_DARK},
    {"pack90-acid-lime", "black/acid lime", "1990s", "decade-packs", {24,20,30}, {186,255,40}, {255,96,200}, S | MS_PAL_DARK},
    {"pack90-dial-up", "dial up blue/sky", "1990s", "decade-packs", {10,44,112}, {130,190,232}, {246,242,224}, S | MS_PAL_DARK},
    {"pack00-soft-sage", "deep sage/soft sage", "modern", "decade-packs", {36,52,46}, {138,170,128}, {232,226,204}, S | MS_PAL_DARK},
    /* era-moods: original 1970s and 1980s sets, after the colors of the time */
    {"era-70s-harvest-rust", "harvest gold/rust", "1970s", "era-moods", {235,175,20}, {165,45,10}, {110,70,10}, S},
    {"era-70s-avocado-cream", "avocado/cream", "1970s", "era-moods", {130,140,30}, {250,225,150}, {200,100,20}, S | MS_PAL_DARK},
    {"era-70s-teal-terracotta", "teal/terracotta", "1970s", "era-moods", {0,105,105}, {205,90,55}, {245,200,120}, S | MS_PAL_DARK},
    {"era-70s-olive-mustard", "olive/mustard", "1970s", "era-moods", {80,86,20}, {225,180,20}, {150,60,20}, S | MS_PAL_DARK},
    {"era-70s-rust-sand", "rust/sand", "1970s", "era-moods", {140,44,16}, {232,200,140}, {90,120,90}, S | MS_PAL_DARK},
    {"era-70s-plum-gold", "plum/gold", "1970s", "era-moods", {92,20,86}, {245,190,30}, {240,90,130}, S | MS_PAL_DARK},
    {"era-70s-studio-purple", "deep purple/hot magenta", "1970s", "era-moods", {40,0,90}, {235,30,190}, {255,205,70}, S | MS_PAL_DARK},
    {"era-70s-denim-orange", "denim/orange", "1970s", "era-moods", {45,75,130}, {250,135,30}, {240,210,150}, S},
    {"era-70s-lagoon-lime", "lagoon/citron", "1970s", "era-moods", {0,140,150}, {200,220,40}, {250,140,30}, S},
    {"era-70s-navy-gold", "navy/brass", "1970s", "era-moods", {8,22,70}, {215,160,45}, {190,70,25}, S | MS_PAL_DARK},
    {"era-70s-tangerine-turquoise", "tangerine/turquoise", "1970s", "era-moods", {255,110,10}, {0,175,165}, {255,230,120}, S},
    {"era-70s-lilac-marigold", "lilac/marigold", "1970s", "era-moods", {175,130,210}, {250,170,0}, {210,60,30}, S},
    {"era-70s-brick-teal", "brick/aqua", "1970s", "era-moods", {130,35,25}, {60,185,175}, {240,190,90}, S | MS_PAL_DARK},
    {"era-70s-earth-sage", "umber/sage", "1970s", "era-moods", {74,50,24}, {150,185,110}, {220,140,50}, S | MS_PAL_DARK},
    {"era-70s-cocoa-gold", "cocoa/old gold", "1970s", "era-moods", {48,24,8}, {190,150,50}, {120,110,30}, S | MS_PAL_DARK},
    {"era-70s-peach-mist", "peach mist/rust", "1970s", "era-moods", {250,180,130}, {180,60,20}, {230,130,30}, S | M},
    {"era-70s-peacock", "peacock/gold", "1970s", "era-moods", {0,70,95}, {235,180,30}, {0,190,150}, S | MS_PAL_DARK},
    {"era-70s-poppy-cream", "poppy/butter", "1970s", "era-moods", {220,45,15}, {250,205,90}, {120,40,20}, S},
    {"era-70s-ochre-teal", "ochre/deep teal", "1970s", "era-moods", {215,140,20}, {0,90,95}, {120,40,20}, S},
    {"era-70s-berry-peach", "berry/peach", "1970s", "era-moods", {150,15,75}, {255,190,130}, {255,120,40}, S | MS_PAL_DARK},
    {"era-70s-marigold-violet", "marigold/violet", "1970s", "era-moods", {250,185,0}, {130,50,190}, {220,60,90}, S},
    {"era-80s-laser-red", "black/laser red", "1980s", "era-moods", {14,0,4}, {255,20,30}, {255,110,0}, S | MS_PAL_DARK},
    {"era-80s-electric-blue", "black/electric blue", "1980s", "era-moods", {2,2,20}, {30,90,255}, {0,230,200}, S | MS_PAL_DARK},
    {"era-80s-ultraviolet", "black/ultraviolet", "1980s", "era-moods", {16,0,30}, {150,40,255}, {255,0,170}, S | MS_PAL_DARK},
    {"era-80s-miami-coral", "turquoise/hot coral", "1980s", "era-moods", {0,200,205}, {255,80,100}, {255,205,90}, S},
    {"era-80s-miami-mint", "flamingo/mint", "1980s", "era-moods", {255,105,170}, {130,255,200}, {120,200,255}, S},
    {"era-80s-memphis-teal", "yellow/teal", "1980s", "era-moods", {255,225,40}, {0,160,170}, {230,40,140}, S},
    {"era-80s-acid-house", "black/acid yellow green", "1980s", "era-moods", {20,18,8}, {210,255,0}, {255,120,0}, S | MS_PAL_DARK},
    {"era-80s-jade-magenta", "jade black/magenta", "1980s", "era-moods", {0,38,34}, {255,0,220}, {0,255,170}, S | MS_PAL_DARK},
    {"era-80s-royal-lime", "royal purple/lime", "1980s", "era-moods", {75,20,170}, {170,255,30}, {255,80,180}, S},
    {"era-80s-lipstick-sky", "pale cyan/lipstick", "1980s", "era-moods", {120,225,250}, {235,0,95}, {120,60,220}, S},
    {"era-80s-neon-orange", "indigo/neon orange", "1980s", "era-moods", {22,0,70}, {255,100,0}, {0,220,255}, S | MS_PAL_DARK},
    {"era-80s-rad-green", "hot pink/neon green", "1980s", "era-moods", {255,30,130}, {60,255,60}, {255,240,0}, S},
    {"era-80s-pastel-lilac", "periwinkle/peach pink", "1980s", "era-moods", {140,150,255}, {255,165,140}, {255,120,200}, S},
    {"era-80s-pacific-teal", "deep teal/aqua", "1980s", "era-moods", {0,60,70}, {30,230,200}, {250,90,120}, S | MS_PAL_DARK},
    {"era-80s-rose-neon", "plum black/neon rose", "1980s", "era-moods", {34,4,30}, {255,110,140}, {120,120,255}, S | MS_PAL_DARK},
    {"era-80s-grid-blue", "deep blue/hot orange", "1980s", "era-moods", {10,20,120}, {255,60,0}, {255,200,0}, S | MS_PAL_DARK},
    {"era-80s-tron-teal", "black/teal glow", "1980s", "era-moods", {0,14,22}, {0,180,200}, {255,130,20}, S | MS_PAL_DARK},
    {"era-80s-bubblegum", "bubblegum/sky", "1980s", "era-moods", {255,120,200}, {40,160,255}, {255,240,120}, S},
    {"era-80s-hyper-red", "red/ice white", "1980s", "era-moods", {225,0,40}, {215,240,255}, {0,200,255}, S},
    {"era-80s-aqua-grape", "grape/aqua", "1980s", "era-moods", {90,0,160}, {0,255,210}, {255,90,200}, S | MS_PAL_DARK},
    {"era-70s-kelly-tomato", "kelly green/tomato", "1970s", "era-moods", {30,135,10}, {230,35,40}, {255,190,210}, S | MS_PAL_DARK},
    /* magmasimplex-ways: ways[0..29] (linear), names from colourway_names[] */
    {"way-01", "clear/tangerine", "modern", "magmasimplex-ways", {1, 1, 1}, {1.00f, 0.55f, 0.20f}, {0.95f, 0.15f, 0.55f}, C},
    {"way-02", "clear/yellow", "modern", "magmasimplex-ways", {1, 1, 1}, {1.00f, 0.85f, 0.10f}, {0.85f, 0.10f, 0.55f}, C},
    {"way-03", "clear/violet", "modern", "magmasimplex-ways", {1, 1, 1}, {0.70f, 0.10f, 0.95f}, {0.10f, 0.55f, 1.00f}, C},
    {"way-04", "clear/green", "modern", "magmasimplex-ways", {1, 1, 1}, {0.20f, 0.95f, 0.30f}, {0.10f, 0.55f, 1.00f}, C},
    {"way-06", "blue/cherry", "modern", "magmasimplex-ways", {0.10f, 0.25f, 0.95f}, {1.00f, 0.10f, 0.20f}, {1.00f, 0.85f, 0.10f}, 0},
    {"way-08", "blue/white", "modern", "magmasimplex-ways", {0.10f, 0.25f, 0.95f}, {0.95f, 0.95f, 0.95f}, {0.70f, 0.10f, 0.95f}, 0},
    {"way-09", "blue/green", "modern", "magmasimplex-ways", {0.10f, 0.25f, 0.95f}, {0.20f, 0.95f, 0.30f}, {0.70f, 0.10f, 0.95f}, 0},
    {"way-10", "blue/violet", "modern", "magmasimplex-ways", {0.10f, 0.25f, 0.95f}, {0.70f, 0.10f, 0.95f}, {1.00f, 0.10f, 0.20f}, 0},
    {"way-11", "rose/white", "modern", "magmasimplex-ways", {0.95f, 0.20f, 0.55f}, {0.95f, 0.95f, 0.95f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-13", "red/yellow", "modern", "magmasimplex-ways", {0.95f, 0.10f, 0.10f}, {1.00f, 0.85f, 0.10f}, {0.70f, 0.10f, 0.95f}, 0},
    {"way-14", "red/spring green", "modern", "magmasimplex-ways", {0.95f, 0.10f, 0.10f}, {0.20f, 0.95f, 0.40f}, {1.00f, 0.30f, 0.85f}, 0},
    {"way-15", "violet/white", "modern", "magmasimplex-ways", {0.70f, 0.10f, 0.95f}, {0.95f, 0.95f, 0.95f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-16", "violet/vermilion", "modern", "magmasimplex-ways", {0.70f, 0.10f, 0.95f}, {1.00f, 0.20f, 0.10f}, {1.00f, 0.85f, 0.10f}, 0},
    {"way-18", "orange/white", "modern", "magmasimplex-ways", {1.00f, 0.50f, 0.10f}, {0.95f, 0.95f, 0.95f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-19", "orange/violet", "modern", "magmasimplex-ways", {1.00f, 0.50f, 0.10f}, {0.70f, 0.10f, 0.95f}, {0.20f, 0.95f, 0.30f}, 0},
    {"way-21", "green/white", "modern", "magmasimplex-ways", {0.20f, 0.95f, 0.30f}, {0.95f, 0.95f, 0.95f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-22", "green/blue", "modern", "magmasimplex-ways", {0.20f, 0.95f, 0.30f}, {0.10f, 0.25f, 0.95f}, {1.00f, 0.85f, 0.10f}, 0},
    {"way-24", "midnight/white", "modern", "magmasimplex-ways", {0.05f, 0.05f, 0.25f}, {0.95f, 0.95f, 0.95f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-27", "brown/yellow", "modern", "magmasimplex-ways", {0.30f, 0.10f, 0.05f}, {1.00f, 0.85f, 0.10f}, {1.00f, 0.10f, 0.10f}, 0},
    {"way-28", "navy/gold", "modern", "magmasimplex-ways", {0.05f, 0.10f, 0.45f}, {1.00f, 0.85f, 0.20f}, {0.70f, 0.10f, 0.95f}, 0},
    {"way-29", "crimson/mint", "modern", "magmasimplex-ways", {0.95f, 0.05f, 0.20f}, {0.20f, 1.00f, 0.50f}, {1.00f, 0.85f, 0.20f}, 0},
};
#undef S
#undef C
#undef M
#define NPAL ((int)(sizeof PALS / sizeof PALS[0]))

/* Ids that were removed (they looked like another entry, or did not read),
 * with the entry that now stands in for each, so saved settings and decade
 * packs keep working. glitter: the removed entry's flecks (0 none). */
static const struct { const char *was, *now; int glitter; } ALIASES[] = {
    {"show-silver-apple", "footage-cyan-in-blue", 0},
    {"lime-on-magenta", "yellow-on-pink", 0},
    {"orange-on-yellow", "era-60s-yellow-orange", 0},
    {"pack70-harvest", "way-27", 0},
    {"pack00-glass-aqua", "pack90-dial-up", 0},
    {"pack00-night-neon", "pack80-neon-night", 0},
    {"pack00-warm-dusk", "pack70-dusk-van", 0},
    {"era-60s-champagne-mist", "code-37w", 0},
    {"era-60s-orange-mist-yellow", "code-37w", 0},
    {"era-60s-green-mist-lime", "code-29", 0},
    {"era-60s-topaz-in-blue-green", "era-60s-blue-green-yellow", 0},
    {"era-70s-blue-white", "footage-cyan-in-blue", 0},
    {"era-60s-mint-green-mist", "code-29", 0},
    {"era-60s-red-pale-blue", "orange-on-cyan", 0},
    {"era-60s-glitter-gold", "code-37w", 2},
    {"era-60s-glitter-silver", "era-70s-rust-sand", 1},
    {"era-80s-red-yellow", "era-60s-yellow-orange", 0},
    {"footage-red-in-clear", "era-60s-clear-red", 0},
    {"code-01", "code-11", 0},
    {"code-02", "era-60s-yellow-orange", 0},
    {"code-03", "footage-cyan-in-blue", 0},
    {"code-04", "era-60s-ruby-in-rose", 0},
    {"code-06", "era-60s-clear-red", 0},
    {"code-07", "era-80s-gold-clear", 0},
    {"code-08", "era-80s-gold-clear", 0},
    {"code-09", "footage-blue-in-clear", 0},
    {"code-10", "era-60s-clear-red", 0},
    {"code-12", "code-11", 0},
    {"code-16", "era-70s-olive-mustard", 0},
    {"code-16a", "era-70s-olive-mustard", 0},
    {"code-18", "era-60s-clear-red", 0},
    {"code-19", "code-11", 0},
    {"code-20", "era-80s-pastel-lilac", 0},
    {"code-23", "era-60s-blue-green", 0},
    {"code-24", "era-60s-blue-green", 0},
    {"code-28", "code-29", 0},
    {"code-30w", "code-11", 1},
    {"code-30wg", "code-11", 3},
    {"code-31w", "footage-cyan-in-blue", 1},
    {"code-31wg", "footage-cyan-in-blue", 3},
    {"code-32w", "code-26", 1},
    {"code-32wg", "code-26", 3},
    {"code-33w", "era-60s-lavender-cream", 1},
    {"code-33wg", "era-60s-lavender-cream", 3},
    {"code-38w", "code-05", 1},
    {"way-00", "era-60s-clear-red", 0},
    {"way-05", "code-14", 0},
    {"way-07", "way-06", 0},
    {"way-12", "code-26", 0},
    {"way-17", "way-16", 0},
    {"way-20", "era-70s-harvest-rust", 0},
    {"way-23", "pack80-poolside", 0},
    {"way-25", "pink-on-violet", 0},
    {"way-26", "code-36w", 0},
};

/* Every id, for the option's choices (kept in step with PALS by the
 * randomize test, which resolves each one). */
const char ms_palette_choices_str[] =
    "auto,generated-vintage,generated-neon,"
    "yellow-on-pink,orange-on-cyan,lime-on-green,red-on-amber,pink-on-violet,violet-on-green,cream-on-blue,"
    "footage-red-in-amber,footage-cyan-in-blue,footage-violet-in-teal,footage-blue-in-clear,era-60s-yellow-orange,"
    "era-60s-blue-green,era-60s-clear-red,era-60s-fluorescent-green-red,era-60s-blue-green-yellow,era-60s-lavender-cream,"
    "era-60s-lavender-blue,era-60s-blue-mist-blue,era-60s-ruby-in-rose,era-60s-red-green-mist,era-60s-amber-yellow,"
    "era-60s-glitter-emerald,era-80s-gold-clear,code-05,code-11,code-13,code-14,code-15,code-17,code-21,"
    "code-22,code-25,code-26,code-27,code-29,code-34w,code-35w,code-36w,code-37w,halloween,winter,valentine,"
    "stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas,show-cyan-red,"
    "show-royal-white,show-green-blue-yellow,show-yellow-red,show-holo-pink-teal,show-veins,show-ember-gold,"
    "show-neon-pulse,show-fillmore-splat,show-fillmore-red,show-technicolor,show-ufo,show-middle-earth,"
    "show-roundhouse,show-hapshash,show-kaleido,show-piper,show-itchycoo,show-carnaby,pack70-avocado,"
    "pack70-dusk-van,pack70-mirror,pack80-neon-night,pack80-grid-sunset,pack80-poolside,pack80-terminal,"
    "pack90-flannel,pack90-jewel,pack90-acid-lime,pack90-dial-up,pack00-soft-sage,era-70s-harvest-rust,"
    "era-70s-avocado-cream,era-70s-teal-terracotta,era-70s-olive-mustard,era-70s-rust-sand,era-70s-plum-gold,"
    "era-70s-studio-purple,era-70s-denim-orange,era-70s-lagoon-lime,era-70s-navy-gold,era-70s-tangerine-turquoise,"
    "era-70s-lilac-marigold,era-70s-brick-teal,era-70s-earth-sage,era-70s-cocoa-gold,era-70s-peach-mist,"
    "era-70s-peacock,era-70s-poppy-cream,era-70s-ochre-teal,era-70s-berry-peach,era-70s-marigold-violet,"
    "era-80s-laser-red,era-80s-electric-blue,era-80s-ultraviolet,era-80s-miami-coral,era-80s-miami-mint,"
    "era-80s-memphis-teal,era-80s-acid-house,era-80s-jade-magenta,era-80s-royal-lime,era-80s-lipstick-sky,"
    "era-80s-neon-orange,era-80s-rad-green,era-80s-pastel-lilac,era-80s-pacific-teal,era-80s-rose-neon,"
    "era-80s-grid-blue,era-80s-tron-teal,era-80s-bubblegum,era-80s-hyper-red,era-80s-aqua-grape,era-70s-kelly-tomato,way-01,way-02,way-03,way-04,"
    "way-06,way-08,way-09,way-10,way-11,way-13,way-14,way-15,way-16,way-18,way-19,way-21,way-22,way-24,"
    "way-27,way-28,way-29";
const char *ms_palette_choices(void) { return ms_palette_choices_str; }

int ms_palette_count(void) { return NPAL; }
const MsPaletteDef *ms_palette_def(int i) { return (i >= 0 && i < NPAL) ? &PALS[i] : NULL; }
static int table_index(const char *id) {
    for (int i = 0; i < NPAL; i++)
        if (!strcmp(PALS[i].id, id)) return i;
    return -1;
}
static int alias_index(const char *id) {
    for (int i = 0; i < (int)(sizeof ALIASES / sizeof *ALIASES); i++)
        if (!strcmp(ALIASES[i].was, id)) return i;
    return -1;
}
int ms_palette_find(const char *id) {
    if (!id) return -1;
    int a = alias_index(id);
    return table_index(a < 0 ? id : ALIASES[a].now);
}
int ms_palette_alias_glitter(const char *id) {
    int a = id ? alias_index(id) : -1;
    return a < 0 ? 0 : ALIASES[a].glitter;
}
int ms_palette_alias_count(void) { return (int)(sizeof ALIASES / sizeof *ALIASES); }
const char *ms_palette_alias(int i) { return (i >= 0 && i < ms_palette_alias_count()) ? ALIASES[i].was : NULL; }

static float srgb_to_lin(float v) {
    v /= 255.f;
    return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
}
static float maxc(const float *c) { return fmaxf(c[0], fmaxf(c[1], c[2])); }

/* Warm incandescent bulb; clear liquids show it directly. */
static const float BULB[3] = {1.00f, 0.84f, 0.55f};

static void finish(MsPalette *o) {
    /* The liquid is a glowing carrier: its brightness comes from the bulb,
     * so normalise it to full intensity (mists stay a little paler). */
    if (o->clear) {
        /* Clear liquid is transparent: the dark room shows through, lit warm
         * only near the bulb (v2 made it an opaque beige field). */
        /* Darker than v2's 0.42/0.32/0.20: in the reference footage the wax
         * glows against a dim room, and an opaque beige field read as a
         * tinted liquid (maintainer photo IMG_8240). */
        o->liquid[0] = 0.26f; o->liquid[1] = 0.19f; o->liquid[2] = 0.11f;
    } else {
        float m = maxc(o->liquid);
        if (m > 1e-4f)
            for (int k = 0; k < 3; k++) o->liquid[k] /= m;
    }
    if (o->mist)
        for (int k = 0; k < 3; k++) o->liquid[k] = 0.75f * o->liquid[k] + 0.25f * BULB[k];
    /* Wax is an albedo: keep dark wax dark (clear/black is a real lamp), but
     * lift mid-dark sampled colours so the body can glow. */
    float wm = maxc(o->wax);
    if (wm > 0.12f && wm < 0.85f)
        for (int k = 0; k < 3; k++) o->wax[k] *= 0.85f / wm;
    if (maxc(o->secondary) <= 0.f)
        for (int k = 0; k < 3; k++) o->secondary[k] = fminf(1.f, 0.7f * o->wax[k] + 0.3f * BULB[k]);
    memcpy(o->bulb, BULB, sizeof BULB);
}

void ms_palette_get(int i, MsPalette *o) {
    memset(o, 0, sizeof *o);
    if (i < 0 || i >= NPAL) i = 0;
    const MsPaletteDef *d = &PALS[i];
    for (int k = 0; k < 3; k++) {
        if (d->flags & MS_PAL_SRGB) {
            o->liquid[k] = srgb_to_lin(d->liquid[k]);
            o->wax[k] = srgb_to_lin(d->wax[k]);
            o->secondary[k] = srgb_to_lin(d->secondary[k]);
        } else {
            o->liquid[k] = d->liquid[k];
            o->wax[k] = d->wax[k];
            o->secondary[k] = d->secondary[k];
        }
    }
    o->clear = (d->flags & MS_PAL_CLEAR) != 0;
    o->mist = (d->flags & MS_PAL_MIST) != 0;
    o->glitter = (d->flags & MS_PAL_GLITTER_SILVER) ? 1 : (d->flags & MS_PAL_GLITTER_GOLD) ? 2 : (d->flags & MS_PAL_GLITTER_RAINBOW) ? 3 : 0;
    snprintf(o->id, sizeof o->id, "%s", d->id);
    float dark[3] = {o->liquid[0], o->liquid[1], o->liquid[2]};
    finish(o);
    /* A dark dye field stays dark (the ember light show): no normalisation. */
    if (d->flags & MS_PAL_DARK) memcpy(o->liquid, dark, sizeof dark);
}

static void hsv(float h, float s, float v, float *out) {
    h = h - floorf(h);
    float r = fabsf(h * 6.f - 3.f) - 1.f, g = 2.f - fabsf(h * 6.f - 2.f), b = 2.f - fabsf(h * 6.f - 4.f);
    float c[3] = {fminf(fmaxf(r, 0.f), 1.f), fminf(fmaxf(g, 0.f), 1.f), fminf(fmaxf(b, 0.f), 1.f)};
    for (int k = 0; k < 3; k++) out[k] = v * (1.f - s + s * c[k]);
    for (int k = 0; k < 3; k++) out[k] = out[k] * out[k] * 1.0f; /* rough sRGB -> linear */
}
static float rnd(uint32_t *s) {
    *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5;
    return (float)(*s & 0xffffffu) / 16777216.f;
}
void ms_palette_oklab(const float c[3], float out[3]) {
    float l = cbrtf(0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2]);
    float m = cbrtf(0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2]);
    float s = cbrtf(0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2]);
    out[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    out[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    out[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static float lab_apart(const float a[3], const float b[3]) {
    float x[3], y[3];
    ms_palette_oklab(a, x);
    ms_palette_oklab(b, y);
    return sqrtf((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
}

float ms_palette_distance(const MsPalette *a, const MsPalette *b) {
    /* The two inks are interchangeable to the eye, so try them both ways. */
    float l = lab_apart(a->liquid, b->liquid);
    float same = fmaxf(lab_apart(a->wax, b->wax), 0.7f * lab_apart(a->secondary, b->secondary));
    float swapped = fmaxf(lab_apart(a->wax, b->secondary), lab_apart(a->secondary, b->wax));
    return fmaxf(l, fminf(same, swapped));
}

int ms_palette_readable(const MsPalette *p) {
    float l[3], w[3], s[3];
    ms_palette_oklab(p->liquid, l);
    ms_palette_oklab(p->wax, w);
    ms_palette_oklab(p->secondary, s);
    float cl = hypotf(l[1], l[2]), cw = hypotf(w[1], w[2]), cs = hypotf(s[1], s[2]);
    /* Wax must stand off the liquid; mists are hazy on purpose but not flat. */
    if (lab_apart(p->liquid, p->wax) < (p->mist ? 0.13f : 0.15f)) return 0;
    /* A grey set: nothing carries color (a clear liquid carries none). */
    if (fmaxf(cw, cs) < 0.06f && (p->clear || cl < 0.06f)) return 0;
    /* A muddy mid-tone wax. */
    if (w[0] > 0.25f && w[0] < 0.55f && cw < 0.05f) return 0;
    /* Glare on a TV: both inks near white over a pale liquid. */
    if (l[0] > 0.8f && cl < 0.12f && w[0] > 0.9f && cw < 0.06f && s[0] > 0.9f && cs < 0.06f) return 0;
    /* A dark set needs one bright ink. */
    if (l[0] < 0.5f && fmaxf(w[0], s[0]) < 0.6f) return 0;
    return 1;
}

void ms_palette_generate(uint32_t *rng, int family, MsPalette *o) {
    for (int tries = 0; tries < 64; tries++) {
        memset(o, 0, sizeof *o);
        float hl, hw;
        if (family == 0) {
            /* Vintage: warm or deep liquids; wax a complement or split
             * complement, often cream/white or orange/red, as in the
             * sixties lineup. */
            static const float warm[] = {0.13f, 0.08f, 0.95f, 0.58f, 0.47f, 0.33f, 0.78f};
            hl = warm[(int)(rnd(rng) * 7) % 7] + (rnd(rng) - 0.5f) * 0.04f;
            float r = rnd(rng);
            hw = r < 0.5f ? hl + 0.5f : (r < 0.8f ? hl + 0.5f + (rnd(rng) < 0.5f ? -0.08f : 0.08f) : 0.06f);
            hsv(hl, 0.8f + 0.15f * rnd(rng), 0.95f, o->liquid);
            if (rnd(rng) < 0.25f) hsv(0.1f, 0.12f, 1.f, o->wax); /* cream */
            else hsv(hw, 0.75f + 0.2f * rnd(rng), 1.f, o->wax);
        } else {
            /* Modern neon: electric complements, analogous pairs only with a
             * strong luminance step. */
            hl = rnd(rng);
            float r = rnd(rng);
            hw = r < 0.6f ? hl + 0.5f : hl + (rnd(rng) < 0.5f ? 0.1f : -0.1f);
            hsv(hl, 0.95f, 1.f, o->liquid);
            hsv(hw, 0.9f, r < 0.6f ? 1.f : 0.55f, o->wax);
        }
        for (int k = 0; k < 3; k++) o->secondary[k] = 0.f;
        o->mist = family == 0 && rnd(rng) < 0.1f;
        snprintf(o->id, sizeof o->id, "generated-%s", family ? "neon" : "vintage");
        finish(o);
        if (ms_palette_readable(o)) return;
    }
    /* No readable draw in 64 tries (not seen in 1000 test draws): fall back
     * to the classic yellow/orange pairing rather than an unreadable one. */
    int i = ms_palette_find("era-60s-yellow-orange");
    ms_palette_get(i >= 0 ? i : 0, o);
    snprintf(o->id, sizeof o->id, "generated-%s", family ? "neon" : "vintage");
}
