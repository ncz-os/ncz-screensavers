/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_GALAXY_HOSTS_H
#define BLACKHOLE_GALAXY_HOSTS_H

#include <math.h>
#include "blackhole_objects.h"

/* Keep the original bake IDs stable. E0..E7 are apparent axis ratios. */
enum {
    BHG_SPIRAL, BHG_FLOCCULENT, BHG_BARRED, BHG_S0, BHG_ELLIPTICAL,
    BHG_MAGELLANIC, BHG_RING, BHG_EDGE, BHG_PAIR, BHG_MULTI, BHG_WEAK,
    BHG_RINGED, BHG_BURST, BHG_E0, BHG_E1, BHG_E2, BHG_E3, BHG_E4,
    BHG_E5, BHG_E6, BHG_E7, BHG_COUNT
};
static const char *const bhg_type_names[BHG_COUNT] = {
    "spiral","flocculent","barred","lenticular","elliptical","irregular",
    "ring","edge-on","interacting","multi-arm","weak-bar","ringed-bar",
    "starburst","e0","e1","e2","e3","e4","e5","e6","e7"
};
static inline int bhg_pin(const char *type)
{
    for (int i=0;i<BHG_COUNT;i++) if (!strcmp(type,bhg_type_names[i])) return i;
    return -1;
}

/* Position angles measured east of north, from the approaching side.
 * The counterjet fractions are display contrasts, not measured fluxes.
 * A negative PA means the orientation is illustrative. See REPORT.md. */
typedef struct {
    const char *id;
    int kind;
    float pa, counter;
} BhGalaxyHost;

/* Values shared with the bake's nucleus and the viewer's u_galaxy_nucleus.
 * Positive selects the Milky Way's S-stars. Negative selects a radio source. */
enum { BHG_SGRA=1, BHG_M87=-1, BHG_CEN_A=-2, BHG_3C273=-3,
       BHG_TON618=-4, BHG_CYG_A=-5 };
static inline int bhg_nucleus(const char *id)
{
    if (!id) return 0;
    if (!strcmp(id,"sgr-a-star")) return BHG_SGRA;
    if (!strcmp(id,"m87-star")) return BHG_M87;
    if (!strcmp(id,"centaurus-a")) return BHG_CEN_A;
    if (!strcmp(id,"3c-273")) return BHG_3C273;
    if (!strcmp(id,"ton-618")) return BHG_TON618;
    if (!strcmp(id,"cygnus-a")) return BHG_CYG_A;
    return 0;
}

/* Tangent-plane scale times the lens factor. A projected lobe occupies
 * ten scale lengths along its axis and up to two across. Leave room for
 * the epicycle and the slight advance during the opening portrait. */
static inline float bhg_extent(int kind, float aspect, float pa, int jets)
{
    if (jets) {
        float x=fabsf(sinf(pa)), y=fabsf(cosf(pa));
        return 22500.f*fminf(aspect/(10.f*x+1.8f*y),1.f/(10.f*y+1.8f*x));
    }
    float span=kind==BHG_RING?10600.f:kind==BHG_MAGELLANIC?8600.f:
               kind==BHG_BURST?7700.f:kind==BHG_EDGE?5650.f:6500.f;
    float fit=span*fminf(1.f,aspect/1.6f);
    if(kind==BHG_ELLIPTICAL||kind>=BHG_E0){
        float ratio=kind==BHG_ELLIPTICAL?.86f:1.f-.1f*(kind-BHG_E0);
        return fminf(fit,5020.f/ratio);
    }
    return fit;
}

