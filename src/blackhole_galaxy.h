/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_GALAXY_H
#define BLACKHOLE_GALAXY_H
#include "blackhole_galaxy_model.h"
#include "blackhole_scenes.h"
/* Types: spiral, flocculent, barred, lenticular, elliptical, irregular,
 * ring, edge-on, interacting. A cycle permutes all nine before repeating. */
static int bh_galaxy_type(uint32_t seed,long cycle,int pin){
 return pin>=0?pin:(int)((bhs_hash(seed,975)+(uint32_t)cycle)%9);
}
#define BH_GAL_STRINGIFY_(...) #__VA_ARGS__
#define BH_GAL_STRINGIFY(...) BH_GAL_STRINGIFY_(__VA_ARGS__)
#define BH_GAL_LOCAL
#define BH_GAL_FLOAT(x) float(x)
#define BH_GAL_ABS abs
static const char *bh_galaxy_fs =
"#version 300 es\n"
"precision highp float;\n"
"uniform float seed;\n"
"uniform int kind;\n"
"uniform float refinement;\n"
"uniform float nucleus;\n"
"out vec4 color;\n"
BH_GAL_STRINGIFY(BH_GALAXY_MODEL) "\n"
"float rnd(float k){return bhg_random(mod(seed,8191.),k); }\n"
"float starsAt(vec2 p,float cells){\n"
" vec2 q=mat2(.8,.6,-.6,.8)*p*cells;\n"
" vec2 cell=floor(q)+rnd(19.)*182., f=fract(q);\n"
" float hit=bhg_hash(cell.x+9.,cell.y+27.);\n"
" if(hit<.975)return 0.;\n"
" vec2 center=.24+.52*vec2(bhg_hash(cell.x,cell.y),bhg_hash(cell.x+21.,cell.y-4.));\n"
" float d=length(f-center);\n"
" return bhg_bell(d/.13)*mix(.19,1.,pow((hit-.975)/.025,4.));\n"
"}\n"
"void main(){\n"
" float scale=refinement>.5?.03125:1.;\n"
" float size=refinement<0.?1024.:2048.;\n"
" vec2 p=(gl_FragCoord.xy/size-.5)*12.*scale;\n"
" float r=length(p), a=r>0.?atan(p.y,p.x):0., edge=bhg_edge(r);\n"
" if(edge<=0.){color=vec4(0.);return;}\n"
" float modelSeed=mod(seed,8191.);\n"
" if(refinement<0.){\n"
"  float stars=starsAt(p,10.)*edge*exp(-r*.66)*smoothstep(.24,.6,r);\n"
"  color=vec4(stars,0.,0.,1.);return;\n"
" }\n"
" BhGalaxyPopulation pop=bhg_population(kind,modelSeed,r,a);\n"
" float start=bhg_start(kind);\n"
" float bulge=.49*exp(-5.1*pow(r,.60));\n"
" if(kind==2)bulge+=.35*exp(-pow(abs(p.x)/start,4.)*2.0-p.y*p.y*37.);\n"
" if(kind==3)bulge*=1.7;\n"
" if(kind==4)bulge=2.6*exp(-4.4*pow(length(p*vec2(1.,1.13)),.38));\n"
" if(kind==5)bulge*=.23;\n"
" if(kind==8){\n"
"  vec2 q=p-vec2(2.1,1.1);\n"
"  pop.oldDisk+=(.23*exp(-length(q)*2.8)+.055*bhg_bell((p.y-.28*p.x*p.x)/.25)*exp(-r*.55))*edge;\n"
"  pop.young+=.035*bhg_cloud(p.x*11.,p.y*11.)*exp(-length(q)*1.7)*edge;\n"
" }\n"
" bulge=(bulge+.45*bhg_bell(r/.027))*edge;\n"
" float dust=clamp(pop.dust,0.,1.);\n"
" vec3 c=vec3(bhg_red(pop,bulge),bhg_green(pop,bulge),bhg_blue(pop,bulge));\n"
" if(refinement>.5)c*=1.+.15*(bhg_noise(p.x*630.+rnd(12.)*41.,p.y*630.+rnd(12.)*41.)-.5)*smoothstep(.003,.03,r);\n"
" if(kind==4)c+=vec3(1.,.89,.70)*starsAt(p,18.)*exp(-r*.77)*edge*.20;\n"
" // M87: one-sided, tapered kiloparsec-scale jet embedded in the halo.\n"
" // The closing view uses the existing bent-ray relativistic jet.\n"
" if(nucleus<-.5){float along=p.x,wide=.012+.025*abs(along);\n"
"  float jet=exp(-p.y*p.y/(wide*wide)-abs(along)*.7)*smoothstep(.04,.12,abs(along));\n"
"  jet*=along>0.?1.:.06;jet*=.55+.45*pow(.5+.5*cos(along*24.),4.);\n"
"  c+=vec3(.12,.23,.36)*jet*edge;}\n"

" float resolved=0.;\n"
" if(nucleus>.5&&refinement>.5){\n"
"  // Compressed circular S-star orbits; angular evolution is applied by\n"
"  // the sampler with Kepler omega proportional to radius^-3/2.\n"
"  for(int i=0;i<8;i++){float k=float(i),rr=.012+.012*k;\n"
"   float az=6.2831853*rnd(40.+k);vec2 center=rr*vec2(cos(az),sin(az));\n"
"   resolved+=exp(-dot(p-center,p-center)/.00000018)*(.3+.7*rnd(60.+k));}\n"
"  // A broad optically thin, ring-like nuclear flow, with no centre fill.\n"
"  c=vec3(1.,.72,.43)*bulge; // circular flow: rotation does not shear nuclear dust texels\n"
"  float ring=bhg_bell((r-.0035)/.0015);\n"
"  c+=ring*vec3(.28,.11,.025);\n"
" }\n"
" color=vec4(c*bhg_highlight(max(c.r,max(c.g,c.b))),nucleus>.5&&refinement>.5?resolved:dust);\n"
"}\n";
#undef BH_GAL_LOCAL
#undef BH_GAL_ABS
#undef BH_GAL_FLOAT
#undef BH_GAL_STRINGIFY
#undef BH_GAL_STRINGIFY_
#endif
