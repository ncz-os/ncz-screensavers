/* SPDX-License-Identifier: Apache-2.0 */
/* Reads a "Share my scene" code (ports/ios/app/ShareCode.swift): "BH1", base32
 * of a raw deflate stream, and four symbols of FNV-1a that say where the code
 * ends and that it is whole. A code comes from anywhere, so every length is
 * checked. */
#include <stdint.h>
#include <string.h>
#include "bh_share_code.h"

#define LIMIT 4000 /* symbols: longer than any real code */
static const char ALPHABET[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* ---- inflate (RFC 1951), stored, fixed and dynamic blocks ---------------- */

typedef struct {
    const uint8_t *in;
    size_t len, at;
    uint32_t pool;
    int bits, bad;
    char *out;
    size_t cap, n;
} Flate;

typedef struct { short count[16], symbol[288]; } Huffman;

static unsigned take(Flate *f, int want)
{
    while (f->bits < want) {
        if (f->at >= f->len) { f->bad = 1; return 0; }
        f->pool |= (uint32_t)f->in[f->at++] << f->bits;
        f->bits += 8;
    }
    const unsigned v = f->pool & ((1u << want) - 1u);
    f->pool >>= want;
    f->bits -= want;
    return v;
}

static int construct(Huffman *h, const uint8_t *length, int n)
{
    short next[16] = {0};
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; ++i) h->count[length[i]]++;
    int left = 1;
    for (int bits = 1; bits < 16; ++bits) {
        left = left * 2 - h->count[bits];
        if (left < 0) return 0;
    }
    for (int bits = 2; bits < 16; ++bits) next[bits] = (short)(next[bits - 1] + h->count[bits - 1]);
    for (int i = 0; i < n; ++i)
        if (length[i]) h->symbol[next[length[i]]++] = (short)i;
    return 1;
}

