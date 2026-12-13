/* SPDX-License-Identifier: Apache-2.0 */
/* bh_warm_variants.h - every distinct blackhole.frag source the saver can
 * select, enumerated in one place.
 *
 * Why this exists
 * ---------------
 * The program cache key (bh_cache_path in gles3_blackhole.c) hashes the GL
 * renderer, the GL version and the exact vertex and fragment source. The
 * fragment source is built from the defines below, so every DISTINCT combination
 * is a separate cold compile. On ANGLE/D3D11 that compile takes 104 s (measured
 * on an Intel Iris Xe Surface), and the saver used to show nothing while it ran.
 *
 * The palette-dependent branches (the thermal transport and the new-palette
 * tint) are runtime uniform gates, not compile-time variant axes: the shader
 * decides from u_pal_a / u_pal_b which endpoints need them, so the variant set
 * never depends on the configured palettes or the launch-day season. No macro
 * named BH_NEW_PALETTES exists; BH_THERMAL is emitted as a constant 1 so the
 * warm source matches the engine's load() define block (same define, value
 * derived from bh_uses_thermal() there). What remains as variant axes:
 *
 *   BH_SCENE          one per shipped scene (7)
 *   BH_LIGHT          0 = integrated, 1 = thin-lens (only multi-hole scenes)
 *   BH_KERR           0/1  (single-hole spin views)
 *   BH_AMBIENT_VOLUMES 0/1 (supermassive nuclei)
 *   BH_TIDAL          0/1  (tidal disruption debris)
 *   BH_TDE_SOLID      0/1  (solid tidal bodies)
 *   BH_LITE           0/1  (weak-GPU quality class)
 *   BH_DISK_STREAKS   0/1  (disk-streaks > 0)
 *   BH_INFALL_SPRITE  0/1  (tidal sprite pass)
 *   BH_INFALL_CAMERA  0/1  (infall camera pass)
 *
 * ... but a variant is only ever built when its preconditions hold, which is
 * why the live count is far below the full cross product. bh_warm_variants.c
 * applies exactly the same predicates the engine applies, so the warm list can
 * never miss a variant the saver would select for a shipped preset. The test
 * tests/test_bh_warm_variants.c proves the coverage preset by preset.
 */
#ifndef BH_WARM_VARIANTS_H
#define BH_WARM_VARIANTS_H
#include <stddef.h>

#include "blackhole_scenes.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One distinct fragment-source specialization. `defines` is appended after the
 * #version line, in the same order and spelling the engine uses, so a warm
 * build and a live build hash to the same cache key. */
typedef struct {
    int scene;              /* BH_SC_* */
    int light;              /* BH_LIGHT */
    int kerr;               /* BH_KERR */
    int ambient_volumes;    /* BH_AMBIENT_VOLUMES */
    int tidal;              /* BH_TIDAL */
    int tde_solid;          /* BH_TDE_SOLID */
    int lite;               /* BH_LITE */
    int disk_streaks;       /* BH_DISK_STREAKS */
    int infall_sprite;      /* BH_INFALL_SPRITE */
    int infall_camera;      /* BH_INFALL_CAMERA */
} BhShaderVariant;

/* Status of one warm pass. */
typedef struct {
    int built;              /* programs compiled (cache miss) */
    int cached;             /* programs already in the program cache */
    int failed;             /* compile or link errors */
} BhWarmStats;

/* The predicates the engine uses to pick a variant. Exposed so the tests can
 * recompute a variant straight from the option values a preset sets, instead
 * of trusting the enumeration. */
typedef struct {
    int scene, light;
} BhVariantPredicates;

/* Does a multi-hole scene (binary, merger, three-body) use the light mode? */
int bh_variant_multi_light(int scene, int light);
/* Can a TDE scene use solid bodies (quality != low and not the lite class)? */
int bh_variant_tde_solid(int scene, int lite, int quality_low);
/* The warm candidates: one variant per possible engine selection. */
const BhShaderVariant *bh_warm_variants(size_t *count);
/* Build the define block for one variant into buf (NUL-terminated). Returns the
 * number of characters written, or -1 when buf is too small. */
int bh_variant_defines(const BhShaderVariant *v, char *buf, size_t cap);
/* Find the variant the engine would select for these independent booleans.
 * Returns the index into bh_warm_variants() or -1 if not found. */
int bh_warm_variant_index(int scene, int light, int kerr, int ambient_volumes,
                          int tidal, int tde_solid, int lite, int disk_streaks,
                          int infall_sprite, int infall_camera);

#ifdef __cplusplus
}
#endif

#endif
