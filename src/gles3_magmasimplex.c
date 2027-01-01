/* SPDX-License-Identifier: Apache-2.0 */
/* gles3_magmasimplex.c — GLES3-native volumetric molten-wax-in-a-
 *                        luminous-fluid piece driven by a real fluid
 *                        simulation.
 *
 * Round 20 (replace kinematic metaballs with a real fluid sim).
 *
 * Why this round exists: the round-19 build was kinematic metaballs
 * raymarched per pixel — the blobs followed scripted paths, were
 * unioned by a smooth-min SDF, and never deformed. The visible
 * defects — perfectly smooth surfaces, no necking, no pinch-off,
 * no internal churn, motion that reads as "objects being moved"
 * rather than "fluid flowing" — are not fixable in that pipeline.
 * They need an actual fluid.
 *
 * What this round does: runs a real two-phase fluid simulation on a
 * low-resolution grid, ping-ponged in FBOs every frame, then renders
 * the result. Stable-fluids velocity (semi-Lagrangian advection +
 * Jacobi pressure projection + viscosity); temperature field driven
 * by an emitter low in frame and cooled at the top, advected by the
 * velocity; an Allen-Cahn phase field with surface tension that
 * gives necking, coalescence and breakup for free; per-cell hue
 * advected by the flow so merges mix colour automatically.
 *
 * Tier model (per docs/superpowers/specs/2026-09-25-screensaver-
 * family-doctrine.md):
 *   - Low (default on Intel UHD): 2D field simulation, raymarched
 *     surface using the phase field for thickness/SDF. Cheaper than
 *     the round-19 SDF march because the march steps are bound to a
 *     single bilinear field lookup rather than N analytic SDF
 *     evaluations per step.
 *   - High/Medium (reference target): voxel volumetric simulation,
 *     64x64x64 atlas, raymarched with real Beer-Lambert absorption
 *     and emission. Opt-in via NCZ_MAGMASIMPLEX_3D=1.
 *
 * Tier is auto-selected: Intel UHD (detected via GL_RENDERER) lands
 * on Low. Anything else lands on High. Both tiers go through the
 * same simulation primitives; the 2D tier is not a degraded version
 * of the 3D tier but a separate, honestly-modeled fluid field.
 *
 * Optics unchanged in spirit from round 19: real subsurface
 * scattering (thin edges glow hot, thick cores go deep-saturated),
 * the fluid is a scattering medium (Beer-Lambert attenuation along
 * the camera ray), saturated psychedelic colourways, per-blob hue
 * that mixes visibly at merges. What changes is HOW these are
 * computed: from a real field, not from a sum of analytic SDF
 * blobs.
 *
 * Per-launch randomisation (seeded from /dev/urandom, overridable
 * via NCZ_MAGMASIMPLEX_FIXED_SEED) covers: way_idx (30 colourways),
 * emitter strength, surface tension coefficient (the single most
 * characterful knob — controls how readily blobs merge and split),
 * viscosity, scale, hotness, and the initial seed blob layout.
 *
 * Printed to stderr in the established [diag] format. The first
 * frame also samples eight points along a horizontal slice and
 * prints their RGB to prove multicolour on screen. Frame times are
 * logged every 30 frames when NCZ_MAGMASIMPLEX_PERF_LOG is set.
 */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include <GLES3/gl32.h>
#include "ncz_gl.h"
#ifdef NCZ_SDL
#include "ncz_platform.h"
#endif
#include "bh_atlas.h"
#include "ncz_hack_shim.h"
#include "ncz_options.h"
#include "ncz_harness_cfg.h"
#include "ncz_render.h"
#ifdef __APPLE__
/* Compiled in here, so that only this platform carries it. */
#include "../vendor/scenes/engine/magma_variety.c"
#endif
#include "magmasimplex_goo.h"

#define MAX_BLOBS 8

/* ------------------------------------------------------------------ */
/* Tier selection                                                       */
/* ------------------------------------------------------------------ */
typedef enum {
  TIER_LOW_2D = 0,   /* 2D field on the plane. Default on Intel UHD.  */
  TIER_HIGH_3D = 1   /* Voxel volumetric on a tiled 3D atlas.        */
} Tier;

/* Uniforms the simulation shaders take; SIM_NAMES is in the same order. */
enum { U_SRC, U_FIELD, U_RESOLUTION, U_ATLAS_SIZE, U_ATLAS_SLICES, U_GRID_N,
       U_DT, U_TIME, U_SEED, U_EMITTER_X, U_EMITTER_Y, U_EMITTER_R,
       U_EMITTER_STRENGTH, U_HOTNESS, U_AMB_COOL, U_BUOY_ALPHA,
       U_SURFACE_TENSION, U_SUBTRACT, U_WRITE_HUE, U_BLOB_COUNT,
       U_BLOB0, SIM_UNIFORM_COUNT = U_BLOB0 + 8 };
#define SIM_PROGRAM_MAX 24
static const char *const SIM_NAMES[SIM_UNIFORM_COUNT] = {
  "u_src", "u_field", "u_resolution", "u_atlas_size", "u_atlas_slices", "u_grid_n",
  "u_dt", "u_time", "u_seed", "u_emitter_pos_x", "u_emitter_pos_y", "u_emitter_r",
  "u_emitter_strength", "u_hotness", "u_amb_cool", "u_buoy_alpha",
  "u_surface_tension", "u_subtract", "u_write_hue", "u_blob_count",
  "u_blob0", "u_blob1", "u_blob2", "u_blob3", "u_blob4", "u_blob5", "u_blob6", "u_blob7",
};

/* ------------------------------------------------------------------ */
/* State                                                                */
/* ------------------------------------------------------------------ */
typedef struct {
  /* ---- Public GL handles ---- */
  GLuint vbo;
  GLuint program_render;
  /* 2D simulation programs. */
  GLuint program_advect_v;
  GLuint program_advect_t;
  GLuint program_advect_p;
  GLuint program_advect_h;
  GLuint program_buoyancy;
  GLuint program_project;
  GLuint program_heat;
  GLuint program_phase;
  GLuint program_init_seed;
  GLuint program_zero;
  /* 3D simulation programs (only used in TIER_HIGH_3D). */
  GLuint program_advect_v_3d;
  GLuint program_advect_t_3d;
  GLuint program_advect_p_3d;
  GLuint program_advect_h_3d;
  GLuint program_buoyancy_3d;
  GLuint program_project_3d;
  GLuint program_heat_3d;
  GLuint program_phase_3d;
  GLuint program_init_seed_3d;

  /* ---- Field grids (ping-pong) ---- */
  /* 2D tier: 256x256 fields. */
  GLuint fbo_v_a, fbo_v_b;     GLuint tex_v_a, tex_v_b;
  GLuint fbo_t_a, fbo_t_b;     GLuint tex_t_a, tex_t_b;
  GLuint fbo_p_a, fbo_p_b;     GLuint tex_p_a, tex_p_b;
  GLuint fbo_hue;              GLuint tex_hue;
  GLuint fbo_hue_b;            GLuint tex_hue_b;   /* 2D hue advection target */
  GLuint fbo_pressure_a, fbo_pressure_b;
  GLuint                       tex_pressure_a, tex_pressure_b;

  /* 3D tier: 64^3 atlas (RGBA16F) tiled in a 2D texture. */
  GLuint fbo_atlas_v_a, fbo_atlas_v_b;       GLuint atlas_v_a, atlas_v_b;
  GLuint fbo_atlas_t_a, fbo_atlas_t_b;       GLuint atlas_t_a, atlas_t_b;
  GLuint fbo_atlas_p_a, fbo_atlas_p_b;       GLuint atlas_p_a, atlas_p_b;
  GLuint fbo_atlas_hue_a, fbo_atlas_hue_b;   GLuint atlas_hue_a, atlas_hue_b;
  GLuint fbo_atlas_pr_a, fbo_atlas_pr_b;     GLuint atlas_pr_a, atlas_pr_b;

  /* ---- Uniform locations (cached) ---- */
  GLint u_render_seed, u_render_time, u_render_resolution;
  GLint u_render_liquid, u_render_wax, u_render_secondary;
  GLint u_render_emitter, u_render_hotness, u_render_tier;
  GLint u_render_tex_phase, u_render_tex_hue, u_render_tex_temp;
  /* u_atlas_size/u_atlas_slices/u_grid_n (3D render) and u_subtract (both
   * project passes) used to be resolved inside the per-frame draw/step code;
   * they are program constants, so they live here with the rest. */
  GLint u_render_atlas_size, u_render_atlas_slices, u_render_grid_n;
  GLint u_project_subtract, u_project3d_subtract;

  /* Uniform locations differ between programs, so each sim program has its
   * own set, filled the first time the program is used. */
  struct SimLocs { GLuint program; GLint at[SIM_UNIFORM_COUNT]; } sim_locs[SIM_PROGRAM_MAX];

  /* ---- Per-launch state ---- */
  Tier tier;
  int grid_w, grid_h;       /* 2D grid dimensions */
  int grid_n;               /* 3D grid (cubic) */
  int atlas_w, atlas_h;     /* 3D atlas texture dims */
  int sim_tick;
  double started;
  uint32_t seed;
  int way_idx;
  const char *way_name;
  /* Per-launch knobs */
  float emitter_x, emitter_y, emitter_r;
  float emitter_strength;
  float amb_cool;
  float buoyancy_alpha;
  float surface_tension;
  float viscosity;
  float scale;
  float hotness;
  float liquid_r, liquid_g, liquid_b;
  float wax_r, wax_g, wax_b;
  float secondary_r, secondary_g, secondary_b;
  int clear_liquid;
  int rainbow;
  int low_perf;
  /* Per-blob layout (only used to seed the fields initially) */
  float bx[MAX_BLOBS], by[MAX_BLOBS], bz[MAX_BLOBS], br[MAX_BLOBS];
  float bhue[MAX_BLOBS];
  int render_3d;
  int have_half_float_rt;
  /* engine=goo (the default): wax bodies with translucent optics. When set,
   * none of the grid fluid resources above are created. */
  MsGoo *goo;
} State;

/* ------------------------------------------------------------------ */
/* Colourways                                                           */
/* ------------------------------------------------------------------ */
static const char *colourway_names[] = {
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
  "ember", "orchid", "ultraviolet", "sunflower", "neon",
};
#define COLOURWAY_COUNT 30
#define COLOURWAY_COUNT_MAX 29

