/* SPDX-License-Identifier: Apache-2.0 */
/* Reads one manifest for tests/test_update_manifest.py:
 *   test_update_manifest FILE PUBLIC_KEY CHANNEL FEED_URL HAVE */
#include <stdio.h>

#include "bh_update_manifest.h"

int main(int argc, char **argv)
{
    static char text[16384];
    if (argc != 6) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    const size_t n = fread(text, 1, sizeof text, f);
    fclose(f);
    BhManifest m;
    switch (bh_update_read(text, n, argv[2], argv[3], argv[4], argv[5], &m)) {
    case BH_UPDATE_OFFERED: printf("offered %s %lu\n", m.version, m.size); break;
    case BH_UPDATE_CURRENT: printf("current\n"); break;
    default: printf("bad\n"); break;
    }
    return 0;
}
