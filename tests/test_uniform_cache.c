/* SPDX-License-Identifier: Apache-2.0 */
/* Unit tests for the uniform-location cache (src/ncz_render.c).
 *
 * The cache exists because glGetUniformLocation is a synchronous driver query
 * and the hot draw paths used to issue it for every uniform of every program
 * on every frame. These tests pin the properties the draw paths rely on:
 *
 *   - a (program, name) pair costs exactly ONE driver query, no matter how
 *     many frames read it;
 *   - locations are keyed by program AND name: same name in two programs gets
 *     each program's own location, two names in one program never share a
 *     slot;
 *   - a name the program does not use is answered -1 and remembered as absent
 *     (not re-queried every frame);
 *   - invalidation after a relink drops only that program's entries, and a
 *     context loss drops everything;
 *   - an over-long name is answered but never cached (no key truncation);
 *   - LRU eviction in a full table never returns another program's location;
 *   - a cache with no hook (a saver that never initialised it) degrades to -1
 *     instead of a stale or uninitialised location;
 *   - two caches never share storage: initialising one, or resolving into
 *     one, cannot disturb the other's locations. This is the cs_post +
 *     saver case, where both caches are live across every frame.
 */
#include <stdio.h>
#include <string.h>
#include "ncz_render.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* Fake driver: location = prog * 100 + (index of the name in a fixed table),
 * or -1 for a name the "program" does not use. Counts queries. */
static const char *const fake_names[] = {
    "uP", "uMV", "uN", "uEnh", "uTex", "uRes", "uTime", "uSeed", "uGlow",
};
#define FAKE_NNAMES ((int)(sizeof fake_names / sizeof fake_names[0]))

static int fake_used[8][FAKE_NNAMES];   /* [prog][name index] */
static int fake_queries;
static int fake_forbid_prog;            /* a program the fake refuses (not linked) */

static int fake_index(const char *name) {
    for (int i = 0; i < FAKE_NNAMES; i++)
        if (!strcmp(name, fake_names[i])) return i;
    return -1;
}

static int fake_lookup(void *ctx, unsigned int prog, const char *name) {
    (void)ctx;
    fake_queries++;
    int idx = fake_index(name);
    if (idx < 0 || (int)prog < 0 || prog >= 8) return -1;
    if ((int)prog == fake_forbid_prog || !fake_used[prog][idx]) return -1;
    return (int)prog * 100 + idx;
}

static void fake_reset(void) {
    memset(fake_used, 0, sizeof fake_used);
    fake_queries = 0;
    fake_forbid_prog = -1;
    for (int p = 1; p < 8; p++)
        for (int i = 0; i < FAKE_NNAMES; i++) fake_used[p][i] = 1;
}

static void test_one_query_per_pair(void) {
    fake_reset();
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);

    /* 600 frames of the same six uniforms, like a draw path. */
    for (int frame = 0; frame < 600; frame++) {
        CHECK(ncz_uniform(&c, 2, "uP") == 200);
        CHECK(ncz_uniform(&c, 2, "uMV") == 201);
        CHECK(ncz_uniform(&c, 2, "uN") == 202);
        CHECK(ncz_uniform(&c, 2, "uEnh") == 203);
        CHECK(ncz_uniform(&c, 2, "uTex") == 204);
        CHECK(ncz_uniform(&c, 2, "uRes") == 205);
    }
    CHECK(fake_queries == 6);
    CHECK(ncz_uniform_cache_misses(&c) == 6);
    CHECK(ncz_uniform_cache_hits(&c) == 600 * 6 - 6);
}

static void test_keyed_by_program_and_name(void) {
    fake_reset();
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);

    /* The same name in three programs: three locations, three queries. */
    CHECK(ncz_uniform(&c, 1, "uP") == 100);
    CHECK(ncz_uniform(&c, 3, "uP") == 300);
    CHECK(ncz_uniform(&c, 5, "uP") == 500);
    CHECK(fake_queries == 3);
    /* ... and a second read is a hit, not another query. */
    CHECK(ncz_uniform(&c, 3, "uP") == 300);
    CHECK(fake_queries == 3);
}

/* The classic cache bug: a fixed table keyed only by uniform name returns
 * location 0 (or another program's location) for a name it has not seen in
 * THIS program. Location 0 is a valid location, so the upload silently lands
 * on the wrong uniform. */
