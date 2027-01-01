/* SPDX-License-Identifier: Apache-2.0 */
/* bh_code.c - base32 take-home code text and the GF(32) check symbol.
 *
 * Alphabet: Crockford base32, "0123456789ABCDEFGHJKMNPQRSTVWXYZ". Decoding
 * is case insensitive, ignores '-' and spaces, and maps O to 0 and I/L to 1
 * so a child can read a code off a screen without guessing at letter shapes.
 *
 * Check symbol: c = sum_i alpha^(i+1) * d_i over GF(32) with the primitive
 * polynomial x^5 + x^2 + 1 and alpha = 2, where d_i are the data symbols in
 * order. The weights alpha^(i+1) are pairwise distinct and non-zero, so a
 * single substituted symbol always changes the sum, and so does a swap of
 * two adjacent unequal symbols (the change is (w_i - w_j) * (d_i - d_j)).
 * Up to 30 data symbols are covered.
 *
 * GF(32) here is the field with 32 elements: the non-zero elements form a
 * group of order 31, so alpha = 2 has order 31 and the 30 weights used here
 * are all distinct.
 */
#include "bh_code.h"

#include <string.h>

#define BH_CODE_GROUP 5

/* Payload widths (see the layout in bh_code.h). */
#define BH_CODE_PLACE_BITS 45
#define BH_CODE_PLACE_SYMS (BH_CODE_PLACE_BITS / 5)
#define BH_CODE_MOMENT_BITS 2

/* The counts the payload fields are sized against. The headers below are
 * included for their counts only; their helpers are not used here, so the
 * unused-function warnings of the included headers are silenced locally. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "blackhole_scenes.h"
#include "blackhole_palette.h"
#include "blackhole_flight_plans.h"
#pragma GCC diagnostic pop

_Static_assert(BH_SC_COUNT <= 32, "scene field holds 32 scenes");
_Static_assert(BH_CODE_NARROW_SCENES == BH_SC_QUASAR + 1,
               "format 0 carries the scenes released with it");
_Static_assert(BH_CODE_GENERATOR < 16, "format 1 has four generator bits");
_Static_assert(BH_PALETTE_COUNT <= 63, "palette field holds 64 palettes");
_Static_assert(BH_FLIGHT_PLAN_COUNT <= 64, "tour field holds 64 tours");

static const char bh_code_alphabet[32] =
    "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* alpha^i for i = 0..30 (alpha = 2 in GF(32), x^5 + x^2 + 1). */
static const uint8_t bh_code_exp[31] = {
    1,  2,  4,  8, 16,  5, 10, 20, 13, 26, 17,  7, 14, 28, 29, 31,
    27, 19,  3,  6, 12, 24, 21, 15, 30, 25, 23, 11, 22,  9, 18
};

/* log(v) for v = 0..31; log[0] is unused (there is no zero in the group). */
static const uint8_t bh_code_log[32] = {
    0,  0,  1, 18,  2,  5, 19, 11,  3, 29,  6, 27, 20,  8, 12, 23,
    4, 10, 30, 17,  7, 22, 28, 26, 21, 25,  9, 16, 13, 14, 24, 15
};

static uint8_t bh_code_gf_mul(uint8_t a, uint8_t b)
{
    if (!a || !b)
        return 0;
    return bh_code_exp[(bh_code_log[a] + bh_code_log[b]) % 31];
}

uint8_t bh_code_check(const uint8_t *sym, int n)
{
    uint8_t sum = 0;
    int i;
    if (!sym || n <= 0)
        return 0;
    for (i = 0; i < n; i++) {
        uint8_t w = bh_code_exp[(i + 1) % 31];
        sum ^= bh_code_gf_mul(w, sym[i]);
    }
    return sum;
}

/* Value of one text character, or -1 when it is not in the alphabet. */
static int bh_code_value(int c)
{
    int i;
    if (c >= 'a' && c <= 'z')
        c = c - 'a' + 'A';
    if (c == 'O')
        return 0;
    if (c == 'I' || c == 'L')
        return 1;
    for (i = 0; i < 32; i++)
        if (bh_code_alphabet[i] == c)
            return i;
    return -1;
}

int bh_code_format(const uint8_t *sym, int n, char *out, size_t cap)
{
    uint8_t all[BH_CODE_MAX_SYMBOLS + 2];
    int total, chars, i, o = 0;
    if (!sym || n < 0 || !out || n > BH_CODE_MAX_SYMBOLS)
        return -1;
    total = n + 1;                       /* data symbols plus the check */
    chars = total + (total - 1) / BH_CODE_GROUP;
    if (cap < (size_t)chars + 1)
        return -1;
    for (i = 0; i < n; i++)
        all[i] = sym[i];
    all[n] = bh_code_check(sym, n);
    for (i = 0; i < total; i++) {
        if (i && i % BH_CODE_GROUP == 0)
            out[o++] = '-';
        out[o++] = bh_code_alphabet[all[i] & 31];
    }
    out[o] = '\0';
    return o;
}

