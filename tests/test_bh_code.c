/* SPDX-License-Identifier: Apache-2.0 */
/* Tests for the take-home codes: base32 text, the GF(32) check symbol and
 * the place and moment payloads. */
#include "bh_code.h"
#include "blackhole_scenes.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_check.h"

static const char bh_alpha[33] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

static uint32_t rng_state = 0x13579bdfu;

static uint32_t rng_next(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state;
}

static uint32_t rng_below(uint32_t n)
{
    return rng_next() % n;
}

static void test_format_groups(void)
{
    uint8_t sym[9];
    char text[32];
    int n = 9, w, i;
    for (i = 0; i < n; i++)
        sym[i] = (uint8_t)rng_below(32);
    w = bh_code_format(sym, n, text, sizeof(text));
    BH_CHECK(w == 11);
    BH_CHECK(strlen(text) == 11);
    BH_CHECK(text[5] == '-');
    BH_CHECK(text[6] != '-');
    for (i = 0; i < 11; i++)
        BH_CHECK(i == 5 || (text[i] >= '0' && text[i] <= '9') ||
                  (text[i] >= 'A' && text[i] <= 'Z'));
    /* A short buffer is refused instead of truncated. */
    BH_CHECK(bh_code_format(sym, n, text, 4) == -1);
}

/* The text is groups of five separated by dashes and never ends with a
 * dash, whatever the symbol count is. */
static void test_no_trailing_dash(void)
{
    int n;
    for (n = 1; n <= 20; n++) {
        uint8_t sym[32];
        char text[64];
        int w, i, syms = 0;
        for (i = 0; i < n; i++)
            sym[i] = (uint8_t)rng_below(32);
        w = bh_code_format(sym, n, text, sizeof(text));
        BH_CHECK(w > 0);
        BH_CHECK(strlen(text) == (size_t)w);
        BH_CHECK(text[w - 1] != '-');
        for (i = 0; i < w; i++)
            if (text[i] == '-') {
                BH_CHECK(i > 0 && i + 1 < w);
                BH_CHECK(text[i + 1] != '-');
            }
        /* Every group but the last holds five symbols. */
        syms = 0;
        for (i = 0; i < w; i++) {
            if (text[i] == '-')
                syms = 0;
            else
                syms++;
        }
        BH_CHECK(syms >= 1 && syms <= 5);
        BH_CHECK(syms == ((n + 1) % 5 ? (n + 1) % 5 : 5));
    }
}

/* The longest code the format allows is 30 data symbols plus the check
 * symbol; one symbol more is refused. */
static void test_max_symbols(void)
{
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    uint8_t got[BH_CODE_MAX_SYMBOLS];
    char text[128];
    int n = 0, i, w;
    for (i = 0; i < BH_CODE_MAX_SYMBOLS; i++)
        sym[i] = (uint8_t)rng_below(32);
    w = bh_code_format(sym, BH_CODE_MAX_SYMBOLS, text, sizeof(text));
    BH_CHECK(w > 0);
    BH_CHECK(bh_code_parse(text, got, &n) == BH_CODE_OK);
    BH_CHECK(n == BH_CODE_MAX_SYMBOLS);
    for (i = 0; i < n; i++)
        BH_CHECK(got[i] == sym[i]);
    /* One symbol more is too long: the text of a valid code plus one
     * extra symbol is refused. */
    {
        uint8_t over[BH_CODE_MAX_SYMBOLS];
        int n2 = 0;
        char long_text[160];
        for (i = 0; i < BH_CODE_MAX_SYMBOLS; i++)
            over[i] = (uint8_t)rng_below(32);
        w = bh_code_format(over, BH_CODE_MAX_SYMBOLS, text, sizeof(text));
        BH_CHECK(w > 0);
        strcpy(long_text, text);
        long_text[w] = bh_alpha[rng_below(32)];
        long_text[w + 1] = '\0';
        BH_CHECK(bh_code_parse(long_text, got, &n2) == BH_CODE_BAD_LENGTH);
    }
}