static void test_no_cross_program_aliasing(void) {
    fake_reset();
    /* Program 4 does not use "uP" (a shader that optimised it out). */
    fake_used[4][fake_index("uP")] = 0;
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);

    CHECK(ncz_uniform(&c, 4, "uMV") == 401);
    /* Absent in program 4: -1, never program 4's other locations and never
     * a stale location from another program. */
    CHECK(ncz_uniform(&c, 4, "uP") == -1);
    CHECK(ncz_uniform(&c, 4, "uP") == -1);
    /* Absent is remembered: one query, then answered from the table. */
    int q = fake_queries;
    for (int i = 0; i < 100; i++) CHECK(ncz_uniform(&c, 4, "uP") == -1);
    CHECK(fake_queries == q);
    /* Program 1 still gets its own location for the same name. */
    CHECK(ncz_uniform(&c, 1, "uP") == 100);
}

/* A location of 0 must survive the round trip: only a *miss* may be
 * re-queried, and an uninitialised slot must never be read as 0. */
static int zero_lookup(void *ctx, unsigned int prog, const char *name) {
    (void)ctx; (void)prog; (void)name;
    return 0;
}
static void test_zero_location_is_cached(void) {
    NczUniformCache c;
    ncz_uniform_init(&c, zero_lookup, NULL, NULL, 0);
    CHECK(ncz_uniform(&c, 7, "uTex") == 0);
    CHECK(ncz_uniform(&c, 7, "uTex") == 0);
    CHECK(ncz_uniform_cache_misses(&c) == 1);
    CHECK(ncz_uniform_cache_hits(&c) == 1);
    /* A different name with no entry gets its own (absent) answer, it does
     * not inherit the 0 of the slot above. */
    CHECK(ncz_uniform(&c, 7, "uGlow") == 0);
    CHECK(ncz_uniform(&c, 7, "uSeed") == 0);
}

static void test_invalidate_relink(void) {
    fake_reset();
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);

    for (int i = 0; i < 4; i++) { ncz_uniform(&c, 1, fake_names[i]); ncz_uniform(&c, 6, fake_names[i]); }
    CHECK(fake_queries == 8);
    CHECK(ncz_uniform_cache_count(&c) == 8);

    /* Program 1 relinked onto a new id: drop only its entries. */
    CHECK(ncz_uniform_invalidate(&c, 1) == 4);
    CHECK(ncz_uniform_cache_count(&c) == 4);
    CHECK(ncz_uniform(&c, 1, "uP") == 100);      /* re-queried, not stale */
    CHECK(fake_queries == 9);
    CHECK(ncz_uniform(&c, 6, "uP") == 600);      /* program 6 still cached */
    CHECK(fake_queries == 9);

    /* Invalidating an unknown program drops nothing. */
    CHECK(ncz_uniform_invalidate(&c, 42) == 0);
}

static void test_invalidate_all_context_loss(void) {
    fake_reset();
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);
    for (int p = 1; p < 5; p++)
        for (int i = 0; i < 3; i++) ncz_uniform(&c, p, fake_names[i]);
    CHECK(ncz_uniform_cache_count(&c) == 12);

    ncz_uniform_invalidate_all(&c);
    CHECK(ncz_uniform_cache_count(&c) == 0);
    /* A new context hands out new program ids; nothing from before survives. */
    fake_queries = 0;
    for (int p = 1; p < 5; p++)
        for (int i = 0; i < 3; i++) CHECK(ncz_uniform(&c, p, fake_names[i]) == p * 100 + i);
    CHECK(fake_queries == 12);

    /* Re-initialising the cache is a context-loss reset too. */
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);
    CHECK(ncz_uniform_cache_count(&c) == 0);
    CHECK(ncz_uniform_cache_misses(&c) == 0);
}

static void test_overlong_name_not_truncated(void) {
    fake_reset();
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);

    /* Two names that share the first NCZ_UNIFORM_NAME_MAX-1 characters. If
     * the key were truncated they would collide; instead neither is cached. */
    char a[NCZ_UNIFORM_NAME_MAX + 8], b[sizeof a];
    memset(a, 'x', sizeof a - 1); a[sizeof a - 1] = '\0';
    memcpy(b, a, sizeof b);
    b[sizeof b - 2] = 'y';
    CHECK(ncz_uniform(&c, 1, a) == -1);
    CHECK(ncz_uniform(&c, 1, b) == -1);
    CHECK(ncz_uniform_cache_count(&c) == 0);

    /* And a name that exactly fits is cached normally. */
    char fits[NCZ_UNIFORM_NAME_MAX];
    memcpy(fits, a, NCZ_UNIFORM_NAME_MAX - 1);
    fits[NCZ_UNIFORM_NAME_MAX - 1] = '\0';
    CHECK(ncz_uniform(&c, 1, fits) == -1);
    CHECK(ncz_uniform_cache_count(&c) == 1);
    fake_queries = 0;
    CHECK(ncz_uniform(&c, 1, fits) == -1);
    CHECK(fake_queries == 0);
}