BhCodeStatus bh_code_parse(const char *text, uint8_t *sym, int *n)
{
    /* Room for the data symbols plus the check symbol. */
    uint8_t buf[BH_CODE_MAX_SYMBOLS + 1];
    int count = 0, i;
    if (!text || !sym || !n)
        return BH_CODE_BAD_CHAR;
    for (i = 0; text[i]; i++) {
        int c = text[i];
        int v;
        if (c == '-' || c == ' ')
            continue;
        v = bh_code_value(c);
        if (v < 0)
            return BH_CODE_BAD_CHAR;
        if (count >= (int)sizeof(buf))
            return BH_CODE_BAD_LENGTH;
        buf[count++] = (uint8_t)v;
    }
    if (count == 0)
        return BH_CODE_EMPTY;
    if (count < 2)
        return BH_CODE_BAD_LENGTH;
    if (count - 1 > BH_CODE_MAX_SYMBOLS)
        return BH_CODE_BAD_LENGTH;
    if (bh_code_check(buf, count - 1) != buf[count - 1])
        return BH_CODE_TYPO;
    memcpy(sym, buf, (size_t)(count - 1));
    *n = count - 1;
    return BH_CODE_OK;
}

/* ------------------------------------------------------------------ */
/* Place and moment payloads                                           */
/* ------------------------------------------------------------------ */

/* A bit writer over the symbol array: bits are packed five to a symbol,
 * most significant bit first. */
typedef struct {
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    int n;        /* symbols written */
    int nbits;    /* bits used in the last symbol */
    uint32_t acc; /* pending bits, left aligned in the low bits */
} BhBitWriter;

static void bh_bits_write(BhBitWriter *w, uint32_t value, int nbits)
{
    int i;
    for (i = nbits - 1; i >= 0; i--) {
        w->acc = (w->acc << 1) | ((value >> i) & 1u);
        w->nbits++;
        if (w->nbits == 5) {
            if (w->n < BH_CODE_MAX_SYMBOLS)
                w->sym[w->n++] = (uint8_t)(w->acc & 31u);
            w->acc = 0;
            w->nbits = 0;
        }
    }
}

static void bh_bits_finish(BhBitWriter *w)
{
    if (w->nbits > 0) {
        if (w->n < BH_CODE_MAX_SYMBOLS)
            w->sym[w->n++] = (uint8_t)((w->acc << (5 - w->nbits)) & 31u);
        w->acc = 0;
        w->nbits = 0;
    }
}

/* A bit reader over the symbol array, most significant bit first. */
typedef struct {
    const uint8_t *sym;
    int n;
    int pos; /* bit position */
} BhBitReader;

static uint32_t bh_bits_read(BhBitReader *r, int nbits)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < nbits; i++) {
        int sym = r->pos / 5;
        int bit = 4 - (r->pos % 5);
        uint32_t b = 0;
        if (sym < r->n)
            b = (r->sym[sym] >> bit) & 1u;
        v = (v << 1) | b;
        r->pos++;
    }
    return v;
}

static const float bh_code_spin_table[8] = {
    0.0f, 0.15f, 0.3f, 0.5f, 0.7f, 0.85f, 0.95f, 0.998f
};

float bh_code_spin(uint8_t spin_step)
{
    return spin_step < 8 ? bh_code_spin_table[spin_step] : 0.0f;
}

int bh_code_encode(const BhPlace *p, const BhMoment *m, char *out, size_t cap)
{
    BhBitWriter w;
    int moment = m && m->mode != BH_MOMENT_NONE;
    int wide;

    if (!p || !out)
        return -1;
    if (p->seed >= (1u << 24) || p->scene >= BH_SC_COUNT || p->palette >= 64 ||
        p->spin_step >= 8 || p->labels > 1)
        return -1;
    /* Palette 63 is the "automatic" placeholder; the encoder always writes
     * the resolved palette, so the caller has to resolve it first. */
    if (p->palette == 63)
        return -1;

    w.n = 0;
    w.nbits = 0;
    w.acc = 0;
    wide = p->scene >= BH_CODE_NARROW_SCENES;
    bh_bits_write(&w, wide ? BH_CODE_FORMAT_WIDE : BH_CODE_FORMAT, 2);
    bh_bits_write(&w, BH_CODE_GENERATOR, wide ? 4 : 5);
    bh_bits_write(&w, p->seed, 24);
    bh_bits_write(&w, p->scene, wide ? 5 : 4);
    bh_bits_write(&w, p->palette, 6);
    bh_bits_write(&w, p->spin_step, 3);
    bh_bits_write(&w, p->labels, 1);

    if (moment) {
        switch (m->mode) {
        case BH_MOMENT_TOUR:
            if (m->clock >= 0x80u || m->tour >= 0x40u || m->progress >= 0x400u)
                return -1;
            bh_bits_write(&w, 0, 2);
            bh_bits_write(&w, m->clock, 7);
            bh_bits_write(&w, m->tour, 6);
            bh_bits_write(&w, m->progress, 10);
            break;
        case BH_MOMENT_PROBE:
            if (m->aim >= 0x40u || m->pass >= 0x80u || m->speed >= 0x40u ||
                m->pos >= 0x200u)
                return -1;
            bh_bits_write(&w, 1, 2);
            bh_bits_write(&w, m->aim, 6);
            bh_bits_write(&w, m->pass, 7);
            bh_bits_write(&w, m->speed, 6);
            bh_bits_write(&w, m->pos, 9);
            break;
        case BH_MOMENT_FREE:
            if (m->clock >= 0x40u || m->dist >= 0x40u || m->az >= 0x80u ||
                m->el >= 0x40u || m->roll >= 0x10u || m->look >= 0x10u)
                return -1;
            bh_bits_write(&w, 2, 2);
            bh_bits_write(&w, m->clock, 6);
            bh_bits_write(&w, m->dist, 6);
            bh_bits_write(&w, m->az, 7);
            bh_bits_write(&w, m->el, 6);
            bh_bits_write(&w, m->roll, 4);
            bh_bits_write(&w, m->look, 4);
            break;
        default:
            return -1;
        }
    }
    bh_bits_finish(&w);

    return bh_code_format(w.sym, w.n, out, cap);
}

