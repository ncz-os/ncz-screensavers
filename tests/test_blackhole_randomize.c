/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_randomize.c - deterministic, in-envelope, class-gated rolls.
 *
 * Fail-before/pass-after: before this feature the symbols did not exist. The
 * test pins the safety envelope from docs/BLACKHOLE-RANDOMIZE.md and the
 * class gating rule (a scene flagged above the GPU class is never picked
 * unless the heavy pool was opted into).
 *
 * Composition envelope (2026-11-14, live-vs-capture investigation): a preset
 * whose [blackhole] scene= is not "single"/"quasar"/unset changes the composition and
 * may park the singularity off-centre. It must not roll under the default
 * entry point (fail-before: it did), and must be reachable via the explicit
 * opt-in (pass-after: both directions proven).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "blackhole_randomize.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

/* The documented envelope: one row per rolled option, [weak],[mid],[strong].
 * Every value must also sit inside the option's schema min/max (checked by
 * blackhole-schema-in-sync plus eye here). */
typedef struct { const char *name; double wlo, whi, mlo, mhi, slo, shi; } Row;
static const Row ENV[] = {
    {"exposure",            0.60, 1.40, 0.60, 1.60, 0.60, 1.80},
    {"disk-brightness",     0.70, 1.40, 0.70, 1.50, 0.70, 1.60},
    {"bloom",               0.00, 0.00, 0.00, 0.90, 0.00, 1.80},
    {"fringe",              0.00, 0.35, 0.00, 0.35, 0.00, 0.35},
    {"beaming",             0.50, 1.60, 0.50, 1.60, 0.50, 1.60},
    {"star-density",        0.40, 1.00, 0.50, 1.40, 0.50, 1.80},
    {"nebula",              0.00, 0.60, 0.20, 1.20, 0.20, 1.50},
    {"jet",                 0.40, 1.50, 0.40, 1.50, 0.40, 1.50},
    {"hot-sector",          0.05, 0.45, 0.05, 0.45, 0.05, 0.45},
    {"temperature",         0.70, 1.30, 0.70, 1.30, 0.70, 1.30},
    {"rotation-speed",      0.40, 1.60, 0.40, 1.60, 0.40, 1.60},
    {"precession",          0.30, 1.80, 0.30, 1.80, 0.30, 1.80},
    {"disk-outer",          8.00, 30.0, 8.00, 30.0, 8.00, 30.0},
    {"jet-length",          10.0, 60.0, 10.0, 60.0, 10.0, 60.0},
    {"spin",                0.00, 0.90, 0.00, 0.90, 0.00, 0.90},
    {"ripples",             0.40, 1.50, 0.40, 1.50, 0.40, 1.50},
    {"speed",               0.60, 1.60, 0.60, 1.60, 0.60, 1.60},
    {"palette-transition",  3.00, 15.0, 3.00, 15.0, 3.00, 15.0},
};
#define NENV (sizeof ENV / sizeof ENV[0])

#define GET(r, n) (!strcmp(n, "exposure") ? (r).exposure : !strcmp(n, "disk-brightness") ? (r).disk_brightness : \
                   !strcmp(n, "bloom") ? (r).bloom : !strcmp(n, "fringe") ? (r).fringe : !strcmp(n, "beaming") ? (r).beaming : \
                   !strcmp(n, "star-density") ? (r).star_density : !strcmp(n, "nebula") ? (r).nebula : !strcmp(n, "jet") ? (r).jet : \
                   !strcmp(n, "hot-sector") ? (r).hot_sector : !strcmp(n, "temperature") ? (r).temperature : \
                   !strcmp(n, "rotation-speed") ? (r).rotation_speed : !strcmp(n, "precession") ? (r).precession : \
                   !strcmp(n, "disk-outer") ? (r).disk_outer : !strcmp(n, "jet-length") ? (r).jet_length : \
                   !strcmp(n, "spin") ? (r).spin : !strcmp(n, "ripples") ? (r).ripples : \
                   !strcmp(n, "speed") ? (r).speed : (r).palette_transition)

static const char *CLASSES[3] = {"weak", "mid", "strong"};

static const BhRandomPreset CAT[] = {
    {"alpha-weak", "weak", ""},
    {"beta-mid", "mid", ""},
    {"gamma-strong", "strong", ""},
    {"delta-weak", "weak", ""},
    {"epsilon-scene", "weak", "galaxy-zoom"},
    {"zeta-scene-strong", "strong", "binary"},
};
#define NCAT (sizeof CAT / sizeof CAT[0])

