/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_randomize.c - see blackhole_randomize.h.
 *
 * The named-stream hashing is the same algorithm xst_core.c uses for
 * xshadertoy's iSeed (xst_hash_u32 / xst_fnv1a / xst_stream): each draw is
 * keyed by name, so adding a new rolled option never shifts the others and a
 * given seed reproduces exactly. The engine's existing `seed` option carries
 * the roll seed, so NCZ_BLACKHOLE_SEED / --seed reproduces the render too.
 */
#define _POSIX_C_SOURCE 200809L
#include "blackhole_randomize.h"
#ifdef NCZ_SDL
#include "ncz_platform_portable.h"
#endif

#include "ncz_preset_io.h"
#include "ncz_preset_id.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- hashing */

static uint32_t bh_hash_u32(uint32_t x) { /* lowbias32, as xst_core.c */
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
static uint32_t bh_fnv1a(const char *s) {
    uint32_t h = 2166136261u;
    for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h;
}
static uint32_t bh_stream(uint32_t seed, const char *key) {
    return bh_hash_u32(bh_hash_u32(seed * 0x9E3779B9u + 0x632BE5ABu) ^ bh_fnv1a(key));
}
static double bh_u01(uint32_t h) { return (double)(h >> 8) / 16777216.0; }
static double bh_rnd(uint32_t seed, const char *key, double lo, double hi) {
    return lo + (hi - lo) * bh_u01(bh_stream(seed, key));
}

double bh_randomize_infall(uint32_t seed, double *weight_scale, size_t classes) {
    for (size_t i = 0; i < classes; i++) {
        char key[40];
        snprintf(key, sizeof key, "infall-class-%zu", i);
        weight_scale[i] = bh_rnd(seed, key, .65, 1.40);
    }
    return bh_rnd(seed, "infall-density", .72, 1.);
}

int bh_class_rank(const char *name) {
    if (name && !strcmp(name, "strong")) return 2;
    if (name && !strcmp(name, "mid")) return 1;
    return 0; /* weak, empty or unknown */
}

int bh_randomize_pinned(const char *csv, const char *name) {
    if (!csv || !*csv || !name) return 0;
    size_t len = strlen(name);
    for (const char *p = csv; p && *p; ) {
        const char *c = strchr(p, ',');
        size_t l = c ? (size_t)(c - p) : strlen(p);
        if (l == len && !strncmp(p, name, len)) return 1;
        p = c ? c + 1 : NULL;
    }
    return 0;
}

static const char *const BH_PALETTES[13] = {
    "stylized", "kipthorne", "thermal", "singularity", "slingshot",
    "whitehole", "eht", "psychedelic", "synthwave", "cygnus", "ember", "frost", "lilac",
};

/* ---- the safe envelope -------------------------------------------------
 * Every range is inside the option's schema [min,max] AND inside the safety
 * envelope from docs/BLACKHOLE-RANDOMIZE.md and
 * docs/audit/blackhole-black-floor-evidence/ROOTCAUSE.md. Weak keeps bloom
 * off and star/nebula density low; the render scale stays the launcher's
 * weak default (0.5, not rolled here). Returns 0 when the option is not
 * part of the roll. */
static int look_range(const char *name, int cls, double *lo, double *hi) {
    /* cls: 0 weak, 1 mid, 2 strong. Values below the schema minimum are
     * impossible; the schema maxima are only reached on strong where the
     * audit found no floor. */
    if (!strcmp(name, "exposure"))          { *lo = 0.60; *hi = cls == 0 ? 1.40 : 1.60; return 1; }
    if (!strcmp(name, "disk-brightness"))   { *lo = 0.70; *hi = cls == 0 ? 1.40 : cls == 1 ? 1.50 : 1.60; return 1; }
    if (!strcmp(name, "bloom"))             { *lo = 0.00; *hi = cls == 0 ? 0.00 : cls == 1 ? 0.90 : 1.20; return 1; }
    if (!strcmp(name, "fringe"))            { *lo = 0.00; *hi = 0.35; return 1; }
    if (!strcmp(name, "beaming"))           { *lo = 0.50; *hi = 1.60; return 1; }
    if (!strcmp(name, "star-density"))      { *lo = cls == 0 ? 0.40 : 0.50; *hi = cls == 0 ? 1.00 : cls == 1 ? 1.40 : 1.80; return 1; }
    if (!strcmp(name, "nebula"))            { *lo = cls == 0 ? 0.00 : 0.20; *hi = cls == 0 ? 0.60 : cls == 1 ? 1.20 : 1.50; return 1; }
    /* The jet and its length were rolled up to 1.5 and 60: a bright beam with a long column across the
     * screen on one launch in three. */
    if (!strcmp(name, "jet"))               { *lo = 0.40; *hi = 1.00; return 1; }
    if (!strcmp(name, "hot-sector"))        { *lo = 0.05; *hi = 0.45; return 1; }
    if (!strcmp(name, "temperature"))       { *lo = 0.70; *hi = 1.30; return 1; }
    if (!strcmp(name, "rotation-speed"))    { *lo = 0.40; *hi = 1.60; return 1; }
    if (!strcmp(name, "precession"))        { *lo = 0.30; *hi = 1.80; return 1; }
    if (!strcmp(name, "disk-outer"))        { *lo = 8.00; *hi = 30.0; return 1; }
    if (!strcmp(name, "jet-length"))        { *lo = 10.0; *hi = 40.0; return 1; }
    if (!strcmp(name, "jet-beaming"))       { *lo = 0.20; *hi = 1.20; return 1; }
    if (!strcmp(name, "jet-width"))         { *lo = 0.60; *hi = 1.60; return 1; }
    if (!strcmp(name, "spin"))              { *lo = 0.00; *hi = 0.90; return 1; }
    if (!strcmp(name, "ripples"))           { *lo = 0.40; *hi = 1.50; return 1; }
    if (!strcmp(name, "speed"))             { *lo = 0.60; *hi = 1.60; return 1; }
    if (!strcmp(name, "palette-transition")){ *lo = 3.00; *hi = 15.0; return 1; }
    return 0;
}

static int cmp_preset_ptr(const void *a, const void *b) {
    return strcmp((*(const BhRandomPreset *const *)a)->id, (*(const BhRandomPreset *const *)b)->id);
}

int bh_randomize_roll_ex(uint32_t seed, int mode, const char *gpu_class, int heavy_pool,
                         const BhRandomPreset *presets, size_t npresets,
                         const char *pinned_csv, int allow_scene_presets,
                         BhRandomRoll *out) {
    if (!out || (mode != BH_RAND_LOOK && mode != BH_RAND_EVERYTHING)) return -1;
    memset(out, 0, sizeof *out);
    int cls = bh_class_rank(gpu_class);
    out->seed = seed;
    out->mode = mode;
    snprintf(out->mode_name, sizeof out->mode_name, "%s", mode == BH_RAND_EVERYTHING ? "everything" : "look");

    /* Read the rest of the roll. Each draw is its own named stream so the
     * order and the addition of options never change the others. An option
     * named in pinned_csv is left at 0 with its bit clear. */
#define ROLL(field, name, bit) do { \
        if (!bh_randomize_pinned(pinned_csv, name)) { \
            double lo, hi; \
            if (look_range(name, cls, &lo, &hi)) { out->field = bh_rnd(seed, name, lo, hi); out->rolled |= (bit); } \
        } \
    } while (0)
    ROLL(exposure, "exposure", BH_RF_EXPOSURE);
    ROLL(disk_brightness, "disk-brightness", BH_RF_DISK_BRIGHTNESS);
    ROLL(bloom, "bloom", BH_RF_BLOOM);
    ROLL(fringe, "fringe", BH_RF_FRINGE);
    ROLL(beaming, "beaming", BH_RF_BEAMING);
    ROLL(star_density, "star-density", BH_RF_STAR_DENSITY);
    ROLL(nebula, "nebula", BH_RF_NEBULA);
    ROLL(jet, "jet", BH_RF_JET);
    ROLL(hot_sector, "hot-sector", BH_RF_HOT_SECTOR);
    ROLL(temperature, "temperature", BH_RF_TEMPERATURE);
    ROLL(rotation_speed, "rotation-speed", BH_RF_ROTATION_SPEED);
    ROLL(precession, "precession", BH_RF_PRECESSION);
    ROLL(disk_outer, "disk-outer", BH_RF_DISK_OUTER);
    ROLL(jet_length, "jet-length", BH_RF_JET_LENGTH);
    ROLL(spin, "spin", BH_RF_SPIN);
    ROLL(ripples, "ripples", BH_RF_RIPPLES);
    ROLL(speed, "speed", BH_RF_SPEED);
    ROLL(palette_transition, "palette-transition", BH_RF_PALETTE_TRANSITION);
    ROLL(jet_beaming, "jet-beaming", BH_RF_JET_BEAMING);
    ROLL(jet_width, "jet-width", BH_RF_JET_WIDTH);
#undef ROLL

    /* Palette: any standard palette, unless pinned. */
    if (!bh_randomize_pinned(pinned_csv, "palette")) {
        snprintf(out->palette, sizeof out->palette, "%s", BH_PALETTES[bh_stream(seed, "palette") % 13u]);
        out->rolled |= BH_RF_PALETTE;
    }

    /* Style and camera path are deliberately NOT rolled: both move whole
     * bundles (enhanced features, per-scene camera) and are the preset's /
     * user's job. Documented in docs/BLACKHOLE-RANDOMIZE.md. */
    out->style[0] = 0;

    if (mode == BH_RAND_EVERYTHING && !bh_randomize_pinned(pinned_csv, "preset")) {
        /* The presets this class may run: min-gpu-class at or below the
         * current class, unless the heavy pool was opted into. The
         * composition envelope (2026-11-14): a preset whose scene= is not
         * "single"/"quasar"/unset (quasar is still one centred hole) changes the composition (multi-hole, galaxy zoom,
         * ...) and may park the singularity off-centre or out of frame, so
         * it is only eligible when the caller opted into scene presets. */
        size_t allowed_n = 0;
        int limit = heavy_pool ? 2 : cls;
        const BhRandomPreset **ok = npresets ? malloc(npresets * sizeof *ok) : NULL;
        if (!ok) return -1;
        for (size_t i = 0; i < npresets; i++) {
            if (!presets[i].id[0] || bh_class_rank(presets[i].min_class) > limit) continue;
            if (!allow_scene_presets && presets[i].scene[0] &&
                strcmp(presets[i].scene, "single") != 0 &&
                strcmp(presets[i].scene, "quasar") != 0) continue;
            ok[allowed_n++] = &presets[i];
        }
        if (allowed_n == 0) { free(ok); return -1; }
        /* Sort the eligible set by id so the seeded pick does not depend on
         * the order the caller listed (or the filesystem enumerated) them. */
        qsort(ok, allowed_n, sizeof *ok, cmp_preset_ptr);
        const BhRandomPreset *pick = ok[bh_stream(seed, "preset") % allowed_n];
        snprintf(out->preset, sizeof out->preset, "%s", pick->id);
        free(ok);
        out->rolled |= BH_RF_PRESET;
    }
    return 0;
}

