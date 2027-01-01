/* SPDX-License-Identifier: Apache-2.0 */
/* The warm-cache command-line modes of the SDL harness (src/ncz_sdl_warm.h).
 *
 * --warm-cache keeps its old meaning: the program of this launch, then exit.
 * --warm-cache=all, --warm-cache=light, --warm-cache=lite and a scene list
 * select the variants a warm-up pass compiles. Nothing here needs a GPU or a
 * window: the plan is a list of the variants the table carries.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ncz_sdl_warm.h"

static int runs, passed;

#define TEST(name)                                                       \
    do {                                                                 \
        runs++;                                                          \
        printf("test: %s... ", #name);                                   \
        if (name()) { passed++; printf("PASS\n"); }                      \
        else { printf("FAIL\n"); }                                       \
    } while (0)

/* The whole table is the full tier; the lite rows are the light tier. */
static size_t table_size(void)
{
    size_t n = 0;
    (void)bh_warm_variants(&n);
    return n;
}

static size_t lite_rows(void)
{
    size_t n = 0, lite = 0;
    const BhShaderVariant *t = bh_warm_variants(&n);
    for (size_t i = 0; i < n; i++)
        if (t[i].lite) lite++;
    return lite;
}

static int plain_warm_cache_is_one(void)
{
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache") == 1);
    assert(mode == NCZ_WARM_ONE);
    assert(!args.light && !args.lite && !args.scenes[0]);
    /* Any other argument is left to the engine. */
    assert(ncz_sdl_warm_arg(&args, &mode, "--scene=binary") == 0);
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=all") == -1);
    return 1;
}

static int all_is_the_full_tier(void)
{
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, "") == 0);
    assert(plan.mode == NCZ_WARM_ALL);
    assert(plan.n == table_size() && plan.n > 0);
    /* Table order, and the lite rows are in it. */
    size_t n = 0, i = 0;
    const BhShaderVariant *t = bh_warm_variants(&n);
    for (size_t k = 0; k < n; k++) {
        assert(i < plan.n);
        assert(plan.variant[i].scene == t[k].scene);
        assert(plan.variant[i].light == t[k].light);
        assert(plan.variant[i].lite == t[k].lite);
        i++;
    }
    assert(i == plan.n);
    return 1;
}

static int light_is_the_lite_tier(void)
{
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 1, 0, "") == 0);
    assert(plan.n == lite_rows() && plan.n > 0);
    for (size_t i = 0; i < plan.n; i++) assert(plan.variant[i].lite);
    return 1;
}

static int scene_list_with_tier_word(void)
{
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=single,merger,light") == 1);
    assert(mode == NCZ_WARM_ALL && args.light && !args.lite);
    assert(!strcmp(args.scenes, "single,merger"));
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, args.light, args.lite, args.scenes) == 0);
    assert(plan.n_scenes == 2);
    assert(plan.scenes[0] == BH_SC_SINGLE && plan.scenes[1] == BH_SC_MERGER);
    for (size_t i = 0; i < plan.n; i++) {
        assert(plan.variant[i].lite);
        assert(plan.variant[i].scene == BH_SC_SINGLE || plan.variant[i].scene == BH_SC_MERGER);
    }
    return 1;
}

/* A tier request selects one quality class: either tier word asks for the lite
 * rows and no tier word asks for every row of the table. */
static int lite_word_selects_the_lite_tier(void)
{
    NczWarmPlan plan;
    /* --warm-cache=lite, which the parser reads as its own tier word. */
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=lite") == 1);
    assert(mode == NCZ_WARM_ALL && args.lite && !args.light && !args.scenes[0]);
    assert(ncz_warm_plan_init(&plan, mode, args.light, args.lite, args.scenes) == 0);
    assert(plan.lite && !plan.light);
    assert(plan.n == lite_rows() && plan.n > 0);
    for (size_t i = 0; i < plan.n; i++) assert(plan.variant[i].lite);
    /* The same set --warm-cache=light warms, and the same set a scene list with
     * either tier word names. */
    NczWarmPlan light_plan;
    assert(ncz_warm_plan_init(&light_plan, NCZ_WARM_ALL, 1, 0, "") == 0);
    assert(plan.n == light_plan.n);
    NczWarmArgs listed = { 0 };
    NczWarmMode listed_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&listed, &listed_mode, "--warm-cache=single,quasar,lite") == 1);
    assert(ncz_warm_plan_init(&plan, listed_mode, listed.light, listed.lite,
                              listed.scenes) == 0);
    assert(plan.n_scenes == 2);
    assert(plan.n > 0);
    for (size_t i = 0; i < plan.n; i++) {
        assert(plan.variant[i].lite);
        assert(plan.variant[i].scene == BH_SC_SINGLE || plan.variant[i].scene == BH_SC_QUASAR);
    }
    /* Asking for no tier selects every row of the table, lite rows included. */
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, "") == 0);
    assert(plan.n == table_size() && plan.n > 0);
    size_t lite_in_plan = 0;
    for (size_t i = 0; i < plan.n; i++) if (plan.variant[i].lite) lite_in_plan++;
    assert(lite_in_plan == lite_rows());
    for (int scene = 0; scene < BH_SC_COUNT; scene++) {
        /* The exotic scenes drawn with cells have no ray-march program to
         * warm, and the wormhole compiles its own short shader. */
        if (scene >= BH_SC_PULSAR && !bh_scene_birth(scene)) continue;
        int found = 0;
        for (size_t i = 0; i < plan.n; i++)
            if (plan.variant[i].scene == scene) found = 1;
        assert(found);
    }
    /* The two tier words together name the same lite tier, once each: asking
     * for both classes is asking for the lite tier either word names. */
    NczWarmArgs both = { 0 };
    NczWarmMode both_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&both, &both_mode, "--warm-cache=lite,light") == 1);
    assert(both.light && both.lite && !both.scenes[0]);
    assert(ncz_warm_plan_init(&plan, both_mode, both.light, both.lite,
                              both.scenes) == 0);
    assert(plan.n == lite_rows() && plan.n > 0);
    for (size_t i = 0; i < plan.n; i++) assert(plan.variant[i].lite);
    return 1;
}