static inline BhGalaxyHost bhg_host(const bh_object *o)
{
    static const BhGalaxyHost hosts[] = {
        /* Bland-Hawthorn & Gerhard (2016), Beaton et al. (2007), RC3. */
        {"sgr-a-star",BHG_BARRED,-1,0}, {"m31-star",BHG_WEAK,-1,0},
        {"ngc-1068",BHG_RINGED,-1,.35f}, {"ngc-4151",BHG_WEAK,77,.45f},
        {"ngc-4258",BHG_WEAK,-1,.55f}, {"m104",BHG_EDGE,-1,0},
        {"ngc-1277",BHG_S0,-1,0}, {"m32",BHG_E2,-1,0},
        {"ngc-6240",BHG_PAIR,-1,0}, {"m60-ucd1",BHG_E1,-1,0},
        /* EHT 2019 I, Carilli & Barthel 1996, Courvoisier 1998,
         * Hardcastle et al. 2003, Worrall et al. 2010. */
        {"m87-star",BHG_ELLIPTICAL,290,.006f}, {"cygnus-a",BHG_E2,284,.72f},
        {"3c-273",BHG_E1,222,.003f}, {"centaurus-a",BHG_ELLIPTICAL,55,.27f},
        {"ngc-4261",BHG_E2,268,.72f}, {"ngc-1275",BHG_ELLIPTICAL,-1,.13f},
        {"hercules-a",BHG_E2,100,.60f}, {"ms0735",BHG_E1,-1,.73f},
        {"mrk-421",BHG_E1,-1,.015f}, {"oj-287",BHG_E1,-1,.015f},
        {"4c-37-11",BHG_E2,-1,.66f}, {"phoenix-a",BHG_ELLIPTICAL,-1,.55f},
        {"ngc-4889",BHG_E4,-1,0}, {"ngc-3842",BHG_E2,-1,0},
        {"ic-1101",BHG_E3,-1,0}, {"holm-15a",BHG_E2,-1,0},
        /* Merger interpretations and unresolved high-z analogues.
         * Marshall et al. 2024 (J1120), ApJ 737, 64 (H1821),
         * A&A 688, A157 (Ansky, early type). The exact early-type
         * subtypes and high-redshift surrogates are illustrative. */
        {"h1821-643",BHG_PAIR,-1,.40f}, {"ulas-j1120",BHG_PAIR,-1,0},
        {"sdss-j1502-1115",BHG_PAIR,-1,.5f}, {"pg1302-102",BHG_E2,-1,.25f},
        {"uhz1",BHG_MAGELLANIC,-1,0}, {"ghz9",BHG_MAGELLANIC,-1,0},
        {"ansky",BHG_S0,-1,0}, {"cid-947",BHG_BURST,-1,0},
        {"poniuaena",BHG_BURST,-1,0}, {"apm-08279",BHG_BURST,-1,0},
        {"s5-0014-81",BHG_E1,-1,.015f}, {"ton-618",BHG_E2,-1,.55f},
        {"j0529-4351",BHG_E2,-1,0}, {"smss-j2157",BHG_E2,-1,0},
        /* Morphological types from RC3 and the discovery papers; the far
         * quasars and galaxies use illustrative surrogates, as above. */
        {"m81-star",BHG_SPIRAL,-1,0}, {"circinus-nucleus",BHG_SPIRAL,-1,0},
        {"ngc-3115",BHG_S0,-1,0}, {"m84",BHG_E1,-1,0},
        {"ngc-4649",BHG_E2,-1,0}, {"ngc-1600",BHG_E3,-1,0},
        {"ngc-6166",BHG_ELLIPTICAL,-1,0}, {"abell-1201-bcg",BHG_ELLIPTICAL,-1,0},
        {"abell-2261-bcg",BHG_ELLIPTICAL,-1,0}, {"cosmic-horseshoe",BHG_ELLIPTICAL,-1,0},
        {"3c-279",BHG_E1,-1,0}, {"j0313-1806",BHG_BURST,-1,0},
        {"ulas-j1342",BHG_BURST,-1,0}, {"j0100-2802",BHG_BURST,-1,0},
        {"j1148-5251",BHG_BURST,-1,0}, {"gn-z11",BHG_MAGELLANIC,-1,0},
        {"ceers-1019",BHG_MAGELLANIC,-1,0},
        /* Non-nuclear objects only enter the zoom by explicit selection. */
        {"lmc-x1",BHG_MAGELLANIC,-1,0}, {"lmc-x3",BHG_MAGELLANIC,-1,0},
        {"ic10-x1",BHG_BURST,-1,0}, {"m33-x7",BHG_FLOCCULENT,-1,0},
        {"ngc300-x1",BHG_FLOCCULENT,-1,0}, {"sn-1997d",BHG_BARRED,-1,0},
        {"cxou-j132527",BHG_ELLIPTICAL,-1,0}, {"hlx-1",BHG_S0,-1,0},
        {"omega-cen-imbh",BHG_BARRED,-1,0}, {"m82-x1",BHG_BURST,-1,0},
        {"ngc205-imbh",BHG_E5,-1,0}, {"g1-imbh",BHG_WEAK,-1,0},
        {"tde-first-context",BHG_BARRED,-1,0}, {"at2022cmc",BHG_BURST,-1,.02f},
        {"sdss-j1201-30",BHG_E2,-1,0}
    };
    if (o && o->catalog_id) {
        for (size_t i=0;i<sizeof hosts/sizeof hosts[0];i++)
            if (!strcmp(hosts[i].id,o->catalog_id)) return hosts[i];
        if (o->group && !strcmp(o->group,"stellar"))
            return (BhGalaxyHost){o->catalog_id,BHG_BARRED,-1,0};
    }
    /* No unique host for a gravitational wave localization. */
    return (BhGalaxyHost){NULL,-1,-1,0};
}

static inline int bhg_quasar(const bh_object *o)
{
    return o && o->scene && !strcmp(o->scene,"quasar");
}
/* Most quasars are radio-quiet: a bright disk and a wind, without jets. */
static inline int bhg_radio_quiet_quasar(const bh_object *o)
{
    return bhg_quasar(o) && !o->jet;
}
/* Counterjet fraction of the zoom, 0 for no jets. The record of the object
 * decides; the table only says how bright the far side is. */
static inline float bhg_jets(const bh_object *o, float counter)
{
    if (bhg_radio_quiet_quasar(o)) return 0;
    return o && o->jet && counter<=0 ? .45f : counter;
}
#endif
