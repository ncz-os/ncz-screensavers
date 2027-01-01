/* SPDX-License-Identifier: Apache-2.0 */
/* bh_jet_class.h - how large a jet is drawn, by the kind of object. Stellar
 * holes get short, thin jets so that a quasar's dwarfs them. An illustration
 * of rank only: no jet is drawn to scale. */
#ifndef BH_JET_CLASS_H
#define BH_JET_CLASS_H

#include <string.h>

enum { BHJ_PLAIN, BHJ_STELLAR, BHJ_ACTIVE, BHJ_RADIO, BHJ_QUASAR };

static inline int bh_jet_class(const char *group, const char *type, const char *id,
                               double mass_msun, int quasar_scene)
{
    /* A chosen list, not the type string: lobes are drawn only for these
     * catalog objects. Other hosts called radio galaxies keep the active jet. */
    static const char *const lobed[] = {"cygnus-a", "hercules-a", "ms0735",
                                        "centaurus-a", "ngc-4261", "ngc-1275"};
    /* stellar first: a "microquasar" is no quasar */
    if ((group && !strcmp(group, "stellar")) || (mass_msun > 0. && mass_msun < 100.))
        return BHJ_STELLAR;
    for (size_t i = 0; id && i < sizeof lobed / sizeof *lobed; ++i)
        if (!strcmp(id, lobed[i])) return BHJ_RADIO;
    if (quasar_scene || (type && (strstr(type, "uasar") || strstr(type, "lazar"))))
        return BHJ_QUASAR;
    /* intermediate-mass candidates and the like are left as they were */
    return group && !strcmp(group, "supermassive") ? BHJ_ACTIVE : BHJ_PLAIN;
}

/* The drawn length in r_s, fixed in the scene so that zooming and flying never
 * stretch or shrink a jet. Far past the frame at the usual views and ranked by
 * class; a lobed source ends nearer, so its lobes come into view on zooming
 * out. Real jets run millions of times farther: none of this is to scale. */
static inline float bh_jet_length(int jet_class)
{
    static const float r_s[] = {[BHJ_PLAIN] = 110.f, [BHJ_STELLAR] = 70.f, [BHJ_ACTIVE] = 140.f,
                                [BHJ_RADIO] = 100.f, [BHJ_QUASAR] = 180.f};
    return r_s[jet_class >= BHJ_PLAIN && jet_class <= BHJ_QUASAR ? jet_class : BHJ_PLAIN];
}

#endif