int bh_randomize_roll(uint32_t seed, int mode, const char *gpu_class, int heavy_pool,
                      const BhRandomPreset *presets, size_t npresets,
                      const char *pinned_csv, BhRandomRoll *out) {
    /* Composition envelope enforced: scene presets never roll. */
    return bh_randomize_roll_ex(seed, mode, gpu_class, heavy_pool,
                                presets, npresets, pinned_csv, 0, out);
}

/* ---- preset catalogue (filesystem) ------------------------------------ */

/* Trim trailing whitespace (space, tab, CR, LF, VT, FF) in place. fgets keeps
 * the line terminator, so section headers and keys must be matched after it is
 * removed. The loop reads line[n-1] only while n>0 and stops at 0, so it never
 * indexes below the buffer; a line that fills the buffer without a terminator
 * is still NUL-terminated by fgets and trimmed safely. */
static void trim_trailing(char *line) {
    size_t n = strlen(line);
    while (n > 0) {
        char c = line[n-1];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\v' && c != '\f') break;
        line[--n] = '\0';
    }
}

/* One read of a preset conf for everything the roll's eligibility depends on:
 * [preset] min-gpu-class= (default weak), [blackhole] scene= (empty when
 * unset: the engine default "single", composition envelope) and [preset]
 * randomize=off (explicit palette presets such as ember and frost opt out, so
 * later palette presets need no C edit to stay out of the roll). Returns 0, or
 * -1 when the file cannot be opened or read: a preset whose metadata is
 * unknown is never admitted with defaults, the caller fails the catalogue. */