static int palette_ok(const char *p) {
    static const char *P[10] = {"stylized","kipthorne","thermal","singularity","slingshot",
                                "whitehole","eht","psychedelic","synthwave","cygnus"};
    for (int i = 0; i < 10; i++) if (!strcmp(p, P[i])) return 1;
    return 0;
}

static int rank_of(const char *c) { return !strcmp(c,"strong")?2:!strcmp(c,"mid")?1:0; }

static void test_determinism(void) {
    BhRandomRoll a, b;
    CHECK(bh_randomize_roll(123456u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &a) == 0, "roll failed");
    CHECK(bh_randomize_roll(123456u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &b) == 0, "roll failed");
    CHECK(memcmp(&a, &b, sizeof a) == 0, "same seed is not deterministic");
    BhRandomRoll c;
    bh_randomize_roll(123457u, BH_RAND_EVERYTHING, "mid", 0, CAT, NCAT, NULL, &c);
    CHECK(memcmp(&a, &c, sizeof a) != 0, "different seeds produced the same roll");
    /* A look roll has no preset. */
    BhRandomRoll l;
    CHECK(bh_randomize_roll(9u, BH_RAND_LOOK, "weak", 0, NULL, 0, NULL, &l) == 0, "look roll needs no catalogue");
    CHECK(l.preset[0] == 0, "look roll picked a preset");
    CHECK(palette_ok(l.palette), "look roll palette %s", l.palette);
}

static void test_envelope(void) {
    long checked = 0;
    for (int ci = 0; ci < 3; ci++) {
        for (uint32_t s = 1; s <= 10000u; s++) {
            BhRandomRoll r;
            if (bh_randomize_roll(s, BH_RAND_EVERYTHING, CLASSES[ci], 0, CAT, NCAT, NULL, &r) != 0) { CHECK(0, "roll failed"); continue; }
            for (size_t k = 0; k < NENV; k++) {
                double v = GET(r, ENV[k].name);
                double lo = ci == 0 ? ENV[k].wlo : ci == 1 ? ENV[k].mlo : ENV[k].slo;
                double hi = ci == 0 ? ENV[k].whi : ci == 1 ? ENV[k].mhi : ENV[k].shi;
                if (!(v >= lo - 1e-9 && v <= hi + 1e-9)) {
                    CHECK(0, "class %s %s=%.6f outside [%.3f,%.3f] seed=%u", CLASSES[ci], ENV[k].name, v, lo, hi, s);
                    k = NENV; /* one report per seed */
                }
            }
            /* weak must never bloom (the black-floor audit's rule) */
            if (ci == 0) CHECK(r.bloom == 0.0, "weak rolled bloom=%.3f", r.bloom);
            CHECK(palette_ok(r.palette), "palette %s", r.palette);
            checked++;
        }
    }
    fprintf(stderr, "envelope: %ld seeded rolls checked, all inside the table\n", checked);
}

static void test_class_gating(void) {
    for (int ci = 0; ci < 3; ci++) {
        for (int heavy = 0; heavy <= 1; heavy++) {
            int want = heavy ? 2 : ci;
            for (uint32_t s = 1; s <= 10000u; s++) {
                BhRandomRoll r;
                if (bh_randomize_roll(s, BH_RAND_EVERYTHING, CLASSES[ci], heavy, CAT, NCAT, NULL, &r) != 0) { CHECK(0, "roll failed"); continue; }
                /* find the picked preset and check its declared class */
                int got = -1;
                for (size_t k = 0; k < NCAT; k++) if (!strcmp(CAT[k].id, r.preset)) got = rank_of(CAT[k].min_class);
                CHECK(got >= 0, "picked unknown preset '%s'", r.preset);
                CHECK(got <= want, "class %s heavy=%d picked '%s' (rank %d > %d)", CLASSES[ci], heavy, r.preset, got, want);
                if (ci == 0 && !heavy) CHECK(got == 0, "weak picked a heavier scene '%s'", r.preset);
            }
        }
    }
    /* No allowed preset -> the roll refuses rather than overreach. */
    BhRandomRoll r;
    CHECK(bh_randomize_roll(1u, BH_RAND_EVERYTHING, "weak", 0, NULL, 0, NULL, &r) == -1, "empty catalogue should fail");
    CHECK(bh_randomize_roll(1u, BH_RAND_OFF, "weak", 0, CAT, NCAT, NULL, &r) == -1, "off is not a roll mode");
}