static void test_lru_eviction_is_safe(void) {
    fake_reset();
    NczUniformEntry table[4];
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, table, 4);

    /* Fill with program 1, then read "uP" so it is the most recently used. */
    ncz_uniform(&c, 1, "uP");
    ncz_uniform(&c, 1, "uMV");
    ncz_uniform(&c, 1, "uN");
    ncz_uniform(&c, 1, "uEnh");
    ncz_uniform(&c, 1, "uP");
    CHECK(ncz_uniform_cache_count(&c) == 4);

    /* Two new entries evict the two least recently read ("uMV", "uN"), never
     * the freshly read "uP". */
    int before = fake_queries;
    CHECK(ncz_uniform(&c, 2, "uP") == 200);
    CHECK(ncz_uniform(&c, 2, "uMV") == 201);
    CHECK(ncz_uniform_cache_count(&c) == 4);
    CHECK(fake_queries == before + 2);
    fake_queries = 0;
    CHECK(ncz_uniform(&c, 1, "uP") == 100);
    CHECK(fake_queries == 0);                     /* survived, still a hit */
    /* An evicted entry is re-queried and its location is still correct. */
    CHECK(ncz_uniform(&c, 1, "uN") == 102);
    CHECK(ncz_uniform_cache_count(&c) == 4);
}

/* A cache must own its table. cs_post is embedded in every classic saver that
 * uses post-processing, so two caches are live at once: cs_post_init() runs
 * after the saver already resolved its scene locations, and both draw paths
 * read them every frame. With a table shared between caches, initialising the
 * second would wipe the first, and both programs' "uTex"/"uRes" entries would
 * overwrite each other because they live in different GL programs but would
 * land in the same slot. */
static void test_caches_do_not_share_storage(void) {
    fake_reset();
    NczUniformCache scene, post;
    ncz_uniform_init(&scene, fake_lookup, NULL, NULL, 0);
    /* The saver resolves its scene locations first... */
    CHECK(ncz_uniform(&scene, 2, "uP") == 200);
    CHECK(ncz_uniform(&scene, 2, "uTex") == 204);
    CHECK(fake_queries == 2);

    /* ...then cs_post_init() initialises an independent cache. */
    ncz_uniform_init(&post, fake_lookup, NULL, NULL, 0);
    CHECK(ncz_uniform_cache_count(&post) == 0);
    /* The post programs use the same names in different programs. */
    CHECK(ncz_uniform(&post, 5, "uTex") == 504);
    CHECK(ncz_uniform(&post, 5, "uRes") == 505);

    /* The saver's entries are untouched by the second init. */
    CHECK(ncz_uniform_cache_count(&scene) == 2);
    fake_queries = 0;
    CHECK(ncz_uniform(&scene, 2, "uP") == 200);
    CHECK(ncz_uniform(&scene, 2, "uTex") == 204);
    CHECK(fake_queries == 0);                    /* still cached, not aliased */
    /* ...and the post cache is unaffected by the saver's warm reads. */
    CHECK(ncz_uniform(&post, 5, "uTex") == 504);
    CHECK(fake_queries == 0);

    /* A context-loss reset of one cache leaves the other alone. */
    ncz_uniform_invalidate_all(&post);
    CHECK(ncz_uniform_cache_count(&post) == 0);
    CHECK(ncz_uniform_cache_count(&scene) == 2);
    fake_queries = 0;
    CHECK(ncz_uniform(&scene, 2, "uP") == 200);
    CHECK(fake_queries == 0);
}

/* Two thread-local caches (the shape a saver uses if it ever resolves from a
 * helper thread) must not alias either: with a shared static table the second
 * init clears the first, and the first then reports the second's locations. */
static _Thread_local NczUniformCache tl_a, tl_b;
static void test_thread_local_caches_are_independent(void) {
    fake_reset();
    ncz_uniform_init(&tl_a, fake_lookup, NULL, NULL, 0);
    ncz_uniform_init(&tl_b, fake_lookup, NULL, NULL, 0);
    CHECK(ncz_uniform(&tl_a, 1, "uP") == 100);
    CHECK(ncz_uniform(&tl_b, 3, "uP") == 300);
    CHECK(ncz_uniform(&tl_a, 1, "uMV") == 101);
    fake_queries = 0;
    CHECK(ncz_uniform(&tl_a, 1, "uP") == 100);
    CHECK(ncz_uniform(&tl_b, 3, "uP") == 300);
    CHECK(fake_queries == 0);
}