BhCodeStatus bh_code_decode(const char *text, BhPlace *p, BhMoment *m)
{
    uint8_t sym[BH_CODE_MAX_SYMBOLS];
    int n = 0;
    BhBitReader r;
    BhCodeStatus st = bh_code_parse(text, sym, &n);
    uint32_t format, generator, mode;
    uint32_t seed, scene, palette, spin, labels;

    if (st != BH_CODE_OK)
        return st;
    /* A code shorter than the place payload cannot be a code at all. */
    if (n < BH_CODE_PLACE_SYMS)
        return BH_CODE_BAD_LENGTH;

    r.sym = sym;
    r.n = n;
    r.pos = 0;

    format = bh_bits_read(&r, 2);
    if (format != BH_CODE_FORMAT && format != BH_CODE_FORMAT_WIDE)
        return BH_CODE_NEWER;
    generator = bh_bits_read(&r, format == BH_CODE_FORMAT_WIDE ? 4 : 5);
    if (generator != BH_CODE_GENERATOR)
        return BH_CODE_NEWER;

    seed = bh_bits_read(&r, 24);
    scene = bh_bits_read(&r, format == BH_CODE_FORMAT_WIDE ? 5 : 4);
    /* A scene this version does not have came from a newer one. */
    if (scene >= (format == BH_CODE_FORMAT_WIDE ? (uint32_t)BH_SC_COUNT : BH_CODE_NARROW_SCENES))
        return BH_CODE_NEWER;
    palette = bh_bits_read(&r, 6);
    spin = bh_bits_read(&r, 3);
    labels = bh_bits_read(&r, 1);

    if (p) {
        p->seed = seed;
        p->scene = (uint8_t)scene;
        p->palette = (uint8_t)palette;
        p->spin_step = (uint8_t)spin;
        p->labels = (uint8_t)labels;
    }
    if (m) {
        memset(m, 0, sizeof(*m));
        m->mode = BH_MOMENT_NONE;
    }
    if (n == BH_CODE_PLACE_SYMS)
        return BH_CODE_OK;

    /* The moment payload follows the place payload and starts with two
     * mode bits. Mode 3 is reserved for a newer generator. */
    mode = bh_bits_read(&r, BH_CODE_MOMENT_BITS);
    if (mode > 2)
        return BH_CODE_NEWER;
    switch (mode) {
    case 0: /* tour */
        if (n != BH_CODE_PLACE_SYMS + 5)
            return BH_CODE_BAD_LENGTH;
        if (m) {
            m->mode = BH_MOMENT_TOUR;
            m->clock = (uint16_t)bh_bits_read(&r, 7);
            m->tour = (uint8_t)bh_bits_read(&r, 6);
            m->progress = (uint16_t)bh_bits_read(&r, 10);
        }
        break;
    case 1: /* probe */
        if (n != BH_CODE_PLACE_SYMS + 6)
            return BH_CODE_BAD_LENGTH;
        if (m) {
            m->mode = BH_MOMENT_PROBE;
            m->aim = (uint8_t)bh_bits_read(&r, 6);
            m->pass = (uint8_t)bh_bits_read(&r, 7);
            m->speed = (uint8_t)bh_bits_read(&r, 6);
            m->pos = (uint16_t)bh_bits_read(&r, 9);
        }
        break;
    case 2: /* free camera */
        if (n != BH_CODE_PLACE_SYMS + 7)
            return BH_CODE_BAD_LENGTH;
        if (m) {
            m->mode = BH_MOMENT_FREE;
            m->clock = (uint16_t)bh_bits_read(&r, 6);
            m->dist = (uint8_t)bh_bits_read(&r, 6);
            m->az = (uint8_t)bh_bits_read(&r, 7);
            m->el = (uint8_t)bh_bits_read(&r, 6);
            m->roll = (uint8_t)bh_bits_read(&r, 4);
            m->look = (uint8_t)bh_bits_read(&r, 4);
        }
        break;
    default:
        return BH_CODE_NEWER;
    }
    return BH_CODE_OK;
}
