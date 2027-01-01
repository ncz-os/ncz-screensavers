/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_sdl_warm.h -- the shader warm-up modes of the SDL harness, and the rule
 * for how a warm-up run ends.
 *
 * Why this exists
 * ---------------
 * On ANGLE/D3D11 the first compile of each distinct Black Hole program takes
 * minutes; the result is cached per user, GPU and driver (see bh_cache_path in
 * gles3_blackhole.c). Two warm-up modes exist:
 *
 *   --warm-cache        compile the program of this launch, then exit. This is
 *                       the long-standing behaviour and does not change.
 *   --warm-cache=all    compile every shipped scene variant, one scene after
 *                       another, so a fresh install does not pay a compile
 *                       inside its first screensaver start. Each variant is in
 *                       the cache before the next one starts.
 *
 * The variant table lives in bh_warm_variants.h next to the engine, and the
 * scene names are the --scene names, so a warm-up list reads like a scene list.
 * The parsing rule is here, so the harness, the tests and the docs agree on one
 * spelling: a list is scene names and commas, the tier words light and lite pick
 * the lite tier of variants, all names every scene, and an empty entry or a name
 * the saver does not ship is refused where it is read. The argument is walked
 * into locals and committed only when every entry is good, so a refused
 * argument leaves the caller's state as it found it.
 *
 * Everything here is inert unless the process was started with a warm-up
 * argument: a run that does not ask for a warm-up keeps its present behaviour.
 */
#ifndef NCZ_SDL_WARM_H
#define NCZ_SDL_WARM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "bh_warm_variants.h"
#include "blackhole_scenes.h"

#define NCZ_WARM_MAX_VARIANTS 64
/* Scene names one warm-up list may carry. */
#define NCZ_WARM_SCENE_NAMES_MAX BH_SC_COUNT
/* The scene names of the saver, in the order of the scene enum. The same
 * spelling --scene takes and the warm-up list accepts. */
static const char *const ncz_warm_scene_names[BH_SC_COUNT] = {
    "single", "binary", "merger", "tidal-disruption", "galaxy-zoom",
    "three-body", "quasar", "pulsar", "magnetar", "xray-binary",
    "precessing-jets", "colliding-winds", "supernova-remnant", "type-ia",
    "wormhole", "birth-collapse", "birth-neutron", "core-collapse", "grb", "grb-far"
};

/* The warm-up modes, read from the command line only. */
typedef enum {
    NCZ_WARM_OFF = 0,   /* a normal run: no warm-up behaviour at all */
    NCZ_WARM_ONE,       /* --warm-cache: this launch's program, then exit */
    NCZ_WARM_ALL        /* --warm-cache=all, or a scene list: many programs */
} NczWarmMode;

/* What one --warm-cache=<value> argument carried. The harness collects these
 * while it reads the command line, then builds the plan. */
#define NCZ_WARM_SCENES_MAX 384
typedef struct {
    bool seen;          /* a warm-up argument was read */
    bool light;         /* light tier requested (--warm-cache=light or ",light") */
    bool lite;          /* lite quality class requested (weak GPUs; ",lite") */
    char scenes[NCZ_WARM_SCENES_MAX]; /* the scene list string, without the tier words */
    /* The entries the argument carried, in order. scenes[] above holds them as
     * one comma-separated string for the plan builder and the log; scenes_ids[]
     * is the same list as shipped-scene ids, so a caller never has to parse the
     * string back. Every entry is a shipped scene name, never a tier word and
     * never empty. A name the argument repeats is kept once, in the order it
     * first appeared. */
    int scenes_ids[BH_SC_COUNT];
    size_t n_scenes;
} NczWarmArgs;

/* What one warm-up run was asked to compile. */
typedef struct {
    NczWarmMode mode;
    int light;          /* light tier requested */
    int lite;           /* lite quality class requested */
    int scenes[NCZ_WARM_SCENE_NAMES_MAX];
    size_t n_scenes;    /* 0 = every scene of the tier */
    size_t n;           /* the variants to compile, in table order */
    BhShaderVariant variant[NCZ_WARM_MAX_VARIANTS];
} NczWarmPlan;