typedef struct { float lr, lg, lb; float wr, wg, wb; float sr, sg, sb; int clear; } Way;
static const Way ways[COLOURWAY_COUNT] = {
  { 1, 1, 1, 1.00, 0.10, 0.10, 1.00, 0.55, 0.20, 1 },
  { 1, 1, 1, 1.00, 0.55, 0.20, 0.95, 0.15, 0.55, 1 },
  { 1, 1, 1, 1.00, 0.85, 0.10, 0.85, 0.10, 0.55, 1 },
  { 1, 1, 1, 0.70, 0.10, 0.95, 0.10, 0.55, 1.00, 1 },
  { 1, 1, 1, 0.20, 0.95, 0.30, 0.10, 0.55, 1.00, 1 },
  { 1, 1, 1, 1.00, 0.30, 0.75, 1.00, 0.10, 0.45, 1 },
  { 0.10, 0.25, 0.95, 1.00, 0.10, 0.20, 1.00, 0.85, 0.10, 0 },
  { 0.10, 0.25, 0.95, 1.00, 1.00, 0.20, 0.95, 0.10, 0.10, 0 },
  { 0.10, 0.25, 0.95, 0.95, 0.95, 0.95, 0.70, 0.10, 0.95, 0 },
  { 0.10, 0.25, 0.95, 0.20, 0.95, 0.30, 0.70, 0.10, 0.95, 0 },
  { 0.10, 0.25, 0.95, 0.70, 0.10, 0.95, 1.00, 0.10, 0.20, 0 },
  { 0.95, 0.20, 0.55, 0.95, 0.95, 0.95, 1.00, 0.10, 0.10, 0 },
  { 0.95, 0.10, 0.10, 0.95, 0.95, 0.95, 1.00, 0.85, 0.10, 0 },
  { 0.95, 0.10, 0.10, 1.00, 0.85, 0.10, 0.70, 0.10, 0.95, 0 },
  { 0.95, 0.10, 0.10, 0.20, 0.95, 0.40, 1.00, 0.30, 0.85, 0 },
  { 0.70, 0.10, 0.95, 0.95, 0.95, 0.95, 1.00, 0.10, 0.10, 0 },
  { 0.70, 0.10, 0.95, 1.00, 0.20, 0.10, 1.00, 0.85, 0.10, 0 },
  { 0.70, 0.10, 0.95, 1.00, 0.85, 0.10, 1.00, 0.10, 0.20, 0 },
  { 1.00, 0.50, 0.10, 0.95, 0.95, 0.95, 1.00, 0.10, 0.10, 0 },
  { 1.00, 0.50, 0.10, 0.70, 0.10, 0.95, 0.20, 0.95, 0.30, 0 },
  { 1.00, 0.50, 0.10, 0.05, 0.05, 0.05, 1.00, 0.10, 0.10, 0 },
  { 0.20, 0.95, 0.30, 0.95, 0.95, 0.95, 1.00, 0.10, 0.10, 0 },
  { 0.20, 0.95, 0.30, 0.10, 0.25, 0.95, 1.00, 0.85, 0.10, 0 },
  { 0.20, 0.95, 0.30, 1.00, 0.85, 0.10, 1.00, 0.10, 0.20, 0 },
  { 0.05, 0.05, 0.25, 0.95, 0.95, 0.95, 1.00, 0.10, 0.10, 0 },
  { 0.25, 0.05, 0.45, 1.00, 0.30, 0.85, 1.00, 0.85, 0.10, 0 },
  { 0.05, 0.40, 0.15, 0.95, 0.95, 0.95, 1.00, 0.85, 0.10, 0 },
  { 0.30, 0.10, 0.05, 1.00, 0.85, 0.10, 1.00, 0.10, 0.10, 0 },
  { 0.05, 0.10, 0.45, 1.00, 0.85, 0.20, 0.70, 0.10, 0.95, 0 },
  { 0.95, 0.05, 0.20, 0.20, 1.00, 0.50, 1.00, 0.85, 0.20, 0 },
};

/* ------------------------------------------------------------------ */
/* Options                                                                */
/* ------------------------------------------------------------------ */
static const ncz_opt_def MS_OPTS[] = {
 /* name, type, default, min, max, choices, aliases, env_alias, label, description, group */
 {"engine", NCZ_OPT_ENUM, "goo", 0, 0, "goo,fluid", "", NULL,
  "Engine", "goo: molten wax bodies with translucent optics (default). fluid: the older grid fluid simulation.", "Look"},
 {"preset", NCZ_OPT_STRING, "", 0, 0, "", "", NULL,
  "Scene", "Named bundle of options (see --list-presets): applied above the saved config file and below environment and command line. Empty = none.", "Scene"},
 /* engine=goo settings. Anything not set explicitly (by the user, a scene
  * or the environment) is drawn from the seed when randomize=auto. */
 {"randomize", NCZ_OPT_ENUM, "auto", 0, 0, "auto,off", "", NULL,
  "Randomize", "auto: every setting you leave unset is drawn from the seed, so each launch is a different, reproducible lamp. off: unset settings take their defaults.", "Scene"},
 {"view", NCZ_OPT_ENUM, "auto", 0, 0, "auto,inside,glass,show,field,butterfly", "", NULL,
  "View", "auto: slow chapters that cross-fade between the others. inside: suspended in the liquid among the wax. glass: eye against the glass. show: a 1960s liquid light show. field: the classic full-screen lamp (lightest). butterfly: Flowerchild, an overhead-projector dye show, saturated and slowly pulsing.", "Scene"},
 {"world", NCZ_OPT_ENUM, "auto", 0, 0, "auto,tank,dish,radial,drift", "", NULL,
  "World", "Where the heat comes from: tank (below), dish (one side), radial (a hot centre), drift (gravity swings slowly).", "Scene"},
 {"palette-era", NCZ_OPT_ENUM, "auto", 0, 0, "auto,1960s,1970s,1980s,1990s,modern", "", NULL,
  "Palette era", "Narrows the palettes drawn when palette=auto: the lamps of a decade, or modern.", "Look"},
 {"palette", NCZ_OPT_ENUM, "auto", 0, 0, ms_palette_choices_str, "", NULL,
  "Palette", "Liquid and wax pairing: lamp colour codes of 1992-2004 (code-NN), documented 1960s-1980s pairings (era-NNs-...), the reference photos and videos, the original colourways (way-NN) or a generated pair; auto draws one.", "Look"},
 {"material", NCZ_OPT_ENUM, "auto", 0, 0, "auto,milky,translucent,jelly", "", NULL,
  "Wax material", "milky: opaque, matte, pitted wax like real lamps. translucent: lit through. jelly: the earlier glossy candy look; opt-in, never drawn.", "Look"},
 {"texture", NCZ_OPT_FLOAT, "1", 0, 2, "", "", NULL,
  "Wax texture", "Strength of the pits, marbling, striations and cooled skin; 0 = smooth.", "Look"},
 {"glitter", NCZ_OPT_ENUM, "auto", 0, 0, "auto,none,silver,gold,rainbow", "", NULL,
  "Glitter", "Metal flecks suspended in the liquid; auto follows the palette (the glitter lamps).", "Look"},
 {"glitter-amount", NCZ_OPT_FLOAT, "1", 0, 2, "", "", NULL,
  "Glitter amount", "How many flecks.", "Look"},
 {"motes", NCZ_OPT_FLOAT, "1", 0, 2, "", "", NULL,
  "Motes and bubbles", "Density of drifting specks and micro-bubbles.", "Look"},
 {"glass", NCZ_OPT_FLOAT, "1", 0, 2, "", "", NULL,
  "Glass", "Strength of reflections, dust and smudges on the glass.", "Look"},
  {"refraction", NCZ_OPT_BOOL, "true", 0, 0, "", "", NULL,
   "Refraction", "Refract the dye bands and droplet lenses; off draws a flat matte goo (weak GPUs).", "Look"},
  {"ior", NCZ_OPT_FLOAT, "1.5", 1.0, 1.9, "", "", NULL,
   "Index of refraction", "Index of refraction for translucent wax; how far droplet lenses bend the dye bands.", "Look"},
 {"depth", NCZ_OPT_FLOAT, "1", 0.3, 2, "", "", NULL,
  "Immersion depth", "How far apart the depth layers sit and how much the liquid fogs the far wax.", "Camera"},
 {"drift", NCZ_OPT_FLOAT, "1", 0, 2, "", "", NULL,
  "Camera drift", "How far the camera wanders; 0 = still.", "Camera"},
 {"kaleidoscope", NCZ_OPT_INT, "-1", -1, 12, "", "", NULL,
  "Kaleidoscope", "Light show mirror sectors: 0 or 1 off, 2 to 12 sectors; -1 draws one.", "Camera"},
 {"chapter", NCZ_OPT_FLOAT, "1", 0.1, 5, "", "", NULL,
  "Chapter length", "Scales how long each view lasts before cross-fading to the next (views 6-10 min, light show 2-4 min at 1).", "Camera"},
 {"speed", NCZ_OPT_FLOAT, "1", 0.1, 8, "", "", NULL,
  "Speed", "1 = the pace of a real lamp (calibrated on real-time footage); higher compresses time.", "Physics"},
 {"viscosity", NCZ_OPT_FLOAT, "1", 0.5, 2, "", "", NULL,
  "Viscosity", "How thick the liquid is: higher is slower and heavier.", "Physics"},
 {"heat", NCZ_OPT_FLOAT, "1", 0.5, 1.5, "", "", NULL,
  "Heat", "How hard the bulb heats the wax: higher lifts more often.", "Physics"},
 {"wax", NCZ_OPT_FLOAT, "1", 0.6, 1.4, "", "", NULL,
  "Wax amount", "How much wax is in play in the column.", "Physics"},
 {"cap", NCZ_OPT_ENUM, "auto", 0, 0, "auto,on,off", "", NULL,
  "Top mass", "Cooled wax collects under the top and drips stalactites.", "Physics"},
 {"startup", NCZ_OPT_BOOL, "false", 0, 0, "", "", NULL,
  "Warm up from cold", "Start as a lamp just switched on: a cold slab that softens, a first column, then the cap.", "Physics"},
  {"projector-mask", NCZ_OPT_ENUM, "soft", 0, 0, "off,soft,dish,disc", "", NULL,
   "Projector mask", "Light shows (show, Flowerchild). off: the picture fills the whole screen. soft: the projector's round throw with a dark surround. dish: a bright dish on black, pulsing. disc: a larger, brighter, cooler dish (both Flowerchild only). The dish and disc default to a large size that fills most of the screen.", "Camera"},
  {"projector-mask-size", NCZ_OPT_FLOAT, "0", 0, 1, "", "", NULL,
   "Projector mask size", "Light shows (dish/disc). 0 = the style's default (about 0.92 of the short side, a large lit disc). Otherwise the radius as a fraction of the short side, 0.30 to 1.00; values between 0.01 and 0.30 are clamped up so the lit area never breaks at the screen edge.", "Camera"},
  {"dendrites", NCZ_OPT_ENUM, "off", 0, 0, "off,ink,veins", "", NULL,
   "Dendrites", "Flowerchild only. off: the dye field unchanged (default). ink: a dark branching ink tree with red droplets over the bright dish. veins: a fibrous vein network where two dyes interdigitate. Never drawn: scenes set it.", "Look"},
  {"dendrite-strength", NCZ_OPT_FLOAT, "1", 0, 1, "", "", NULL,
   "Dendrite strength", "Flowerchild only: how strongly the ink tree or the vein network is drawn, 0 to 1.", "Look"},
  {"poster", NCZ_OPT_BOOL, "false", 0, 0, "", "", NULL,
  "Poster art", "Flowerchild only: flat colour bands with hard edges and no glow, like a printed poster.", "Look"},
  {"overlay", NCZ_OPT_ENUM, "off", 0, 0, "off,streaks,neon,both", "", NULL,
   "Projector layers", "Flowerchild only: extra projectors over the dye. streaks: tall drifting colour streaks. neon: neon-sign tubes. both.", "Look"},
  {"dynamics", NCZ_OPT_FLOAT, "0", 0, 1, "", "", NULL,
   "Dynamics", "How strongly the beat drives every magmasimplex view. 0 = the pre-beat look exactly (default); the Fillmore live presets raise it.", "Dynamics"},
  {"tempo", NCZ_OPT_INT, "0", 0, 180, "", "", NULL,
   "Tempo", "0 = auto: the virtual beat draws 96..132 BPM and drifts slowly. 60..180 fixes the tempo (used when no audio is driving).", "Dynamics"},
  {"audio", NCZ_OPT_ENUM, "off", 0, 0, "off,system,mic", "", NULL,
   "Audio sync", "off: a procedural virtual beat, no audio (default). system: listen to the default output monitor (what is playing). mic: listen to the default microphone ONLY when explicitly selected; a log line is printed every time capture starts. Falls back to the virtual beat quietly if capture fails.", "Dynamics"},
 {"colourway", NCZ_OPT_INT, "-1", -1, COLOURWAY_COUNT_MAX, "", "", NULL,
  "Colourway", "fluid engine. Liquid and wax colour pairing, 0 to 29; -1 picks one per run.", "Look"},
 {"quality", NCZ_OPT_ENUM, "auto", 0, 0, "auto,low,high,ultra", "", NULL,
  "Quality", "auto: light on weak GPUs, full elsewhere. low: light. high and ultra: full (ultra also raises the fluid grid).", "System"},
 {"seed", NCZ_OPT_INT, "0", 0, 4294967295.0, "", "", "NCZ_MAGMASIMPLEX_FIXED_SEED",
  "Random seed", "Fixes the per-launch randomness so a run can be reproduced; 0 = random.", "System"},
 {"pattern-seed", NCZ_OPT_ENUM, "auto", 0, 0, "auto,fixed", "", NULL,
  "Pattern seed", "What draws the pattern geometry. auto: the run or slice seed (the driver's per-slice seed) wins, and a seed that only a scene set is ignored; fixed: a scene that sets seed keeps it as the pattern seed, to reproduce one exact layout.", "System"},
};
const ncz_opt_def *ncz_hack_options(size_t *n, const char **prefix, const char **group){
  *n = sizeof MS_OPTS / sizeof MS_OPTS[0]; *prefix = "NCZ_MAGMASIMPLEX_"; *group = "magmasimplex";
  return MS_OPTS;
}
/* Test-only accessor for the same table (tests/test_magmasimplex_opts.c); the
 * harness reaches the table through ncz_hack_options instead. */