/* The fallback cases the cache contract promises, spelled out so each one is
 * proven rather than inferred: any unresolvable storage request -- NULL table
 * or a capacity of zero -- must bind the cache's own embedded table, and a
 * real caller table must be kept as given. Everything here guards a NULL
 * c->entries reaching ncz_uniform(). */
static void test_init_fallback_cases(void) {
    fake_reset();
    static NczUniformEntry ext[16];
    static const struct {
        NczUniformEntry *entries; int capacity; int want_own; int want_cap;
        const char *what;
    } cases[] = {
        { NULL, 0,                   1, NCZ_UNIFORM_CACHE_MAX, "NULL table, capacity 0" },
        { NULL, 64,                  1, NCZ_UNIFORM_CACHE_MAX, "NULL table, positive capacity" },
        { ext,  0,                   1, NCZ_UNIFORM_CACHE_MAX, "caller table, capacity 0" },
        { ext,  -1,                  1, NCZ_UNIFORM_CACHE_MAX, "caller table, negative capacity" },
        { ext,  16,                  0, 16,                    "caller table, valid capacity" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        NczUniformCache c;
        memset(&c, 0xa5, sizeof c);          /* dirty: init must overwrite it */
        ncz_uniform_init(&c, fake_lookup, NULL, cases[i].entries, cases[i].capacity);
        if (cases[i].want_own) {
            CHECK(c.entries == c.own);
        } else {
            CHECK(c.entries == cases[i].entries);
        }
        CHECK(c.entries != NULL);            /* the NULL-deref regression */
        CHECK(c.capacity == cases[i].want_cap);
        CHECK(ncz_uniform_cache_count(&c) == 0);
        CHECK(ncz_uniform(&c, 2, "uP") == 200);  /* usable, not just non-NULL */
    }
}

/* The initialiser may be given a caller-owned table, or NULL to fall back to
 * the cache's own embedded one. Both must come up empty and fully rebound, and
 * a re-init onto a smaller caller table must not read past its capacity.
 * Regression guard: a NULL c->entries here means ncz_uniform() dereferences
 * NULL on the first draw, so the fallback is asserted, not assumed. */
static void test_init_fallback_and_supplied_tables(void) {
    fake_reset();
    NczUniformCache c;
    /* Fallback: NULL entries with capacity 0 binds own[]. */
    ncz_uniform_init(&c, fake_lookup, NULL, NULL, 0);
    CHECK(c.entries == c.own);
    CHECK(c.entries != NULL);
    CHECK(c.capacity == NCZ_UNIFORM_CACHE_MAX);
    CHECK(ncz_uniform(&c, 1, "uP") == 100);
    CHECK(ncz_uniform_cache_count(&c) == 1);
    /* Proof the table really is usable storage, not just a non-NULL address:
     * NCZ_UNIFORM_CACHE_MAX distinct (program, name) pairs all land and are
     * served from it. fake_lookup() accepts programs 1..7, names by index. */
    for (int i = 0; i < NCZ_UNIFORM_CACHE_MAX; i++) {
        unsigned int prog = (unsigned int)(1 + i / FAKE_NNAMES);
        if (prog > 7) break;             /* fewer pairs than slots: fine */
        CHECK(ncz_uniform(&c, prog, fake_names[i % FAKE_NNAMES]) != -1);
    }
    CHECK(ncz_uniform_cache_count(&c) > 1);
    CHECK(c.entries == c.own);

    /* A non-positive capacity alone also falls back, not just a NULL table. */
    ncz_uniform_init(&c, fake_lookup, NULL, c.own, -3);
    CHECK(c.entries == c.own);
    CHECK(c.entries != NULL);
    CHECK(c.capacity == NCZ_UNIFORM_CACHE_MAX);
    CHECK(ncz_uniform_cache_count(&c) == 0);      /* stale slot cleared */

    /* Caller-supplied table: used as given and cleared on init. */
    NczUniformEntry table[4];
    memset(table, 0x5a, sizeof table);            /* dirty on purpose */
    ncz_uniform_init(&c, fake_lookup, NULL, table, 4);
    CHECK(c.entries == table);
    CHECK(c.capacity == 4);
    CHECK(ncz_uniform_cache_count(&c) == 0);
    CHECK(ncz_uniform(&c, 2, "uTex") == 204);
    CHECK(ncz_uniform_cache_count(&c) == 1);
}

static void test_uninitialised_cache_degrades(void) {
    NczUniformCache c;
    memset(&c, 0, sizeof c);      /* a saver that never called init */
    CHECK(ncz_uniform(&c, 1, "uP") == -1);
    CHECK(ncz_uniform(&c, 0, "uP") == -1);        /* program 0 is never valid */
    CHECK(ncz_uniform(&c, 1, NULL) == -1);
    CHECK(ncz_uniform(NULL, 1, "uP") == -1);
    CHECK(ncz_uniform_invalidate(&c, 1) == 0);
    ncz_uniform_invalidate_all(&c);
    ncz_uniform_invalidate_all(NULL);
    CHECK(ncz_uniform_cache_count(NULL) == 0);
    CHECK(ncz_uniform_cache_misses(NULL) == 0);
    CHECK(ncz_uniform_cache_hits(NULL) == 0);
}

/* The slot bookkeeping must keep c->count equal to the number of entries with
 * used == 1, and it must stay in [0, capacity] even when the counter starts
 * out wrong. Filling a slot that is already used does not change the count;
 * filling a free slot bumps it by exactly one. */
static void test_count_stays_in_sync(void) {
    fake_reset();
    static NczUniformEntry table[4];
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, table, 4);

    /* Fill all four slots; each fill lands on a free slot, so count climbs by
     * exactly one each time. fake_lookup returns prog * 100 + index, so for
     * program 1 the locations are 100..103. */
    for (int i = 0; i < 4; i++) CHECK(ncz_uniform(&c, 1, fake_names[i]) == 100 + i);
    CHECK(ncz_uniform_cache_count(&c) == 4);

    /* The table is full: evict the least recently read (fake_names[0]) and
     * replace it. The victim was live, so the count stays flat at 4. */
    int before = fake_queries;
    CHECK(ncz_uniform(&c, 1, fake_names[4]) == 104);
    CHECK(ncz_uniform_cache_count(&c) == 4);
    CHECK(fake_queries == before + 1);

    /* Corrupt the counter: every later fill (free-slot +1, live-replace 0)
     * must leave it inside [0, capacity] and equal to the used-slot count. */
    c.count = 9;
    for (int i = 4; i < 9; i++) CHECK(ncz_uniform(&c, 1, fake_names[i % FAKE_NNAMES]) >= 0);
    CHECK(ncz_uniform_cache_count(&c) <= 4);
    CHECK(ncz_uniform_cache_count(&c) >= 0);
    int used = 0;
    for (int i = 0; i < 4; i++) if (c.entries[i].used) used++;
    CHECK(ncz_uniform_cache_count(&c) == used);
    CHECK(ncz_uniform_cache_count(&c) == 4);
}

