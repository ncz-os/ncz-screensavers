/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_CAPTURE_H
#define BLACKHOLE_CAPTURE_H
#include <errno.h>
#include <stdlib.h>

/* One int is supplied to snprintf. Never allow pointer, length-modified,
 * positional, star-width, or multiple conversions in a capture filename. */
static int bh_capture_pattern_ok(const char *p) {
    int conversions = 0;
    for (; *p; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        if (++conversions > 1) return 0;
        if (*p == '0') p++;
        unsigned width = 0;
        while (*p >= '0' && *p <= '9') {
            width = width * 10 + (unsigned)(*p++ - '0');
            if (width > 9) return 0;
        }
        if (*p != 'd') return 0;
    }
    return 1;
}
static int bh_capture_size(const char *text, int *width, int *height) {
    char *end;
    errno = 0;
    long w = strtol(text, &end, 10);
    if (errno || end == text || *end != 'x' || w < 16 || w > 32768) return 0;
    text = end + 1;
    long h = strtol(text, &end, 10);
    if (errno || end == text || *end || h < 16 || h > 32768) return 0;
    *width = (int)w; *height = (int)h;
    return 1;
}
#endif
