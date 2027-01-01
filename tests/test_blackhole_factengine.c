/* SPDX-License-Identifier: Apache-2.0 */
/* Tests for the fact engine (src/blackhole_factengine.[ch]): the scheduler is deterministic and
 * never repeats before the eligible facts are used up, facts follow the shot, every text keeps to
 * the length budget of its layout and aspect ratio, every value row carries a confidence tag, and
 * objects with missing catalog fields fall back cleanly. No GPU needed. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_factengine.h"
#include "blackhole_datapanel.h"
#include "blackhole_objects.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static bhf_pool pool, pool2;
#define NH (sizeof bh_objects / sizeof bh_objects[0])
#define NOBJ (NH + BH_OBJECTS_GEN_COUNT)
/* the whole catalog: the hand-written rows, then the generated ones */
static const bh_object *obj_at(size_t i) { return i < NH ? &bh_objects[i] : &bh_objects_gen[i - NH]; }

static int printable(const char *s)
{
    for (; *s; s++) if ((unsigned char)*s < 0x20 || (unsigned char)*s > 0x7e) return 0;
    return 1;
}

static int valid_tag(const char *t)
{
    static const char *const ok[] = { "measured", "estimated", "contested", "class-typical", "unverified", "illustrative" };
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) if (!strcmp(t, ok[i])) return 1;
    return 0;
}

static void test_basics(void)
{
    CHECK(bhf_aspect_of(1920, 1080) == BHF_WIDE);
    CHECK(bhf_aspect_of(1080, 1920) == BHF_PORTRAIT);
    CHECK(bhf_aspect_of(1000, 1000) == BHF_SQUARE);
    CHECK(bhf_aspect_of(0, 0) == BHF_WIDE);
    CHECK(bhf_phase_of("plunge approach 9s") == BHF_PH_PLUNGE);
    CHECK(bhf_phase_of("look-up departure 4s") == BHF_PH_LOOKUP);
    CHECK(bhf_phase_of("dread") == BHF_PH_DREAD);
    CHECK(bhf_phase_of("") == BHF_PH_NONE && bhf_phase_of(NULL) == BHF_PH_NONE && bhf_phase_of("plungex 3s") == BHF_PH_NONE);
    CHECK(!strcmp(bhf_tag_for_confidence("measured"), "measured"));
    CHECK(!strcmp(bhf_tag_for_confidence("model-dependent"), "estimated"));
    CHECK(!strcmp(bhf_tag_for_confidence("disputed"), "contested"));
    CHECK(!strcmp(bhf_tag_for_confidence("candidate"), "unverified"));
    CHECK(!strcmp(bhf_tag_for_confidence(NULL), "unverified"));
    /* budgets: dual data holds the most text, portrait the least; the scene side of a dual is minimal */
    for (int a = 0; a < 3; a++) {
        bhf_budget s = bhf_budget_for(BHF_SINGLE, (bhf_aspect)a), ds = bhf_budget_for(BHF_DUAL_SCENE, (bhf_aspect)a), dd = bhf_budget_for(BHF_DUAL_DATA, (bhf_aspect)a);
        CHECK(s.caption_chars > 0 && ds.caption_chars > 0 && ds.caption_chars <= s.caption_chars);
        CHECK(ds.note_chars == 0 && ds.dyk_chars == 0 && ds.look_chars == 0);
        CHECK(dd.note_chars > s.caption_chars && dd.look_chars > 0 && dd.ref_chars > 0);
    }
    CHECK(bhf_budget_for(BHF_DUAL_DATA, BHF_WIDE).note_chars > bhf_budget_for(BHF_DUAL_DATA, BHF_PORTRAIT).note_chars);
    CHECK(bhf_budget_for(BHF_SINGLE, BHF_WIDE).caption_chars > bhf_budget_for(BHF_SINGLE, BHF_PORTRAIT).caption_chars);
}

static int eligible_count(const bhf_pool *p, bhf_kind k, bhf_phase ph, int max)
{
    int n = 0;
    for (int i = 0; i < p->n; i++)
        if (p->items[i].kind == k && ((p->items[i].phases >> ph) & 1u) && p->items[i].len <= max) n++;
    return n;
}

