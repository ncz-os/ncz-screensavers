/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_GALAXY_MODEL_H
#define BLACKHOLE_GALAXY_MODEL_H

#include <math.h>

/* Radii are in disk scale lengths and angles in radians. The smooth disk,
 * arm populations and colours use the same scalar equations in C and GLSL.
 * Knot radii sample a truncated inverse-cube size distribution. */
typedef struct BhGalaxyPopulation BhGalaxyPopulation;

#define BH_GALAXY_MODEL \
struct BhGalaxyPopulation { float oldDisk, young, hii, dust; }; \
BH_GAL_LOCAL float bhg_clamp(float x, float lo, float hi) { \
    return x < lo ? lo : x > hi ? hi : x; \
} \
BH_GAL_LOCAL float bhg_smooth(float lo, float hi, float x) { \
    float t = bhg_clamp((x-lo)/(hi-lo), 0., 1.); \
    return t*t*(3.-2.*t); \
} \
BH_GAL_LOCAL float bhg_fract(float x) { return x-floor(x); } \
BH_GAL_LOCAL float bhg_hash(float x, float y) { \
    float a = bhg_fract(x*.1031+y*.13787); \
    float b = bhg_fract(y*.11369+x*.1099); \
    return bhg_fract((a+19.19)*(b+7.17)*(a+b)); \
} \
BH_GAL_LOCAL float bhg_random(float seed, float key) { \
    return bhg_hash(seed*.017, key+seed*.011); \
} \
BH_GAL_LOCAL int bhg_arms(int kind) { \
    return kind==9 ? 4 : kind==0 || kind==2 || kind==7 || kind==8 || kind==10 || kind==11 ? 2 : 0; \
} \
BH_GAL_LOCAL int bhg_segments(int kind) { return kind==1 ? 7 : 0; } \
BH_GAL_LOCAL float bhg_start(int kind) { return kind==2 || kind==11 ? 1.18 : kind==10 ? .78 : .55; } \
BH_GAL_LOCAL float bhg_winding(float seed) { return bhg_random(seed, 4.) < .5 ? -1. : 1.; } \
BH_GAL_LOCAL float bhg_log_radius(int kind, float r) { \
    return log(bhg_clamp(r,.35,6.)/bhg_start(kind)); \
} \
BH_GAL_LOCAL float bhg_slope(int kind, float seed) { \
    float t = bhg_random(seed, 2.); \
    return kind==2 || kind==11 ? 3.08+.57*t : kind==8 || kind==1 ? 2.40+.47*t : kind==9 ? 3.35+.45*t : 2.28+.99*t; \
} \
BH_GAL_LOCAL float bhg_pitch(int kind, float seed, float r) { \
    return atan(1./(bhg_slope(kind,seed)+.16*bhg_log_radius(kind,r))); \
} \
BH_GAL_LOCAL float bhg_wrap(float a) { \
    return 6.2831853*(bhg_fract(a/6.2831853+.5)-.5); \
} \
BH_GAL_LOCAL float bhg_angle(int kind, float seed, float r, int arm) { \
    float q = bhg_log_radius(kind,r); \
    float phase = kind==2 || kind==10 || kind==11 ? 0. : 6.2831853*bhg_random(seed,7.); \
    float offset = arm==0 ? 0. : 3.14159265+(kind==2 ? 0. : .28*(bhg_random(seed,9.)-.5)); \
    if(kind==9)offset=BH_GAL_FLOAT(arm)*1.5707963+.20*(bhg_random(seed,30.+BH_GAL_FLOAT(arm))-.5); \
    return phase+offset+bhg_winding(seed)*q*(bhg_slope(kind,seed)+.08*q); \
} \
BH_GAL_LOCAL float bhg_bell(float x) { return exp(-x*x); } \
BH_GAL_LOCAL float bhg_edge(float r) { return 1.-bhg_smooth(3.65,5.8,r); } \
BH_GAL_LOCAL float bhg_old_disk(float r, float arm) { \
    return .32*exp(-r*.86)*bhg_edge(r)*(1.+.78*bhg_clamp(arm,0.,1.)); \
} \
BH_GAL_LOCAL float bhg_young_ridge(float across, float width) { \
    return bhg_bell((across-.64*width)/(.76*width)); \
} \
BH_GAL_LOCAL float bhg_dust_ridge(float across, float width, float compression) { \
    return bhg_bell((across+.49*width)/(.39*width*compression)); \
} \
BH_GAL_LOCAL float bhg_mix(float a, float b, float t) { return a+(b-a)*t; } \
BH_GAL_LOCAL float bhg_noise(float x, float y) { \
    float i=floor(x), j=floor(y), u=x-i, v=y-j; \
    u=u*u*(3.-2.*u); v=v*v*(3.-2.*v); \
    return bhg_mix(bhg_mix(bhg_hash(i,j),bhg_hash(i+1.,j),u), \
                   bhg_mix(bhg_hash(i,j+1.),bhg_hash(i+1.,j+1.),u),v); \
} \
BH_GAL_LOCAL float bhg_cloud(float x, float y) { \
    return .54*bhg_noise(x,y)+.29*bhg_noise((.84*x-.54*y)*2.07+27.,(.54*x+.84*y)*2.07+27.)+ \
        .17*bhg_noise((.63*x+.78*y)*4.19-16.,(-.78*x+.63*y)*4.19-16.); \
} \
BH_GAL_LOCAL float bhg_knot_radius(float u) { \
    float ratio=.13/.31; \
    return .13/sqrt(1.-(1.-ratio*ratio)*u); \
} \
BH_GAL_LOCAL float bhg_knot(float x, float y) { \
    float i=floor(x), j=floor(y); \
    float u=bhg_hash(i+23.,j-5.); \
    float dx=bhg_fract(x)-(.32+.36*bhg_hash(i-8.,j)); \
    float dy=bhg_fract(y)-(.32+.36*bhg_hash(i,j+12.)); \
    float radius=bhg_knot_radius(u); \
    float t=bhg_clamp((dx*dx+dy*dy)/(radius*radius),0.,1.); \
    return (1.-t)*(1.-t) * bhg_mix(.32,1.,u); \
} \
BH_GAL_LOCAL BhGalaxyPopulation bhg_add_arm(BhGalaxyPopulation p, float seed, float across, \
                                           float along, float width, float strength, float key) { \
    float x=along*3.3+key*17., y=across*16.+bhg_random(seed,5.)*79.; \
    float broad=bhg_noise(x*.31,y*.23); \
    float ripple=bhg_noise(x*.40+11.,key*3.1+bhg_random(seed,17.)*49.); \
    across+=width*(.90*(ripple-.5)+.68*(broad-.5)); \
    y=across*16.+bhg_random(seed,5.)*79.; \
    float gas=bhg_cloud(x,y), gap=bhg_smooth(.29,.66,.68*broad+.32*ripple); \
    float fork=width*(1.4+3.6*bhg_noise(along*.73+key,19.)); \
    float split=bhg_bell((across-fork)/(.60*width))*bhg_smooth(.48,.73,broad); \
    float section=floor(along*4.7+key), run=bhg_fract(along*4.7+key); \
    float featherNoise=bhg_hash(section+key,bhg_random(seed,6.)*89.); \
    float feather=bhg_bell((run-.47-.065*across/width)/.13)* \
               bhg_smooth(.75,1.7,across/width)*(1.-bhg_smooth(2.,4.2,across/width))* \
               bhg_smooth(.65,.88,featherNoise)*bhg_smooth(.02,.16,run)*(1.-bhg_smooth(.84,.98,run)); \
    float ridge=bhg_young_ridge(across,width); \
    float knots=1.6*bhg_knot(x*1.75+53.,y*.56+53.)+1.1*pow(gas,9.); \
    p.oldDisk+=strength*bhg_bell(across/(2.25*width)); \
    p.young+=strength*((.045+1.1*pow(gas,1.45))*ridge*(.10+.90*gap)+.36*split+.25*feather); \
    p.hii+=strength*knots*(ridge*gap+.22*split+.17*feather); \
    float compression=.56+.95*bhg_smooth(.21,.84,ripple); \
    float lane=bhg_dust_ridge(across,width,compression); \
    p.dust+=strength*(.18+.62*gas)*lane*(.21+.79*gap); \
    return p; \
} \
BH_GAL_LOCAL BhGalaxyPopulation bhg_population(int kind, float seed, float r, float a) { \
    BhGalaxyPopulation p; p.oldDisk=0.; p.young=0.; p.hii=0.; p.dust=0.; \
    float start=bhg_start(kind); \
    if(r>start && bhg_arms(kind)>0){ \
        float normal=sin(bhg_pitch(kind,seed,r)); \
        float mask=bhg_smooth(start,start+(kind==2||kind==11?.11:.31),r); \
        for(int arm=0;arm<bhg_arms(kind);arm++){ \
            float across=-bhg_winding(seed)*bhg_wrap(a-bhg_angle(kind,seed,r,arm))*r*normal; \
            float width=(.075+.035*r)*(kind==9?.70:1.); \
            float taper=1.-bhg_smooth(4.5,5.5,BH_GAL_ABS(across)/width); \
            if(taper>0.)p=bhg_add_arm(p,seed,across,r/normal,width,mask*taper*(arm==0?1.:.78),BH_GAL_FLOAT(arm+1)); \
        } \
    }else if(bhg_segments(kind)>0 && r>.38){ \
        for(int layer=0;layer<2;layer++){ \
            float radial=(r-.38)*1.65+BH_GAL_FLOAT(layer)*.5; \
            float band=floor(radial), t=bhg_fract(radial); \
            float center=.38+(band+.5-BH_GAL_FLOAT(layer)*.5)/1.65; \
            float curve=bhg_angle(kind,seed,r,0)-bhg_angle(kind,seed,center,0); \
            float sectors=BH_GAL_FLOAT(bhg_segments(kind)); \
            float sector=bhg_fract((a-curve)/6.2831853+bhg_random(seed,20.+band+BH_GAL_FLOAT(layer)*11.))*sectors; \
            float cell=floor(sector), key=cell+sectors*band+BH_GAL_FLOAT(layer)*67.; \
            float shift=bhg_mix(.31,.69,bhg_random(seed,120.+key)), u=bhg_fract(sector); \
            float mask=bhg_smooth(.04,.29,t)*(1.-bhg_smooth(.72,.96,t)); \
            mask*=bhg_smooth(.04,.19,u)*(1.-bhg_smooth(.81,.96,u)); \
            if(mask>0.)p=bhg_add_arm(p,seed,-bhg_winding(seed)*(u-shift)*r*.34,r*2.5,.039+.022*r,mask*bhg_mix(.35,.95,bhg_random(seed,200.+key)),key); \
        } \
    }else if(kind==5 || kind==6){ \
        float jitter=bhg_random(seed,13.)*75.; \
        float gas=bhg_cloud(r*cos(a)*4.+jitter,r*sin(a)*4.+jitter); \
        float ridge=kind==6?bhg_bell((r-1.64-.12*(gas-.5))/.16):bhg_smooth(.39,.72,gas); \
        /* Ring (kind 6): HII knots doubled (x4 vs x2) so the star-forming ring */ \
        /* shows pink knots and a bluer arm, lifting arm B/R toward the .83 target. */ \
        p.oldDisk=ridge*.68; p.young=ridge*gas*.33; p.hii=ridge*pow(gas,8.)*(kind==6?4.:2.); p.dust=ridge*gas*.22; \
    } \
    float edge=bhg_edge(r), envelope=exp(-r*.82)*edge; \
    p.young*=envelope*.91; p.hii*=envelope*.49; p.dust*=exp(-r*.23)*edge; \
    p.oldDisk=bhg_old_disk(r,p.oldDisk); \
    if(kind==3)p.oldDisk*=.78; \
    if(kind==4)p.oldDisk=0.; \
    if(kind==5)p.oldDisk*=.60; \
    /* Ring (kind 6): dim the old disk to .70 so the blue ring, not a red bulge, dominates. */ \
    if(kind==6)p.oldDisk*=.70; \
    return p; \
} \
BH_GAL_LOCAL float bhg_rgb(float oldDisk, float young, float hii, float bulge, \
                           float oldColor, float youngColor, float hiiColor, float bulgeColor) { \
    return oldDisk*oldColor+young*youngColor+hii*hiiColor+bulge*bulgeColor; \
} \
BH_GAL_LOCAL float bhg_red(BhGalaxyPopulation p, float bulge) { \
    return bhg_rgb(p.oldDisk,p.young,p.hii,bulge,1.,.48,1.,1.); \
} \
BH_GAL_LOCAL float bhg_green(BhGalaxyPopulation p, float bulge) { \
    return bhg_rgb(p.oldDisk,p.young,p.hii,bulge,.91,.70,.45,.68); \
} \
BH_GAL_LOCAL float bhg_blue(BhGalaxyPopulation p, float bulge) { \
    return bhg_rgb(p.oldDisk,p.young,p.hii,bulge,.76,1.,.60,.38); \
} \
BH_GAL_LOCAL float bhg_extinction(float dust, float cosineInclination, float band) { \
    float path = 1./sqrt(.04+.96*cosineInclination*cosineInclination); \
    return exp(-dust*path*band); \
} \
BH_GAL_LOCAL float bhg_highlight(float peak) { return 1./(.66+peak); }

/* GLSL uses the bare struct name at function boundaries. */
#define BH_GAL_FLOAT(x) ((float)(x))
#define BH_GAL_ABS fabs
#define BH_GAL_LOCAL static inline
BH_GALAXY_MODEL
#undef BH_GAL_LOCAL
#undef BH_GAL_ABS
#undef BH_GAL_FLOAT

#endif
