/* SPDX-License-Identifier: Apache-2.0 */
/* "BH1", base32 of a raw deflate stream, and four symbols of FNV-1a. The text
 * is short, so it goes in one stored (uncompressed) deflate block, which every
 * inflater reads. */
#include <stdint.h>
#include <string.h>
#include "bh_share_code.h"

static const char ALPHABET[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

size_t bh_share_code(const char *lines, char *out, size_t cap)
{
    const size_t n = strlen(lines), packed = n + 5;
    if (n > 2000 || cap < 3 + (packed * 8 + 4) / 5 + 4 + 1) return 0;
    uint8_t data[2005];
    data[0] = 1; /* the last block, stored */
    data[1] = (uint8_t)(n & 255);
    data[2] = (uint8_t)(n >> 8);
    data[3] = (uint8_t)~data[1];
    data[4] = (uint8_t)~data[2];
    memcpy(data + 5, lines, n);

    size_t k = 0;
    memcpy(out, "BH1", 3);
    k = 3;
    unsigned pool = 0, bits = 0;
    for (size_t i = 0; i < packed; ++i) {
        pool = (pool << 8 | data[i]) & 0xfff;
        for (bits += 8; bits >= 5;) {
            bits -= 5;
            out[k++] = ALPHABET[pool >> bits & 31];
        }
    }
    if (bits) out[k++] = ALPHABET[(pool << (5 - bits)) & 31];
    uint32_t hash = 2166136261u;
    for (size_t i = 3; i < k; ++i) hash = (hash ^ (uint8_t)out[i]) * 16777619u;
    for (int i = 0; i < 4; ++i) out[k++] = ALPHABET[hash >> (5 * i) & 31];
    out[k] = 0;
    return k;
}
