/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_SEASON_H
#define BLACKHOLE_SEASON_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    BH_SEASON_NONE = -1,
    BH_PALETTE_LILAC = 12, BH_PALETTE_HALLOWEEN, BH_PALETTE_WINTER,
    BH_PALETTE_VALENTINE, BH_PALETTE_STPATRICK, BH_PALETTE_INDEPENDENCE,
    BH_PALETTE_PRIDE, BH_PALETTE_LUNARNEW, BH_PALETTE_DIWALI,
    BH_PALETTE_THANKSGIVING, BH_PALETTE_EASTER, BH_PALETTE_HANUKKAH,
    BH_PALETTE_CHRISTMAS
};

/* Gregorian ordinal, with January 1 of year 1 at day 1. */
static inline int bh_season_day(int y, int m, int d)
{
    static const int offsets[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    int n = y - 1;
    int leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    return 365*n + n/4 - n/100 + n/400 + offsets[m-1] + d + (m > 2 && leap);
}

static inline int bh_season_parse_date(const char *s)
{
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return 0;
    for (int i = 0; i < 10; ++i)
        if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return 0;
    int y = atoi(s), m = atoi(s+5), d = atoi(s+8);
    if (y < 1 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
    int day = bh_season_day(y,m,d);
    int next = m == 12 ? bh_season_day(y+1,1,1) : bh_season_day(y,m+1,1);
    return day < next ? day : 0;
}

/* Gregorian computus (Meeus/Jones/Butcher). */
static inline int bh_easter_date(int y)
{
    int a = y%19, b = y/100, c = y%100;
    int h = (19*a+b-b/4-(b-(b+8)/25+1)/3+15)%30;
    int l = (32+2*(b%4)+2*(c/4)-h-c%4)%7;
    int n = h+l-7*((a+11*h+22*l)/451)+114;
    return bh_season_day(y,n/31,n%31+1);
}

static inline int bh_thanksgiving(int y)
{
    int nov = bh_season_day(y,11,1);
    return nov + (4-nov%7+7)%7 + 21;
}

/* Dershowitz and Reingold, Calendrical Calculations, Hebrew calendar.
 * Apply the molad postponement and the adjacent-year adjustments. */
static inline int bh_hebrew_delay(int year)
{
    int months = (235*year-234)/19;
    int64_t parts = 12084+13753LL*months;
    int day = 29*months+parts/25920;
    return day + ((3*(day+1))%7 < 3);
}

static inline int bh_hebrew_new_year(int year)
{
    int day = bh_hebrew_delay(year);
    int next = bh_hebrew_delay(year+1) - day;
    int prev = day - bh_hebrew_delay(year-1);
    return day - 1373427 + (next == 356 ? 2 : prev == 382 ? 1 : 0);
}

static inline int bh_hanukkah_start(int y)
{
    int hebrew = y+3761;
    int tishri = bh_hebrew_new_year(hebrew);
    int length = bh_hebrew_new_year(hebrew+1)-tishri;
    /* 25 Kislev begins on the preceding Gregorian evening. */
    return tishri + 30 + 29 + (length%10 == 5) + 23;
}

/* Meeus, Astronomical Algorithms, 2nd ed., chapter 49. The principal
 * new-moon corrections suffice here. The windows absorb a day or two
 * of error, including civil-date and local observance differences. */
static inline double bh_new_moon(double k)
{
    const double rad = .017453292519943295;
    double t = k/1236.85;
    double m = rad*(2.5534+29.10535670*k-.0000014*t*t);
    double moon = rad*(201.5643+385.81693528*k+.0107582*t*t);
    double f = rad*(160.7108+390.67050284*k-.0016118*t*t);
    double e = 1.-.002516*t-.0000074*t*t;
    return 2451550.09765+29.530588853*k+.0001337*t*t
           -.40720*sin(moon)+.17241*e*sin(m)+.01608*sin(2*moon)
           +.01039*sin(2*f)+.00739*e*sin(moon-m)-.00514*e*sin(moon+m)
           +.00208*e*e*sin(2*m)-.00111*sin(moon-2*f)-.00057*sin(moon+2*f);
}

static inline int bh_moon_in_window(int first, int last, double offset, int latest)
{
    /* Convert TT approximately to local civil days (TT is about a minute ahead). */
    const double epoch = 1721424.5;
    double k = floor((first+epoch-2451550.09765)/29.530588853);
    int found = 0;
    for (int i = 0; i < 4; ++i) {
        int day = (int)floor(bh_new_moon(k+i)-epoch+offset-.001);
        if (day < first || day > last) continue;
        if (!latest) return day;
        found = day;
    }
    return found;
}

static inline int bh_lunar_new_year(int y)
{
    return bh_moon_in_window(bh_season_day(y,1,21),bh_season_day(y,2,20),8./24.,0);
}

static inline int bh_diwali(int y)
{
    /* Kartika amavasya at evening. Approximate with the last evening
     * before conjunction, using 18:00 IST for the evening boundary. */
    return bh_moon_in_window(bh_season_day(y,10,15),bh_season_day(y,11,15),
                             (5.5-18.)/24.,1);
}

typedef struct {
    int palette, month, day, before, after;
    int (*date)(int);
} BhSeasonWindow;

static const BhSeasonWindow bh_season_windows[] = {
    {BH_PALETTE_HALLOWEEN,    10,31,13, 1,NULL},
    {BH_PALETTE_CHRISTMAS,    12,25, 1, 0,NULL},
    {BH_PALETTE_WINTER,       12,25,15, 8,NULL},
    {BH_PALETTE_VALENTINE,     2,14, 7, 0,NULL},
    {BH_PALETTE_STPATRICK,     3,17, 7, 0,NULL},
    {BH_PALETTE_INDEPENDENCE,  7, 4, 3, 0,NULL},
    {BH_PALETTE_PRIDE,         6,15,14,15,NULL},
    {BH_PALETTE_LUNARNEW,      0, 0, 5,10,bh_lunar_new_year},
    {BH_PALETTE_DIWALI,        0, 0, 3, 3,bh_diwali},
    {BH_PALETTE_THANKSGIVING,  0, 0, 5, 2,bh_thanksgiving},
    {BH_PALETTE_EASTER,        0, 0, 7, 1,bh_easter_date},
    {BH_PALETTE_HANUKKAH,      0, 0, 0, 8,bh_hanukkah_start},
};

static inline int bh_season_active_day(int year, int day)
{
    int best = BH_SEASON_NONE, distance = 366;
    if (!day) return best;
    for (unsigned i = 0; i < sizeof bh_season_windows/sizeof *bh_season_windows; ++i) {
        const BhSeasonWindow *w = &bh_season_windows[i];
        int anchor = w->date ? w->date(year) : bh_season_day(year,w->month,w->day);
        if (year > 1 && day < bh_season_day(year,1,10)) {
            if (w->palette == BH_PALETTE_WINTER) anchor = bh_season_day(year-1,12,25);
            if (w->palette == BH_PALETTE_HANUKKAH) anchor = bh_hanukkah_start(year-1);
        }
        int delta = day-anchor;
        /* Equal distances keep the first row in the table. */
        if (anchor && delta >= -w->before && delta <= w->after && abs(delta) < distance) {
            best = w->palette;
            distance = abs(delta);
        }
    }
    return best;
}

static inline int bh_season_active(int year, int month, int day)
{
    if (year < 1 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31)
        return BH_SEASON_NONE;
    int ordinal = bh_season_day(year,month,day);
    int next = month == 12 ? bh_season_day(year+1,1,1) : bh_season_day(year,month+1,1);
    return ordinal < next ? bh_season_active_day(year,ordinal) : BH_SEASON_NONE;
}

static inline int bh_season_override(const char *date, int *active)
{
    int day = bh_season_parse_date(date);
    if (!day) return 0;
    *active = bh_season_active_day(atoi(date),day);
    return 1;
}

/* The Palette choice that follows the calendar. */
#define BH_PALETTE_HOLIDAYS "holidays"
#define BH_PALETTE_HOLIDAYS_LABEL "Holiday colors, by date"

/* The one Palette choice, from the palette value and the retired "seasonal"
 * setting that old files, variables and share codes may still carry: a palette
 * name there replaced the palette, "auto" asked for holiday colors where no
 * palette was chosen, "off" says nothing. keep_palette: the palette was given
 * by a later source than the old setting, so it is the newer choice. */
static inline const char *bh_palette_choice(const char *seasonal, const char *palette,
                                            int palette_set, int keep_palette)
{
    if (!seasonal || !*seasonal || !strcmp(seasonal,"off") || keep_palette) return palette;
    if (strcmp(seasonal,"auto")) return seasonal;
    return palette_set ? palette : BH_PALETTE_HOLIDAYS;
}
#endif