static int symbol(Flate *f, const Huffman *h)
{
    int code = 0, first = 0, index = 0;
    for (int bits = 1; bits < 16; ++bits) {
        code |= (int)take(f, 1);
        if (f->bad) return -1;
        const int count = h->count[bits];
        if (code - first < count) return h->symbol[index + code - first];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static int put(Flate *f, char c)
{
    if (f->n + 1 >= f->cap) return 0;
    f->out[f->n++] = c;
    return 1;
}

static int codes(Flate *f, const Huffman *lit, const Huffman *dist)
{
    static const short lens[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                   35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                   3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int dists[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
                                  513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                   7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        int s = symbol(f, lit);
        if (s < 0) return 0;
        if (s == 256) return 1;
        if (s < 256) {
            if (!put(f, (char)s)) return 0;
            continue;
        }
        s -= 257;
        if (s >= 29) return 0;
        int length = lens[s] + (int)take(f, lext[s]);
        const int d = symbol(f, dist);
        if (d < 0 || d >= 30) return 0;
        const size_t back = (size_t)dists[d] + take(f, dext[d]);
        if (f->bad || back > f->n) return 0;
        while (length--)
            if (!put(f, f->out[f->n - back])) return 0;
    }
}

static int block(Flate *f, int type)
{
    static Huffman lit, dist;
    uint8_t length[320] = {0};
    if (type == 0) {
        f->pool = 0;
        f->bits = 0;
        if (f->len - f->at < 4) return 0;
        const size_t n = f->in[f->at] | (size_t)f->in[f->at + 1] << 8;
        const size_t not_n = f->in[f->at + 2] | (size_t)f->in[f->at + 3] << 8;
        f->at += 4;
        if (n != (not_n ^ 0xffff) || f->len - f->at < n) return 0;
        for (size_t i = 0; i < n; ++i)
            if (!put(f, (char)f->in[f->at++])) return 0;
        return 1;
    }
    if (type == 1) {
        for (int i = 0; i < 288; ++i) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        construct(&lit, length, 288);
        for (int i = 0; i < 30; ++i) length[i] = 5;
        construct(&dist, length, 30);
        return codes(f, &lit, &dist);
    }
    if (type != 2) return 0;
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const int nlen = (int)take(f, 5) + 257, ndist = (int)take(f, 5) + 1, ncode = (int)take(f, 4) + 4;
    if (nlen > 286 || ndist > 30) return 0;
    for (int i = 0; i < ncode; ++i) length[order[i]] = (uint8_t)take(f, 3);
    if (!construct(&lit, length, 19)) return 0;
    memset(length, 0, sizeof length);
    for (int i = 0; i < nlen + ndist;) {
        int s = symbol(f, &lit), repeat = 0;
        uint8_t value = 0;
        if (s < 0) return 0;
        if (s < 16) { length[i++] = (uint8_t)s; continue; }
        if (s == 16) {
            if (!i) return 0;
            value = length[i - 1];
            repeat = 3 + (int)take(f, 2);
        } else repeat = s == 17 ? 3 + (int)take(f, 3) : 11 + (int)take(f, 7);
        if (i + repeat > nlen + ndist) return 0;
        while (repeat--) length[i++] = value;
    }
    uint8_t far_lengths[30] = {0};
    memcpy(far_lengths, length + nlen, (size_t)ndist);
    if (!construct(&lit, length, nlen) || !construct(&dist, far_lengths, ndist)) return 0;
    return codes(f, &lit, &dist);
}

static int inflate_text(const uint8_t *in, size_t len, char *out, size_t cap)
{
    Flate f = {in, len, 0, 0, 0, 0, out, cap, 0};
    for (;;) {
        const unsigned last = take(&f, 1), type = take(&f, 2);
        if (f.bad || !block(&f, (int)type) || f.bad) return 0;
        if (last) break;
    }
    out[f.n] = 0;
    return strlen(out) == f.n;
}

/* ---- the code ------------------------------------------------------------ */

static int value_of(char c)
{
    const char *at = c ? strchr(ALPHABET, c) : NULL;
    return at ? (int)(at - ALPHABET) : -1;
}

/* The text inside the code at the start of body, when its check symbols fit
 * somewhere: what follows them is taken to be other words. */
static int unpack(const char *body, int n, char *lines, size_t cap)
{
    static int ends[LIMIT];
    static uint8_t packed[LIMIT];
    int found = 0;
    uint32_t hash = 2166136261u;
    for (int end = 1; end + 4 <= n; ++end) {
        hash = (hash ^ (uint8_t)body[end - 1]) * 16777619u;
        int fits = 1;
        for (int i = 0; i < 4 && fits; ++i) fits = body[end + i] == ALPHABET[hash >> (5 * i) & 31];
        if (fits) ends[found++] = end;
    }
    while (found--) {
        size_t k = 0;
        unsigned pool = 0, bits = 0;
        for (int i = 0; i < ends[found]; ++i) {
            pool = (pool << 5 | (unsigned)value_of(body[i])) & 0xfff;
            bits += 5;
            if (bits >= 8) {
                bits -= 8;
                packed[k++] = (uint8_t)(pool >> bits);
            }
        }
        if (inflate_text(packed, k, lines, cap) && !strncmp(lines, "v=", 2)) return 1;
    }
    return 0;
}

int bh_share_decode(const char *input, char *lines, size_t cap)
{
    static char symbols[2 * LIMIT + 1];
    int n = 0;
    if (cap) lines[0] = 0;
    if (strlen(input) > 2 * LIMIT) return BH_SHARE_UNREADABLE;
    for (const unsigned char *p = (const unsigned char *)input; *p; ++p) {
        char c = (char)*p;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c == 'O') c = '0';
        else if (c == 'I' || c == 'L' || c == '|') c = '1';
        else if (c == 'U') c = 'V';
        if (strchr(" \t\r\n-_~.,'`", c)) continue;
        /* Dashes and no-break spaces from word processors, in UTF-8. */
        if (p[0] == 0xE2 && p[1] == 0x80 && p[2]) { p += 2; continue; }
        if (p[0] == 0xC2 && p[1] == 0xA0) { ++p; continue; }
        symbols[n++] = value_of(c) >= 0 ? c : '#';
    }
    symbols[n] = 0;
    if (!n) return BH_SHARE_EMPTY;
    int problem = BH_SHARE_UNREADABLE, newer = 0;
    for (int at = 0; at + 8 < n; ++at) {
        if ((symbols[at] != 'B' && symbols[at] != '8') || symbols[at + 1] != 'H') continue;
        const int version = value_of(symbols[at + 2]);
        if (version < 0) continue;
        int run = (int)strcspn(symbols + at + 3, "#");
        if (run > LIMIT) run = LIMIT;
        if (version != 1) {
            if (version > 1 && version < 10 && run >= 20) newer = 1;
            continue;
        }
        problem = BH_SHARE_TYPO;
        if (unpack(symbols + at + 3, run, lines, cap)) return BH_SHARE_OK;
    }
    if (cap) lines[0] = 0;
    return newer && problem == BH_SHARE_UNREADABLE ? BH_SHARE_NEWER : problem;
}
