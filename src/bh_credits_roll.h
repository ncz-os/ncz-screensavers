/* SPDX-License-Identifier: Apache-2.0 */
/* The credits of the interactive window: the shared words (bh_credits_data.h)
 * cut into rows the overlay font can draw. No SDL and no GL, so
 * tests/test_bh_app.c runs it anywhere. */
#ifndef BH_CREDITS_ROLL_H
#define BH_CREDITS_ROLL_H
#include <string.h>
#include "bh_credits_data.h"

#define BHCR_COLS 26 /* BHO_MAX_CHARS */
#define BHCR_ROWS 600

typedef struct {
    char text[BHCR_COLS + 1];
    int title; /* 2 the name, 1 a section's title, 0 words */
} BhCreditsRow;

/* One paragraph, broken at spaces; a word wider than the column is cut.
 * Returns the new count, never more than cap. */
static inline int bhcr_wrap(BhCreditsRow *rows, int n, int cap, const char *s, int title)
{
    while (*s && n < cap) {
        int len = (int)strlen(s), cut = len;
        if (len > BHCR_COLS) {
            cut = BHCR_COLS;
            while (cut > 0 && s[cut] != ' ') --cut;
            if (!cut) cut = BHCR_COLS;
        }
        memcpy(rows[n].text, s, (size_t)cut);
        rows[n].text[cut] = 0;
        rows[n++].title = title;
        s += cut;
        while (*s == ' ') ++s;
    }
    return n;
}

static inline int bhcr_gap(BhCreditsRow *rows, int n, int cap)
{
    if (n < cap) { rows[n].text[0] = 0; rows[n++].title = 0; }
    return n;
}

/* The whole roll. Returns the number of rows. */
static inline int bhcr_build(BhCreditsRow *rows, int cap)
{
    int n = bhcr_wrap(rows, 0, cap, BHC_TITLE, 2);
    n = bhcr_wrap(rows, n, cap, BHC_AUTHOR, 1);
    n = bhcr_wrap(rows, n, cap, BHC_SITE, 0);
    for (int i = 0; bhc_lines[i].line; ++i) {
        n = bhcr_gap(rows, n, cap);
        if (bhc_lines[i].title) {
            n = bhcr_gap(rows, n, cap);
            n = bhcr_wrap(rows, n, cap, bhc_lines[i].title, 1);
        }
        n = bhcr_wrap(rows, n, cap, bhc_lines[i].line, 0);
    }
    return n;
}
#endif
