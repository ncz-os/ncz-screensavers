/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_randomize.h - the "Randomize everything" re-roll of blackhole_gles3.
 *
 * The option `randomize` (off | look | everything) re-rolls the look on every
 * screensaver start. `look` re-rolls the palette and the look/tuning options
 * inside the safe envelope (docs/BLACKHOLE-RANDOMIZE.md); `everything` also
 * picks the scene type at random from the presets this GPU class may run,
 * inside the COMPOSITION envelope: by default only presets that keep the
 * single, centred singularity are picked (see BhRandomPreset.scene and
 * bh_randomize_roll_ex). Presets that change the composition (scene=binary /
 * galaxy-zoom / merger / three-body / tidal-disruption) roll only when the
 * caller opts in (NCZ_BLACKHOLE_RANDOMIZE_SCENES=1).
 *
 * The roll itself (bh_randomize_roll) is pure: no file I/O, no GL, no globals,
 * so the unit test can drive thousands of seeded rolls. The preset catalogue
 * (bh_randomize_catalogue) is the only part that touches the filesystem.
 */
#ifndef BLACKHOLE_RANDOMIZE_H
#define BLACKHOLE_RANDOMIZE_H
#include <stddef.h>
#include <stdint.h>
#include "ncz_preset_id.h"

/* Randomize modes, matching the `randomize` option choices. */
enum { BH_RAND_OFF = 0, BH_RAND_LOOK = 1, BH_RAND_EVERYTHING = 2 };

/* A preset the launcher may run, with its declared minimum GPU class and the
 * composition it declares. `scene` is the preset's [blackhole] scene= value
 * ("single" when unset): presets with a non-single scene change the
 * composition (multi-hole, galaxy zoom, ...) and are excluded from the
 * randomize roll unless the caller opts into scene presets. */
typedef struct {
    char id[NCZ_PRESET_ID_MAX + 1];
    char min_class[8]; /* weak | mid | strong */
    char scene[24];    /* [blackhole] scene= value; "" or "single" = centred single hole */
} BhRandomPreset;

/* One rolled configuration, all values already inside the envelope.
 * `rolled` has the BH_RF_* bit of each option that was actually drawn; an
 * option named in pinned_csv keeps its bit clear, so the caller must not write
 * it. Strings point at the arrays below and stay valid. */
enum {
    BH_RF_EXPOSURE = 1u << 0,  BH_RF_DISK_BRIGHTNESS = 1u << 1,
    BH_RF_BLOOM = 1u << 2,     BH_RF_FRINGE = 1u << 3,
    BH_RF_BEAMING = 1u << 4,   BH_RF_STAR_DENSITY = 1u << 5,
    BH_RF_NEBULA = 1u << 6,    BH_RF_JET = 1u << 7,
    BH_RF_HOT_SECTOR = 1u << 8, BH_RF_TEMPERATURE = 1u << 9,
    BH_RF_ROTATION_SPEED = 1u << 10, BH_RF_PRECESSION = 1u << 11,
    BH_RF_DISK_OUTER = 1u << 12, BH_RF_JET_LENGTH = 1u << 13,
    BH_RF_SPIN = 1u << 14,     BH_RF_RIPPLES = 1u << 15,
    BH_RF_SPEED = 1u << 16,    BH_RF_PALETTE_TRANSITION = 1u << 17,
    BH_RF_PALETTE = 1u << 18,  BH_RF_PRESET = 1u << 19,
    BH_RF_JET_BEAMING = 1u << 20, BH_RF_JET_WIDTH = 1u << 21,
};

typedef struct {
    uint32_t seed;
    uint32_t rolled;       /* BH_RF_* bits of the options that were drawn */
    int mode;              /* BH_RAND_LOOK or BH_RAND_EVERYTHING */
    char preset[NCZ_PRESET_ID_MAX + 1]; /* chosen preset id, empty for mode==LOOK or pinned */
    char palette[24];      /* chosen palette name, empty when pinned */
    char mode_name[16];    /* "look" or "everything" */
    /* Look/tuning options (see docs/BLACKHOLE-RANDOMIZE.md for the ranges). */
    double exposure, disk_brightness, bloom, fringe, beaming;
    double star_density, nebula, jet, hot_sector, temperature;
    double rotation_speed, precession, disk_outer, jet_length, spin;
    double ripples, speed, palette_transition;
    double jet_beaming, jet_width;
    char style[16];        /* classic | enhanced */
} BhRandomRoll;

/* Roll one configuration from `seed`.
 *
 * gpu_class is "weak", "mid" or "strong" (the class of the GPU that will
 * render it). heavy_pool is nonzero when the user opted into the heavy pool
 * (launcher pool-gpu-class=all/strong): only then may a scene whose
 * min-gpu-class is above gpu_class be picked.
 *
 * mode must be BH_RAND_LOOK or BH_RAND_EVERYTHING. For BH_RAND_EVERYTHING the
 * preset catalogue must hold at least one allowed preset. `pinned_csv` is a
 * comma-separated list of option names the user (or the image default) set
 * explicitly: those are never drawn (precedence env/CLI > pinned stored >
 * rolled > engine default). May be NULL or empty. Returns 0 on success and -1
 * when mode is not a roll mode or no preset is allowed.
 *
 * bh_randomize_roll is the composition-envelope entry point: presets whose
 * scene= is anything other than "single"/unset are never picked (so the
 * singularity stays centred). bh_randomize_roll_ex takes allow_scene_presets
 * explicitly: nonzero opts into the composition-changing presets too. */
int bh_randomize_roll_ex(uint32_t seed, int mode, const char *gpu_class,
                         int heavy_pool, const BhRandomPreset *presets, size_t npresets,
                         const char *pinned_csv, int allow_scene_presets,
                         BhRandomRoll *out);
int bh_randomize_roll(uint32_t seed, int mode, const char *gpu_class,
                      int heavy_pool, const BhRandomPreset *presets, size_t npresets,
                      const char *pinned_csv, BhRandomRoll *out);

/* Nonzero when `name` is named in the comma-separated `csv` (NULL -> 0). */
int bh_randomize_pinned(const char *csv, const char *name);

/* Rank of a class name (weak=0, mid=1, strong=2); unknown -> weak. */
int bh_class_rank(const char *name);

/* Scan the preset directories for `group` ("blackhole") and fill up to `cap`
 * catalogue entries: the whole catalogue is sorted by id first, then the first
 * `cap` are returned. Returns the number written, or 0, or
 * BH_RANDOMIZE_CATALOGUE_FAIL when memory ran out. */
size_t bh_randomize_catalogue(const char *group, BhRandomPreset *out, size_t cap);

/* Every catalogue entry sorted by id (no truncation); caller frees *out.
 * Returns the count, 0 with *out NULL when there is none, or
 * BH_RANDOMIZE_CATALOGUE_FAIL (*out NULL) when memory ran out: a partial list
 * is never returned as a success. A preset id is decided by the first search
 * directory that carries it even when that copy opts out (randomize=off). */
#define BH_RANDOMIZE_CATALOGUE_FAIL ((size_t)-1)
size_t bh_randomize_catalogue_all(const char *group, BhRandomPreset **out);

/* Test hook: when non-NULL, replaces realloc for the catalogue's tables. */
extern void *(*bh_randomize_realloc_hook)(void *, size_t);

/* Named streams keep new population rolls independent of the existing look. */
double bh_randomize_infall(uint32_t seed, double *weight_scale, size_t classes);

#endif /* BLACKHOLE_RANDOMIZE_H */
