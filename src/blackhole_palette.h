/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_PALETTE_H
#define BLACKHOLE_PALETTE_H

#include "blackhole_season.h"
#include "blackhole_thermal.h"

/* Five sRGB stops from outer disk to inner rim. Sky and tints are linear.
 * A palette with an inner_kelvin takes its disk colors from the thermal table in
 * the ray marcher; the voxel engine uses the stops of every palette, so none may
 * be left empty. */
typedef struct {
    const char *name;
    float ramp[5][3], sky[3], bloom, spark[3], spark_strength;
    float transport, inner_kelvin, outer_kelvin, gain, tint[3];
} BhPalette;

#define BH_PALETTE_COUNT (BH_PALETTE_CHRISTMAS+1)
#define BH_PALETTE_PARAMS 9
static const BhPalette bh_new_palettes[BH_PALETTE_COUNT-BH_PALETTE_LILAC] = {
    {"lilac", {{.12,.07,.21},{.31,.20,.48},{.60,.44,.80},{.84,.70,.96},{1,.93,1}},
     {.0004,.0003,.0020}, .14, {.9,.7,1}, .30,
     BH_FROST_TRANSPORT, 14000,7000,.60, {1.14,.79,1.15}},
    {"halloween", {{.12,.025,.20},{.25,.05,.29},{.55,.13,.22},{.83,.32,.07},{1,.58,.21}},
     {.001,.0002,.002}, .15, {.16,.89,.08}, .13, .48,0,0,.58,{0}},
    {"winter", {{.03,.06,.20},{.03,.28,.30},{.22,.68,.62},{.90,.36,.34},{1,.92,.78}},
     {.0003,.001,.002}, .14, {1,.77,.29}, .13, .48,0,0,.58,{0}},
    {"valentine", {{.17,.02,.14},{.37,.04,.26},{.66,.11,.36},{.92,.34,.57},{1,.82,.91}},
     {.0014,.0002,.001}, .12, {1,.49,.68}, .12, .48,0,0,.58,{0}},
    {"stpatrick", {{.02,.13,.09},{.03,.28,.14},{.10,.49,.21},{.50,.73,.22},{1,.86,.41}},
     {.0002,.0014,.0008}, .12, {.71,1,.27}, .12, .48,0,0,.58,{0}},
    {"independence", {{.50,.02,.05},{.92,.05,.10},{.10,.28,1},{1,1,1},{1,.22,.24}},
     {.0003,.0004,.002}, .10, {1,1,1}, .10, .48,0,0,.58,{0}},
    {"pride", {{.29,.06,.78},{.09,.42,1},{.11,.78,.38},{1,.85,.18},{1,.23,.29}},
     {.0005,.0003,.0017}, .10, {.9,.72,1}, .10, .48,0,0,.58,{0}},
    {"lunarnew", {{.14,0,.03},{.45,0,.05},{.75,.01,.07},{1,.04,.06},{1,.72,.12}},
     {.0014,.0002,.0003}, .17, {1,.77,.20}, .17, .48,0,0,.58,{0}},
    {"diwali", {{.10,.02,.36},{.30,.02,.70},{.70,.03,.85},{1,.10,.55},{1,.62,.05}},
     {.0013,.0005,.0002}, .17, {1,.64,.17}, .24, .48,0,0,.58,{0}},
    {"thanksgiving", {{.13,.09,.02},{.27,.19,.04},{.42,.36,.08},{.66,.27,.05},{.88,.62,.34}},
     {.0012,.0004,.0002}, .10, {1,.47,.19}, .10, .48,0,0,.58,{0}},
    {"easter", {{.20,.13,.31},{.48,.33,.64},{.43,.74,.61},{.78,.87,.58},{1,.92,.66}},
     {.0004,.0005,.0012}, .06, {1,.91,.56}, .08, .48,0,0,.49,{0}},
    {"hanukkah", {{.04,.07,.24},{.08,.17,.45},{.15,.37,.69},{.53,.72,.94},{.87,.93,1}},
     {.0002,.0005,.0020}, .14, {.71,.84,1}, .14, .48,0,0,.58,{0}},
    {"christmas", {{.50,.02,.04},{.92,.03,.05},{.04,.60,.17},{.06,.80,.22},{.98,.04,.08}},
     {.0010,.0004,.0003}, .14, {1,.82,.35}, .14, .48,0,0,.58,{0}},
};

static inline const BhPalette *bh_new_palette(int id)
{
    return id >= BH_PALETTE_LILAC && id < BH_PALETTE_COUNT ?
           &bh_new_palettes[id-BH_PALETTE_LILAC] : NULL;
}

static inline int bh_new_palette_id(const char *name)
{
    for (int id = BH_PALETTE_LILAC; id < BH_PALETTE_COUNT; ++id)
        if (!strcmp(name,bh_new_palette(id)->name)) return id;
    return BH_SEASON_NONE;
}

/* Mirrors the shader's limited hybrid transport and bounded clump radiance. */
static inline double bh_new_palette_luma(const BhPalette *p, double radial,
                                         double dop, double grav, double clump)
{
    return fmin(.85, (.045+.955*pow(1.-radial,1.65)) *
                pow(dop*grav,4.*p->transport)*p->gain*(1.+p->spark_strength*clump));
}

/* The readout accent of a palette, sRGB. */
static inline void bh_palette_accent(const char *name, float rgb[3])
{
    static const struct { const char *name; float c[3]; } t[] = {
        {"stylized", {1.f, .74f, .41f}}, {"kipthorne", {1.f, .74f, .41f}}, {"thermal", {1.f, .66f, .38f}},
        {"singularity", {.79f, .66f, 1.f}}, {"slingshot", {.55f, .86f, 1.f}}, {"whitehole", {.64f, .81f, 1.f}},
        {"eht", {1.f, .55f, .28f}}, {"psychedelic", {1.f, .47f, .90f}}, {"synthwave", {.35f, .92f, 1.f}},
        {"cygnus", {.64f, .81f, 1.f}}, {"ember", {1.f, .55f, .28f}}, {"frost", {.68f, .89f, 1.f}},
        {"radio", {1.f, .62f, .25f}},
    };
    rgb[0] = 1.f; rgb[1] = .74f; rgb[2] = .41f;
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++)
        if (!strcmp(name, t[i].name)) { memcpy(rgb, t[i].c, sizeof t[i].c); return; }
    int id = bh_new_palette_id(name);
    const BhPalette *p = bh_new_palette(id);
    if (p) memcpy(rgb, p->ramp[3], 3 * sizeof *rgb);
}

static inline void bh_palette_uniforms(const BhPalette *p, float out[BH_PALETTE_PARAMS][4])
{
    memset(out,0,BH_PALETTE_PARAMS*4*sizeof(float));
    if (!p) return;
    for (int i = 0; i < 5; ++i)
        for (int c = 0; c < 3; ++c) out[i][c] = powf(p->ramp[i][c],2.2f);
    memcpy(out[5],p->sky,sizeof p->sky);
    out[5][3] = p->bloom;
    memcpy(out[6],p->spark,sizeof p->spark);
    out[6][3] = p->spark_strength;
    out[7][0] = p->transport;
    out[7][1] = p->inner_kelvin;
    out[7][2] = p->outer_kelvin;
    out[7][3] = p->gain;
    memcpy(out[8],p->tint,sizeof p->tint);
}
#endif
