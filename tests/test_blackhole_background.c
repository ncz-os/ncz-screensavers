/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_background.c - the seeded-sky / debris / quasar option surface.
 *
 * Pure C, no GL. Pins the option rows added for:
 *   - item 6  seeded starfield (--starfield, --background-seed)
 *   - item 7  randomized interstellar background + far galaxies
 *             (--background-detail, --galaxies, --nebulae, --nebula-kinds)
 *   - item 2  debris-rich accretion ring (--debris*, --debris-kinds, ...)
 *   - item 3  the first-class `quasar` scene id.
 * It also pins the pure background-seed contract (same seed -> same sky,
 * different seeds -> different skies, explicit seed wins) that the shader's
 * u_sky_seed uniform is derived from.
 *
 * The pixel-level determinism (a measured pairwise image difference between
 * two seeds' skies) requires rendered contact sheets, not
 * a unit test; here we pin the seed derivation that makes it possible.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ncz_options.h"
#include "blackhole_opts.h"
#include "blackhole_randomize.h"
#include "blackhole_scenes.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static const ncz_opt_def *find_opt(const char *name) {
    for (size_t i = 0; i < BH_NOPTS; i++)
        if (!strcmp(BH_OPTS[i].name, name)) return &BH_OPTS[i];
    return NULL;
}

static void want_float(const char *name, const char *def, double lo, double hi) {
    const ncz_opt_def *o = find_opt(name);
    CHECK(o != NULL, "%s row missing", name);
    if (!o) return;
    CHECK(o->type == NCZ_OPT_FLOAT, "%s type %d", name, o->type);
    CHECK(!strcmp(o->def, def), "%s def '%s' != '%s'", name, o->def, def);
    CHECK(o->min == lo && o->max == hi, "%s range %g..%g != %g..%g", name, o->min, o->max, lo, hi);
    CHECK(!strcmp(o->group, "Look"), "%s group %s", name, o->group);
}

static void want_int(const char *name, const char *def, double lo, double hi) {
    const ncz_opt_def *o = find_opt(name);
    CHECK(o != NULL, "%s row missing", name);
    if (!o) return;
    CHECK(o->type == NCZ_OPT_INT, "%s type %d", name, o->type);
    CHECK(!strcmp(o->def, def), "%s def '%s' != '%s'", name, o->def, def);
    CHECK(o->min == lo && o->max == hi, "%s range %g..%g != %g..%g", name, o->min, o->max, lo, hi);
    CHECK(!strcmp(o->group, "Look"), "%s group %s", name, o->group);
}

static void want_enum(const char *name, const char *def, const char *choices) {
    const ncz_opt_def *o = find_opt(name);
    CHECK(o != NULL, "%s row missing", name);
    if (!o) return;
    CHECK(o->type == NCZ_OPT_ENUM || o->type == NCZ_OPT_LIST, "%s type %d", name, o->type);
    CHECK(!strcmp(o->def, def), "%s def '%s' != '%s'", name, o->def, def);
    CHECK(!strcmp(o->choices, choices), "%s choices '%s' != '%s'", name, o->choices, choices);
    CHECK(!strcmp(o->group, "Look"), "%s group %s", name, o->group);
}

static void test_rows(void) {
    /* item 6 */
    want_enum("starfield", "seeded", "seeded,fixed");
    want_float("star-density", "1", 0, 3);          /* pre-existing, unchanged */
    /* item 7 */
    want_enum("background-detail", "auto", "auto,off,low,rich");
    want_float("galaxies", "1", 0, 3);
    want_float("nebulae", "1", 0, 3);
    want_enum("nebula-kinds", "", "ha,oiii,reflection,dark,cygnus");
    want_int("background-seed", "0", 0, 4294967295.0);
    /* item 2 */
    want_enum("debris", "auto", "auto,off,low,rich");
    want_float("debris-density", "1", 0, 3);
    want_float("debris-size-bias", "0", -1, 1);
    want_enum("debris-kinds", "planetoids,stars,systems,nebulae",
              "planetoids,stars,systems,nebulae");
    want_float("debris-infall-rate", "1", 0, 3);
}

static void test_scene(void) {
    CHECK(strstr(BH_SCENES, "quasar") != NULL, "quasar missing from BH_SCENES ('%s')", BH_SCENES);
    CHECK(bh_scene_id("quasar") == BH_SC_QUASAR, "bh_scene_id(quasar) = %d", bh_scene_id("quasar"));
    CHECK(BH_SC_COUNT == 7, "BH_SC_COUNT = %d", BH_SC_COUNT);
    CHECK(BH_SC_CYCLE[BH_SC_QUASAR] == 0, "quasar should be continuous, cycle=%g", BH_SC_CYCLE[BH_SC_QUASAR]);
    /* The scene definition tables must be index-complete (no zero rows). */
    CHECK(BH_SC_ZOOM[BH_SC_QUASAR] > 0, "quasar zoom %g", BH_SC_ZOOM[BH_SC_QUASAR]);
    CHECK(BH_SC_INCL[BH_SC_QUASAR] > 0 && BH_SC_INCL[BH_SC_QUASAR] < 1.5708,
          "quasar inclination %g out of range", BH_SC_INCL[BH_SC_QUASAR]);
}

/* Every row validates its own default, so a stray range never ships. */
static void test_table_consistency(void) {
    for (size_t i = 0; i < BH_NOPTS; i++) {
        char out[NCZ_OPT_VALMAX];
        CHECK(ncz_opt_validate(&BH_OPTS[i], BH_OPTS[i].def, out, sizeof out, NULL, 0) == 0,
              "row %s default '%s' fails validation", BH_OPTS[i].name, BH_OPTS[i].def);
    }
}

/* The pure sky-seed contract. */
static void test_sky_seed(void) {
    /* same seed -> same sky */
    CHECK(bh_bg_seed(0, 20261010u) == bh_bg_seed(0, 20261010u), "same seed differs");
    /* an explicit --background-seed wins verbatim */
    CHECK(bh_bg_seed(12345u, 999u) == 12345u, "explicit background seed ignored");
    CHECK(bh_bg_seed(4294967295u, 1u) == 4294967295u, "explicit max seed truncated");
    /* different seeds -> (almost surely) different skies; check a spread */
    int distinct = 0;
    for (uint32_t s = 1; s <= 64u; s++)
        if (bh_bg_seed(0, s) != bh_bg_seed(0, s + 100000u)) distinct++;
    CHECK(distinct >= 60, "only %d/64 seed pairs differed", distinct);
    /* and the derivation is not the identity (it actually mixes) */
    CHECK(bh_bg_seed(0, 7u) != 7u, "bg seed derivation is the identity");
}

int main(void) {
    test_rows();
    test_scene();
    test_table_consistency();
    test_sky_seed();
    if (failures) { fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    printf("blackhole background/debris/quasar options: ok\n");
    return 0;
}
