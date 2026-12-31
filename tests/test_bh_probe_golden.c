/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_probe_golden.c - cross-architecture determinism gate for probe
 * paths.
 *
 * Each line of tests/data/bh_probe_golden.txt holds one launch from the
 * grid aim {0, 17, 63} x pass {0, 10, 64, 127} x speed {0, 31, 63}:
 *   aim pass speed fate n fnv1a64
 * where fnv1a64 is the FNV-1a 64-bit hash of the reported sample bytes
 * (x, y, tau, t as IEEE-754 binary32 little-endian). Run with
 * BH_GOLDEN_WRITE=1 to regenerate the file from the current build; the
 * file is generated on one architecture and must then pass unchanged on
 * every other. */
#include "bh_geodesic.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GOLDEN_PATH "tests/data/bh_probe_golden.txt"
#define GOLDEN_LINES 36

static uint64_t path_hash(const BhProbePath *p)
{
    unsigned char buf[16];
    uint64_t h = 1469598103934665603ULL;
    int i;
    static const uint64_t prime = 1099511628211ULL;
    for (i = 0; i < p->n; i++) {
        uint32_t w;
        int k;
        memcpy(&w, &p->s[i].x, 4); buf[0] = (unsigned char)w; buf[1] = (unsigned char)(w >> 8);
        buf[2] = (unsigned char)(w >> 16); buf[3] = (unsigned char)(w >> 24);
        memcpy(&w, &p->s[i].y, 4); buf[4] = (unsigned char)w; buf[5] = (unsigned char)(w >> 8);
        buf[6] = (unsigned char)(w >> 16); buf[7] = (unsigned char)(w >> 24);
        memcpy(&w, &p->s[i].tau, 4); buf[8] = (unsigned char)w; buf[9] = (unsigned char)(w >> 8);
        buf[10] = (unsigned char)(w >> 16); buf[11] = (unsigned char)(w >> 24);
        memcpy(&w, &p->s[i].t, 4); buf[12] = (unsigned char)w; buf[13] = (unsigned char)(w >> 8);
        buf[14] = (unsigned char)(w >> 16); buf[15] = (unsigned char)(w >> 24);
        for (k = 0; k < 16; k++) {
            h ^= (uint64_t)buf[k];
            h *= prime;
        }
    }
    return h;
}

int main(void)
{
    static const int aims[3] = { 0, 17, 63 };
    static const int passes[4] = { 0, 10, 64, 127 };
    static const int speeds[3] = { 0, 31, 63 };
    const char *write_env = getenv("BH_GOLDEN_WRITE");
    int writing = write_env && write_env[0] == '1';
    FILE *f;
    int ai, pi, si, line = 0, bad = 0;

    f = fopen(GOLDEN_PATH, writing ? "w" : "r");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", GOLDEN_PATH);
        return 2;
    }
    for (ai = 0; ai < 3; ai++) {
        for (pi = 0; pi < 4; pi++) {
            for (si = 0; si < 3; si++) {
                BhMoment m;
                BhProbeLaunch l;
                BhProbePath path;
                uint64_t h;
                memset(&m, 0, sizeof(m));
                m.aim = (uint8_t)aims[ai];
                m.pass = (uint8_t)passes[pi];
                m.speed = (uint8_t)speeds[si];
                l = bh_probe_from_moment(&m);
                bh_probe_plan(&l, &path);
                h = path_hash(&path);
                if (writing) {
                    fprintf(f, "%d %d %d %d %d %016llx\n",
                            aims[ai], passes[pi], speeds[si],
                            (int)path.fate, path.n,
                            (unsigned long long)h);
                } else {
                    int g_aim, g_pass, g_speed, g_fate, g_n;
                    unsigned long long g_h;
                    if (fscanf(f, "%d %d %d %d %d %llx", &g_aim, &g_pass,
                               &g_speed, &g_fate, &g_n, &g_h) != 6) {
                        fprintf(stderr, "short golden file at line %d\n", line + 1);
                        bad++;
                        break;
                    }
                    if (g_aim != aims[ai] || g_pass != passes[pi] ||
                        g_speed != speeds[si] || g_fate != (int)path.fate ||
                        g_n != path.n || g_h != (unsigned long long)h) {
                        fprintf(stderr,
                                "mismatch line %d: aim=%d pass=%d speed=%d "
                                "got fate=%d n=%d hash=%016llx "
                                "expected fate=%d n=%d hash=%016llx\n",
                                line + 1, aims[ai], passes[pi], speeds[si],
                                (int)path.fate, path.n,
                                (unsigned long long)h, g_fate, g_n, g_h);
                        bad++;
                    }
                }
                line++;
            }
        }
    }
    fclose(f);
    if (line != GOLDEN_LINES) {
        fprintf(stderr, "expected %d lines, ran %d\n", GOLDEN_LINES, line);
        bad++;
    }
    if (bad) {
        fprintf(stderr, "%d golden mismatches\n", bad);
        return 1;
    }
    printf("bh_probe_golden: %d launches match\n", line);
    return 0;
}