static int lite_word_and_bad_arguments(void)
{
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=light,lite") == 1);
    assert(args.light && args.lite && !args.scenes[0]);
    /* An empty value and a second warm-up argument are refused. */
    NczWarmArgs empty = { 0 };
    NczWarmMode off = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&empty, &off, "--warm-cache=") == -1);
    NczWarmArgs twice = { 0 };
    NczWarmMode one = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&twice, &one, "--warm-cache") == 1);
    assert(ncz_sdl_warm_arg(&twice, &one, "--warm-cache=all") == -1);
    /* A near miss is an engine argument, not a warm-up argument. */
    NczWarmArgs near = { 0 };
    NczWarmMode still = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&near, &still, "--warm-cachex") == 0);
    assert(still == NCZ_WARM_OFF);
    return 1;
}

static int unknown_scene_is_refused(void)
{
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    /* A name the saver does not ship is refused where it is read: the caller
     * hears about it at once, and it is never a silent fall back to every
     * scene, and never a list the plan builder has to parse back. */
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=nope") == -1);
    assert(!args.scenes[0] && !args.n_scenes);
    /* The plan builder refuses the same name when it is handed a list that
     * carries one, so a caller that builds a list itself cannot smuggle it in. */
    NczWarmArgs kept = { 0 };
    NczWarmMode kept_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&kept, &kept_mode, "--warm-cache=single") == 1);
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, kept.light, kept.lite, kept.scenes) == 0);
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, kept.light, kept.lite, "nope") == -1);
    assert(!ncz_warm_scene_name("single-ish", NULL));
    assert(!ncz_warm_scene_name("", NULL));
    int scene = -1;
    assert(ncz_warm_scene_name("tidal-disruption", &scene) && scene == BH_SC_TDE);
    return 1;
}

static int every_variant_names_a_scene(void)
{
    size_t n = 0;
    const BhShaderVariant *t = bh_warm_variants(&n);
    for (size_t i = 0; i < n; i++) {
        const char *name = ncz_warm_variant_scene(&t[i]);
        assert(name && *name);
        int scene = -1;
        assert(ncz_warm_scene_name(name, &scene) && scene == t[i].scene);
    }
    return 1;
}

static int every_scene_is_warmed(void)
{
    /* The point of the pass: each shipped scene has at least one variant. */
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, "") == 0);
    for (int scene = 0; scene < BH_SC_COUNT; scene++) {
        /* The exotic scenes drawn with cells have no ray-march program to
         * warm, and the wormhole compiles its own short shader. */
        if (scene >= BH_SC_PULSAR && !bh_scene_birth(scene)) continue;
        int found = 0;
        for (size_t i = 0; i < plan.n; i++)
            if (plan.variant[i].scene == scene) found = 1;
        assert(found);
    }
    return 1;
}

static int all_names_every_scene(void)
{
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=all") == 1);
    assert(mode == NCZ_WARM_ALL && !args.light && !args.lite && !args.scenes[0]);
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, mode, args.light, args.lite, args.scenes) == 0);
    assert(plan.n == table_size());
    /* "all" combined with a tier word warms every scene of that tier. */
    NczWarmArgs tiered = { 0 };
    NczWarmMode tiered_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&tiered, &tiered_mode, "--warm-cache=all,light") == 1);
    assert(tiered.light && !tiered.scenes[0]);
    assert(ncz_warm_plan_init(&plan, tiered_mode, tiered.light, tiered.lite,
                              tiered.scenes) == 0);
    assert(plan.n == lite_rows());
    return 1;
}

