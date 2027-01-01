/* SPDX-License-Identifier: Apache-2.0 */
#ifndef HIVE_PANEL_H
#define HIVE_PANEL_H

#include <ctype.h>
#include <string.h>
#include "hive_hud.h"

/* The bus packs panel readings into consecutive lines. Match their leading
 * labels (or mount names) before allocating slots for new readings, so an
 * optional line cannot displace the ones that are still present. Repeated
 * labels such as GPU are matched in bus order. */
typedef struct { char key[HH_PANEL_LINES][HH_PANEL_CHARS]; } panel_order;

static const char *reading(const char *line) {
    if (!strncmp(line, "! ", 2)) line += 2;
    return line + strspn(line, " ");
}

static inline void pin_rows(panel_order *order, char lines[][HH_PANEL_CHARS],
                     unsigned char *inks, int *count) {
    panel_order next = {0};
    int dest[HH_PANEL_LINES], used[HH_PANEL_LINES] = {0};
    for (int i = 0; i < *count; i++) {
        const char *key = reading(lines[i]);
        size_t len = strcspn(key, " ");
        dest[i] = -1;
        for (int k = 0; k < HH_PANEL_LINES; k++) {
            if (!used[k] && strlen(order->key[k]) == len &&
                !strncmp(order->key[k], key, len)) {
                strcpy(next.key[k], order->key[k]);
                used[k] = 1;
                dest[i] = k;
                break;
            }
        }
    }
    char sorted[HH_PANEL_LINES][HH_PANEL_CHARS] = {{0}};
    unsigned char colors[HH_PANEL_LINES] = {0};
    int end = 0;
    for (int i = 0; i < *count; i++) {
        int k = dest[i];
        if (k < 0) {
            for (k = 0; k < HH_PANEL_LINES - 1 && used[k]; k++) {}
            used[k] = 1;
            const char *key = reading(lines[i]);
            memcpy(next.key[k], key, strcspn(key, " "));
        }
        strcpy(sorted[k], lines[i]);
        colors[k] = inks[i];
        if (k >= end) end = k + 1;
    }
    memcpy(lines, sorted, sizeof sorted);
    memcpy(inks, colors, sizeof colors);
    *order = next;
    *count = end;
}

/* Change the labels in bus-composed readings without touching names, paths
 * or model strings. Keep the two marker cells reserved even before an alarm. */
static inline int panel_text(char out[HH_PANEL_CHARS + 20], const char *line, int alt,
                             int alarm, int width) {
    static const char *const labels[] = {
        "kernel", "load", "ram", "gpu", "temp", "heat", "fans", "net", "link", "mac",
        "up", "network storage", "workers", "model slots", "models", "gate", "draining", "build busy",
        "disk full", "shared storage", "power", "heartbeat"
    };
    const char *s = reading(line);
    if (!strcmp(s, "STORAGE") && alt) s = "VOLUMES";
    /* line is a bare pointer, so the reading may be longer than the value
     * column will ever show: take at most what the buffer holds. */
    size_t size = sizeof(char[HH_PANEL_CHARS + 20]);
    memcpy(out, alarm ? "! " : "  ", 2);
    size_t slen = 0;
    while (slen < size - 3 && s[slen]) slen++;
    memcpy(out + 2, s, slen);
    out[2 + slen] = 0;
    /* Some composite lines from host_machine and host_storage include
     * span_num's -1 for an absent secondary reading. Leave that space dark. */
    static const char *const absent[] = {
        "  verify -1 of -1", "  cpu -1%", " nvme -1C", " x-1", " -1.00",
        " -1C", " -1%", " of -1", " -1"
    };
    if (!strncmp(s, "load ", 5) || !strncmp(s, "temp ", 5) ||
        !strncmp(s, "model slots ", 12) || !strncmp(s, "gpu ", 4) ||
        !strncmp(s, "fans ", 5) || *s == '/' || strstr(s, " x-1")) {
        for (size_t i = 0; i < sizeof absent / sizeof *absent; i++) {
            char *p;
            while ((p = strstr(out, absent[i]))) memset(p, ' ', strlen(absent[i]));
        }
    }
    for (size_t i = 0; i < sizeof labels / sizeof *labels; i++) {
        size_t n = strlen(labels[i]);
        if (!strncmp(s, labels[i], n) && (!s[n] || s[n] == ' ')) {
            if (alt)
                for (size_t j = 0; j < n; j++) out[2+j] = (char)toupper((unsigned char)s[j]);
            /* Choose the value column by screen size and label alone.
             * Wrapped readings and long device or model lists need the
             * original space for names and trailing units. */
            if (!s[n] || width < 55 ||
                (width < 80 && (!strcmp(labels[i], "models") || !strcmp(labels[i], "gpu") ||
                                !strcmp(labels[i], "gate") || !strcmp(labels[i], "kernel"))))
                return (int)n;
            size_t src = 3 + n;
            size_t size = sizeof(char[HH_PANEL_CHARS + 20]);
            size_t keep = strlen(out + src) + 1;
            /* out has HH_PANEL_CHARS + 20 bytes; the 18-column label pad
             * occupies out[2..19], so the moved value starts at out[20] and
             * must end in a NUL at or before out[HH_PANEL_CHARS + 19]. The
             * source clamp alone is not enough: it only keeps the read
             * inside out, and a short src would let the copy run past the
             * end once the destination offset is added. Clamp the
             * destination too and force a terminator there when truncated. */
            size_t room = size - 20;
            if (src >= size) keep = 0;
            else if (keep > size - src) keep = size - src;
            if (keep > room) keep = room;
            memmove(out + 20, out + src, keep);
            if (keep) out[20 + keep - 1] = 0;
            memset(out + 2 + n, ' ', 18 - n);
            for (int j = 16; j > 2 + (int)n; j -= 2) out[j] = '.';
            out[18] = ':';
            return 18;
        }
    }
    return 0;
}

#endif
