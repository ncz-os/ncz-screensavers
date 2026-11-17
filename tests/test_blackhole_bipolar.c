/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_bipolar.c - the twin-jet (bipolar) option surface.
 *
 * Pure C, no GL: it pins the four new jet options (jet-beaming, jet-precession,
 * jet-width, jet-color) in the option table and the two new rolled fields
 * (jet_beaming, jet_width) in the randomize roll. The two-lobe geometry and
 * the Doppler beaming factor itself live in the fragment shader, so they are
 * not assertable here (the schema-sync test covers the shader-visible table).
 *
 * Style follows tests/test_ncz_options.c (table consistency) and
 * tests/test_blackhole_randomize.c (seeded, in-envelope rolls).
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ncz_options.h"
#include "blackhole_opts.h"
#include "blackhole_randomize.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)


/* A tiny catalogue so EVERYTHING rolls have somewhere to pick a preset. */
static const BhRandomPreset CAT[] = {
    {"alpha-weak", "weak"},
    {"beta-mid", "mid"},
};
#define NCAT (sizeof CAT / sizeof CAT[0])

static const ncz_opt_def *find_opt(const char *name) {
    for (size_t i = 0; i < BH_NOPTS; i++)
        if (!strcmp(BH_OPTS[i].name, name)) return &BH_OPTS[i];
    return NULL;
}

/* The four new rows must exist, with the stated defaults, group "Look", and
 * (for the numeric rows) a default inside [min,max]. */
static void test_rows(void) {
    const ncz_opt_def *jb = find_opt("jet-beaming");
    CHECK(jb != NULL, "jet-beaming row missing");
    if (jb) {
        CHECK(jb->type == NCZ_OPT_FLOAT, "jet-beaming type %d", jb->type);
        CHECK(!strcmp(jb->def, "0.5"), "jet-beaming def %s", jb->def);
        CHECK(jb->min == 0 && jb->max == 1.5, "jet-beaming range %g..%g", jb->min, jb->max);
        CHECK(!strcmp(jb->group, "Look"), "jet-beaming group %s", jb->group);
        CHECK(atof(jb->def) >= jb->min && atof(jb->def) <= jb->max, "jet-beaming default out of range");
    }
    const ncz_opt_def *jp = find_opt("jet-precession");
    CHECK(jp != NULL, "jet-precession row missing");
    if (jp) {
        CHECK(jp->type == NCZ_OPT_FLOAT, "jet-precession type %d", jp->type);
        CHECK(!strcmp(jp->def, "1"), "jet-precession def %s", jp->def);
        CHECK(jp->min == 0 && jp->max == 4, "jet-precession range %g..%g", jp->min, jp->max);
        CHECK(!strcmp(jp->group, "Look"), "jet-precession group %s", jp->group);
        CHECK(atof(jp->def) >= jp->min && atof(jp->def) <= jp->max, "jet-precession default out of range");
    }
    const ncz_opt_def *jw = find_opt("jet-width");
    CHECK(jw != NULL, "jet-width row missing");
    if (jw) {
        CHECK(jw->type == NCZ_OPT_FLOAT, "jet-width type %d", jw->type);
        CHECK(!strcmp(jw->def, "1"), "jet-width def %s", jw->def);
        CHECK(jw->min == 0.3 && jw->max == 3, "jet-width range %g..%g", jw->min, jw->max);
        CHECK(!strcmp(jw->group, "Look"), "jet-width group %s", jw->group);
        CHECK(atof(jw->def) >= jw->min && atof(jw->def) <= jw->max, "jet-width default out of range");
    }
    const ncz_opt_def *jc = find_opt("jet-color");
    CHECK(jc != NULL, "jet-color row missing");
    if (jc) {
        CHECK(jc->type == NCZ_OPT_ENUM, "jet-color type %d", jc->type);
        CHECK(!strcmp(jc->def, "auto"), "jet-color def %s", jc->def);
        CHECK(!strcmp(jc->group, "Look"), "jet-color group %s", jc->group);
        CHECK(!strcmp(jc->choices, "auto,palette,blue,white,orange,cyan"), "jet-color choices '%s'", jc->choices);
    }
    /* The pre-existing jet rows are untouched. */
    const ncz_opt_def *j = find_opt("jet");
    CHECK(j != NULL && !strcmp(j->def, "1") && j->min == 0 && j->max == 2, "jet row changed");
    const ncz_opt_def *jl = find_opt("jet-length");
    CHECK(jl != NULL && !strcmp(jl->def, "22.2") && jl->min == 5 && jl->max == 250, "jet-length row changed");
}

/* Every row in the table must validate its own default (the same check
 * test_ncz_options.c uses), so a stray range never ships. */
static void test_table_consistency(void) {
    for (size_t i = 0; i < BH_NOPTS; i++) {
        char out[NCZ_OPT_VALMAX];
        CHECK(ncz_opt_validate(&BH_OPTS[i], BH_OPTS[i].def, out, sizeof out, NULL, 0) == 0,
              "row %s default '%s' fails validation", BH_OPTS[i].name, BH_OPTS[i].def);
    }
}

/* 5000 seeded everything-rolls keep the two new fields inside their roll
 * envelope, and the same seed reproduces them exactly. */
static void test_rolls(void) {
    long checked = 0;
    for (uint32_t s = 1; s <= 5000u; s++) {
        BhRandomRoll r;
        if (bh_randomize_roll(s, BH_RAND_EVERYTHING, "weak", 0, CAT, NCAT, NULL, &r) != 0) {
            CHECK(0, "roll failed seed=%u", s);
            continue;
        }
        CHECK((r.rolled & BH_RF_JET_BEAMING) != 0, "jet-beaming not rolled seed=%u", s);
        CHECK((r.rolled & BH_RF_JET_WIDTH) != 0, "jet-width not rolled seed=%u", s);
        CHECK(r.jet_beaming >= 0.20 - 1e-9 && r.jet_beaming <= 1.20 + 1e-9,
              "jet_beaming=%.6f outside [0.20,1.20] seed=%u", r.jet_beaming, s);
        CHECK(r.jet_width >= 0.60 - 1e-9 && r.jet_width <= 1.60 + 1e-9,
              "jet_width=%.6f outside [0.60,1.60] seed=%u", r.jet_width, s);
        checked++;
    }
    fprintf(stderr, "bipolar jet roll: %ld seeded rolls checked, all inside the envelope\n", checked);
}

static void test_determinism(void) {
    BhRandomRoll a, b;
    CHECK(bh_randomize_roll(424242u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &a) == 0, "roll failed");
    CHECK(bh_randomize_roll(424242u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &b) == 0, "roll failed");
    CHECK(a.jet_beaming == b.jet_beaming, "same seed jet_beaming %g != %g", a.jet_beaming, b.jet_beaming);
    CHECK(a.jet_width == b.jet_width, "same seed jet_width %g != %g", a.jet_width, b.jet_width);
    BhRandomRoll c;
    bh_randomize_roll(424243u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &c);
    CHECK(a.jet_beaming != c.jet_beaming || a.jet_width != c.jet_width,
          "different seeds produced the same jet roll");
}

int main(void) {
    test_rows();
    test_table_consistency();
    test_rolls();
    test_determinism();
    if (failures) { fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    printf("blackhole bipolar jets: ok\n");
    return 0;
}
