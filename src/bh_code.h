/* SPDX-License-Identifier: Apache-2.0 */
/* bh_code.h - take-home codes: base32 text with a GF(32) check symbol.
 *
 * A take-home code is a short piece of text a child can copy down and type
 * in on another device. The text is Crockford base32 (no look-alike letters)
 * in groups of five separated by '-', and it carries one extra check symbol
 * so a mistyped character is rejected instead of opening a different place.
 *
 * The core is platform free: no I/O, no allocation, no locale, no text
 * generation. Callers turn the status enum into localized strings.
 *
 * Layout (MSB first, five bits per symbol):
 *
 *   place, format 0 (scenes single to quasar):
 *           format 2 | generator 5 | seed 24 | scene 4 | palette 6 |
 *           spin 3 | labels 1                                  = 45 bits
 *   place, format 1 (every later scene):
 *           format 2 | generator 4 | seed 24 | scene 5 | palette 6 |
 *           spin 3 | labels 1                                  = 45 bits
 *
 * The encoder writes format 0 whenever it can, so codes for the scenes of
 * 0.8.41 and earlier do not change and older versions still read them; an
 * older version answers "newer" to a format 1 code.
 *   moment  mode 2 | mode specific payload
 *           tour:  clock 7 | tour 6 | progress 10               = 25 bits
 *           probe: aim 6 | pass 7 | speed 6 | position 9        = 30 bits
 *           free:  clock 6 | dist 6 | az 7 | el 6 | roll 4 |
 *                  look 2 + look 2                             = 35 bits
 *
 * The place payload is nine symbols, the moment payload is appended after
 * it and padded with zero bits to a whole symbol, and the check symbol
 * covers every data symbol of the code.
 */
#ifndef BH_CODE_H
#define BH_CODE_H

#include <stddef.h>
#include <stdint.h>

/* Data symbols carried by one code (the check symbol is not counted). */
#define BH_CODE_MAX_SYMBOLS 30

/* Code format versions and the generator version written into every place. */
#define BH_CODE_FORMAT 0      /* four bit scene field */
#define BH_CODE_FORMAT_WIDE 1 /* five bit scene field */
/* Scene indexes below this one are written in BH_CODE_FORMAT. */
#define BH_CODE_NARROW_SCENES 7
#define BH_CODE_GENERATOR 0

typedef enum {
    BH_CODE_OK,          /* text is a valid code */
    BH_CODE_EMPTY,       /* nothing but separators */
    BH_CODE_BAD_CHAR,    /* a character outside the alphabet */
    BH_CODE_BAD_LENGTH,  /* not a possible number of symbols */
    BH_CODE_TYPO,        /* the check symbol does not match */
    BH_CODE_NEWER        /* a code from a newer format or generator */
} BhCodeStatus;

/* Where the place sits: the seed and the settings that change the image. */
typedef struct {
    uint32_t seed;       /* scene seed, below 2^24 */
    uint8_t scene;       /* BH_SC_* scene index */
    uint8_t palette;     /* resolved palette index, below 64 */
    uint8_t spin_step;   /* spin step, 0..7 */
    uint8_t labels;      /* labels on (1) or off (0) */
} BhPlace;

typedef enum {
    BH_MOMENT_NONE = -1,
    BH_MOMENT_TOUR = 0,
    BH_MOMENT_PROBE = 1,
    BH_MOMENT_FREE = 2
} BhMomentMode;

/* Where in the scene the moment sits. Fields hold quantized steps in the
 * bit widths of the layout above; fields that do not belong to the mode
 * are zero. The free camera look offset is two two bit steps in one
 * field: bits 3-2 are the horizontal offset and bits 1-0 the vertical
 * one, both in steps of five degrees over -10..+5. */
typedef struct {
    BhMomentMode mode;
    uint16_t clock;      /* simulation clock step */
    uint8_t tour;        /* flight plan index */
    uint16_t progress;   /* progress along the tour, in steps */
    uint8_t aim;         /* probe aim step */
    uint8_t pass;        /* probe closest pass step */
    uint8_t speed;       /* probe speed step */
    uint16_t pos;        /* position along the probe path, in steps */
    uint8_t dist;        /* free camera distance step */
    uint8_t az;          /* free camera azimuth step */
    uint8_t el;          /* free camera elevation step */
    uint8_t roll;        /* free camera roll step */
    uint8_t look;        /* free camera look offset steps */
} BhMoment;

/* Writes sym[0..n-1] plus the check symbol as grouped upper-case text.
 * Returns the number of characters written (not counting the terminator),
 * or -1 when cap is too small. */
int bh_code_format(const uint8_t *sym, int n, char *out, size_t cap);

/* Normalizes text, verifies the check symbol and strips it.
 * sym receives the data symbols only; n receives their count.
 * Returns BH_CODE_OK or the reason the text is not a code. */
BhCodeStatus bh_code_parse(const char *text, uint8_t *sym, int *n);

/* The check symbol for n data symbols (0..31). */
uint8_t bh_code_check(const uint8_t *sym, int n);

/* Writes the code for a place and an optional moment.
 * m == NULL (or mode BH_MOMENT_NONE) writes the place only.
 * Returns the number of characters written, or -1 on a bad argument. */
int bh_code_encode(const BhPlace *p, const BhMoment *m, char *out, size_t cap);

/* Reads a code back into a place and a moment.
 * m may be NULL; otherwise its mode is BH_MOMENT_NONE for a place only
 * code. Returns BH_CODE_OK or the reason the text is not a code. */
BhCodeStatus bh_code_decode(const char *text, BhPlace *p, BhMoment *m);

/* The spin parameter for a spin step (0..7). */
float bh_code_spin(uint8_t spin_step);

#endif /* BH_CODE_H */