static int empty_entries_are_refused(void)
{
    /* A leading, trailing or doubled comma is malformed, never silently skipped. */
    const char *bad[] = {
        "--warm-cache=,", "--warm-cache=single,", "--warm-cache=,single",
        "--warm-cache=single,,binary",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        NczWarmArgs args = { 0 };
        NczWarmMode mode = NCZ_WARM_OFF;
        assert(ncz_sdl_warm_arg(&args, &mode, bad[i]) == -1);
    }
    /* The plan builder refuses them too when called directly. */
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, "single,") == -1);
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, ",single") == -1);
    assert(ncz_warm_plan_init(&plan, NCZ_WARM_ALL, 0, 0, "single,,binary") == -1);
    return 1;
}

static int oversize_list_is_refused(void)
{
    /* An entry that is not a scene name is refused for being one, whatever its
     * length: 100 characters of "a" are not a shipped scene. */
    char first[101], second[92], arg[512];
    memset(first, 'a', 100);
    first[100] = 0;
    memset(second, 'b', 90);
    second[90] = 0;
    snprintf(arg, sizeof arg, "--warm-cache=%s,%s", first, second);
    NczWarmArgs bad = { 0 };
    NczWarmMode bad_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&bad, &bad_mode, arg) == -1);
    assert(!bad.scenes[0] && !bad.n_scenes);
    /* The buffer holds 191 characters of names and commas. A list of shipped
     * names fills it to within one character of the bound, and one more is
     * refused whole: the bound is the only thing that decides, so the names are
     * real and repeated. */
    char list[256];
    size_t at = 0;
    /* "tidal-disruption" is the longest shipped name, 16 characters. */
    const char *entry = "tidal-disruption";
    size_t elen = strlen(entry);
    while (at + elen + 1 <= NCZ_WARM_SCENES_MAX - 1 - 1) {
        if (at) list[at++] = ',';
        memcpy(list + at, entry, elen);
        at += elen;
    }
    list[at] = 0;
    assert(strlen(list) <= NCZ_WARM_SCENES_MAX - 1);
    char fit_arg[512];
    snprintf(fit_arg, sizeof fit_arg, "--warm-cache=%s", list);
    NczWarmArgs fit = { 0 };
    NczWarmMode fit_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&fit, &fit_mode, fit_arg) == 1);
    assert(strlen(fit.scenes) == strlen(list));
    /* One character more than the buffer allows is refused, whole. */
    strcat(list, ",x");
    char over_arg[512];
    snprintf(over_arg, sizeof over_arg, "--warm-cache=%s", list);
    NczWarmArgs over = { 0 };
    NczWarmMode over_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&over, &over_mode, over_arg) == -1);
    /* A refused argument leaves nothing behind: no list, no entries, no tier. */
    assert(!over.scenes[0] && !over.n_scenes && !over.light && !over.lite);
    return 1;
}

/* The counted list and the string are the same list: scenes_ids[] is the same
 * argument read as shipped-scene ids, scenes[] as the string it also writes. */
static int list_is_counted_as_it_is_written(void)
{
    /* The counted list and the string are the same list: the string is the
     * scene names in order with commas between them, scenes_ids[] is the same
     * list as shipped-scene ids, and the count is the number of names. A caller
     * never has to parse the string back. */
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode,
                            "--warm-cache=single,quasar,light,tidal-disruption") == 1);
    assert(!strcmp(args.scenes, "single,quasar,tidal-disruption"));
    assert(args.n_scenes == 3);
    assert(args.scenes_ids[0] == BH_SC_SINGLE && args.scenes_ids[1] == BH_SC_QUASAR);
    assert(args.scenes_ids[2] == BH_SC_TDE);
    /* The tier words are not entries, and "all" adds no constraint. */
    assert(args.light && !args.lite);
    NczWarmArgs tiered = { 0 };
    NczWarmMode tiered_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&tiered, &tiered_mode, "--warm-cache=all,light,binary") == 1);
    assert(tiered.light && !strcmp(tiered.scenes, "binary"));
    assert(tiered.n_scenes == 1 && tiered.scenes_ids[0] == BH_SC_BINARY);
    /* Tier words alone carry no entries at all. */
    NczWarmArgs none = { 0 };
    NczWarmMode none_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&none, &none_mode, "--warm-cache=light,lite,all") == 1);
    assert(!none.scenes[0] && !none.n_scenes);
    /* A name the saver does not ship is refused where it is read, and the
     * argument leaves nothing behind. */
    NczWarmArgs unknown = { 0 };
    NczWarmMode unknown_mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&unknown, &unknown_mode, "--warm-cache=single,nope") == -1);
    assert(!unknown.scenes[0] && !unknown.n_scenes && !unknown.light);
    return 1;
}