void ms_opts_table(const ncz_opt_def **defs, size_t *n, const char **prefix, const char **group){
  *defs = ncz_hack_options(n, prefix, group);
}

/* ------------------------------------------------------------------ */
/* Time + RNG                                                            */
/* ------------------------------------------------------------------ */
static double now(void){
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static uint32_t seed_rng(void){
  const char *override = getenv("NCZ_MAGMASIMPLEX_FIXED_SEED");
  if(override && *override){
    uint32_t s = (uint32_t)strtoul(override, NULL, 10);
    if(s != 0) return s;
  }
  uint32_t s = 0;
  int f = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if(f >= 0){
    ssize_t n = read(f, &s, 4); close(f);
    if(n == 4) return s;
  }
  struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
  return (uint32_t)(t.tv_nsec ^ t.tv_sec ^ getpid());
}
/* --seed (or NCZ_MAGMASIMPLEX_FIXED_SEED) when set, otherwise a fresh seed. */
static uint32_t run_seed(const ncz_opts *o){
  const char *sd = o ? ncz_opts_get(o, "seed") : NULL;
  uint32_t z = sd ? (uint32_t)strtoul(sd, NULL, 0) : 0;
  return z ? z : seed_rng();
}
/* The seed that drives the pattern geometry: the seeded randomize draws, the
 * goo pattern uniforms and the fluid initial blob layout. By default the
 * run/slice seed wins; a seed that came only from a scene (preset) is ignored,
 * so two launches of the same scene do not pin the same layout. A scene that
 * sets pattern-seed=fixed keeps its own seed (reproduce one exact layout). */
static uint32_t pattern_run_seed(const ncz_opts *o){
  const char *ps = o ? ncz_opts_get(o, "pattern-seed") : NULL;
  int fixed = ps && !strcmp(ps, "fixed");
  int src = o ? ncz_opts_source(o, "seed") : 0;
  if(fixed || src != NCZ_SRC_PRESET) return run_seed(o);
  return seed_rng();
}
static float rnd(uint32_t *s, float a, float b){
  *s ^= *s << 13;
  *s ^= *s >> 17;
  *s ^= *s << 5;
  return a + (b - a) * (float)(*s & 0x00ffffffu) / 16777215.0f;
}
static int rndi(uint32_t *s, int a, int b){
  return a + (int)(rnd(s, 0.0f, 1.0f) * (float)(b - a + 1));
}

/* ------------------------------------------------------------------ */
/* Shader plumbing                                                       */
/* ------------------------------------------------------------------ */
static char *load_text(const char *vendor_rel){
  const char *base = vendor_rel + strlen("vendor/magmasimplex/");
  char path[1024];
  FILE *f = NULL; const char *u = NULL;
#ifdef NCZ_SDL
  if(ncz_asset_path(vendor_rel+strlen("vendor/"),path,sizeof path)){
    f=fopen(path,"rb");
    if(f)u=path;
  }
#endif
  const char *roots[] = {
    "vendor/magmasimplex/",
    "../vendor/magmasimplex/",
    "../../vendor/magmasimplex/",
    "/usr/share/ncz-screensavers/shaders/magmasimplex/"
  };
  for(unsigned i = 0; !f && i < 4; i++){
    snprintf(path, sizeof path, "%s%s", roots[i], base);
    f = fopen(path, "rb");
    if(f){ u = path; break; }
  }
  if(!f){
    fprintf(stderr, "magmasimplex: cannot locate %s\n", vendor_rel);
    return NULL;
  }
  fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
  char *b = malloc((size_t)n + 1);
  if(!b || fread(b, 1, (size_t)n, f) != (size_t)n){
    free(b); fclose(f); return NULL;
  }
  fclose(f); b[n] = 0;
  fprintf(stderr, "[diag] magmasimplex shader=%s\n", u);
  return b;
}

static GLuint compile(GLenum t, const char *x){
  GLuint s = glCreateShader(t);
  glShaderSource(s, 1, &x, NULL);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if(!ok){
    char l[8192]; glGetShaderInfoLog(s, sizeof l, NULL, l);
    fprintf(stderr, "magmasimplex compile: %s\n", l);
    glDeleteShader(s); return 0;
  }
  return s;
}

static GLuint make_program(const char *vs_src, const char *fs_src, const char *name){
  GLuint v = compile(GL_VERTEX_SHADER, vs_src);
  GLuint f = compile(GL_FRAGMENT_SHADER, fs_src);
  if(!v || !f){ return 0; }
  GLuint p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "a_pos");
  glLinkProgram(p);
  glDeleteShader(v); glDeleteShader(f);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if(!ok){
    char l[8192];
    glGetProgramInfoLog(p, sizeof l, NULL, l);
    fprintf(stderr, "magmasimplex link %s: %s\n", name, l);
    glDeleteProgram(p); return 0;
  }
  return p;
}

static const char *fullscreen_vs =
  "#version 300 es\n"
  "precision highp float;\n"
  "layout(location=0) in vec2 a_pos;\n"
  "void main(){ gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

/* ------------------------------------------------------------------ */
/* FBO helpers                                                           */
/* ------------------------------------------------------------------ */
static int check_fbo(const char *what){
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if(st != GL_FRAMEBUFFER_COMPLETE){
    fprintf(stderr, "magmasimplex: FBO %s incomplete 0x%x\n", what, (unsigned)st);
    return -1;
  }
  return 0;
}