static void test_roundtrip_random(void)
{
    int iter;
    for (iter = 0; iter < 10000; iter++) {
        uint8_t sym[16], got[32];
        char text[64];
        int n = 9 + (int)rng_below(8);   /* 9..16 data symbols */
        int gotn = 0, w, i;
        for (i = 0; i < n; i++)
            sym[i] = (uint8_t)rng_below(32);
        w = bh_code_format(sym, n, text, sizeof(text));
        BH_CHECK(w > 0);
        BH_CHECK(bh_code_parse(text, got, &gotn) == BH_CODE_OK);
        BH_CHECK(gotn == n);
        for (i = 0; i < n; i++)
            BH_CHECK(got[i] == sym[i]);
    }
}

/* Lower case, spaces instead of dashes and O/I/L instead of 0/1 all read
 * back as the same code. */
static void test_lenient_input(void)
{
    uint8_t sym[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    char text[64], lenient[64];
    uint8_t got[32];
    int n = 10, gotn = 0, i;
    BH_CHECK(bh_code_format(sym, n, text, sizeof(text)) > 0);
    for (i = 0; text[i]; i++) {
        int c = text[i];
        if (c == '-') {
            lenient[i] = ' ';
            continue;
        }
        if (c >= 'A' && c <= 'Z')
            c = c - 'A' + 'a';
        if (c == '0')
            c = 'o';
        else if (c == '1')
            c = 'i';
        lenient[i] = (char)c;
    }
    lenient[strlen(text)] = '\0';
    BH_CHECK(bh_code_parse(lenient, got, &gotn) == BH_CODE_OK);
    BH_CHECK(gotn == n);
    for (i = 0; i < n; i++)
        BH_CHECK(got[i] == sym[i]);

    /* 'L' is read as 1 as well. */
    {
        uint8_t one[1] = { 1 };
        uint8_t out[4];
        int cnt = 0;
        char hand[3];
        uint8_t check = bh_code_check(one, 1);
        hand[0] = 'L';
        hand[1] = bh_alpha[check];
        hand[2] = '\0';
        BH_CHECK(bh_code_parse(hand, out, &cnt) == BH_CODE_OK);
        BH_CHECK(cnt == 1);
        BH_CHECK(out[0] == 1);
    }
}

static void test_detects_typos(void)
{
    int code;
    for (code = 0; code < 200; code++) {
        uint8_t sym[16];
        char text[64];
        int n = 9 + (int)rng_below(8);
        int total, i;
        for (i = 0; i < n; i++)
            sym[i] = (uint8_t)rng_below(32);
        BH_CHECK(bh_code_format(sym, n, text, sizeof(text)) > 0);
        total = n + 1;
        /* Every single symbol substitution is caught. */
        for (i = 0; i < total; i++) {
            int pos, k;
            uint8_t got[32];
            int gotn = 0;
            char broken[64];
            strcpy(broken, text);
            pos = i + i / 5;   /* one dash before every group of five */
            {
                int c = broken[pos];
                int v = 0;
                while (bh_alpha[v] != c)
                    v++;
                broken[pos] = bh_alpha[(v + 1 + (int)rng_below(31)) % 32];
                BH_CHECK(broken[pos] != c);
                BH_CHECK(bh_code_parse(broken, got, &gotn) == BH_CODE_TYPO);
            }
            (void)k;
        }
        /* Every swap of two adjacent unequal symbols is caught. */
        for (i = 0; i + 1 < total; i++) {
            int pa = i + i / 5, pb = (i + 1) + (i + 1) / 5;
            uint8_t got[32];
            int gotn = 0;
            char broken[64];
            if (text[pa] == text[pb])
                continue;
            strcpy(broken, text);
            {
                char t = broken[pa];
                broken[pa] = broken[pb];
                broken[pb] = t;
            }
            BH_CHECK(bh_code_parse(broken, got, &gotn) == BH_CODE_TYPO);
        }
    }
}

static void test_bad_chars(void)
{
    uint8_t sym[8];
    int n = 0;
    BH_CHECK(bh_code_parse("U", sym, &n) == BH_CODE_BAD_CHAR);
    BH_CHECK(bh_code_parse("*", sym, &n) == BH_CODE_BAD_CHAR);
}

static void test_empty(void)
{
    uint8_t sym[8];
    int n = 0;
    BH_CHECK(bh_code_parse("", sym, &n) == BH_CODE_EMPTY);
    BH_CHECK(bh_code_parse("--", sym, &n) == BH_CODE_EMPTY);
}

/* ------------------------------------------------------------------ */
/* Place and moment payloads                                           */
/* ------------------------------------------------------------------ */

/* Counts the symbols of a code text (dashes and spaces do not count). */
static int count_symbols(const char *text)
{
    int n = 0;
    for (; *text; text++)
        if (*text != '-' && *text != ' ')
            n++;
    return n;
}

/* Packs bits into symbols the same way the encoder does, so a test can
 * hand-build a code with a chosen format, generator or mode. */
static int pack_bits(uint8_t *sym, const uint32_t *values, const int *widths,
                     int count)
{
    int n = 0, nbits = 0;
    uint32_t acc = 0;
    int i;
    for (i = 0; i < count; i++) {
        int b;
        for (b = widths[i] - 1; b >= 0; b--) {
            acc = (acc << 1) | ((values[i] >> b) & 1u);
            nbits++;
            if (nbits == 5) {
                sym[n++] = (uint8_t)(acc & 31u);
                acc = 0;
                nbits = 0;
            }
        }
    }
    if (nbits > 0)
        sym[n++] = (uint8_t)((acc << (5 - nbits)) & 31u);
    return n;
}

/* Builds the nine place symbols with a chosen format, generator and
 * payload: format 2, generator 5, seed 24, scene 4, palette 6, spin 3,
 * labels 1. */
static int pack_place(uint8_t *sym, uint32_t format, uint32_t generator,
                       uint32_t seed, uint32_t scene, uint32_t palette,
                       uint32_t spin, uint32_t labels)
{
    uint32_t v[7] = { format, generator, seed, scene, palette, spin, labels };
    int w[7] = { 2, 5, 24, 4, 6, 3, 1 };
    return pack_bits(sym, v, w, 7);
}

/* Formats hand-built symbols and reads them back. */
static BhCodeStatus decode_symbols(const uint8_t *sym, int n)
{
    char text[64];
    BhPlace p;
    BhMoment m;
    BH_CHECK(bh_code_format(sym, n, text, sizeof(text)) > 0);
    memset(&p, 0, sizeof(p));
    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_NONE;
    return bh_code_decode(text, &p, &m);
}

static void test_place_length(void)
{
    BhPlace p = { 0x123456u, 3, 12, 5, 1 };
    char text[64];
    int w = bh_code_encode(&p, NULL, text, sizeof(text));
    BH_CHECK(w == 11);
    BH_CHECK(count_symbols(text) == 10);
    BH_CHECK(strlen(text) == 11);
    BH_CHECK(text[5] == '-');
}

static void test_moment_lengths(void)
{
    BhPlace p = { 42u, 1, 12, 0, 0 };
    BhMoment m;
    char text[64];
    int w;

    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_TOUR;
    m.clock = 7;
    m.tour = 3;
    m.progress = 100;
    w = bh_code_encode(&p, &m, text, sizeof(text));
    BH_CHECK(w > 0);
    BH_CHECK(count_symbols(text) == 15);

    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_PROBE;
    m.aim = 20;
    m.pass = 30;
    m.speed = 10;
    m.pos = 400;
    w = bh_code_encode(&p, &m, text, sizeof(text));
    BH_CHECK(w > 0);
    BH_CHECK(count_symbols(text) == 16);

    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_FREE;
    m.clock = 30;
    m.dist = 20;
    m.az = 100;
    m.el = 40;
    m.roll = 5;
    m.look = 9;
    w = bh_code_encode(&p, &m, text, sizeof(text));
    BH_CHECK(w > 0);
    BH_CHECK(count_symbols(text) == 17);
}

static void check_roundtrip(const BhPlace *p, const BhMoment *m)
{
    char text[64];
    BhPlace dp;
    BhMoment dm;
    BH_CHECK(bh_code_encode(p, m, text, sizeof(text)) > 0);
    memset(&dp, 0, sizeof(dp));
    memset(&dm, 0, sizeof(dm));
    dm.mode = BH_MOMENT_NONE;
    BH_CHECK(bh_code_decode(text, &dp, &dm) == BH_CODE_OK);
    BH_CHECK(dp.seed == p->seed);
    BH_CHECK(dp.scene == p->scene);
    BH_CHECK(dp.palette == p->palette);
    BH_CHECK(dp.spin_step == p->spin_step);
    BH_CHECK(dp.labels == p->labels);
    if (!m || m->mode == BH_MOMENT_NONE) {
        BH_CHECK(dm.mode == BH_MOMENT_NONE);
        return;
    }
    BH_CHECK(dm.mode == m->mode);
    switch (m->mode) {
    case BH_MOMENT_TOUR:
        BH_CHECK(dm.clock == m->clock);
        BH_CHECK(dm.tour == m->tour);
        BH_CHECK(dm.progress == m->progress);
        break;
    case BH_MOMENT_PROBE:
        BH_CHECK(dm.aim == m->aim);
        BH_CHECK(dm.pass == m->pass);
        BH_CHECK(dm.speed == m->speed);
        BH_CHECK(dm.pos == m->pos);
        break;
    case BH_MOMENT_FREE:
        BH_CHECK(dm.clock == m->clock);
        BH_CHECK(dm.dist == m->dist);
        BH_CHECK(dm.az == m->az);
        BH_CHECK(dm.el == m->el);
        BH_CHECK(dm.roll == m->roll);
        BH_CHECK(dm.look == m->look);
        break;
    default:
        break;
    }
}

static void test_payload_roundtrip(void)
{
    static const int variants = 3; /* zero, maximum, random */
    BhPlace p;
    BhMoment m;
    int v, mode, iter;

    for (v = 0; v < variants; v++) {
        for (iter = 0; iter < 200; iter++) {
            p.seed = v == 0 ? 0u : (v == 1 ? 0xffffffu : rng_below(1u << 24));
            p.scene = (uint8_t)(v == 0 ? 0u : (v == 1 ? BH_SC_COUNT - 1u : rng_below(BH_SC_COUNT)));
            p.palette = (uint8_t)(v == 0 ? 0u : (v == 1 ? 62u : rng_below(63)));
            p.spin_step = (uint8_t)(v == 0 ? 0u : (v == 1 ? 7u : rng_below(8)));
            p.labels = (uint8_t)(v == 0 ? 0u : (v == 1 ? 1u : rng_below(2)));

            check_roundtrip(&p, NULL);

            for (mode = 0; mode < 3; mode++) {
                memset(&m, 0, sizeof(m));
                m.mode = (BhMomentMode)mode;
                if (mode == BH_MOMENT_TOUR) {
                    m.clock = (uint16_t)(v == 0 ? 0u : (v == 1 ? 127u : rng_below(128)));
                    m.tour = (uint8_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.progress = (uint16_t)(v == 0 ? 0u : (v == 1 ? 1023u : rng_below(1024)));
                } else if (mode == BH_MOMENT_PROBE) {
                    m.aim = (uint8_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.pass = (uint8_t)(v == 0 ? 0u : (v == 1 ? 127u : rng_below(128)));
                    m.speed = (uint8_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.pos = (uint16_t)(v == 0 ? 0u : (v == 1 ? 511u : rng_below(512)));
                } else {
                    m.clock = (uint16_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.dist = (uint8_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.az = (uint8_t)(v == 0 ? 0u : (v == 1 ? 127u : rng_below(128)));
                    m.el = (uint8_t)(v == 0 ? 0u : (v == 1 ? 63u : rng_below(64)));
                    m.roll = (uint8_t)(v == 0 ? 0u : (v == 1 ? 15u : rng_below(16)));
                    m.look = (uint8_t)(v == 0 ? 0u : (v == 1 ? 15u : rng_below(16)));
                }
                check_roundtrip(&p, &m);
            }
        }
    }
}

static void test_newer_version(void)
{
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    int n;

    /* A newer format version. */
    n = pack_place(sym, 2, 0, 12345u, 2, 12, 3, 1);
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_NEWER);

    /* A newer generator version. */
    n = pack_place(sym, 0, 1, 12345u, 2, 12, 3, 1);
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_NEWER);

    /* A reserved moment mode. */
    n = pack_place(sym, 0, 0, 12345u, 2, 12, 3, 1);
    sym[n++] = 3u << 3;   /* the mode bits sit in the top of the next symbol */
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_NEWER);
}

/* The released scenes keep their format 0 codes; later ones take format 1. */
static void test_scene_formats(void)
{
    BhPlace p = { 12345u, 0, 12, 3, 1 }, back;
    char text[64];
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    uint32_t v[7] = { 1, 0, 12345u, 0, 12, 3, 1 };
    int w[7] = { 2, 4, 24, 5, 6, 3, 1 };
    int n;

    for (p.scene = 0; p.scene < BH_SC_COUNT; p.scene++) {
        BH_CHECK(bh_code_encode(&p, NULL, text, sizeof(text)) > 0);
        BH_CHECK(bh_code_parse(text, sym, &n) == BH_CODE_OK);
        BH_CHECK((sym[0] >> 3) == (p.scene < BH_CODE_NARROW_SCENES ? 0 : 1));
        BH_CHECK(bh_code_decode(text, &back, NULL) == BH_CODE_OK);
        BH_CHECK(back.scene == p.scene && back.seed == p.seed);
    }
    p.scene = BH_SC_COUNT;
    BH_CHECK(bh_code_encode(&p, NULL, text, sizeof(text)) == -1);
    /* A scene this version does not have. */
    v[3] = BH_SC_COUNT;
    n = pack_bits(sym, v, w, 7);
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_NEWER);
}

static void test_wrong_length(void)
{
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    int n, i;

    /* A place payload with a tour mode but the wrong number of symbols:
     * eleven data symbols make twelve symbols in the code text. */
    n = pack_place(sym, 0, 0, 99u, 1, 5, 2, 0);
    sym[n++] = 0u;       /* mode 0 (tour) in the top of the next symbol */
    sym[n++] = (uint8_t)rng_below(32);
    BH_CHECK(count_symbols("") == 0);
    {
        char text[64];
        BH_CHECK(bh_code_format(sym, n, text, sizeof(text)) > 0);
        BH_CHECK(count_symbols(text) == 12);
    }
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_BAD_LENGTH);

    /* A place payload with a mode but nothing behind it. */
    n = pack_place(sym, 0, 0, 99u, 1, 5, 2, 0);
    sym[n++] = 0u;
    BH_CHECK(decode_symbols(sym, n) == BH_CODE_BAD_LENGTH);

    /* Too short to hold a place at all. */
    n = pack_place(sym, 0, 0, 99u, 1, 5, 2, 0);
    for (i = 0; i < 9; i++)
        BH_CHECK(sym[i] < 32);
    BH_CHECK(decode_symbols(sym, n - 1) == BH_CODE_BAD_LENGTH);
}

static void test_spin_table(void)
{
    BH_CHECK(bh_code_spin(0) == 0.0f);
    BH_CHECK(bh_code_spin(7) == 0.998f);
    BH_CHECK(bh_code_spin(1) > 0.0f && bh_code_spin(1) < bh_code_spin(7));
    BH_CHECK(bh_code_spin(3) == 0.5f);
}

int main(void)
{
    test_format_groups();
    test_no_trailing_dash();
    test_max_symbols();
    test_roundtrip_random();
    test_lenient_input();
    test_detects_typos();
    test_bad_chars();
    test_empty();
    test_place_length();
    test_moment_lengths();
    test_payload_roundtrip();
    test_newer_version();
    test_scene_formats();
    test_wrong_length();
    test_spin_table();
    printf("ok - bh code text\n");
    return 0;
}