static void test_pinning(void) {
    /* Pin palette: 10 000 rolled configurations must never carry a palette. */
    for (uint32_t s = 1; s <= 10000u; s++) {
        BhRandomRoll r;
        CHECK(bh_randomize_roll(s, BH_RAND_EVERYTHING, "strong", 1, CAT, NCAT, "palette", &r) == 0, "roll failed");
        CHECK((r.rolled & BH_RF_PALETTE) == 0, "pinned palette was rolled seed=%u", s);
        CHECK(r.palette[0] == 0, "pinned palette changed seed=%u -> %s", s, r.palette);
        CHECK((r.rolled & BH_RF_PRESET) != 0, "preset should still roll when only palette is pinned");
    }
    /* Pin preset and palette: the scene never changes, the look still rolls. */
    for (uint32_t s = 1; s <= 10000u; s++) {
        BhRandomRoll r;
        CHECK(bh_randomize_roll(s, BH_RAND_EVERYTHING, "strong", 1, CAT, NCAT, "preset,palette", &r) == 0, "roll failed");
        CHECK((r.rolled & BH_RF_PRESET) == 0, "pinned preset was rolled seed=%u", s);
        CHECK(r.preset[0] == 0, "pinned preset changed seed=%u -> %s", s, r.preset);
        CHECK((r.rolled & BH_RF_EXPOSURE) != 0, "an unpinned look option must still roll");
    }
    BhRandomRoll r;
    CHECK(bh_randomize_roll(7u, BH_RAND_LOOK, "mid", 0, NULL, 0, "bloom,exposure", &r) == 0, "roll failed");
    CHECK((r.rolled & (BH_RF_BLOOM | BH_RF_EXPOSURE)) == 0, "pinned look options rolled");
    CHECK((r.rolled & BH_RF_SPEED) != 0, "unpinned option did not roll");
    CHECK(bh_randomize_pinned("a,bc,palette", "palette"), "pinned helper missed palette");
    CHECK(!bh_randomize_pinned("a,bc,palette", "pal"), "pinned helper prefix-matched");
    CHECK(!bh_randomize_pinned(NULL, "palette"), "NULL pin list");
}

static int is_scene_preset(const char *id) {
    for (size_t k = 0; k < NCAT; k++)
        if (!strcmp(CAT[k].id, id))
            return CAT[k].scene[0] && strcmp(CAT[k].scene, "single") != 0 &&
                   strcmp(CAT[k].scene, "quasar") != 0;
    return -1; /* unknown id */
}

static void test_composition_envelope(void) {
    /* Enforced entry point (allow_scene_presets=0): a composition-changing
     * preset must never roll. Fail-before: it did (this is the defect the
     * 2026-11-14 live evidence showed on the lock screen). */
    for (uint32_t s = 1; s <= 10000u; s++) {
        BhRandomRoll r;
        CHECK(bh_randomize_roll(s, BH_RAND_EVERYTHING, "strong", 1, CAT, NCAT, NULL, &r) == 0, "roll failed");
        int scene = is_scene_preset(r.preset);
        CHECK(scene == 0, "composition envelope violated seed=%u picked '%s' (scene preset)", s, r.preset);
    }
    /* Opt-in (allow_scene_presets=1): scene presets become reachable again
     * (both-ways proof of the gate). */
    long scene_hits = 0;
    for (uint32_t s = 1; s <= 10000u; s++) {
        BhRandomRoll r;
        CHECK(bh_randomize_roll_ex(s, BH_RAND_EVERYTHING, "strong", 1, CAT, NCAT, NULL, 1, &r) == 0, "roll failed");
        if (is_scene_preset(r.preset) == 1) scene_hits++;
    }
    CHECK(scene_hits > 0, "allow_scene_presets=1 never reached a scene preset (pool dead)");
    fprintf(stderr, "composition envelope: 10000 enforced rolls clean, %ld scene picks with opt-in\n", scene_hits);
    /* A catalogue of only scene presets must refuse under the envelope
     * rather than overreach. */
    static const BhRandomPreset ONLY_SCENE[] = {
        {"s1", "weak", "binary"}, {"s2", "weak", "merger"},
    };
    BhRandomRoll r;
    CHECK(bh_randomize_roll(1u, BH_RAND_EVERYTHING, "strong", 1, ONLY_SCENE, 2, NULL, &r) == -1,
          "envelope must refuse an all-scene catalogue");
    CHECK(bh_randomize_roll_ex(1u, BH_RAND_EVERYTHING, "strong", 1, ONLY_SCENE, 2, NULL, 1, &r) == 0,
          "opt-in must accept an all-scene catalogue");
    /* scene=quasar is still one centred hole (jets, corona): inside the envelope */
    static const BhRandomPreset ONLY_QUASAR[] = {{"q1", "weak", "quasar"}};
    CHECK(bh_randomize_roll(1u, BH_RAND_EVERYTHING, "strong", 1, ONLY_QUASAR, 1, NULL, &r) == 0 &&
          !strcmp(r.preset, "q1"),
          "the quasar scene is a single-hole composition and must stay eligible");
}