/* Is this scene name one the saver ships? */
static inline bool ncz_warm_scene_name(const char *name, int *scene)
{
    for (int i = 0; i < BH_SC_COUNT; i++)
        if (!strcmp(ncz_warm_scene_names[i], name)) {
            if (scene) *scene = i;
            return true;
        }
    return false;
}

/* Does this variant belong to the requested tier and scene list?
 *
 * Asking for no tier selects every row of the table, lite rows included. With
 * either tier word ("light" or "lite", alone or together) the set is the lite
 * rows of the table -- the tier a weak GPU runs -- so --warm-cache=light,
 * --warm-cache=lite and --warm-cache=light,lite name the same set. */
static inline bool ncz_warm_variant_selected(const NczWarmPlan *plan,
                                             const BhShaderVariant *v)
{
    if ((plan->light || plan->lite) && !v->lite) return false;
    if (!plan->n_scenes) return true;
    for (size_t i = 0; i < plan->n_scenes; i++)
        if (plan->scenes[i] == v->scene) return true;
    return false;
}

/* Fill plan for a mode, a tier request, a lite-class request and an optional
 * comma-separated scene list. Returns 0 when the plan is good and -1 when a
 * name is unknown, the list does not fit, or nothing is left to compile. An
 * empty scene list selects every scene of the tier: every scene of the table
 * when no tier word is given, and every scene of the lite tier when either
 * tier word is given, alone or together. */
static inline int ncz_warm_plan_init(NczWarmPlan *plan, NczWarmMode mode, int light,
                                     int lite, const char *scenes)
{
    if (!plan) return -1;
    plan->mode = mode;
    plan->light = light ? 1 : 0;
    plan->lite = lite ? 1 : 0;
    plan->n_scenes = 0;
    plan->n = 0;
    if (mode != NCZ_WARM_ALL) return 0;
    /* The command line hands the list over as one string; ncz_sdl_warm_arg has
     * already refused every malformed entry, so this parse only has to accept
     * the names it is given. An empty entry is still refused here, because the
     * plan builder is also called directly (tests and any other caller), and an
     * unknown name is a mistake the caller must hear about, never a silent fall
     * back to every scene. strtok skips empty entries, so find them first: a
     * leading, trailing or doubled comma. */
    if (scenes && *scenes) {
        char buf[256];
        size_t len = strlen(scenes);
        if (!len || len >= sizeof buf) return -1;
        if (scenes[0] == ',' || scenes[len - 1] == ',' || strstr(scenes, ",,")) return -1;
        memcpy(buf, scenes, len + 1);
        for (char *part = strtok(buf, ","); part; part = strtok(NULL, ",")) {
            int scene;
            if (!*part || !ncz_warm_scene_name(part, &scene)) return -1;
            bool seen = false;
            for (size_t i = 0; i < plan->n_scenes; i++)
                if (plan->scenes[i] == scene) seen = true;
            if (seen) continue;
            if (plan->n_scenes >= NCZ_WARM_SCENE_NAMES_MAX) return -1;
            plan->scenes[plan->n_scenes++] = scene;
        }
        if (!plan->n_scenes) return -1;
    }
    size_t total = 0;
    const BhShaderVariant *table = bh_warm_variants(&total);
    for (size_t i = 0; i < total; i++) {
        if (!ncz_warm_variant_selected(plan, &table[i])) continue;
        if (plan->n >= NCZ_WARM_MAX_VARIANTS) return -1;
        plan->variant[plan->n++] = table[i];
    }
    return plan->n ? 0 : -1;
}

/* The scene name of a variant, for the per-variant log line. */
static inline const char *ncz_warm_variant_scene(const BhShaderVariant *v)
{
    return v->scene >= 0 && v->scene < BH_SC_COUNT
               ? ncz_warm_scene_names[v->scene]
               : ncz_warm_scene_names[0];
}

/* Parse one argument into warm-up arguments. Returns 1 when the argument is a
 * warm-up argument (the caller consumes it), 0 for any other argument, and -1
 * when it is malformed or given twice.
 *
 *   --warm-cache         NCZ_WARM_ONE: this launch's program only, unchanged.
 *   --warm-cache=all     NCZ_WARM_ALL: every scene of the current tier.
 *   --warm-cache=light   NCZ_WARM_ALL: the lite-tier scenes only.
 *   --warm-cache=lite    NCZ_WARM_ALL: the same lite-tier scenes only.
 *   --warm-cache=<list>  NCZ_WARM_ALL for the listed scenes, for example
 *                        --warm-cache=single,tidal-disruption,light
 *
 * An empty entry (a leading, trailing or doubled comma) is malformed, never
 * silently skipped. A list that does not fit is malformed too.
 */