static void test_every_object_pool(void)
{
    for (size_t i = 0; i < NOBJ; i++) {
        bhf_pool_build(&pool, obj_at(i));
        CHECK(pool.n > 0 && pool.n < BHF_POOL_MAX);
        for (int j = 0; j < pool.n; j++) {
            const char *s = pool.items[j].text;
            CHECK(!strstr(s, "glowing flow drawn here"));
            CHECK(!strstr(s, "brakes above the innermost"));
            if (!strcmp(pool.obj->group, "gw"))
                CHECK(!strstr(s, "model uses a luminous thin disk"));
        }
        for (int k = 0; k < BHF_K_N; k++) {
            if (k == BHF_K_REF) continue;   /* references exist only where the catalog audit has them */
            int any = 0;
            for (int j = 0; j < pool.n; j++) if (pool.items[j].kind == k) any = 1;
            CHECK(any);
        }
        for (int j = 0; j < pool.n; j++) {
            CHECK(printable(pool.items[j].text));
            CHECK(pool.items[j].len == strlen(pool.items[j].text));
        }
        /* a short fact exists for every shot, so single-screen captions never run dry */
        for (int ph = 0; ph < BHF_PH_N; ph++) CHECK(eligible_count(&pool, BHF_K_CAPTION, (bhf_phase)ph, 120) >= 1);
        bhf_row rows[BHF_MAX_ROWS];
        bhf_scene_info si = { .mass_msun = 10, .mass_illustrative = 1, .has_spin = 1, .spin = 0.5f, .spin_basis = "drawn", .has_view = 1, .view_deg = 30, .accretion = "disk", .jet = 0 };
        int n = bhf_rows(&pool, &si, 90, rows, BHF_MAX_ROWS);
        CHECK(n > 0);
        for (int r = 0; r < n; r++) {
            CHECK(rows[r].value[0] && rows[r].label[0]);
            CHECK(valid_tag(rows[r].tag));   /* every displayed value carries a tag */
            CHECK(printable(rows[r].value) && printable(rows[r].method));
        }
    }
    /* the illustrative scene (no catalog object) */
    bhf_pool_build(&pool, NULL);
    CHECK(pool.n > 0 && eligible_count(&pool, BHF_K_NOTE, BHF_PH_NONE, 600) >= 1 && eligible_count(&pool, BHF_K_LOOK, BHF_PH_NONE, 300) >= 2);
    bhf_row rows[BHF_MAX_ROWS];
    bhf_scene_info si = { .mass_msun = 12.5, .mass_illustrative = 1, .has_spin = 1, .spin = 0.3f, .spin_basis = "drawn", .has_view = 1, .view_deg = 55, .accretion = "disk", .jet = 1 };
    int n = bhf_rows(&pool, &si, 90, rows, BHF_MAX_ROWS);
    int saw_mass = 0;
    for (int r = 0; r < n; r++) {
        CHECK(!strcmp(rows[r].tag, "illustrative"));   /* nothing here is an observed value */
        if (!strcmp(rows[r].label, "MASS")) saw_mass = 1;
    }
    CHECK(!saw_mass);   /* a drawn mass is never a row */
    /* a catalog object with no published mass says so, and gives no number */
    bh_object bare;
    memset(&bare, 0, sizeof bare);
    bare.preset = "bare"; bare.name = "Bare"; bare.type = "quasar"; bare.group = "supermassive";
    bhf_pool_build(&pool, &bare);
    n = bhf_rows(&pool, &si, 90, rows, BHF_MAX_ROWS);
    saw_mass = 0;
    for (int r = 0; r < n; r++)
        if (!strcmp(rows[r].label, "MASS")) { saw_mass = 1; CHECK(!strcmp(rows[r].value, "not measured")); }
    CHECK(saw_mass);
    bare.preset = "1e-1740";
    bhf_pool_build(&pool, &bare);
    n = bhf_rows(&pool, &si, 90, rows, BHF_MAX_ROWS);
    saw_mass = 0;
    for (int r = 0; r < n; r++)
        if (!strcmp(rows[r].label, "MASS")) {
            saw_mass = 1;
            CHECK(strstr(rows[r].value, "5 Suns") && strstr(rows[r].method, "no dynamical mass"));
        }
    CHECK(saw_mass);
    bhf_pool_build(&pool, NULL);
    /* nothing to show for a bare scene without values: rows are omitted, never blank */
    bhf_scene_info none;
    memset(&none, 0, sizeof none);
    none.jet = -1;
    CHECK(bhf_rows(&pool, &none, 90, rows, BHF_MAX_ROWS) == 0);
}