static int preset_read_meta(const char *path, char *min_class, size_t mc_sz,
                            char *scene, size_t sc_sz, int *randomize_off) {
    snprintf(min_class, mc_sz, "weak");
    scene[0] = 0;
    *randomize_off = 0;
    FILE *f = ncz_fopen(path, "r");
    if (!f) return -1;
    char line[600];
    int sect = 0; /* 1 = [preset], 2 = [blackhole] */
    int have_class = 0, have_scene = 0;
    while (fgets(line, sizeof line, f)) {
        trim_trailing(line);
        if (line[0] == '[') {
            sect = !strcmp(line, "[preset]") ? 1 : !strcmp(line, "[blackhole]") ? 2 : 0;
            continue;
        }
        if (sect == 1) {
            if (!have_class && !strncmp(line, "min-gpu-class=", 14)) {
                snprintf(min_class, mc_sz, "%s", line + 14);
                have_class = 1;
            } else if (!strcmp(line, "randomize=off")) {
                *randomize_off = 1;
            }
        } else if (sect == 2 && !have_scene && !strncmp(line, "scene=", 6)) {
            snprintf(scene, sc_sz, "%s", line + 6);
            have_scene = 1;
        }
    }
    int bad = ferror(f);
    fclose(f);
    return bad ? -1 : 0;
}

