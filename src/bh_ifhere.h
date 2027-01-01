/* bh_ifhere.h - "if it were here": how bright an object of a known total
 * luminosity would be at a chosen distance, and how much more glare the picture
 * gives it. All wavelengths, inverse square; dust, beaming, lensing and
 * redshift are ignored. */
#ifndef BH_IFHERE_H
#define BH_IFHERE_H
#include <math.h>
#include <string.h>

#include "bh_skyview.h"
#include "blackhole_luminosity_gen.h"

#define BHIF_PC_M 3.0856775814913673e16

/* Flux at a distance in parsecs, in units of the sunlight that reaches Earth. */
static inline double bhif_suns_at(double lsun, double distance_pc)
{
    return sv_suns(lsun, distance_pc * BHIF_PC_M / SV_LY);
}

/* Apparent bolometric magnitude there. */
static inline double bhif_apparent(double lsun, double distance_pc)
{
    return sv_magnitude(bhif_suns_at(lsun, distance_pc));
}

static inline const bh_luminosity *bhif_find(const char *catalog_id)
{
    for (size_t i = 0; catalog_id && i < sizeof bh_luminosities / sizeof *bh_luminosities; ++i)
        if (!strcmp(bh_luminosities[i].id, catalog_id)) return &bh_luminosities[i];
    return 0;
}

/* The picture's glare: multipliers for exposure, bloom and the light of the
 * core and jets. The real range is
 * fifteen powers of ten, so it is log-compressed, and capped so that detail
 * survives. An object with no published luminosity keeps 1, 1; a hole that
 * gives off no light is dimmed. */
typedef struct { float exposure, bloom, core; } bhif_glare;

static inline bhif_glare bhif_glare_of(const char *catalog_id)
{
    bhif_glare g = {1.f, 1.f, 1.f};
    const bh_luminosity *l = bhif_find(catalog_id);
    if (!l) return g;
    if (l->dark) { g.exposure = .7f; g.bloom = .5f; g.core = .85f; return g; }
    double x = fmin(15., fmax(0., log10(l->lsun)));
    /* Gentle up to a galaxy nucleus (10^9 Suns), steep for quasars. */
    g.exposure = (float)(.8 + .04 * fmin(x, 9.) + .3 * fmax(0., x - 9.));
    g.bloom = (float)(.6 + .09 * fmax(0., x - 4.));
    g.core = (float)(1. + .25 * fmax(0., x - 9.));  /* quasars only */
    return g;
}
#endif