static int pool_has(const char *text)
{
    for (int i = 0; i < pool.n; i++) if (strstr(pool.items[i].text, text)) return 1;
    return 0;
}

/* The host line is a plain sentence: no catalog remarks, no repeated constellation. */
static void test_host_sentence(void)
{
    bhf_pool_build(&pool, bh_object_find("ton-618"));
    CHECK(pool_has("Its host galaxy has not been resolved."));
    bhf_pool_build(&pool, bh_object_find("m87-star"));
    CHECK(pool_has("It lives in M87, Virgo cluster."));
    bhf_pool_build(&pool, bh_object_find("sagittarius-a-star"));
    CHECK(pool_has("It lives in the center of the Milky Way."));
    for (size_t k = 0; k < NOBJ; k++) {
        bhf_pool_build(&pool, obj_at(k));
        CHECK(!pool_has("not re-verified") && !pool_has("It lives in host") && !pool_has("entre."));
    }
}

static void test_rows_m87(void)
{
    const bh_object *o = bh_object_find("m87-star");
    CHECK(o != NULL);
    if (!o) return;
    bhf_pool_build(&pool, o);
    bhf_row rows[BHF_MAX_ROWS];
    bhf_scene_info si = { .mass_msun = 6.5e9, .has_spin = 1, .spin = 0.6f, .spin_basis = "drawn", .has_view = 1, .view_deg = 73, .accretion = "riaf", .jet = 1 };
    int n = bhf_rows(&pool, &si, 100, rows, BHF_MAX_ROWS);
    const bhf_row *mass = NULL, *spin = NULL, *view = NULL, *emission = NULL, *epoch = NULL;
    for (int i = 0; i < n; i++) {
        if (!strcmp(rows[i].label, "MASS")) mass = &rows[i];
        if (!strcmp(rows[i].label, "SPIN")) spin = &rows[i];
        if (!strcmp(rows[i].label, "VIEW ANGLE")) view = &rows[i];
        if (!strcmp(rows[i].label, "OBSERVED EMISSION")) emission = &rows[i];
        if (!strcmp(rows[i].label, "EMISSION EPOCH")) epoch = &rows[i];
    }
    CHECK(mass && !strcmp(mass->tag, "measured") && strstr(mass->value, "Suns"));
    CHECK(spin && !strcmp(spin->tag, "illustrative"));   /* M87* has no measured spin: the drawn one says so */
    CHECK(view && !strcmp(view->tag, "estimated"));
    CHECK(emission && !strcmp(emission->tag, "measured"));
    CHECK(epoch && !strcmp(epoch->value, "2017 EHT campaign"));
    si.spin_basis = "model";
    si.view_deg = 0;
    n = bhf_rows(&pool, &si, 100, rows, BHF_MAX_ROWS);
    view = NULL;
    for (int i = 0; i < n; i++)
        if (!strcmp(rows[i].label, "VIEW ANGLE")) view = &rows[i];
    CHECK(view && !strcmp(view->tag, "illustrative") && strstr(view->value, "0 deg"));
    CHECK(spin && !strcmp(spin->tag, "illustrative") && strstr(spin->method, "preset or default model"));
    char t[400];
    bhf_row_text(mass, t, sizeof t);
    CHECK(strstr(t, "[measured]") != NULL);
    /* method text is clipped to the budget */
    n = bhf_rows(&pool, &si, 30, rows, BHF_MAX_ROWS);
    for (int i = 0; i < n; i++) CHECK(strlen(rows[i].method) <= 30);
    n = bhf_rows(&pool, &si, 0, rows, BHF_MAX_ROWS);
    for (int i = 0; i < n; i++) CHECK(rows[i].method[0] == 0);
}

