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
    {"winter", {{.05,.10,.28},{.20,.42,.68},{.67,.86,1},{.94,.46,.36},{1,.94,.78}},
     {.0003,.001,.002}, .14, {1,.77,.29}, .13, .48,0,0,.58,{0}},
    {"valentine", {{.17,.02,.14},{.37,.04,.26},{.66,.11,.36},{.92,.34,.57},{1,.82,.91}},
     {.0014,.0002,.001}, .12, {1,.49,.68}, .12, .48,0,0,.58,{0}},
    {"stpatrick", {{.02,.13,.09},{.03,.28,.14},{.10,.49,.21},{.50,.73,.22},{1,.86,.41}},
     {.0002,.0014,.0008}, .12, {.71,1,.27}, .12, .48,0,0,.58,{0}},
    {"independence", {{.09,.18,.66},{.32,.56,.98},{.94,.96,1},{.87,.19,.24},{1,.36,.34}},
     {.0003,.0004,.002}, .10, {1,1,1}, .10, .48,0,0,.58,{0}},
    {"pride", {{.29,.06,.78},{.09,.42,1},{.11,.78,.38},{1,.85,.18},{1,.23,.29}},
     {.0005,.0003,.0017}, .10, {.9,.72,1}, .10, .48,0,0,.58,{0}},
    {"lunarnew", {{.16,.018,.035},{.43,.035,.04},{.72,.08,.06},{1,.43,.08},{1,.85,.35}},
     {.0014,.0002,.0003}, .17, {1,.77,.20}, .17, .48,0,0,.58,{0}},
    {"diwali", {{.20,.065,.035},{.47,.14,.035},{.79,.29,.045},{1,.56,.09},{1,.88,.40}},
     {.0013,.0005,.0002}, .17, {1,.64,.17}, .24, .48,0,0,.58,{0}},
    {"thanksgiving", {{.14,.026,.033},{.32,.052,.037},{.53,.18,.07},{.74,.34,.13},{.95,.65,.27}},
     {.0012,.0004,.0002}, .10, {1,.47,.19}, .10, .48,0,0,.58,{0}},
    {"easter", {{.20,.13,.31},{.48,.33,.64},{.43,.74,.61},{.78,.87,.58},{1,.92,.66}},
     {.0004,.0005,.0012}, .06, {1,.91,.56}, .08, .48,0,0,.49,{0}},
    {"hanukkah", {{.04,.07,.24},{.08,.17,.45},{.15,.37,.69},{.53,.72,.94},{.87,.93,1}},
     {.0002,.0005,.0020}, .14, {.71,.84,1}, .14, .48,0,0,.58,{0}},
    {"christmas", {{.02,.12,.05},{.04,.26,.10},{.62,.05,.06},{.95,.16,.10},{1,.86,.44}},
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