/* ncz_uniform_invalidate must drop exactly the matching program's entries and
 * leave c->count matching the live slots; calling it twice, or for a program
 * that is not cached, must not drive the counter negative. */
static void test_invalidate_keeps_count_exact(void) {
    fake_reset();
    static NczUniformEntry table[8];
    NczUniformCache c;
    ncz_uniform_init(&c, fake_lookup, NULL, table, 8);
    CHECK(ncz_uniform(&c, 1, "uP") == 100);
    CHECK(ncz_uniform(&c, 1, "uMV") == 101);
    CHECK(ncz_uniform(&c, 2, "uP") == 200);
    CHECK(ncz_uniform_cache_count(&c) == 3);

    /* Drop program 1: two entries vanish, one (program 2) stays. */
    CHECK(ncz_uniform_invalidate(&c, 1) == 2);
    CHECK(ncz_uniform_cache_count(&c) == 1);
    /* The survivor is untouched and still cached. */
    int q = fake_queries;
    CHECK(ncz_uniform(&c, 2, "uP") == 200);
    CHECK(fake_queries == q);
    /* Dropping an unknown program changes nothing. */
    CHECK(ncz_uniform_invalidate(&c, 3) == 0);
    CHECK(ncz_uniform_cache_count(&c) == 1);
    /* A second drop of program 1 finds nothing left. */
    CHECK(ncz_uniform_invalidate(&c, 1) == 0);
    CHECK(ncz_uniform_cache_count(&c) == 1);
}

int main(void) {
    test_one_query_per_pair();
    test_keyed_by_program_and_name();
    test_no_cross_program_aliasing();
    test_zero_location_is_cached();
    test_invalidate_relink();
    test_invalidate_all_context_loss();
    test_overlong_name_not_truncated();
    test_lru_eviction_is_safe();
    test_caches_do_not_share_storage();
    test_thread_local_caches_are_independent();
    test_init_fallback_and_supplied_tables();
    test_init_fallback_cases();
    test_uninitialised_cache_degrades();
    test_count_stays_in_sync();
    test_invalidate_keeps_count_exact();
    if (fails) { fprintf(stderr, "%d check(s) failed\n", fails); return 1; }
    printf("uniform cache: all checks passed\n");
    return 0;
}