/* TON 618 has no measured spin: the row shows the scene's own value with its
 * sign, as the corner text does, and never as measured or estimated. */
static void test_rows_spin_sign(void)
{
    const bh_object *o = bh_object_find("ton-618");
    CHECK(o != NULL);
    if (!o) return;
    bhf_pool_build(&pool, o);
    bhf_row rows[BHF_MAX_ROWS];
    static const struct { float spin; const char *basis, *value; } cases[] = {
        { -0.9f, "model", "a/M = -0.9" }, { 0.9f, "model", "a/M = 0.9" },
        { -0.9f, "set", "a/M = -0.9" }, { -0.9f, "est", "a/M = -0.9" },
    };
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        bhf_scene_info si = { .mass_msun = 6.6e10, .has_spin = 1, .spin = cases[c].spin, .spin_basis = cases[c].basis, .accretion = "disk", .jet = 1 };
        int n = bhf_rows(&pool, &si, 100, rows, BHF_MAX_ROWS), seen = 0;
        for (int i = 0; i < n; i++) {
            if (strcmp(rows[i].label, "SPIN")) continue;
            seen++;
            CHECK(!strcmp(rows[i].value, cases[c].value));
            CHECK(!strcmp(rows[i].tag, "illustrative"));
            CHECK(!strstr(rows[i].method, "catalog"));
        }
        CHECK(seen == 1);
    }
}

static void test_missing_fields(void)
{
    /* an object with no enrichment record and no catalog mass: the panel still has notes, looks and rows */
    const bh_object *bare = NULL;
    for (size_t i = 0; i < NOBJ && !bare; i++)
        if (!bhf_enrichment_for(obj_at(i)) && obj_at(i)->mass_msun <= 0) bare = obj_at(i);
    if (!bare)
        for (size_t i = 0; i < NOBJ && !bare; i++)
            if (!bhf_enrichment_for(obj_at(i))) bare = obj_at(i);
    CHECK(bare != NULL);
    if (!bare) return;
    bhf_pool_build(&pool, bare);
    CHECK(!pool.has_enrichment);
    CHECK(eligible_count(&pool, BHF_K_NOTE, BHF_PH_NONE, 700) >= 1);
    CHECK(eligible_count(&pool, BHF_K_LOOK, BHF_PH_NONE, 300) >= 2);
    bhf_sched s;
    bhf_sched_init(&s, 7);
    bhf_block b[4];
    int n = bhf_data_blocks(&s, &pool, BHF_WIDE, BHF_PH_NONE, 0.0, b, 4);
    CHECK(n >= 2);   /* look and note at least; no references block is invented */
    for (int i = 0; i < n; i++) CHECK(b[i].text[0] && strcmp(b[i].head, "REFERENCES") != 0);
    bhf_row rows[BHF_MAX_ROWS];
    bhf_scene_info si;
    memset(&si, 0, sizeof si);
    si.jet = -1;
    int nr = bhf_rows(&pool, &si, 80, rows, BHF_MAX_ROWS);
    for (int i = 0; i < nr; i++) CHECK(rows[i].value[0] && valid_tag(rows[i].tag));
    /* an unknown id gets neither enrichment nor data columns */
    bh_object ghost;
    memset(&ghost, 0, sizeof ghost);
    ghost.name = "Ghost"; ghost.type = "Test"; ghost.catalog_id = "no-such-object"; ghost.confidence = "candidate";
    CHECK(bhf_enrichment_for(&ghost) == NULL && bhf_data_for(&ghost) == NULL);
    bhf_pool_build(&pool, &ghost);
    CHECK(pool.n > 0);
}