static void make_2d_fbo_pair(GLuint *fbo_a, GLuint *fbo_b,
                             GLuint *tex_a, GLuint *tex_b,
                             int w, int h, GLenum internal_format,
                             GLenum format, GLenum type){
  glGenFramebuffers(1, fbo_a);
  glGenFramebuffers(1, fbo_b);
  glGenTextures(1, tex_a);
  glGenTextures(1, tex_b);
  GLuint fbos[2] = { *fbo_a, *fbo_b };
  GLuint texs[2] = { *tex_a, *tex_b };
  for(int i = 0; i < 2; i++){
    glBindTexture(GL_TEXTURE_2D, texs[i]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, internal_format, w, h, 0, format, type, NULL);
    glBindFramebuffer(GL_FRAMEBUFFER, fbos[i]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, texs[i], 0);
    check_fbo(i == 0 ? "2d a" : "2d b");
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

/* ------------------------------------------------------------------ */
/* Sim-step helpers                                                      */
/* ------------------------------------------------------------------ */
static const GLint *sim_locations(State *s, GLuint p){
  int i = 0;
  while(i < SIM_PROGRAM_MAX - 1 && s->sim_locs[i].program && s->sim_locs[i].program != p) i++;
  if(s->sim_locs[i].program != p){
    s->sim_locs[i].program = p;
    for(int u = 0; u < SIM_UNIFORM_COUNT; u++)
      s->sim_locs[i].at[u] = glGetUniformLocation(p, SIM_NAMES[u]);
  }
  return s->sim_locs[i].at;
}

static void sim_bind_dst(GLuint dst_fbo, int w, int h){
  glBindFramebuffer(GL_FRAMEBUFFER, dst_fbo);
  glViewport(0, 0, w, h);
  glDisable(GL_DEPTH_TEST);
}

/* Set every uniform of the sim program in use. A uniform a shader does not
 * declare has location -1, which GL ignores. */
static void sim_set_common(State *s, GLuint program, GLuint src_tex){
  const GLint *at = sim_locations(s, program);
  float size[2] = {0.f, 0.f}, slices = 0.f, grid = 0.f;
  bhatlas_uniforms(s->grid_n, size, &slices, &grid);
  /* unit 0: u_src, unit 1: u_field */
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, src_tex);
  glUniform1i(at[U_SRC], 0);
  glUniform1i(at[U_FIELD], 1);
  glUniform2f(at[U_RESOLUTION], (float)s->grid_w, (float)s->grid_h);
  glUniform2f(at[U_ATLAS_SIZE], size[0], size[1]);
  glUniform1f(at[U_ATLAS_SLICES], slices);
  glUniform1f(at[U_GRID_N], grid);
  glUniform1f(at[U_DT], 1.0f / 60.0f);
  glUniform1f(at[U_TIME], (float)s->sim_tick / 60.0f);
  glUniform1f(at[U_SEED], (float)s->seed * 1e-5f);
  glUniform1f(at[U_EMITTER_X], s->emitter_x);
  glUniform1f(at[U_EMITTER_Y], s->emitter_y);
  glUniform1f(at[U_EMITTER_R], s->emitter_r);
  glUniform1f(at[U_EMITTER_STRENGTH], s->emitter_strength);
  glUniform1f(at[U_HOTNESS], s->hotness);
  glUniform1f(at[U_AMB_COOL], s->amb_cool);
  glUniform1f(at[U_BUOY_ALPHA], s->buoyancy_alpha);
  glUniform1f(at[U_SURFACE_TENSION], s->surface_tension);
  /* These two persist in the program, so the normal pass sets them back. */
  glUniform1f(at[U_SUBTRACT], 0.0f);
  glUniform1f(at[U_WRITE_HUE], 0.0f);
  glUniform1f(at[U_BLOB_COUNT], 6.0f);
  for(int i = 0; i < 8; i++){
    /* The 2D seed takes (x, y, radius, hue); the 3D seed (x, y, z, radius). */
    if(program == s->program_init_seed)
      glUniform4f(at[U_BLOB0 + i], s->bx[i], s->by[i], s->br[i], s->bhue[i]);
    else
      glUniform4f(at[U_BLOB0 + i], s->bx[i], s->by[i], s->bz[i], s->br[i]);
  }
}

static void draw_quad(State *s){
  glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  glDrawArrays(GL_TRIANGLES, 0, 6);
  glDisableVertexAttribArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

/* Bind a second field to unit 1 with sampler name u_field, if the
 * shader declares it. The caller must already be in program p. */
static void bind_field_unit1(GLuint p, GLuint field_tex){
  if(!field_tex) return;
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, field_tex);
  GLint loc = glGetUniformLocation(p, "u_field");
  if(loc >= 0) glUniform1i(loc, 1);
  glActiveTexture(GL_TEXTURE0);
}

/* Sim pass with optional second field. */
static void sim_pass2(State *s, GLuint p, GLuint src_tex, GLuint dst_fbo,
                      int w, int h, GLuint field_tex){
  glUseProgram(p);
  sim_set_common(s, p, src_tex);
  bind_field_unit1(p, field_tex);
  sim_bind_dst(dst_fbo, w, h);
  draw_quad(s);
  glUseProgram(0);
}

/* ------------------------------------------------------------------ */
/* 2D simulation step                                                    */
/* ------------------------------------------------------------------ */
static void step_2d(State *s){
  /* Step order, per Stam's "stable fluids" with a phase field:
   *
   *   1. Buoyancy: T (unit 1) -> v.
   *   2. Advect velocity by itself.
   *   3. Project: make v divergence-free. (6 Jacobi iters.)
   *   4. Heat: emitter adds T at the bottom, ambient cools at top.
   *   5. Advect temperature by v.
   *   6. Advect phase by v.
   *   7. Advect hue by v.
   *   8. Allen-Cahn phase update. */
  int W = s->grid_w, H = s->grid_h;

  GLuint v_tex[2] = { s->tex_v_a, s->tex_v_b };
  GLuint v_fbo[2] = { s->fbo_v_a, s->fbo_v_b };
  int v_i = 0;

  /* Buoyancy reads T on unit 1 and writes v. */
  sim_pass2(s, s->program_buoyancy, v_tex[v_i], v_fbo[1 - v_i], W, H, s->tex_t_a);
  v_i = 1 - v_i;

  /* Advect v by itself. */
  sim_pass2(s, s->program_advect_v, v_tex[v_i], v_fbo[1 - v_i], W, H, 0);
  v_i = 1 - v_i;

  /* Project. Three steps:
   *   zero pressure, iterate Jacobi, subtract grad(p) from v. */
  GLuint pr_tex[2] = { s->tex_pressure_a, s->tex_pressure_b };
  GLuint pr_fbo[2] = { s->fbo_pressure_a, s->fbo_pressure_b };
  int pr_i = 0;
  glUseProgram(s->program_zero);
  sim_bind_dst(pr_fbo[0], W, H);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  draw_quad(s);
  glUseProgram(0);

  for(int it = 0; it < 6; it++){
    sim_pass2(s, s->program_project, pr_tex[pr_i], pr_fbo[1 - pr_i], W, H, v_tex[v_i]);
    pr_i = 1 - pr_i;
  }

  /* Subtract grad(p) from v. The project shader branches on
   * u_subtract (>=0.5 = do subtraction). */
  glUseProgram(s->program_project);
  sim_set_common(s, s->program_project, v_tex[v_i]);
  if(s->u_project_subtract >= 0) glUniform1f(s->u_project_subtract, 1.0f);
  bind_field_unit1(s->program_project, pr_tex[pr_i]);
  sim_bind_dst(v_fbo[1 - v_i], W, H);
  draw_quad(s);
  glUseProgram(0);
  v_i = 1 - v_i;

  /* Heat. */
  sim_pass2(s, s->program_heat, s->tex_t_a, s->fbo_t_b, W, H, 0);
  { GLuint tt = s->tex_t_a; s->tex_t_a = s->tex_t_b; s->tex_t_b = tt; }
  { GLuint tf = s->fbo_t_a; s->fbo_t_a = s->fbo_t_b; s->fbo_t_b = tf; }

  /* Advect T by v. */
  sim_pass2(s, s->program_advect_t, v_tex[v_i], s->fbo_t_b, W, H, s->tex_t_a);
  { GLuint tt = s->tex_t_a; s->tex_t_a = s->tex_t_b; s->tex_t_b = tt; }
  { GLuint tf = s->fbo_t_a; s->fbo_t_a = s->fbo_t_b; s->fbo_t_b = tf; }

  /* Advect phase. */
  sim_pass2(s, s->program_advect_p, v_tex[v_i], s->fbo_p_b, W, H, s->tex_p_a);
  { GLuint tt = s->tex_p_a; s->tex_p_a = s->tex_p_b; s->tex_p_b = tt; }
  { GLuint tf = s->fbo_p_a; s->fbo_p_a = s->fbo_p_b; s->fbo_p_b = tf; }

  /* Allen-Cahn phase update. */
  sim_pass2(s, s->program_phase, s->tex_p_a, s->fbo_p_b, W, H, 0);
  { GLuint tt = s->tex_p_a; s->tex_p_a = s->tex_p_b; s->tex_p_b = tt; }
  { GLuint tf = s->fbo_p_a; s->fbo_p_a = s->fbo_p_b; s->fbo_p_b = tf; }

  /* Advect hue (single FBO). */
  sim_pass2(s, s->program_advect_h, v_tex[v_i], s->fbo_hue_b, W, H, s->tex_hue);
  { GLuint tt = s->tex_hue; s->tex_hue = s->tex_hue_b; s->tex_hue_b = tt; }
  { GLuint tf = s->fbo_hue; s->fbo_hue = s->fbo_hue_b; s->fbo_hue_b = tf; }
  /* Three velocity passes: the next step reads "a", so swap the latest into it. */
  if(v_i == 1){
    GLuint tt = s->tex_v_a; s->tex_v_a = s->tex_v_b; s->tex_v_b = tt;
    GLuint tf = s->fbo_v_a; s->fbo_v_a = s->fbo_v_b; s->fbo_v_b = tf;
  }
}

/* ------------------------------------------------------------------ */
/* 3D simulation step                                                    */
/* ------------------------------------------------------------------ */
static void step_3d(State *s){
  int AW = s->atlas_w, AH = s->atlas_h;

  GLuint v_tex[2] = { s->atlas_v_a, s->atlas_v_b };
  GLuint v_fbo[2] = { s->fbo_atlas_v_a, s->fbo_atlas_v_b };
  int v_i = 0;

  sim_pass2(s, s->program_buoyancy_3d, v_tex[v_i], v_fbo[1 - v_i], AW, AH, s->atlas_t_a);
  v_i = 1 - v_i;

  sim_pass2(s, s->program_advect_v_3d, v_tex[v_i], v_fbo[1 - v_i], AW, AH, 0);
  v_i = 1 - v_i;

  GLuint pr_tex[2] = { s->atlas_pr_a, s->atlas_pr_b };
  GLuint pr_fbo[2] = { s->fbo_atlas_pr_a, s->fbo_atlas_pr_b };
  int pr_i = 0;
  glUseProgram(s->program_zero);
  sim_bind_dst(pr_fbo[0], AW, AH);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  draw_quad(s);
  glUseProgram(0);
  for(int it = 0; it < 4; it++){
    sim_pass2(s, s->program_project_3d, pr_tex[pr_i], pr_fbo[1 - pr_i], AW, AH, v_tex[v_i]);
    pr_i = 1 - pr_i;
  }
  glUseProgram(s->program_project_3d);
  sim_set_common(s, s->program_project_3d, v_tex[v_i]);
  if(s->u_project3d_subtract >= 0) glUniform1f(s->u_project3d_subtract, 1.0f);
  bind_field_unit1(s->program_project_3d, pr_tex[pr_i]);
  sim_bind_dst(v_fbo[1 - v_i], AW, AH);
  draw_quad(s);
  glUseProgram(0);
  v_i = 1 - v_i;

  sim_pass2(s, s->program_heat_3d, s->atlas_t_a, s->fbo_atlas_t_b, AW, AH, 0);
  { GLuint tt = s->atlas_t_a; s->atlas_t_a = s->atlas_t_b; s->atlas_t_b = tt; }
  { GLuint tf = s->fbo_atlas_t_a; s->fbo_atlas_t_a = s->fbo_atlas_t_b; s->fbo_atlas_t_b = tf; }

  sim_pass2(s, s->program_advect_t_3d, v_tex[v_i], s->fbo_atlas_t_b, AW, AH, s->atlas_t_a);
  { GLuint tt = s->atlas_t_a; s->atlas_t_a = s->atlas_t_b; s->atlas_t_b = tt; }
  { GLuint tf = s->fbo_atlas_t_a; s->fbo_atlas_t_a = s->fbo_atlas_t_b; s->fbo_atlas_t_b = tf; }

  sim_pass2(s, s->program_advect_p_3d, v_tex[v_i], s->fbo_atlas_p_b, AW, AH, s->atlas_p_a);
  { GLuint tt = s->atlas_p_a; s->atlas_p_a = s->atlas_p_b; s->atlas_p_b = tt; }
  { GLuint tf = s->fbo_atlas_p_a; s->fbo_atlas_p_a = s->fbo_atlas_p_b; s->fbo_atlas_p_b = tf; }

  sim_pass2(s, s->program_phase_3d, s->atlas_p_a, s->fbo_atlas_p_b, AW, AH, 0);
  { GLuint tt = s->atlas_p_a; s->atlas_p_a = s->atlas_p_b; s->atlas_p_b = tt; }
  { GLuint tf = s->fbo_atlas_p_a; s->fbo_atlas_p_a = s->fbo_atlas_p_b; s->fbo_atlas_p_b = tf; }

  sim_pass2(s, s->program_advect_h_3d, v_tex[v_i], s->fbo_atlas_hue_b, AW, AH, s->atlas_hue_a);
  { GLuint tt = s->atlas_hue_a; s->atlas_hue_a = s->atlas_hue_b; s->atlas_hue_b = tt; }
  { GLuint tf = s->fbo_atlas_hue_a; s->fbo_atlas_hue_a = s->fbo_atlas_hue_b; s->fbo_atlas_hue_b = tf; }
  if(v_i == 1){
    GLuint tt = s->atlas_v_a; s->atlas_v_a = s->atlas_v_b; s->atlas_v_b = tt;
    GLuint tf = s->fbo_atlas_v_a; s->fbo_atlas_v_a = s->fbo_atlas_v_b; s->fbo_atlas_v_b = tf;
  }
}

/* ------------------------------------------------------------------ */
/* Seed the fields with the initial per-launch blob layout              */
/* ------------------------------------------------------------------ */
static void seed_fields(State *s){
  int W = s->grid_w, H = s->grid_h;
  int AW = s->atlas_w, AH = s->atlas_h;

  /* Zero velocity and temperature (RGBA16F or RGBA8 fallback). */
  glUseProgram(s->program_zero);
  sim_bind_dst(s->fbo_v_a, W, H);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  draw_quad(s);
  glUseProgram(0);

  glUseProgram(s->program_zero);
  sim_bind_dst(s->fbo_t_a, W, H);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  draw_quad(s);
  glUseProgram(0);

  /* Seed phase from analytic blobs. We write to fbo_p_b then swap
   * so tex_p_a is "current". */
  sim_pass2(s, s->program_init_seed, s->tex_p_a, s->fbo_p_b, W, H, 0);
  { GLuint tt = s->tex_p_a; s->tex_p_a = s->tex_p_b; s->tex_p_b = tt; }
  { GLuint tf = s->fbo_p_a; s->fbo_p_a = s->fbo_p_b; s->fbo_p_b = tf; }

  /* Seed hue in the same call (init_seed branches on u_write_hue). */
  glUseProgram(s->program_init_seed);
  sim_set_common(s, s->program_init_seed, s->tex_p_a);
  GLint loc_h = glGetUniformLocation(s->program_init_seed, "u_write_hue");
  if(loc_h >= 0) glUniform1f(loc_h, 1.0f);
  sim_bind_dst(s->fbo_hue, W, H);
  draw_quad(s);
  glUseProgram(0);

  /* 3D seed. */
  if(s->tier == TIER_HIGH_3D){
    glUseProgram(s->program_zero);
    sim_bind_dst(s->fbo_atlas_v_a, AW, AH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_quad(s);
    glUseProgram(0);
    glUseProgram(s->program_zero);
    sim_bind_dst(s->fbo_atlas_t_a, AW, AH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_quad(s);
    glUseProgram(0);
    sim_pass2(s, s->program_init_seed_3d, s->atlas_p_a, s->fbo_atlas_p_b, AW, AH, 0);
    { GLuint tt = s->atlas_p_a; s->atlas_p_a = s->atlas_p_b; s->atlas_p_b = tt; }
    { GLuint tf = s->fbo_atlas_p_a; s->fbo_atlas_p_a = s->fbo_atlas_p_b; s->fbo_atlas_p_b = tf; }
    glUseProgram(s->program_init_seed_3d);
    sim_set_common(s, s->program_init_seed_3d, s->atlas_p_a);
    GLint loc_h3 = glGetUniformLocation(s->program_init_seed_3d, "u_write_hue");
    if(loc_h3 >= 0) glUniform1f(loc_h3, 1.0f);
    sim_bind_dst(s->fbo_atlas_hue_b, AW, AH);
    draw_quad(s);
    glUseProgram(0);
    { GLuint tt = s->atlas_hue_a; s->atlas_hue_a = s->atlas_hue_b; s->atlas_hue_b = tt; }
    { GLuint tf = s->fbo_atlas_hue_a; s->fbo_atlas_hue_a = s->fbo_atlas_hue_b; s->fbo_atlas_hue_b = tf; }
  }
}

/* ------------------------------------------------------------------ */
/* Init                                                                   */
/* ------------------------------------------------------------------ */
static int detect_intel_uhd(void){
  const char *r = (const char *)glGetString(GL_RENDERER);
  if(!r) return 0;
  if(strstr(r, "Intel") && strstr(r, "UHD")) return 1;
  return 0;
}

static int have_ext(const char *needle){
  const char *ext = (const char *)glGetString(GL_EXTENSIONS);
  if(!ext) return 0;
  return strstr(ext, needle) != NULL;
}

static void init_magmasimplex(ModeInfo *m){
  State *s = calloc(1, sizeof *s);
  if(!s){ ncz_harness_die(1); return; }
  m->data = s;

  const ncz_opts *o = ncz_harness_opts();
  const char *engine = o ? ncz_opts_get(o, "engine") : "goo";
#ifdef __APPLE__
  /* The fluid engine does not draw correctly on the Mac, and earlier builds let
   * it be chosen. A saved or typed choice of it is ignored. */
  engine = "goo";
#endif
  if(!engine || strcmp(engine, "fluid") != 0){
    uint32_t z = pattern_run_seed(o);
    s->seed = z;
    MsGooConfig c;
    ms_goo_cfg_unset(&c);
    int pal_fixed = 0;
#define SET(n) (o && ncz_opts_is_set(o, n))
#define ENUMV(n) (SET(n) ? ncz_opts_get(o, n) : NULL)
    const char *v;
    c.randomize = !((v = ENUMV("randomize")) && !strcmp(v, "off"));
#ifdef __APPLE__
    /* A new start draws what the scene engine draws for "Inside the Wax": that
     * scene's preset, then its own colors and shape. Settings below still win. */
    if(c.randomize){
      c.view = MS_VIEW_INSIDE;
      c.world = MS_WORLD_TANK;
      magma_variety(&c, z);
      /* A chosen era needs the palette drawn again, from that era. A chosen
       * palette is read further down and wins over both, as it always has. */
      if(SET("palette-era") && strcmp(ncz_opts_get(o, "palette-era"), "auto")) c.palette = MS_UNSET_I;
    }
#endif
    if((v = ENUMV("view")) && strcmp(v, "auto")){
      static const char *VN[] = {"inside", "glass", "show", "field", "butterfly"};
      for(int i = 0; i < 5; i++) if(!strcmp(v, VN[i])) c.view = i;
    }
    if((v = ENUMV("world")) && strcmp(v, "auto")){
      static const char *WN[] = {"tank", "dish", "radial", "drift"};
      for(int i = 0; i < 4; i++) if(!strcmp(v, WN[i])) c.world = i;
    }
    if((v = ENUMV("palette-era"))){
      static const char *EN[] = {"auto", "1960s", "1970s", "1980s", "1990s", "modern"};
      for(int i = 0; i < 6; i++) if(!strcmp(v, EN[i])) c.era = i;
    }
    if((v = ENUMV("palette")) && strcmp(v, "auto")){
      if(!strcmp(v, "generated-vintage")) c.palette = MS_PAL_GEN_VINTAGE;
      else if(!strcmp(v, "generated-neon")) c.palette = MS_PAL_GEN_NEON;
      else c.palette = ms_palette_find(v);
      if(c.palette == -1) c.palette = MS_UNSET_I;
      else pal_fixed = 1;
    }
    if((v = ENUMV("material")) && strcmp(v, "auto")){
      static const char *MN[] = {"milky", "translucent", "jelly"};
      for(int i = 0; i < 3; i++) if(!strcmp(v, MN[i])) c.material = i;
    }
    if((v = ENUMV("glitter")) && strcmp(v, "auto")){
      static const char *GN[] = {"none", "silver", "gold", "rainbow"};
      for(int i = 0; i < 4; i++) if(!strcmp(v, GN[i])) c.glitter = i;
    }
    if((v = ENUMV("cap")) && strcmp(v, "auto")) c.cap = !strcmp(v, "on");
    if(SET("startup")) c.startup = !strcmp(ncz_opts_get(o, "startup"), "true");
    if(SET("poster")) c.poster = !strcmp(ncz_opts_get(o, "poster"), "true");
    /* Refraction optics (u_optic): off draws the flat matte goo, on refracts
     * the dye bands and droplet lenses by the index of refraction. */
    if(SET("refraction")) c.refraction = !strcmp(ncz_opts_get(o, "refraction"), "true");
    if((v = ENUMV("overlay"))){
      static const char *OV[] = {"off", "streaks", "neon", "both"};
      for(int i = 0; i < 4; i++) if(!strcmp(v, OV[i])) c.overlay = i;
    }
    if((v = ENUMV("projector-mask"))){
      static const char *PM[] = {"off", "soft", "dish", "disc"};
      for(int i = 0; i < 4; i++) if(!strcmp(v, PM[i])) c.projector_mask = i;
    }
    if(SET("projector-mask-size")){
      /* 0 = the style's default; a positive value is clamped into the usable
       * range so a large dish never breaks at the screen edge. */
      float nms = (float)ncz_opts_get_float(o, "projector-mask-size");
      if(nms > 0.f && nms < MS_MASK_SIZE_MIN) nms = MS_MASK_SIZE_MIN;
      else if(nms > MS_MASK_SIZE_MAX) nms = MS_MASK_SIZE_MAX;
      c.projector_mask_size = nms;
    }
    if((v = ENUMV("dendrites"))){
      static const char *DN[] = {"off", "ink", "veins"};
      for(int i = 0; i < 3; i++) if(!strcmp(v, DN[i])) c.dendrites = i;
    }
    if(SET("kaleidoscope") && ncz_opts_get_int(o, "kaleidoscope") >= 0){
      long k = ncz_opts_get_int(o, "kaleidoscope");
      c.kaleidoscope = k == 1 ? 0 : (int)k;
    }
#define FOPT(n, f) if(SET(n)) c.f = (float)ncz_opts_get_float(o, n)
    FOPT("texture", texture); FOPT("glitter-amount", glitter_amount); FOPT("motes", motes);
    FOPT("glass", glass); FOPT("depth", depth); FOPT("drift", drift); FOPT("chapter", chapter);
    FOPT("speed", speed); FOPT("viscosity", viscosity); FOPT("heat", heat); FOPT("wax", wax);
    FOPT("dendrite-strength", dendrite_strength);
    FOPT("ior", ior);
#undef FOPT
    /* Beat/audio layer (all views; docs/AUDIO-BUS.md). */
    if(SET("dynamics")) c.dynamics = (float)ncz_opts_get_float(o, "dynamics");
    if(SET("tempo")) c.tempo = (int)ncz_opts_get_int(o, "tempo");
    if((v = ENUMV("audio"))){
      static const char *AN[] = {"off", "system", "mic"};
      for(int i = 0; i < 3; i++) if(!strcmp(v, AN[i])) c.audio = i;
    }
#undef ENUMV
#undef SET
    const char *q = o ? ncz_opts_get(o, "quality") : "auto";
    int quality = 1;
    if(q && !strcmp(q, "low")) quality = 0;
    else if(!q || !strcmp(q, "auto")) quality = strcmp(ncz_gpu_class_current(), "weak") ? 1 : 0;
    c.quality = quality;
    ms_goo_cfg_resolve(&c, z);
    s->goo = ms_goo_create(z, &c, pal_fixed);
    if(!s->goo){ ncz_harness_die(1); return; }
    const char *glv = (const char *)glGetString(GL_VERSION);
    fprintf(stderr, "[diag] magmasimplex seed=%u engine=goo GL=%s\n", s->seed, glv ? glv : "unknown");
    return;
  }

  /* Tier selection. */
  int force_3d = (getenv("NCZ_MAGMASIMPLEX_3D") != NULL);
  int force_2d = (getenv("NCZ_MAGMASIMPLEX_2D") != NULL);
  int is_intel = detect_intel_uhd();
  if(force_3d && !force_2d) s->tier = TIER_HIGH_3D;
  else if(is_intel && !force_3d) s->tier = TIER_LOW_2D;
  else s->tier = is_intel ? TIER_LOW_2D : TIER_HIGH_3D;
  s->render_3d = (s->tier == TIER_HIGH_3D);
  s->low_perf = (s->tier == TIER_LOW_2D);

  /* Half-float RT extension check. */
  s->have_half_float_rt =
    have_ext("GL_EXT_color_buffer_half_float") ||
    have_ext("GL_EXT_color_buffer_float");
  if(!s->have_half_float_rt){
    fprintf(stderr, "[diag] magmasimplex: no half-float RT extension; "
                    "sim fields fall back to lower-precision formats.\n");
  }

  /* Load shaders. */
  char *sim_advect_v    = load_text("vendor/magmasimplex/sim_advect_v.frag");
  char *sim_advect_t    = load_text("vendor/magmasimplex/sim_advect_t.frag");
  char *sim_advect_p    = load_text("vendor/magmasimplex/sim_advect_p.frag");
  char *sim_advect_h    = load_text("vendor/magmasimplex/sim_advect_h.frag");
  char *sim_buoyancy    = load_text("vendor/magmasimplex/sim_buoyancy.frag");
  char *sim_project     = load_text("vendor/magmasimplex/sim_project.frag");
  char *sim_heat        = load_text("vendor/magmasimplex/sim_heat.frag");
  char *sim_phase       = load_text("vendor/magmasimplex/sim_phase.frag");
  char *sim_init_seed   = load_text("vendor/magmasimplex/sim_init_seed.frag");
  char *sim_zero        = load_text("vendor/magmasimplex/sim_zero.frag");
  char *render_src      = load_text("vendor/magmasimplex/render.frag");
  if(!sim_advect_v || !sim_advect_t || !sim_advect_p || !sim_advect_h ||
     !sim_buoyancy || !sim_project || !sim_heat || !sim_phase ||
     !sim_init_seed || !sim_zero || !render_src){
    free(sim_advect_v); free(sim_advect_t); free(sim_advect_p); free(sim_advect_h);
    free(sim_buoyancy); free(sim_project); free(sim_heat); free(sim_phase);
    free(sim_init_seed); free(sim_zero); free(render_src);
    ncz_harness_die(1); return;
  }

  char *sim_advect_v_3d = NULL, *sim_advect_t_3d = NULL;
  char *sim_advect_p_3d = NULL, *sim_advect_h_3d = NULL;
  char *sim_buoyancy_3d = NULL, *sim_project_3d = NULL;
  char *sim_heat_3d = NULL, *sim_phase_3d = NULL, *sim_init_seed_3d = NULL;
  if(s->tier == TIER_HIGH_3D){
    sim_advect_v_3d = load_text("vendor/magmasimplex/sim3d_advect_v.frag");
    sim_advect_t_3d = load_text("vendor/magmasimplex/sim3d_advect_t.frag");
    sim_advect_p_3d = load_text("vendor/magmasimplex/sim3d_advect_p.frag");
    sim_advect_h_3d = load_text("vendor/magmasimplex/sim3d_advect_h.frag");
    sim_buoyancy_3d = load_text("vendor/magmasimplex/sim3d_buoyancy.frag");
    sim_project_3d  = load_text("vendor/magmasimplex/sim3d_project.frag");
    sim_heat_3d     = load_text("vendor/magmasimplex/sim3d_heat.frag");
    sim_phase_3d    = load_text("vendor/magmasimplex/sim3d_phase.frag");
    sim_init_seed_3d= load_text("vendor/magmasimplex/sim3d_init_seed.frag");
    if(!sim_advect_v_3d || !sim_advect_t_3d || !sim_advect_p_3d ||
       !sim_advect_h_3d || !sim_buoyancy_3d || !sim_project_3d ||
       !sim_heat_3d || !sim_phase_3d || !sim_init_seed_3d){
      ncz_harness_die(1); return;
    }
  }

  s->program_advect_v = make_program(fullscreen_vs, sim_advect_v, "advect_v");
  s->program_advect_t = make_program(fullscreen_vs, sim_advect_t, "advect_t");
  s->program_advect_p = make_program(fullscreen_vs, sim_advect_p, "advect_p");
  s->program_advect_h = make_program(fullscreen_vs, sim_advect_h, "advect_h");
  s->program_buoyancy = make_program(fullscreen_vs, sim_buoyancy, "buoyancy");
  s->program_project  = make_program(fullscreen_vs, sim_project,  "project");
  s->program_heat     = make_program(fullscreen_vs, sim_heat,     "heat");
  s->program_phase    = make_program(fullscreen_vs, sim_phase,    "phase");
  s->program_init_seed= make_program(fullscreen_vs, sim_init_seed,"init_seed");
  s->program_zero     = make_program(fullscreen_vs, sim_zero,     "zero");
  s->program_render   = make_program(fullscreen_vs, render_src,   "render");
  free(sim_advect_v); free(sim_advect_t); free(sim_advect_p); free(sim_advect_h);
  free(sim_buoyancy); free(sim_project); free(sim_heat); free(sim_phase);
  free(sim_init_seed); free(sim_zero); free(render_src);

  if(!s->program_advect_v || !s->program_advect_t || !s->program_advect_p ||
     !s->program_advect_h || !s->program_buoyancy || !s->program_project ||
     !s->program_heat || !s->program_phase || !s->program_init_seed ||
     !s->program_zero || !s->program_render){
    ncz_harness_die(1); return;
  }

  if(s->tier == TIER_HIGH_3D){
    s->program_advect_v_3d = make_program(fullscreen_vs, sim_advect_v_3d, "advect_v_3d");
    s->program_advect_t_3d = make_program(fullscreen_vs, sim_advect_t_3d, "advect_t_3d");
    s->program_advect_p_3d = make_program(fullscreen_vs, sim_advect_p_3d, "advect_p_3d");
    s->program_advect_h_3d = make_program(fullscreen_vs, sim_advect_h_3d, "advect_h_3d");
    s->program_buoyancy_3d = make_program(fullscreen_vs, sim_buoyancy_3d, "buoyancy_3d");
    s->program_project_3d  = make_program(fullscreen_vs, sim_project_3d,  "project_3d");
    s->program_heat_3d     = make_program(fullscreen_vs, sim_heat_3d,     "heat_3d");
    s->program_phase_3d    = make_program(fullscreen_vs, sim_phase_3d,    "phase_3d");
    s->program_init_seed_3d= make_program(fullscreen_vs, sim_init_seed_3d,"init_seed_3d");
    free(sim_advect_v_3d); free(sim_advect_t_3d); free(sim_advect_p_3d); free(sim_advect_h_3d);
    free(sim_buoyancy_3d); free(sim_project_3d); free(sim_heat_3d); free(sim_phase_3d);
    free(sim_init_seed_3d);
    if(!s->program_advect_v_3d || !s->program_advect_t_3d || !s->program_advect_p_3d ||
       !s->program_advect_h_3d || !s->program_buoyancy_3d || !s->program_project_3d ||
       !s->program_heat_3d || !s->program_phase_3d || !s->program_init_seed_3d){
      ncz_harness_die(1); return;
    }
  }

  /* Fullscreen quad. */
  const float q[] = { -1,-1, 1,-1, -1, 1, -1, 1, 1,-1, 1, 1 };
  glGenBuffers(1, &s->vbo);
  glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, 0);

  /* Grid sizes. */
  s->grid_w = 256; s->grid_h = 256; s->grid_n = 64;
  {
    const char *q = getenv("NCZ_MAGMASIMPLEX_QUALITY");
    if(q){
      if(!strcasecmp(q, "low"))   { s->grid_w = s->grid_h = 192; s->grid_n = 48; }
      else if(!strcasecmp(q, "high"))   { s->grid_w = s->grid_h = 320; s->grid_n = 80; }
      else if(!strcasecmp(q, "ultra"))  { s->grid_w = s->grid_h = 384; s->grid_n = 96; }
    }
  }
  {
    int n = s->grid_n;
    /* The atlas geometry comes from the shared helper (src/bh_atlas.[ch]). */
    s->atlas_w = bhatlas_dim(n);
    s->atlas_h = s->atlas_w;
  }

  /* Allocate 2D ping-pong FBOs. */
  GLenum vf = s->have_half_float_rt ? GL_RGBA16F : GL_RGBA;
  GLenum vt = s->have_half_float_rt ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
  GLenum pf = s->have_half_float_rt ? GL_RGBA16F : GL_RGBA;
  GLenum pt = s->have_half_float_rt ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
  GLenum hf = s->have_half_float_rt ? GL_RGBA16F : GL_RGBA;
  GLenum ht = s->have_half_float_rt ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;

  make_2d_fbo_pair(&s->fbo_v_a, &s->fbo_v_b, &s->tex_v_a, &s->tex_v_b,
                   s->grid_w, s->grid_h, vf, GL_RGBA, vt);
  make_2d_fbo_pair(&s->fbo_t_a, &s->fbo_t_b, &s->tex_t_a, &s->tex_t_b,
                   s->grid_w, s->grid_h, hf, GL_RGBA, ht);
  make_2d_fbo_pair(&s->fbo_p_a, &s->fbo_p_b, &s->tex_p_a, &s->tex_p_b,
                   s->grid_w, s->grid_h, pf, GL_RGBA, pt);

  make_2d_fbo_pair(&s->fbo_hue, &s->fbo_hue_b, &s->tex_hue, &s->tex_hue_b,
                   s->grid_w, s->grid_h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);

  make_2d_fbo_pair(&s->fbo_pressure_a, &s->fbo_pressure_b,
                   &s->tex_pressure_a, &s->tex_pressure_b,
                   s->grid_w, s->grid_h, pf, GL_RGBA, pt);

  /* 3D atlas. */
  if(s->tier == TIER_HIGH_3D){
    GLenum af = s->have_half_float_rt ? GL_RGBA16F : GL_RGBA;
    GLenum at_ = s->have_half_float_rt ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
    if (bhatlas_pair(&s->fbo_atlas_v_a, &s->fbo_atlas_v_b,
                     &s->atlas_v_a, &s->atlas_v_b, s->grid_n, af, GL_RGBA, at_) ||
        bhatlas_pair(&s->fbo_atlas_t_a, &s->fbo_atlas_t_b,
                     &s->atlas_t_a, &s->atlas_t_b, s->grid_n, af, GL_RGBA, at_) ||
        bhatlas_pair(&s->fbo_atlas_p_a, &s->fbo_atlas_p_b,
                     &s->atlas_p_a, &s->atlas_p_b, s->grid_n, af, GL_RGBA, at_) ||
        bhatlas_pair(&s->fbo_atlas_hue_a, &s->fbo_atlas_hue_b,
                     &s->atlas_hue_a, &s->atlas_hue_b, s->grid_n, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE) ||
        bhatlas_pair(&s->fbo_atlas_pr_a, &s->fbo_atlas_pr_b,
                     &s->atlas_pr_a, &s->atlas_pr_b, s->grid_n, af, GL_RGBA, at_)) {
      ncz_harness_die(1);
      return;
    }
  }

  /* Render uniform locations. */
  s->u_render_seed        = glGetUniformLocation(s->program_render, "u_seed");
  s->u_render_time        = glGetUniformLocation(s->program_render, "u_time");
  s->u_render_resolution  = glGetUniformLocation(s->program_render, "u_resolution");
  s->u_render_liquid      = glGetUniformLocation(s->program_render, "u_liquid");
  s->u_render_wax         = glGetUniformLocation(s->program_render, "u_wax");
  s->u_render_secondary   = glGetUniformLocation(s->program_render, "u_secondary");
  s->u_render_emitter     = glGetUniformLocation(s->program_render, "u_emitter");
  s->u_render_hotness     = glGetUniformLocation(s->program_render, "u_hotness");
  s->u_render_tier        = glGetUniformLocation(s->program_render, "u_tier_3d");
  s->u_render_tex_phase   = glGetUniformLocation(s->program_render, "u_tex_phase");
  s->u_render_tex_hue     = glGetUniformLocation(s->program_render, "u_tex_hue");
  s->u_render_tex_temp    = glGetUniformLocation(s->program_render, "u_tex_temp");
  s->u_render_atlas_size  = glGetUniformLocation(s->program_render, "u_atlas_size");
  s->u_render_atlas_slices= glGetUniformLocation(s->program_render, "u_atlas_slices");
  s->u_render_grid_n      = glGetUniformLocation(s->program_render, "u_grid_n");
  s->u_project_subtract   = glGetUniformLocation(s->program_project, "u_subtract");
  s->u_project3d_subtract = glGetUniformLocation(s->program_project_3d, "u_subtract");

  /* Per-launch randomisation (seed: run/slice seed, scene seed ignored unless
   * pattern-seed=fixed). */
  uint32_t z = pattern_run_seed(o);
  s->seed = z;
  int way = rndi(&z, 0, COLOURWAY_COUNT - 1);
  {
    long cw = o ? ncz_opts_get_int(o, "colourway") : -1;
    if(cw >= 0 && cw < COLOURWAY_COUNT) way = (int)cw;
  }
  s->way_idx = way;
  s->way_name = colourway_names[way];
  const Way *wp = &ways[way];
  s->liquid_r = wp->lr; s->liquid_g = wp->lg; s->liquid_b = wp->lb;
  s->wax_r = wp->wr; s->wax_g = wp->wg; s->wax_b = wp->wb;
  s->secondary_r = wp->sr; s->secondary_g = wp->sg; s->secondary_b = wp->sb;
  s->clear_liquid = wp->clear;

  /* Emitter offset: a different hot spot per seed, bounded so the lamp stays
   * centred (maintainer, 2026-10-05: two seeds must never start the same). Not
   * taken from the rnd() stream, so the other per-launch draws are unchanged. */
  s->emitter_x = -0.12f + 0.24f * (float)((s->seed * 2654435761u >> 9 & 0xffffu) / 65535.0f);
  s->emitter_y = -0.85f;
  s->emitter_r = 0.55f;
  s->emitter_strength = 1.8f + rnd(&z, -0.3f, 0.6f);
  s->amb_cool        = 0.04f + rnd(&z, -0.01f, 0.03f);
  s->buoyancy_alpha  = 1.6f + rnd(&z, -0.4f, 0.8f);
  s->surface_tension = rnd(&z, 0.0008f, 0.0040f);
  s->viscosity       = rnd(&z, 0.0001f, 0.0009f);
  s->scale           = rnd(&z, 0.95f, 1.30f);
  s->hotness         = rnd(&z, 0.85f, 1.55f);

  int rainbow = (way >= 25 && way <= 29) ? 1 :
                (rnd(&z, 0.0f, 1.0f) < 0.60f ? 1 : 0);
  s->rainbow = rainbow;

  for(int i = 0; i < MAX_BLOBS; i++){
    float a = (float)i * (2.0f * (float)M_PI / 6.0f)
            + rnd(&z, 0.0f, 0.5f);
    float r;
    if(rnd(&z, 0.0f, 1.0f) < 0.35f){
      r = 0.50f + 0.40f * rnd(&z, 0.0f, 1.0f);
    } else if(rnd(&z, 0.0f, 1.0f) < 0.70f){
      r = 0.85f + 0.45f * rnd(&z, 0.0f, 1.0f);
    } else {
      r = 1.20f + 0.50f * rnd(&z, 0.0f, 1.0f);
    }
    s->bx[i] = cosf(a) * r;
    s->bz[i] = sinf(a) * r;
    s->by[i] = rnd(&z, 0.20f, 1.05f);
    if(rnd(&z, 0.0f, 1.0f) < 0.30f)
      s->by[i] = rnd(&z, -0.80f, -0.10f);
    if(rainbow){
      s->bhue[i] = (float)i / 6.0f + 0.04f * rnd(&z, -1.0f, 1.0f);
    } else {
      s->bhue[i] = rnd(&z, 0.0f, 1.0f);
    }
    if(s->bhue[i] < 0.0f) s->bhue[i] = 0.0f;
    if(s->bhue[i] > 1.0f) s->bhue[i] = 1.0f;
    s->br[i] = (i < 3) ? rnd(&z, 0.18f, 0.26f) : rnd(&z, 0.10f, 0.16f);
  }

  seed_fields(s);
  s->started = now();
  s->sim_tick = 0;

  fprintf(stderr,
   "[diag] magmasimplex seed=%u way=%d (%s) tier=%s "
   "grid=%dx%d (3d atlas %dx%d) "
   "surface_tension=%.5f visc=%.5f buoy=%.3f emitter=(%.2f,%.2f,r=%.2f,str=%.2f) "
   "amb_cool=%.3f hotness=%.3f scale=%.3f rainbow=%d clear_liquid=%d "
   "half_float_rt=%d GL=%s\n",
   s->seed, s->way_idx, s->way_name,
   s->tier == TIER_HIGH_3D ? "3d-voxel" : "2d-field",
   s->grid_w, s->grid_h, s->atlas_w, s->atlas_h,
   s->surface_tension, s->viscosity, s->buoyancy_alpha,
   s->emitter_x, s->emitter_y, s->emitter_r, s->emitter_strength,
   s->amb_cool, s->hotness, s->scale, s->rainbow, s->clear_liquid,
   s->have_half_float_rt,
   glGetString(GL_VERSION));

  fprintf(stderr, "[diag] magmasimplex blobs:");
  for(int i = 0; i < 6; i++)
    fprintf(stderr, " b%d=(%.3f,%.3f,%.3f,r=%.3f,hue=%.3f)", i,
            s->bx[i], s->by[i], s->bz[i], s->br[i], s->bhue[i]);
  fprintf(stderr, "\n");
}

/* ------------------------------------------------------------------ */
/* Draw                                                                   */
/* ------------------------------------------------------------------ */
static void draw_magmasimplex(ModeInfo *m){
  State *s = m->data;
  if(!s || (!s->program_render && !s->goo)) return;

  int w = m->xgwa.width, h = m->xgwa.height;
  if(w < 1) w = 1;
  if(h < 1) h = 1;
  if(s->goo){ ms_goo_draw(s->goo, w, h); return; }

  /* Step the simulation. Two substeps per render frame so the
   * lava-lamp cycle emerges at modest frame rates. */
  int substeps = 2;
  /* The caller's target is not framebuffer 0 once the harness scales the
   * render size, so keep it and draw back into it after the passes. */
  GLint target = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
  for(int sub = 0; sub < substeps; sub++){
    if(s->tier == TIER_HIGH_3D) step_3d(s);
    else                        step_2d(s);
  }
  s->sim_tick += substeps;

  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
  glViewport(0, 0, w, h);
  glDisable(GL_DEPTH_TEST);
  glClear(GL_COLOR_BUFFER_BIT);
  glUseProgram(s->program_render);

  float t = (float)(now() - s->started);
  if(s->u_render_seed >= 0)        glUniform1f(s->u_render_seed, (float)s->seed * 1e-5f);
  if(s->u_render_time >= 0)        glUniform1f(s->u_render_time, t);
  if(s->u_render_resolution >= 0)  glUniform2f(s->u_render_resolution, (float)w, (float)h);
  if(s->u_render_liquid >= 0)      glUniform3f(s->u_render_liquid, s->liquid_r, s->liquid_g, s->liquid_b);
  if(s->u_render_wax >= 0)         glUniform3f(s->u_render_wax, s->wax_r, s->wax_g, s->wax_b);
  if(s->u_render_secondary >= 0)   glUniform3f(s->u_render_secondary, s->secondary_r, s->secondary_g, s->secondary_b);
  if(s->u_render_emitter >= 0)     glUniform2f(s->u_render_emitter, s->emitter_x, s->emitter_y);
  if(s->u_render_hotness >= 0)     glUniform1f(s->u_render_hotness, s->hotness);
  if(s->u_render_tier >= 0)        glUniform1f(s->u_render_tier, s->render_3d ? 1.0f : 0.0f);

  glActiveTexture(GL_TEXTURE0);
  if(s->render_3d) glBindTexture(GL_TEXTURE_2D, s->atlas_p_a);
  else             glBindTexture(GL_TEXTURE_2D, s->tex_p_a);
  if(s->u_render_tex_phase >= 0) glUniform1i(s->u_render_tex_phase, 0);

  glActiveTexture(GL_TEXTURE1);
  if(s->render_3d) glBindTexture(GL_TEXTURE_2D, s->atlas_hue_a);
  else             glBindTexture(GL_TEXTURE_2D, s->tex_hue);
  if(s->u_render_tex_hue >= 0) glUniform1i(s->u_render_tex_hue, 1);

  glActiveTexture(GL_TEXTURE2);
  if(s->render_3d) glBindTexture(GL_TEXTURE_2D, s->atlas_t_a);
  else             glBindTexture(GL_TEXTURE_2D, s->tex_t_a);
  if(s->u_render_tex_temp >= 0) glUniform1i(s->u_render_tex_temp, 2);

  if(s->render_3d){
    /* The atlas uniform values come from the shared helper. */
    float a_size[2] = {0.f, 0.f}, a_slices = 0.f, a_grid = 0.f;
    bhatlas_uniforms(s->grid_n, a_size, &a_slices, &a_grid);
    if(s->u_render_atlas_size >= 0)   glUniform2f(s->u_render_atlas_size, a_size[0], a_size[1]);
    if(s->u_render_atlas_slices >= 0) glUniform1f(s->u_render_atlas_slices, a_slices);
    if(s->u_render_grid_n >= 0)       glUniform1f(s->u_render_grid_n, a_grid);
  }

  draw_quad(s);
  glUseProgram(0);

  /* Per-vendor frame-time measurement. */
  static unsigned long _ft_counter;
  static double _ft_prev;
  static int _ft_enabled;
  if(!_ft_enabled) _ft_enabled = (getenv("NCZ_MAGMASIMPLEX_PERF_LOG") != NULL);
  if(_ft_enabled){
    double _t_now = now();
    if((++_ft_counter % 30) == 0){
      if(_ft_prev > 0.0){
        double _dt = (_t_now - _ft_prev) / 30.0;
        fprintf(stderr, "[diag] magmasimplex frame_t frame=%lu dt_ms=%.3f tier=%s\n",
                _ft_counter, _dt * 1000.0,
                s->tier == TIER_HIGH_3D ? "3d" : "2d");
        fflush(stderr);
      }
      _ft_prev = now();
    }
  }

  /* First-frame sanity samples. */
  static int once;
  if(!once++){
    unsigned char px[32 * 4] = {0};
    int xs[8] = {w/8, 2*w/8, 3*w/8, 4*w/8, 5*w/8, 6*w/8, 7*w/8, w-2};
    int ys[4] = {h/8, h/2, 3*h/4, 7*h/8};
    int idx = 0;
    int rows_done = 0;
    for(int yi = 0; yi < 4 && idx + 4 <= (int)sizeof px; yi++){
      for(int xi = 0; xi < 8 && idx + 4 <= (int)sizeof px; xi++){
        glReadPixels(xs[xi], ys[yi], 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &px[idx]);
        idx += 4;
      }
      rows_done++;
    }
    GLenum e = glGetError();
    fprintf(stderr,
     "[diag] magmasimplex first draw gl_error=0x%x samples=",
     e);
    for(int r = 0; r < rows_done; r++){
      fprintf(stderr, "y%d:", ys[r]);
      for(int xi = 0; xi < 8; xi++){
        int base = (r*8 + xi) * 4;
        if(base + 2 >= (int)sizeof px) break;
        fprintf(stderr, "(%u,%u,%u)", px[base], px[base+1], px[base+2]);
      }
      fprintf(stderr, " ");
    }
    fprintf(stderr, "\n");
    once = 1;
  }
}

/* ------------------------------------------------------------------ */
/* Teardown                                                               */
/* ------------------------------------------------------------------ */
static void destroy_fbo_pair(GLuint *fbo_a, GLuint *fbo_b, GLuint *tex_a, GLuint *tex_b){
  if(*fbo_a) glDeleteFramebuffers(1, fbo_a);
  if(*fbo_b) glDeleteFramebuffers(1, fbo_b);
  if(*tex_a) glDeleteTextures(1, tex_a);
  if(*tex_b) glDeleteTextures(1, tex_b);
  *fbo_a = *fbo_b = 0; *tex_a = *tex_b = 0;
}
static void destroy_program(GLuint *p){ if(*p) glDeleteProgram(*p); *p = 0; }

static void free_magmasimplex(ModeInfo *m){
  State *s = m->data;
  if(!s) return;
  if(s->goo){
    ms_goo_destroy(s->goo);
    free(s);
    m->data = NULL;
    return;
  }
  destroy_fbo_pair(&s->fbo_v_a, &s->fbo_v_b, &s->tex_v_a, &s->tex_v_b);
  destroy_fbo_pair(&s->fbo_t_a, &s->fbo_t_b, &s->tex_t_a, &s->tex_t_b);
  destroy_fbo_pair(&s->fbo_p_a, &s->fbo_p_b, &s->tex_p_a, &s->tex_p_b);
  destroy_fbo_pair(&s->fbo_pressure_a, &s->fbo_pressure_b, &s->tex_pressure_a, &s->tex_pressure_b);
  if(s->fbo_hue){ glDeleteFramebuffers(1, &s->fbo_hue); s->fbo_hue = 0; }
  if(s->fbo_hue_b){ glDeleteFramebuffers(1, &s->fbo_hue_b); s->fbo_hue_b = 0; }
  if(s->tex_hue){ glDeleteTextures(1, &s->tex_hue); s->tex_hue = 0; }
  if(s->tex_hue_b){ glDeleteTextures(1, &s->tex_hue_b); s->tex_hue_b = 0; }
  destroy_fbo_pair(&s->fbo_atlas_v_a, &s->fbo_atlas_v_b, &s->atlas_v_a, &s->atlas_v_b);
  destroy_fbo_pair(&s->fbo_atlas_t_a, &s->fbo_atlas_t_b, &s->atlas_t_a, &s->atlas_t_b);
  destroy_fbo_pair(&s->fbo_atlas_p_a, &s->fbo_atlas_p_b, &s->atlas_p_a, &s->atlas_p_b);
  destroy_fbo_pair(&s->fbo_atlas_hue_a, &s->fbo_atlas_hue_b, &s->atlas_hue_a, &s->atlas_hue_b);
  destroy_fbo_pair(&s->fbo_atlas_pr_a, &s->fbo_atlas_pr_b, &s->atlas_pr_a, &s->atlas_pr_b);
  destroy_program(&s->program_render);
  destroy_program(&s->program_advect_v);
  destroy_program(&s->program_advect_t);
  destroy_program(&s->program_advect_p);
  destroy_program(&s->program_advect_h);
  destroy_program(&s->program_buoyancy);
  destroy_program(&s->program_project);
  destroy_program(&s->program_heat);
  destroy_program(&s->program_phase);
  destroy_program(&s->program_init_seed);
  destroy_program(&s->program_zero);
  destroy_program(&s->program_advect_v_3d);
  destroy_program(&s->program_advect_t_3d);
  destroy_program(&s->program_advect_p_3d);
  destroy_program(&s->program_advect_h_3d);
  destroy_program(&s->program_buoyancy_3d);
  destroy_program(&s->program_project_3d);
  destroy_program(&s->program_heat_3d);
  destroy_program(&s->program_phase_3d);
  destroy_program(&s->program_init_seed_3d);
  if(s->vbo) glDeleteBuffers(1, &s->vbo);
  free(s);
  m->data = NULL;
}

static void reshape_magmasimplex(ModeInfo *m, int w, int h){ (void)m; (void)w; (void)h; }
static Bool magmasimplex_handle_event(ModeInfo *m, XEvent *e){ (void)m; (void)e; return False; }
static void release_magmasimplex(ModeInfo *m){ (void)m; }

static ModeSpecOpt magmasimplex_opts = { 0, NULL, 0, NULL, NULL };
struct xscreensaver_function_table magmasimplex_xscreensaver_function_table = {
  .name = "magmasimplex",
  .class_ = "Magmasimplex",
  .init_cb = init_magmasimplex,
  .draw_cb = draw_magmasimplex,
  .reshape_cb = reshape_magmasimplex,
  .event_cb = magmasimplex_handle_event,
  .free_cb = free_magmasimplex,
  .release_cb = release_magmasimplex,
  .opts = &magmasimplex_opts,
  .defaults_str = DEFAULTS
};