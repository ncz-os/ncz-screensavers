/* How a companion star feeds the hole, from the catalog record alone. */
#ifndef BH_COMPANION_H
#define BH_COMPANION_H
#include <string.h>

enum { BHC_FEED_UNKNOWN, BHC_FEED_ROCHE, BHC_FEED_WIND };

/* type and companion are the record's own words; either may be NULL.
 * A wind for a hot massive star, and the named star wins over the system's type
 * if the two disagree; otherwise Roche-lobe overflow (a tidally drawn star and
 * a stream from its tip) only where the record says low-mass X-ray binary; a
 * wind where it says high-mass X-ray binary and the star is not named.
 * Otherwise unknown: nothing is claimed about the star's shape, so the drawing
 * keeps a round star and its usual illustrative stream. */
static inline int bh_companion_feed(const char *type, const char *companion)
{
    if (type && strstr(type, "supercritical")) return BHC_FEED_UNKNOWN;
    if (companion && (strstr(companion, "supergiant") || strstr(companion, "Wolf-Rayet") ||
                      strstr(companion, "blue giant")) && strcmp(companion, "red supergiant"))
        return BHC_FEED_WIND;
    if (type && strstr(type, "low-mass X-ray binary")) return BHC_FEED_ROCHE;
    if (type && strstr(type, "high-mass X-ray binary")) return BHC_FEED_WIND;
    return BHC_FEED_UNKNOWN;
}
#endif