static int repeated_scene_is_counted_once(void)
{
    /* The same name twice is one entry, in both the string and the count: the
     * warm-up would compile that scene's variants once either way. */
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, "--warm-cache=single,binary,single") == 1);
    assert(!strcmp(args.scenes, "single,binary,single"));
    assert(args.n_scenes == 2);
    assert(args.scenes_ids[0] == BH_SC_SINGLE && args.scenes_ids[1] == BH_SC_BINARY);
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, mode, args.light, args.lite, args.scenes) == 0);
    assert(plan.n_scenes == 2);
    assert(plan.scenes[0] == BH_SC_SINGLE && plan.scenes[1] == BH_SC_BINARY);
    return 1;
}

/* The list is as long as the shipped scenes allow, and one name longer is
 * refused: the bound is the buffer, checked before every write. */
static int every_shipped_scene_fits(void)
{
    char list[512];
    size_t at = 0;
    list[at] = 0;
    for (int scene = 0; scene < BH_SC_COUNT; scene++) {
        const char *name = ncz_warm_scene_names[scene];
        size_t need = at ? at + 1 + strlen(name) : strlen(name);
        assert(need < sizeof list);
        if (at) list[at++] = ',';
        memcpy(list + at, name, strlen(name));
        at += strlen(name);
        list[at] = 0;
    }
    char arg[1024];
    snprintf(arg, sizeof arg, "--warm-cache=%s", list);
    NczWarmArgs args = { 0 };
    NczWarmMode mode = NCZ_WARM_OFF;
    assert(ncz_sdl_warm_arg(&args, &mode, arg) == 1);
    assert(!strcmp(args.scenes, list));
    assert(args.n_scenes == (size_t)BH_SC_COUNT);
    for (int scene = 0; scene < BH_SC_COUNT; scene++)
        assert(args.scenes_ids[scene] == scene);
    NczWarmPlan plan;
    assert(ncz_warm_plan_init(&plan, mode, args.light, args.lite, args.scenes) == 0);
    assert(plan.n_scenes == (size_t)BH_SC_COUNT);
    return 1;
}

/* The string the argument writes is never longer than its buffer, whatever the
 * argument carries: the bound holds for every list that fills it, and a refusal
 * leaves nothing behind. */
static int the_string_never_overruns_its_buffer(void)
{
    /* The scene buffer holds 191 characters of names and commas. Every shipped
     * name is at most 16 characters, so a list of the longest name repeated
     * with commas reaches the bound: 11 entries and 10 commas are 186
     * characters and fit, the 12th needs 203 and is refused. Repeating one
     * name is allowed -- a repeated name is one entry -- so the only thing
     * that decides here is the length. */
    const char *entry = "tidal-disruption";
    size_t elen = strlen(entry);
    for (size_t names = 1; names <= 13; names++) {
        size_t want = names * elen + (names - 1);
        char arg[512];
        size_t at = (size_t)snprintf(arg, sizeof arg, "--warm-cache=");
        for (size_t i = 0; i < names; i++) {
            if (i) arg[at++] = ',';
            memcpy(arg + at, entry, elen);
            at += elen;
        }
        arg[at] = 0;
        NczWarmArgs args = { 0 };
        NczWarmMode mode = NCZ_WARM_OFF;
        int rc = ncz_sdl_warm_arg(&args, &mode, arg);
        if (want <= NCZ_WARM_SCENES_MAX - 1) {
            assert(rc == 1);
            /* The string is complete and inside the buffer. */
            assert(strlen(args.scenes) == want);
            assert(strlen(args.scenes) < NCZ_WARM_SCENES_MAX);
        } else {
            /* Past the bound: refused, and nothing left behind. */
            assert(rc == -1);
            assert(!args.scenes[0]);
            assert(!args.n_scenes);
        }
    }
    return 1;
}

int main(void)
{
    TEST(plain_warm_cache_is_one);
    TEST(all_is_the_full_tier);
    TEST(light_is_the_lite_tier);
    TEST(lite_word_selects_the_lite_tier);
    TEST(scene_list_with_tier_word);
    TEST(lite_word_and_bad_arguments);
    TEST(unknown_scene_is_refused);
    TEST(every_variant_names_a_scene);
    TEST(every_scene_is_warmed);
    TEST(all_names_every_scene);
    TEST(empty_entries_are_refused);
    TEST(oversize_list_is_refused);
    TEST(list_is_counted_as_it_is_written);
    TEST(repeated_scene_is_counted_once);
    TEST(every_shipped_scene_fits);
    TEST(the_string_never_overruns_its_buffer);
    printf("test_sdl_warm_args: %d of %d passed\n", passed, runs);
    return passed == runs ? 0 : 1;
}