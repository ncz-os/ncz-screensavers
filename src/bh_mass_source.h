/* A mass is shown, or used for anything shown, only when somebody published it
 * or the user set it. The picture may run on a nominal value of its own, but no
 * number and no scale comes out of that value. */
#ifndef BH_MASS_SOURCE_H
#define BH_MASS_SOURCE_H

#include <math.h>
#include <stdio.h>

/* How the mass of this run is known. Where the number came from (preset file,
 * command line) says nothing about it: the object record does. PUBLISHED values
 * carry the record's own confidence label (measured, estimated, ...). */
typedef enum {
    BH_MASS_UNKNOWN,      /* the object has no single published mass */
    BH_MASS_PUBLISHED,    /* the number is the object record's mass */
    BH_MASS_ILLUSTRATIVE, /* drawn or chosen for the picture */
    BH_MASS_USER          /* no object named; the user's own number */
} bh_mass_kind;

/* published is the object record's mass, 0 when it has none or no object is
 * named; user_set is true for a number the user (not a preset) gave. */
static inline bh_mass_kind bh_mass_classify(double mass, double published,
                                            int has_object, int user_set)
{
    if (published > 0. && fabs(mass - published) <= 1e-6 * published)
        return BH_MASS_PUBLISHED;
    if (has_object) return published > 0. ? BH_MASS_ILLUSTRATIVE : BH_MASS_UNKNOWN;
    return user_set ? BH_MASS_USER : BH_MASS_ILLUSTRATIVE;
}

/* The middle of a range on a log scale, for the picture only. Never shown. */
static inline double bh_mass_nominal(double lo, double hi)
{
    return hi > lo && lo > 0. ? sqrt(lo * hi) : lo;
}

static inline const char *bh_mass_words(char *out, size_t n, double v)
{
    if (v >= 1e9) snprintf(out, n, "%.3gbn", v / 1e9);
    else if (v >= 1e6) snprintf(out, n, "%.3gm", v / 1e6);
    else snprintf(out, n, "%.6g", v);
    return out;
}

/* What to say about an object with no single published mass: its published
 * range or limit, else that nobody has measured it. */
static inline void bh_mass_note(char *out, size_t n, double lo, double hi)
{
    char a[24], b[24];
    bh_mass_words(a, sizeof a, lo);
    bh_mass_words(b, sizeof b, hi);
    if (lo > 0. && hi > lo) snprintf(out, n, "mass %s to %s suns", a, b);
    else if (lo > 0. && hi == lo) snprintf(out, n, "mass %s suns", a);
    else if (hi > 0.) snprintf(out, n, "mass under %s suns", b);
    else if (lo > 0.) snprintf(out, n, "mass over %s suns", a);
    else snprintf(out, n, "mass not measured");
}

/* The mass of the heaviest of several holes: only a published component mass of
 * a merger is one. The split the animation draws is its own. 0 = not known. */
static inline double bh_mass_largest(int merger, double primary, double secondary)
{
    if (!merger || !(primary > 0.) || !(secondary > 0.)) return 0.;
    return primary > secondary ? primary : secondary;
}

#endif
