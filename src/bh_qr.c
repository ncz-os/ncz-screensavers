/* SPDX-License-Identifier: Apache-2.0 */
#include <string.h>
#include "bh_qr.h"

/* Level M, versions 1..20: check words a block, and blocks. */
static const uint8_t ECC[21] = {0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26};
static const uint8_t BLOCKS[21] = {0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16};

typedef struct {
    int size;
    uint8_t *dark;
    uint8_t fixed[BH_QR_MAX * BH_QR_MAX]; /* patterns and format: not for data */
} Grid;

static void put(Grid *g, int x, int y, int on)
{
    if (x < 0 || y < 0 || x >= g->size || y >= g->size) return;
    g->dark[y * BH_QR_MAX + x] = (uint8_t)(on != 0);
    g->fixed[y * BH_QR_MAX + x] = 1;
}

/* All modules of the symbol that are not patterns. */
static int raw_modules(int v)
{
    int r = (16 * v + 128) * v + 64;
    if (v >= 2) {
        const int n = v / 7 + 2;
        r -= (25 * n - 10) * n - 55;
        if (v >= 7) r -= 36;
    }
    return r;
}

/* A finder with its separator, centred on x, y. */
static void finder(Grid *g, int x, int y)
{
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax : ay;
            put(g, x + dx, y + dy, d != 2 && d != 4);
        }
}

static void format_bits(Grid *g, int mask)
{
    const int data = mask; /* level M is 00 */
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412, n = g->size;
    for (int i = 0; i <= 5; ++i) put(g, 8, i, bits >> i & 1);
    put(g, 8, 7, bits >> 6 & 1);
    put(g, 8, 8, bits >> 7 & 1);
    put(g, 7, 8, bits >> 8 & 1);
    for (int i = 9; i < 15; ++i) put(g, 14 - i, 8, bits >> i & 1);
    for (int i = 0; i < 8; ++i) put(g, n - 1 - i, 8, bits >> i & 1);
    for (int i = 8; i < 15; ++i) put(g, 8, n - 15 + i, bits >> i & 1);
    put(g, 8, n - 8, 1);
}

static void patterns(Grid *g, int v)
{
    const int n = g->size;
    for (int i = 0; i < n; ++i) {
        put(g, 6, i, !(i & 1));
        put(g, i, 6, !(i & 1));
    }
    finder(g, 3, 3);
    finder(g, n - 4, 3);
    finder(g, 3, n - 4);
    if (v >= 2) {
        int at[4], count = v / 7 + 2;
        const int step = (v * 4 + count * 2 + 1) / (count * 2 - 2) * 2;
        at[0] = 6;
        for (int i = count - 1, p = n - 7; i >= 1; --i, p -= step) at[i] = p;
        for (int i = 0; i < count; ++i)
            for (int j = 0; j < count; ++j) {
                if ((!i && !j) || (!i && j == count - 1) || (i == count - 1 && !j)) continue;
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax : ay;
                        put(g, at[i] + dx, at[j] + dy, d != 1);
                    }
            }
    }
    if (v >= 7) {
        int rem = v;
        for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
        const long bits = (long)v << 12 | rem;
        for (int i = 0; i < 18; ++i) {
            const int a = n - 11 + i % 3, b = i / 3;
            put(g, a, b, (int)(bits >> i & 1));
            put(g, b, a, (int)(bits >> i & 1));
        }
    }
    format_bits(g, 0);
}

/* Product in GF(256) with 0x11D. */
static uint8_t mul(uint8_t x, uint8_t y)
{
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return (uint8_t)z;
}

/* Reed-Solomon check words of data. */
static void check_words(const uint8_t *data, int n, int degree, uint8_t *out)
{
    uint8_t gen[30] = {0}, root = 1;
    gen[degree - 1] = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            gen[j] = mul(gen[j], root);
            if (j + 1 < degree) gen[j] ^= gen[j + 1];
        }
        root = mul(root, 2);
    }
    memset(out, 0, (size_t)degree);
    for (int i = 0; i < n; ++i) {
        const uint8_t factor = data[i] ^ out[0];
        memmove(out, out + 1, (size_t)degree - 1);
        out[degree - 1] = 0;
        for (int j = 0; j < degree; ++j) out[j] ^= mul(gen[j], factor);
    }
}

int bh_qr(const void *data, size_t n, uint8_t dark[BH_QR_MAX * BH_QR_MAX])
{
    int v = 1, words = 0;
    for (; v <= 20; ++v) {
        words = raw_modules(v) / 8 - ECC[v] * BLOCKS[v];
        const size_t bits = 4 + (v < 10 ? 8 : 16) + n * 8;
        if (bits <= (size_t)words * 8) break;
    }
    if (v > 20) return 0;

    /* The bit stream: mode, length, bytes, end, padding. */
    uint8_t stream[1100] = {0};
    int at = 0;
#define BITS(value, count)                                                                    \
    for (int b_ = (count) - 1; b_ >= 0; --b_, ++at)                                           \
    stream[at >> 3] |= (uint8_t)((((unsigned)(value) >> b_) & 1u) << (7 - (at & 7)))
    BITS(4, 4);
    BITS(n, v < 10 ? 8 : 16);
    for (size_t i = 0; i < n; ++i) { BITS(((const uint8_t *)data)[i], 8); }
    for (int i = 0; i < 4 && at < words * 8; ++i) ++at;
    at = (at + 7) & ~7;
    for (int pad = 0xEC; at < words * 8; pad ^= 0xEC ^ 0x11) { BITS(pad, 8); }
#undef BITS

    /* Blocks, then interleaved as the standard orders them. */
    const int blocks = BLOCKS[v], ecc = ECC[v], total = raw_modules(v) / 8;
    const int longer = total % blocks, small = words / blocks;
    uint8_t check[16][30], all[1100];
    int start[17];
    for (int b = 0, p = 0; b < blocks; ++b) {
        const int len = small + (b >= blocks - longer);
        start[b] = p;
        check_words(stream + p, len, ecc, check[b]);
        p += len;
        start[b + 1] = p;
    }
    int k = 0;
    for (int i = 0; i <= small; ++i)
        for (int b = 0; b < blocks; ++b)
            if (i < start[b + 1] - start[b]) all[k++] = stream[start[b] + i];
    for (int i = 0; i < ecc; ++i)
        for (int b = 0; b < blocks; ++b) all[k++] = check[b][i];

    Grid g = {.size = v * 4 + 17, .dark = dark};
    memset(dark, 0, BH_QR_MAX * BH_QR_MAX);
    patterns(&g, v);
    /* Up and down in columns of two from the right, around the patterns. */
    int bit = 0;
    for (int right = g.size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int i = 0; i < g.size; ++i)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j, y = ((right + 1) & 2) ? i : g.size - 1 - i;
                if (g.fixed[y * BH_QR_MAX + x]) continue;
                int on = bit < total * 8 && (all[bit >> 3] >> (7 - (bit & 7)) & 1);
                ++bit;
                on ^= !((x + y) & 1); /* mask 0 */
                dark[y * BH_QR_MAX + x] = (uint8_t)on;
            }
    }
    return g.size;
}
