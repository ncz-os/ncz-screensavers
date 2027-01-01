/* SPDX-License-Identifier: Apache-2.0 */
/* bh_jet_knots.h - the ejections that make the knots in the cell renderer's
 * jets, as shader source shared by every scene that draws one.
 *
 * A knot is a launch event: it is a function of the launch time q = t - z/v
 * alone, so it can only travel away from the source, whatever the camera or
 * the drawn length do. Each stretch of launch time holds one event, its moment,
 * strength and length drawn from a hash of its number and the jet's salt; about
 * one in sixteen is a larger outburst. Nothing repeats, and the two sides have
 * different salts. An illustration: sizes and speeds are not to scale. */
#ifndef BH_JET_KNOTS_H
#define BH_JET_KNOTS_H

#define BH_JET_KNOTS_GLSL \
"uint jk_hash(uint x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);}\n" \
"float jk_r(uint x){return float(x>>8)*(1./16777216.);}\n" \
/* q launch time, cad seconds per event: x = light, y = how much it swells */ \
/* (negative q is fine: int to uint keeps the bit pattern, GLSL ES 3.00 5.4.1) */ \
"vec2 jk_train(float q,float cad,uint salt){\n" \
" float c=floor(q/cad);vec2 o=vec2(0.);\n" \
" for(int j=-1;j<=1;j++){\n" \
"  uint h=jk_hash(uint(int(c)+j)*2654435761u^salt),g=jk_hash(h),m=jk_hash(g);\n" \
"  bool burst=(m&15u)==0u;\n" \
"  float p=jk_r(g),w=cad*(.07+.09*jk_r(m))*(burst?2.:1.);\n" \
"  float d=(q-(c+float(j)+.2+.6*jk_r(h))*cad)/w;\n" \
"  o+=exp(-d*d)*vec2(burst?6.:.5+3.*p*p,burst?1.2:.1+.5*p);}\n" \
" return o;}\n"

#endif