static inline int ncz_sdl_warm_arg(NczWarmArgs *args, NczWarmMode *mode, const char *arg)
{
    if (!args || !mode || !arg) return 0;
    if (!strcmp(arg, "--warm-cache")) {
        if (args->seen) return -1;
        args->seen = true;
        *mode = NCZ_WARM_ONE;
        return 1;
    }
    if (strncmp(arg, "--warm-cache=", 13)) return 0;
    const char *value = arg + 13;
    if (!value[0] || args->seen) return -1;
    /* A list entry may carry a tier word inline: "single,light" or "single,lite".
     * Those words pick the variant set; "all" names every scene, so it adds no
     * constraint; every other entry is a scene name.
     *
     * The argument is walked into locals first and committed only when every
     * entry is good, so a refused argument leaves the caller's state exactly as
     * it found it: no half-written list, no tier word from the refused half. */
    bool light = false, lite = false;
    char scenes[NCZ_WARM_SCENES_MAX];
    int scenes_ids[BH_SC_COUNT];
    size_t n_scenes = 0, list_len = 0;
    scenes[0] = 0;
    /* One walk over the argument, one bound on the buffer it fills. list_len is
     * the length of the string scenes holds and never reaches its capacity:
     * every entry below checks that the comma it needs, the entry itself and the
     * terminator all fit before it writes anything, so list_len stays below
     * NCZ_WARM_SCENES_MAX and neither the writes nor the size_t differences in
     * the arithmetic below can leave the buffer or underflow. */
    for (const char *p = value;; ) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len == sizeof("light") - 1 && !strncmp(p, "light", len)) light = true;
        else if (len == sizeof("lite") - 1 && !strncmp(p, "lite", len)) lite = true;
        else if (len == sizeof("all") - 1 && !strncmp(p, "all", len)) { /* every scene */ }
        else {
            /* An empty entry is malformed: the list is a sequence of scene
             * names, and a leading, trailing or doubled comma is a mistake the
             * caller must hear about, never a silently dropped entry. */
            if (!len) return -1;
            size_t need_comma = list_len ? 1 : 0;
            size_t avail = sizeof scenes - list_len;
            if (avail <= need_comma || len > avail - need_comma - 1) return -1;
            if (list_len) scenes[list_len++] = ',';
            memcpy(scenes + list_len, p, len);
            list_len += len;
            scenes[list_len] = 0;
            /* Record the entry the same walk read. It is validated here and
             * not left to a later parse of the string: a name the saver does
             * not ship is refused, and a repeated name is counted once, which
             * is what the plan builder would have done anyway. The entry is
             * the len characters this iteration read, not the rest of the
             * argument, so the comparison stops at the comma. */
            char name[64];
            if (len >= sizeof name) return -1;
            memcpy(name, p, len);
            name[len] = 0;
            int found;
            if (!ncz_warm_scene_name(name, &found)) return -1;
            bool known = false;
            for (size_t i = 0; i < n_scenes; i++)
                if (scenes_ids[i] == found) known = true;
            if (!known) {
                if (n_scenes >= BH_SC_COUNT) return -1;
                scenes_ids[n_scenes++] = found;
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    /* Every entry is good: commit. */
    args->seen = true;
    *mode = NCZ_WARM_ALL;
    args->light = light;
    args->lite = lite;
    memcpy(args->scenes, scenes, list_len + 1);
    args->n_scenes = n_scenes;
    for (size_t i = 0; i < n_scenes; i++) args->scenes_ids[i] = scenes_ids[i];
    return 1;
}

/* The line a warm-up run ends with. The engine prints its own [diag] lines for
 * each program; this is the summary the operator reads (and
 * tests/test_blackhole_program_cache.py checks). */
static inline void ncz_warm_report(int built, int cached, int failed)
{
    fprintf(stderr, "[diag] blackhole warm cache: %d built, %d cached, %d failed\n",
            built, cached, failed);
}

#endif /* NCZ_SDL_WARM_H */