static void test_deterministic(void)
{
    const bh_object *o = bh_object_find("cygnus-x-1");
    CHECK(o != NULL);
    bhf_pool_build(&pool, o);
    bhf_pool_build(&pool2, o);
    bhf_sched a, b, c;
    bhf_sched_init(&a, 12345);
    bhf_sched_init(&b, 12345);
    bhf_sched_init(&c, 54321);
    int differ = 0;
    for (int i = 0; i < 80; i++) {
        bhf_kind k = (bhf_kind)(i % 2 ? BHF_K_DYK : BHF_K_CAPTION);
        bhf_phase ph = (bhf_phase)(i % BHF_PH_N);
        int x = bhf_pick(&a, &pool, k, ph, 120), y = bhf_pick(&b, &pool2, k, ph, 120), z = bhf_pick(&c, &pool, k, ph, 120);
        CHECK(x == y);
        if (x != z) differ = 1;
    }
    CHECK(differ);   /* the seed matters */
    /* the data screen: same seed and time steps give the same blocks */
    bhf_sched_init(&a, 99);
    bhf_sched_init(&b, 99);
    for (double t = 0; t < 600; t += 7.5) {
        bhf_block x[4], y[4];
        int nx = bhf_data_blocks(&a, &pool, BHF_WIDE, BHF_PH_EDGE, t, x, 4), ny = bhf_data_blocks(&b, &pool2, BHF_WIDE, BHF_PH_EDGE, t, y, 4);
        CHECK(nx == ny);
        for (int i = 0; i < nx && i < ny; i++) CHECK(!strcmp(x[i].text, y[i].text) && !strcmp(x[i].head, y[i].head));
    }
}

static void test_no_repeat(void)
{
    bhf_pool_build(&pool, bh_object_find("m87-star"));
    for (int kk = 0; kk < 2; kk++) {
        bhf_kind k = kk ? BHF_K_DYK : BHF_K_CAPTION;
        int max = 200;
        int elig = eligible_count(&pool, k, BHF_PH_NONE, max);
        CHECK(elig >= 3);
        bhf_sched s;
        bhf_sched_init(&s, 4242);
        int seen[BHF_POOL_MAX];
        memset(seen, 0, sizeof seen);
        for (int i = 0; i < elig; i++) {
            int idx = bhf_pick(&s, &pool, k, BHF_PH_NONE, max);
            CHECK(idx >= 0);
            if (idx < 0) break;
            CHECK(!seen[idx]);          /* no repeat before the eligible set is used up */
            seen[idx] = 1;
        }
        /* then it starts over, and does not repeat the last one straight away */
        int last = -1;
        for (int i = 0; i < elig; i++) last = bhf_pick(&s, &pool, k, BHF_PH_NONE, max);
        int next = bhf_pick(&s, &pool, k, BHF_PH_NONE, max);
        CHECK(next >= 0 && next != last);
    }
    /* the object's own fact leads the did-you-know rotation */
    bhf_sched s;
    bhf_sched_init(&s, 1);
    CHECK(pool.lead[BHF_K_DYK] >= 0);
    CHECK(bhf_pick(&s, &pool, BHF_K_DYK, BHF_PH_NONE, 400) == pool.lead[BHF_K_DYK]);
    /* a held slot returns the same fact until the slot or the shot changes */
    bhf_sched_init(&s, 2);
    int a = bhf_pick_slot(&s, &pool, BHF_K_CAPTION, 5, BHF_PH_NONE, 120);
    CHECK(bhf_pick_slot(&s, &pool, BHF_K_CAPTION, 5, BHF_PH_NONE, 120) == a);
    int b = bhf_pick_slot(&s, &pool, BHF_K_CAPTION, 6, BHF_PH_NONE, 120);
    CHECK(b != a);
    /* a rejected fact counts as shown */
    int r = bhf_pick_slot(&s, &pool, BHF_K_CAPTION, 7, BHF_PH_NONE, 120);
    bhf_reject(&s, BHF_K_CAPTION, r);
    int r2 = bhf_pick_slot(&s, &pool, BHF_K_CAPTION, 7, BHF_PH_NONE, 120);
    CHECK(r2 != r);
    /* nothing fits a zero budget */
    CHECK(bhf_pick(&s, &pool, BHF_K_CAPTION, BHF_PH_NONE, 3) == -1);
}

