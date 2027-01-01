/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stddef.h>
#include "bh_jet_class.h"

int main(void)
{
    /* stellar first: a microquasar is no quasar */
    assert(bh_jet_class("stellar", "Microquasar", "ss-433", 0., 0) == BHJ_STELLAR);
    assert(bh_jet_class(NULL, "Microquasar", "microquasar", 21., 0) == BHJ_STELLAR);
    assert(bh_jet_class("supermassive", "blazar (BL Lac)", "mrk-421", 0., 1) == BHJ_QUASAR);
    assert(bh_jet_class("supermassive", "quasar (radio-loud)", "3c-273", 2.6e8, 0) == BHJ_QUASAR);
    assert(bh_jet_class("supermassive", "radio galaxy (FR II)", "cygnus-a", 2.5e9, 0) == BHJ_RADIO);
    assert(bh_jet_class("supermassive", "radio galaxy nucleus", "m87-star", 6.5e9, 0) == BHJ_ACTIVE);
    assert(bh_jet_class(NULL, "Galactic nucleus", NULL, 0., 0) == BHJ_PLAIN);
    assert(bh_jet_class("exotic", "IMBH candidate", "hlx-1", 0., 0) == BHJ_PLAIN);
    assert(bh_jet_class("exotic", "IMBH candidate", NULL, 400., 0) == BHJ_PLAIN);
    /* not on the lobe list, whatever the type says */
    assert(bh_jet_class("supermassive", "binary SMBH candidate in a radio galaxy", "4c-37-11", 0., 0) == BHJ_ACTIVE);
    return 0;
}
