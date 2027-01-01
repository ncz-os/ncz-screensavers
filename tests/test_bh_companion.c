#include <assert.h>
#include <stddef.h>
#include "bh_companion.h"

int main(void)
{
    assert(bh_companion_feed("low-mass X-ray binary, transient", "orange dwarf") == BHC_FEED_ROCHE);
    assert(bh_companion_feed("X-ray binary", "blue supergiant") == BHC_FEED_WIND);
    assert(bh_companion_feed("Wolf-Rayet + black hole X-ray binary", "Wolf-Rayet star") == BHC_FEED_WIND);
    assert(bh_companion_feed("high-mass X-ray binary, persistent", "blue giant") == BHC_FEED_WIND);
    assert(bh_companion_feed("microquasar, supercritical-accretion X-ray binary", "blue supergiant") == BHC_FEED_UNKNOWN);
    assert(bh_companion_feed("candidate black-hole X-ray transient", NULL) == BHC_FEED_UNKNOWN);
    assert(bh_companion_feed(NULL, NULL) == BHC_FEED_UNKNOWN);
    /* a record that disagrees with itself: the named star decides */
    assert(bh_companion_feed("low-mass X-ray binary", "blue giant") == BHC_FEED_WIND);
    assert(bh_companion_feed("low-mass X-ray binary", "red supergiant") == BHC_FEED_ROCHE);
    assert(bh_companion_feed("high-mass X-ray binary", NULL) == BHC_FEED_WIND);
    return 0;
}