static void test_phase_aware(void)
{
    bhf_pool_build(&pool, bh_object_find("sagittarius-a-star"));
    bhf_sched s;
    bhf_sched_init(&s, 31);
    for (int ph = 0; ph < BHF_PH_N; ph++) {
        for (int i = 0; i < 12; i++) {
            int idx = bhf_pick(&s, &pool, BHF_K_CAPTION, (bhf_phase)ph, 120);
            CHECK(idx >= 0);
            if (idx < 0) continue;
            CHECK((pool.items[idx].phases >> ph) & 1u);   /* never a line about another shot */
        }
        /* the shot's own line comes up within one pass of the eligible captions */
        bhf_sched t;
        bhf_sched_init(&t, 31);
        int elig = eligible_count(&pool, BHF_K_CAPTION, (bhf_phase)ph, 120), found = 0;
        for (int i = 0; i < elig; i++) {
            int idx = bhf_pick(&t, &pool, BHF_K_CAPTION, (bhf_phase)ph, 120);
            if (idx >= 0 && pool.items[idx].phases == (1u << ph)) found = 1;
        }
        CHECK(found);
    }
    /* the look line changes at once when the shot changes, inside one slot */
    bhf_sched_init(&s, 8);
    int a = bhf_pick_slot(&s, &pool, BHF_K_LOOK, 3, BHF_PH_DREAD, 300);
    int b = bhf_pick_slot(&s, &pool, BHF_K_LOOK, 3, BHF_PH_PLUNGE, 300);
    CHECK(a >= 0 && b >= 0 && a != b);
    CHECK((pool.items[a].phases >> BHF_PH_DREAD) & 1u && (pool.items[b].phases >> BHF_PH_PLUNGE) & 1u);
}

static void test_length_budgets(void)
{
    static const struct { int w, h; } sizes[] = { { 1920, 1080 }, { 1080, 1920 }, { 1200, 1000 }, { 3840, 2160 }, { 720, 1280 } };
    static const char *const ids[] = { "m87-star", "sagittarius-a-star", "cygnus-x-1", "ton-618", "gw150914", "gaia-bh3" };
    for (size_t oi = 0; oi < sizeof ids / sizeof ids[0]; oi++) {
        const bh_object *o = bh_object_find(ids[oi]);
        if (!o) continue;
        bhf_pool_build(&pool, o);
        for (size_t si = 0; si < sizeof sizes / sizeof sizes[0]; si++) {
            bhf_aspect asp = bhf_aspect_of(sizes[si].w, sizes[si].h);
            for (int lay = 0; lay < 3; lay++) {
                bhf_budget bud = bhf_budget_for((bhf_layout)lay, asp);
                bhf_sched s;
                bhf_sched_init(&s, (uint32_t)(oi * 31 + si));
                for (int i = 0; i < 60; i++) {
                    bhf_phase ph = (bhf_phase)(i % BHF_PH_N);
                    int idx = bhf_pick(&s, &pool, BHF_K_CAPTION, ph, bud.caption_chars);
                    if (idx >= 0) CHECK((int)strlen(pool.items[idx].text) <= bud.caption_chars);
                    if (lay != BHF_DUAL_SCENE) {
                        idx = bhf_pick(&s, &pool, BHF_K_DYK, ph, bud.dyk_chars);
                        if (idx >= 0) CHECK((int)strlen(pool.items[idx].text) <= bud.dyk_chars);
                    } else {
                        CHECK(bud.dyk_chars == 0);   /* a dual scene screen shows no did-you-know */
                    }
                }
            }
            bhf_budget dd = bhf_budget_for(BHF_DUAL_DATA, asp);
            bhf_sched s;
            bhf_sched_init(&s, 5);
            for (double t = 0; t < 900; t += 11) {
                bhf_block b[4];
                int n = bhf_data_blocks(&s, &pool, asp, (bhf_phase)((int)(t / 60) % BHF_PH_N), t, b, 4);
                CHECK(n >= 2 && n <= 3);
                for (int i = 0; i < n; i++) {
                    int lim = !strcmp(b[i].head, "WHAT YOU ARE LOOKING AT") ? dd.look_chars
                            : !strcmp(b[i].head, "SCIENCE NOTE") ? dd.note_chars
                            : !strcmp(b[i].head, "DID YOU KNOW") ? dd.dyk_chars
                            : !strcmp(b[i].head, "REFERENCES") ? 2 * dd.ref_chars + 2 : 0;
                    CHECK(lim > 0 && (int)strlen(b[i].text) <= lim);
                    CHECK(printable(b[i].text));
                }
            }
        }
    }
}