/* Same search order as ncz_harness_cfg.c's preset_dirs(). */
static int catalogue_dirs(const char *group, char dirs[4][512]) {
    int n = 0;
    const char *e = ncz_path_env("NCZ_PRESET_DIR"), *x = ncz_path_env("XDG_DATA_HOME"), *h = ncz_path_env("HOME");
    if (e && *e) snprintf(dirs[n++], 512, "%s", e);
    if (x && *x) snprintf(dirs[n++], 512, "%s/ncz-screensavers/presets/%s", x, group);
    else if (h && *h) snprintf(dirs[n++], 512, "%s/.local/share/ncz-screensavers/presets/%s", h, group);
#ifdef NCZ_SDL
    if (ncz_packaged_preset_dir(group, dirs[n], 512)) n++;
#else
    snprintf(dirs[n++], 512, "/usr/share/ncz-screensavers/presets/%s", group);
#endif
    snprintf(dirs[n++], 512, "assets/screensaver-chooser/options/presets/%s", group);
    return n;
}

static int cmp_preset(const void *a, const void *b) {
    return strcmp(((const BhRandomPreset *)a)->id, ((const BhRandomPreset *)b)->id);
}

/* Test hook: replaces realloc for the catalogue's tables (NULL = realloc). */
void *(*bh_randomize_realloc_hook)(void *, size_t) = NULL;
static void *cat_realloc(void *p, size_t n) {
    return bh_randomize_realloc_hook ? bh_randomize_realloc_hook(p, n) : realloc(p, n);
}

/* Whole catalogue, sorted by id; the caller frees *out. The first directory
 * that carries an id wins, so the result is the same whatever order the
 * filesystem enumerates the files in. That file decides the id even when it
 * opts out with randomize=off: a user override that opts out hides the shipped
 * preset of the same id, a lower-priority copy never takes its place.
 * Returns the number of entries, or BH_RANDOMIZE_CATALOGUE_FAIL (with *out
 * NULL and nothing leaked) when memory runs out, a preset directory that
 * exists cannot be opened or enumerated, or a preset file cannot be read: a
 * short list is never returned as if it were complete. A directory that does
 * not exist (ENOENT/ENOTDIR) is skipped. */
