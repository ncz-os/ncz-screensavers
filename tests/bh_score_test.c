/* SPDX-License-Identifier: Apache-2.0 */
/* cc -std=c11 -Isrc tests/bh_score_test.c src/bh_score.c -o t && ./t */
#include <stdio.h>
#include <string.h>
#include "bh_score.h"

static int failed;
static void is(int got, const char *want, int line)
{
    const char *name = got >= 0 ? bhs_section(got)->name : got == BHS_KEEP ? "keep" : "silence";
    if (strcmp(name, want)) {
        printf("line %d: got %s, want %s\n", line, name, want);
        failed++;
    }
}
#define IS(got, want) is((got), (want), __LINE__)
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static long len(const BhScore *s) { return bhs_section(s->section)->frames; }
static int bar(BhScore *s) { return bhs_boundary(s, bhs_section(s->section)->bar, false); }
static int end(BhScore *s) { return bhs_boundary(s, len(s), true); }

int main(void)
{
    BhScore s;

    /* A scene program: start, event, one-shot with after = none, event back. */
    bhs_init(&s);
    bhs_scene(&s, "single");
    IS(bhs_boundary(&s, 0, false), "home");
    CHECK(bhs_event(&s, "camera-approaching"));
    IS(bar(&s), "arrival");
    IS(bar(&s), "keep");
    IS(end(&s), "silence");              /* never repeat a one-shot */
    IS(bhs_boundary(&s, 512, false), "keep");
    CHECK(bhs_event(&s, "after-event"));
    IS(bhs_boundary(&s, 512, false), "home");
    CHECK(!bhs_event(&s, "holes-meet"));

    /* "then" after one pass; a new scene is due at the next call. */
    bhs_init(&s);
    bhs_scene(&s, "quasar");
    IS(bhs_boundary(&s, 0, false), "first-light");
    IS(bar(&s), "keep");
    IS(end(&s), "turning");
    bhs_scene(&s, "single");
    CHECK(s.moved);
    IS(bhs_boundary(&s, 512, false), "home");
    CHECK(!s.moved);

    /* Every scene moves the music to its piece (cue-map.json), whatever was
     * playing: also in the middle of a moment, and in any order. */
    static const char *const themes[][2] = {
        {"single", "19-sgr-a"},        {"galaxy-zoom", "19-sgr-a"},     {"supernova-remnant", "19-sgr-a"},
        {"xray-binary", "j1-v404"},    {"binary", "t1-andromeda"},      {"three-body", "t1-andromeda"},
        {"precessing-jets", "t1-andromeda"}, {"colliding-winds", "t1-andromeda"}, {"quasar", "a1-ton618"},
        {"wormhole", "a1-ton618"},     {"tidal-disruption", "s1-asassn"}, {"birth-neutron", "x2-crab"},
        {"merger", "d1-s2"},           {"magnetar", "x2-crab"},           {"birth-collapse", "d1-s2"},
        {"core-collapse", "d1-s2"},    {"type-ia", "d1-s2"},            {"grb", "d1-s2"},
        {"pulsar", "x2-crab"},
    };
    enum { N = sizeof themes / sizeof themes[0] };
    for (int from = 0; from < N; from++)
        for (int to = 0; to < N; to++) {
            bhs_init(&s);
            bhs_scene(&s, themes[from][0]);
            bhs_boundary(&s, 0, false);
            if ((to & 1) && from != to) {
                bhs_moment(&s, BHS_READING, true);
                bhs_boundary(&s, 512, false);
            }
            bhs_scene(&s, themes[to][0]);
            bhs_boundary(&s, 512, false);
            if (strcmp(bhs_track(bhs_section(s.section)->track)->id, themes[to][1])) {
                printf("%s -> %s: %s\n", themes[from][0], themes[to][0], bhs_track(bhs_section(s.section)->track)->id);
                failed++;
            }
        }

    /* Every scene, left alone: nothing comes back before the rest of its piece
     * has played, round after round. */
    for (int k = 0; k < N; k++) {
        bhs_init(&s);
        bhs_scene(&s, themes[k][0]);
        int first = bhs_boundary(&s, 0, false), track = bhs_section(first)->track, size = 0;
        for (int i = 0; i < bhs_section_count(); i++)
            size += bhs_section(i)->track == track && bhs_section(i)->walk;
        uint64_t round = (uint64_t)1 << first;
        int got = 1, prev = first;
        for (int i = 1; i < 4 * size; i++) {
            int next = end(&s);
            CHECK(next >= 0 && next != prev && bhs_section(next)->walk && bhs_section(next)->track == track);
            if (next < 0) break;
            if (got == size) got = 0, round = 0;
            if (round >> next & 1) printf("%s repeats %s after %d of %d\n", themes[k][0], bhs_section(next)->name, got, size), failed++;
            round |= (uint64_t)1 << next;
            got++;
            prev = next;
        }
    }

    /* Ambience only follows the scene like Auto does. */
    bhs_init(&s);
    bhs_scene(&s, "quasar");
    bhs_boundary(&s, 0, false);
    bhs_choose(&s, BHS_AMBIENCE);
    CHECK(s.choice == BHS_AMBIENCE && !s.moved);
    IS(bar(&s), "keep");
    bhs_scene(&s, "pulsar");
    IS(bhs_boundary(&s, 512, false), "groove");
    bhs_choose(&s, -7);
    CHECK(s.choice == BHS_FOLLOW);

    /* A chosen piece: all its sections in order, whatever the picture does. */
    for (int t = 0; t < bhs_track_count(); t++) {
        bhs_init(&s);
        bhs_scene(&s, "merger");
        bhs_boundary(&s, 0, false);
        bhs_choose(&s, t);
        CHECK(s.moved);
        int cur = bhs_boundary(&s, 512, false);
        if (cur == BHS_KEEP) cur = s.section;
        CHECK(bhs_section(cur)->track == t);
        int count = 0, played = 1;
        for (int i = 0; i < bhs_section_count(); i++)
            count += bhs_section(i)->track == t && bhs_section(i)->frames >= 5L * BHS_RATE;
        uint64_t seen = (uint64_t)1 << s.section;
        for (int i = 0; i < count - 1; i++) {
            bhs_scene(&s, themes[i % N][0]);
            CHECK(!bhs_event(&s, "holes-meet") && !bhs_phase(&s, "coalescence"));
            bhs_moment(&s, BHS_PILOT, i & 1);
            CHECK(!s.moved);
            IS(bar(&s), "keep");
            int next = end(&s);
            CHECK(next >= 0 && bhs_section(next)->track == t && !(seen >> next & 1));
            if (next >= 0) seen |= (uint64_t)1 << next, played++;
        }
        CHECK(played == count);
        /* Following the scene again. */
        bhs_moment(&s, BHS_PILOT, false);
        bhs_scene(&s, "pulsar");
        bhs_choose(&s, -1);
        int back = bhs_boundary(&s, 512, false);
        CHECK(strcmp(bhs_track(bhs_section(back >= 0 ? back : s.section)->track)->id, "x2-crab") == 0);
    }

    /* A moment still up after a new scene waits until it is asked for again. */
    bhs_init(&s);
    bhs_scene(&s, "single");
    bhs_boundary(&s, 0, false);
    bhs_moment(&s, BHS_READING, true);
    IS(bar(&s), "surface");
    bhs_scene(&s, "pulsar");
    IS(bhs_boundary(&s, 512, false), "groove");
    bhs_moment(&s, BHS_READING, false);
    bhs_moment(&s, BHS_READING, true);
    IS(bar(&s), "surface");

    /* The three neutron-star scenes share the Crab but each starts elsewhere. */
    static const char *const crab_scene[][2] = {{"pulsar", "groove"}, {"magnetar", "drop-1"}, {"birth-neutron", "breakdown"}};
    for (int k = 0; k < 3; k++) {
        bhs_init(&s);
        bhs_scene(&s, crab_scene[k][0]);
        IS(bhs_boundary(&s, 0, false), crab_scene[k][1]);
    }
    /* The neutron-star merger's stages. */
    bhs_init(&s);
    bhs_scene(&s, "birth-neutron");
    bhs_boundary(&s, 0, false);
    CHECK(bhs_phase(&s, "tidal tails"));
    IS(bar(&s), "drive");
    CHECK(bhs_phase(&s, "collapse"));
    IS(bar(&s), "drop-2");
    IS(end(&s), "drop-3");

    /* The merger follows the engine's own stage names. */
    bhs_init(&s);
    bhs_scene(&s, "merger");
    IS(bhs_boundary(&s, 0, false), "two-hearts");
    CHECK(bhs_phase(&s, "inspiral"));    /* the stage it starts in */
    IS(bar(&s), "keep");
    IS(end(&s), "circling");             /* one pass each */
    IS(end(&s), "spiral");
    CHECK(bhs_phase(&s, "coalescence") && !bhs_phase(&s, "coalescence"));
    IS(bar(&s), "flash");
    CHECK(bhs_phase(&s, "ringdown and remnant"));
    IS(bar(&s), "kilonova");
    /* The next round: what has been heard does not come back yet. */
    CHECK(bhs_phase(&s, "inspiral"));
    IS(bar(&s), "keep");
    IS(end(&s), "magnetar-tail");

    /* The pulsar goes through the whole Crab: the drive's event never comes,
     * so nothing waits for it. */
    bhs_init(&s);
    bhs_scene(&s, "pulsar");
    IS(bhs_boundary(&s, 0, false), "groove");
    static const char *const crab[] = {"drive", "drop-1", "breakdown", "drop-2", "drop-3", "groove", "drive"};
    for (int i = 0; i < 7; i++) IS(end(&s), crab[i]);

    /* Wormhole: the throat, then the far side. */
    bhs_init(&s);
    bhs_scene(&s, "wormhole");
    IS(bhs_boundary(&s, 0, false), "wormhole-near");
    CHECK(!bhs_phase(&s, "throat ahead 12.0 km"));
    CHECK(bhs_phase(&s, "in the throat"));
    IS(bar(&s), "wormhole-throat");
    IS(end(&s), "wormhole-far-side");

    /* A moment: on the next bar, holds its minimum, then the scene again. */
    bhs_init(&s);
    bhs_scene(&s, "binary");
    IS(bhs_boundary(&s, 0, false), "under-way");
    bhs_moment(&s, BHS_READING, true);
    IS(bar(&s), "surface");
    IS(end(&s), "flute");
    bhs_moment(&s, BHS_PILOT, true);     /* higher priority takes over */
    IS(bar(&s), "glide");
    bhs_moment(&s, BHS_PILOT, false);
    IS(bhs_boundary(&s, BHS_RATE, false), "keep");
    IS(bhs_boundary(&s, 10L * BHS_RATE, false), "surface"); /* reading is still open */
    bhs_moment(&s, BHS_READING, false);
    IS(bhs_boundary(&s, 11L * BHS_RATE, false), "open-country"); /* under-way was just heard */

    /* A lower moment waits for the running one. */
    bhs_moment(&s, BHS_PILOT, true);
    IS(bar(&s), "glide");
    bhs_moment(&s, BHS_DRIFT, true);
    IS(bhs_boundary(&s, 20L * BHS_RATE, false), "keep");

    /* "too close" leaves through held-breath. */
    bhs_init(&s);
    bhs_scene(&s, "single");
    bhs_moment(&s, BHS_TOO_CLOSE, true);
    IS(bhs_boundary(&s, 0, false), "something");
    IS(end(&s), "closing-in");
    bhs_moment(&s, BHS_TOO_CLOSE, false);
    IS(bhs_boundary(&s, 11L * BHS_RATE, false), "held-breath");
    IS(bar(&s), "keep");
    IS(end(&s), "home");

    /* One-time moment switched off right after it started still plays. */
    bhs_init(&s);
    bhs_scene(&s, "single");
    bhs_moment(&s, BHS_FIRST_LAUNCH, true);
    IS(bhs_boundary(&s, 0, false), "arrival");
    bhs_moment(&s, BHS_FIRST_LAUNCH, false);
    IS(bar(&s), "keep");
    IS(end(&s), "home");

    /* Tables: every section is inside its track, whole bars or longer. */
    for (int i = 0; i < bhs_section_count(); i++) {
        const BhsSection *x = bhs_section(i);
        CHECK(x->frames > 0 && x->bar > 0 && x->track >= 0 && x->track < bhs_track_count());
    }
    CHECK(strstr(bhs_credit(), "CC BY 4.0"));
    /* A stage text longer than the buffer is cut, terminated, and counted once. */
    char lng[200];
    memset(lng, 'x', sizeof lng - 1);
    lng[sizeof lng - 1] = 0;
    bhs_init(&s);
    bhs_scene(&s, "merger");
    CHECK(!bhs_phase(&s, lng));
    CHECK(strlen(s.phase) == sizeof s.phase - 1);
    CHECK(!bhs_phase(&s, lng));

    /* A one-time request waits for its boundary, however late, then ends. */
    bhs_init(&s);
    bhs_scene(&s, "single");
    bhs_boundary(&s, 0, false);
    bhs_moment_once(&s, BHS_FIRST_LAUNCH);
    IS(bar(&s), "arrival");
    CHECK(!s.wanted);
    bhs_moment_once(&s, BHS_FIRST_LAUNCH); /* asked again while it plays */
    IS(bar(&s), "keep");
    CHECK(!s.wanted);
    IS(end(&s), "home");

    printf("%s\n", failed ? "FAILED" : "ok");
    return failed != 0;
}