static void test_rotation_no_repeat_over_time(void)
{
    /* the did-you-know/reference line over a long run: no fact twice in a row, and no fact again
     * until the pool of that kind has cycled */
    bhf_pool_build(&pool, bh_object_find("m87-star"));
    bhf_sched s;
    bhf_sched_init(&s, 77);
    bhf_budget bud = bhf_budget_for(BHF_DUAL_DATA, BHF_WIDE);
    char prev[BHF_BLOCK_MAX] = "";
    char seen[400][BHF_BLOCK_MAX];
    int nseen = 0, repeats_early = 0;
    for (long slot = 0; slot < 120; slot += 2) {   /* even slots are did-you-know turns */
        bhf_block b[4];
        int n = bhf_data_blocks(&s, &pool, BHF_WIDE, BHF_PH_NONE, (double)slot * bud.dyk_s, b, 4);
        for (int i = 0; i < n; i++) {
            if (strcmp(b[i].head, "DID YOU KNOW")) continue;
            CHECK(strcmp(prev, b[i].text) != 0);
            snprintf(prev, sizeof prev, "%s", b[i].text);
            for (int j = 0; j < nseen; j++) if (!strcmp(seen[j], b[i].text)) repeats_early++;
            if (nseen < 400) snprintf(seen[nseen++], BHF_BLOCK_MAX, "%s", b[i].text);
        }
    }
    CHECK(nseen >= 50);
    CHECK(repeats_early == 0);   /* 60 turns, the pool has more eligible facts than that */
}

static void test_note_in_order(void)
{
    const bh_object *o = bh_object_find("m87-star");
    bhf_pool_build(&pool, o);
    if (!pool.has_enrichment) return;   /* catalog audit data not in this tree */
    bhf_sched s;
    bhf_sched_init(&s, 3);
    bhf_block b[4];
    int n = bhf_data_blocks(&s, &pool, BHF_WIDE, BHF_PH_NONE, 0.0, b, 4);
    const char *note = NULL;
    char first[BHF_BLOCK_MAX];
    for (int i = 0; i < n; i++) if (!strcmp(b[i].head, "SCIENCE NOTE")) note = b[i].text;
    CHECK(note && !strncmp(note, "The EHT measured", 16));
    snprintf(first, sizeof first, "%s", note ? note : "");   /* the note starts at its first sentence */
    bhf_budget bud = bhf_budget_for(BHF_DUAL_DATA, BHF_WIDE);
    n = bhf_data_blocks(&s, &pool, BHF_WIDE, BHF_PH_NONE, bud.note_s + 0.1, b, 4);
    const char *page2 = NULL;
    for (int i = 0; i < n; i++) if (!strcmp(b[i].head, "SCIENCE NOTE")) page2 = b[i].text;
    CHECK(page2 && strcmp(page2, first) != 0);       /* the next page follows */
}

int main(void)
{
    test_basics();
    test_every_object_pool();
    test_host_sentence();
    test_rows_m87();
    test_rows_spin_sign();
    bhf_pool_build(&pool, bh_object_find("gaia-bh27"));
    CHECK(pool.obj && !strcmp(pool.obj->confidence, "candidate"));
    CHECK(pool.has_enrichment && strstr(pool.obj->caption, "candidate"));
    bhf_row gaia_rows[20];
    int gaia_count = bhf_rows(&pool, NULL, 90, gaia_rows, 20);
    int estimated_mass = 0;
    for (int i = 0; i < gaia_count; i++)
        if (!strcmp(gaia_rows[i].label, "MASS"))
            estimated_mass = strstr(gaia_rows[i].value, "8.9") &&
                             !strcmp(gaia_rows[i].tag, "estimated");
    CHECK(estimated_mass);
    for (int j = 0; j < pool.n; j++)
        CHECK(!strstr(pool.items[j].text, "the nearest known"));
    test_missing_fields();
    test_deterministic();
    test_no_repeat();
    test_phase_aware();
    test_length_budgets();
    test_rotation_no_repeat_over_time();
    test_note_in_order();
    if (fails) { fprintf(stderr, "%d failure(s)\n", fails); return 1; }
    puts("fact engine: ok");
    return 0;
}