size_t bh_randomize_catalogue_all(const char *group, BhRandomPreset **out) {
    if (out) *out = NULL;
    if (!group || !out) return 0;
    char dirs[4][512];
    int n = catalogue_dirs(group, dirs);
    BhRandomPreset *all = NULL;
    char (*seen)[sizeof all->id] = NULL;
    size_t used = 0, cap = 0, nseen = 0, scap = 0;
    for (int i = 0; i < n; i++) {
        ncz_preset_dir d;
        int opened = ncz_preset_open(dirs[i], &d);
        if (opened > 0) continue; /* absent optional directory */
        if (opened < 0) goto oom; /* present but unreadable: not an empty list */
        int enum_failed = 0;
#ifdef NCZ_SDL
        for (char **e = d; *e; e++) {
#else
        struct dirent *e;
        for (;;) {
            errno = 0;
            e = readdir(d);
            if (!e) { enum_failed = errno != 0; break; }
#endif
            size_t l = strlen(ncz_preset_name(e));
            if (l < 6 || strcmp(ncz_preset_name(e) + l - 5, ".conf") != 0) continue;
            if (l - 5 > NCZ_PRESET_ID_MAX) continue;
            char id[NCZ_PRESET_ID_MAX + 1];
            memcpy(id, ncz_preset_name(e), l - 5); id[l - 5] = 0;
            int dup = 0;
            for (size_t k = 0; k < nseen; k++)
                if (!strcmp(seen[k], id)) { dup = 1; break; }
            if (dup) continue;
            if (nseen == scap) {
                size_t nc = scap ? scap * 2 : 128;
                char (*t)[sizeof all->id] = cat_realloc(seen, nc * sizeof *seen);
                if (!t) { ncz_preset_close(d); goto oom; }
                seen = t; scap = nc;
            }
            snprintf(seen[nseen++], sizeof seen[0], "%s", id);
            char path[1024];
            snprintf(path, sizeof path, "%s/%s", dirs[i], ncz_preset_name(e));
            /* Presets declaring randomize=off (explicit palette presets such
             * as ember and frost) stay out of the roll catalogue. Eligibility
             * is read in one pass; an unreadable file fails the catalogue. */
            char mclass[sizeof all->min_class], mscene[sizeof all->scene];
            int off = 0;
            if (preset_read_meta(path, mclass, sizeof mclass, mscene, sizeof mscene, &off) != 0) {
                ncz_preset_close(d);
                goto oom;
            }
            if (off) continue;
            if (used == cap) {
                size_t nc = cap ? cap * 2 : 128;
                BhRandomPreset *t = cat_realloc(all, nc * sizeof *all);
                if (!t) { ncz_preset_close(d); goto oom; }
                all = t; cap = nc;
            }
            memset(&all[used], 0, sizeof all[used]);
            snprintf(all[used].id, sizeof all[used].id, "%s", id);
            snprintf(all[used].min_class, sizeof all[used].min_class, "%s", mclass);
            snprintf(all[used].scene, sizeof all[used].scene, "%s", mscene);
            used++;
        }
        ncz_preset_close(d);
        if (enum_failed) goto oom;
    }
    free(seen);
    if (used) qsort(all, used, sizeof *all, cmp_preset);
    else { free(all); all = NULL; }
    *out = all;
    return used;
oom:
    free(seen);
    free(all);
    return BH_RANDOMIZE_CATALOGUE_FAIL;
}

/* Bounded form: the whole catalogue is collected and sorted first, then the
 * first `cap` entries by id are returned (never a directory-order prefix). */
size_t bh_randomize_catalogue(const char *group, BhRandomPreset *out, size_t cap) {
    if (!group || !out || cap == 0) return 0;
    BhRandomPreset *all = NULL;
    size_t n = bh_randomize_catalogue_all(group, &all);
    if (n == BH_RANDOMIZE_CATALOGUE_FAIL) return n;
    if (n > cap) n = cap;
    if (n) memcpy(out, all, n * sizeof *out);
    free(all);
    return n;
}