static void test_catalogue_scene(void) {
    /* The catalogue must read each preset's [blackhole] scene= (empty when
     * unset) so the roll can apply the composition envelope. */
    const char *work = getenv("TMPDIR");
    if (!work || !*work) work = ".";
    char dir[512];
    int len = snprintf(dir, sizeof dir, "%s/bh-rand-cat-XXXXXX", work);
    if (len < 0 || (size_t)len >= sizeof dir || !mkdtemp(dir)) {
        CHECK(0, "mkdtemp failed"); return;
    }
    struct { const char *name, *body; } F[] = {
        {"fx-single.conf", "[preset]\nname=Fx single\nmin-gpu-class=weak\n[blackhole]\nflyby=drift\n"},
        {"fx-scene.conf", "[preset]\nname=Fx scene\nmin-gpu-class=weak\n[blackhole]\nscene=binary\n"},
        /* Exclusion is the preset's own randomize=off key, not a hard-coded
         * id list: ember/frost declare it, fx-optin carries the same explicit
         * palette without the key and must stay rollable. */
        {"ember.conf", "[preset]\nname=Ember\nmin-gpu-class=weak\nrandomize=off\n[blackhole]\npalette=ember\n"},
        {"frost.conf", "[preset]\nname=Frost\nmin-gpu-class=weak\nrandomize=off\n[blackhole]\npalette=frost\n"},
        {"fx-optin.conf", "[preset]\nname=Fx opt-in\nmin-gpu-class=weak\n[blackhole]\npalette=ember\n"},
        /* randomize=off is only honored inside [preset]: in [blackhole] or at
         * top level it must not exclude the preset (and must not crash). */
        {"fx-wrongsec.conf", "[preset]\nname=Fx wrongsec\nmin-gpu-class=weak\n[blackhole]\nrandomize=off\nflyby=drift\n"},
        {"fx-nosection.conf", "randomize=off\nname=Fx nosection\nmin-gpu-class=weak\n"},
        /* CRLF line endings, a trailing tab on the [preset] header and trailing
         * space on the key: trim_trailing must strip all of it so the header
         * matches and randomize=off still excludes the preset. */
        {"fx-crlf.conf", "[preset]\t\r\nname=Fx crlf\r\nmin-gpu-class=weak\r\nrandomize=off \r\n[blackhole]\r\npalette=ember\r\n"},
    };
    for (size_t i = 0; i < sizeof F / sizeof *F; i++) {
        char p[640];
        snprintf(p, sizeof p, "%s/%s", dir, F[i].name);
        FILE *f = fopen(p, "w");
        if (!f) { CHECK(0, "cannot write %s", p); goto cleanup; }
        fputs(F[i].body, f);
        fclose(f);
    }
    /* A first line longer than preset_randomize_off's 600-byte buffer must be
     * read safely in chunks (bounded fgets) without crashing or leaking the
     * file handle; the preset still parses and stays rollable. */
    {
        char p[640];
        snprintf(p, sizeof p, "%s/fx-garbage.conf", dir);
        FILE *f = fopen(p, "w");
        if (!f) { CHECK(0, "cannot write %s", p); goto cleanup; }
        for (int j = 0; j < 700; j++) fputc('x', f);
        fputs("\n[preset]\nname=Fx garbage\nmin-gpu-class=weak\n", f);
        fclose(f);
    }
    setenv("NCZ_PRESET_DIR", dir, 1);
    BhRandomPreset cat[64];
    size_t n = bh_randomize_catalogue("blackhole", cat, 64);
    unsetenv("NCZ_PRESET_DIR");
    int saw_single = 0, saw_scene = 0;
    for (size_t k = 0; k < n; k++) {
        if (!strcmp(cat[k].id, "fx-single")) {
            saw_single = 1;
            CHECK(cat[k].scene[0] == 0, "fx-single scene should be empty, got '%s'", cat[k].scene);
        }
        if (!strcmp(cat[k].id, "fx-scene")) {
            saw_scene = 1;
            CHECK(!strcmp(cat[k].scene, "binary"), "fx-scene scene should be 'binary', got '%s'", cat[k].scene);
        }
    }
    CHECK(saw_single && saw_scene, "fixture presets missing from catalogue (n=%zu)", n);
    int saw_optin = 0;
    for (size_t k = 0; k < n; k++) {
        if (!strcmp(cat[k].id, "fx-optin")) saw_optin = 1;
        CHECK(strcmp(cat[k].id, "ember") && strcmp(cat[k].id, "frost") &&
              strcmp(cat[k].id, "fx-crlf"),
              "randomize=off preset entered catalogue: %s", cat[k].id);
    }
    CHECK(saw_optin, "palette preset without randomize=off must stay rollable");
    int saw_wrongsec = 0, saw_garbage = 0, saw_nosection = 0;
    for (size_t k = 0; k < n; k++) {
        if (!strcmp(cat[k].id, "fx-wrongsec")) saw_wrongsec = 1;
        if (!strcmp(cat[k].id, "fx-garbage")) saw_garbage = 1;
        if (!strcmp(cat[k].id, "fx-nosection")) saw_nosection = 1;
    }
    CHECK(saw_wrongsec && saw_garbage && saw_nosection,
          "malformed conf robustness: wrongsec=%d garbage=%d nosection=%d",
          saw_wrongsec, saw_garbage, saw_nosection);
    const int modes[] = {BH_RAND_LOOK, BH_RAND_EVERYTHING};
    for (size_t mode = 0; mode < sizeof modes / sizeof *modes; mode++) {
        for (size_t ci = 0; ci < sizeof CLASSES / sizeof *CLASSES; ci++) {
            for (uint32_t seed = 1; seed <= 1000; seed++) {
                BhRandomRoll roll;
                int rc = bh_randomize_roll(seed, modes[mode], CLASSES[ci],
                                           0, cat, n, NULL, &roll);
                CHECK(rc == 0 && palette_ok(roll.palette) &&
                      strcmp(roll.preset, "ember") && strcmp(roll.preset, "frost"),
                      "explicit palette or preset in class %s mode %d seed %u",
                      CLASSES[ci], modes[mode], seed);
            }
        }
    }
    if (!failures)
        fprintf(stderr, "ember and frost excluded in 6000 look/everything rolls\n");

    /* Every real blackhole preset that declares a scene must carry a
     * non-single value so the envelope can see it. Only enforced when the
     * shipped catalogue is visible from the cwd (meson runs tests from the
     * build dir; the fixture parse above is cwd-independent). */
    int real_scenes = 0;
    for (size_t k = 0; k < n; k++) {
        if (cat[k].scene[0] && strcmp(cat[k].scene, "single") != 0) real_scenes++;
    }
    fprintf(stderr, "catalogue scene: %zu presets, %d composition-changing\n", n, real_scenes);
    if (access("assets/screensaver-chooser/options/presets/blackhole", R_OK) == 0) {
        /* 6 shipped scene presets (binary, binary-quasars, galaxy-zoom,
         * merger, three-body, tidal-disruption) + the fx-scene fixture. */
        CHECK(real_scenes >= 7, "expected the 6 shipped scene presets + fixture, got %d", real_scenes);
    }
cleanup:
    for (size_t i = 0; i < sizeof F / sizeof *F; i++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", dir, F[i].name);
        if (access(p, F_OK) == 0) CHECK(unlink(p) == 0, "cannot remove %s", p);
    }
    {
        char p[512];
        snprintf(p, sizeof p, "%s/fx-garbage.conf", dir);
        if (access(p, F_OK) == 0) CHECK(unlink(p) == 0, "cannot remove %s", p);
    }
    CHECK(rmdir(dir) == 0, "cannot remove %s", dir);
}

static void test_infall_roll(void) {
    double reference[5], sample[5];
    double density = bh_randomize_infall(123, reference, 5);
    CHECK(density == bh_randomize_infall(123, sample, 5) &&
          !memcmp(reference, sample, sizeof sample), "infall roll drift");
    CHECK(density != bh_randomize_infall(124, sample, 5) &&
          memcmp(reference, sample, sizeof sample), "infall seed ignored");
    CHECK(density >= .72 && density <= 1, "infall density outside range");
    for (size_t i = 0; i < 5; i++)
        CHECK(sample[i] >= .65 && sample[i] <= 1.4, "infall weight outside range");
}

int main(void) {
    test_determinism();
    test_infall_roll();
    test_envelope();
    test_class_gating();
    test_pinning();
    test_composition_envelope();
    test_catalogue_scene();
    if (failures) { fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    printf("blackhole randomize: ok\n");
    return 0;
}
