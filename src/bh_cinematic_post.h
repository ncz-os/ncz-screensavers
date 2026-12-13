/* SPDX-License-Identifier: Apache-2.0 */
/* bh_cinematic_post.h - the opt-in HDR post chain of blackhole_gles3.
 *
 * The live renderer tone maps inside the scene shader (vendor/blackhole/
 * blackhole.frag). These programs are only compiled and bound when one of the
 * post options is set (hdr, bloom-mode=karis, auto-exposure-mode=histogram,
 * tonemap=agx, grade>0), so with the defaults the scene shader, the program
 * cache and the first-run compile cost are exactly what they were.
 *
 * The scene pass writes linear radiance when the post chain is active: the
 * shader already has that path (dither < 0, used by capture-quality mode), so
 * nothing in blackhole.frag changes and the default frames stay bit-identical.
 *
 * Chain: scene (linear, RGBA16F) -> 6-level downsample/upsample bloom chain ->
 * composite (tonemap by mode, grade, dither, fade).
 */
#ifndef BH_CINEMATIC_POST_H
#define BH_CINEMATIC_POST_H
/* Levels of the bloom chain: level 0 is half the frame, level 5 is 1/64. */
#define BH_POST_LEVELS 6

/* 13-tap downsample. karis=1 weights every tap by 1/(1+luma) so a single very
 * bright pixel (a star, the photon ring) cannot make the bloom sparkle.
 * gl_FragCoord is in DESTINATION pixels, so uv divides by dst_size (the half
 * size render target), not the source: size is the source texel for the tap
 * offsets t. A wrong uv scales into the bottom-left corner instead of spanning
 * the frame. */
static const char *bh_post_down_fs =
"#version 300 es\nprecision highp float;\n"
"uniform sampler2D source;uniform vec2 size;uniform vec2 dst_size;uniform int karis;out vec4 fragColor;\n"
"float luma(vec3 c){return dot(max(c,vec3(0.)),vec3(.2126,.7152,.0722));}\n"
"float w(vec3 c){return karis==1?1./(1.+luma(c)):1.;}\n"
"void main(){vec2 uv=gl_FragCoord.xy/dst_size,t=1./size;\n"
"vec3 a=texture(source,uv+vec2(-2,-2)*t).rgb,b=texture(source,uv+vec2(0,-2)*t).rgb,c=texture(source,uv+vec2(2,-2)*t).rgb;\n"
"vec3 d=texture(source,uv+vec2(-2,0)*t).rgb,e=texture(source,uv).rgb,f=texture(source,uv+vec2(2,0)*t).rgb;\n"
"vec3 g=texture(source,uv+vec2(-2,2)*t).rgb,h=texture(source,uv+vec2(0,2)*t).rgb,i=texture(source,uv+vec2(2,2)*t).rgb;\n"
"vec3 j=texture(source,uv+vec2(-1,-1)*t).rgb,k=texture(source,uv+vec2(1,-1)*t).rgb,l=texture(source,uv+vec2(-1,1)*t).rgb,m=texture(source,uv+vec2(1,1)*t).rgb;\n"
"float wa=w(a),wb=w(b),wc=w(c),wd=w(d),we=w(e),wf=w(f),wg=w(g),wh=w(h),wi=w(i),wj=w(j),wk=w(k),wl=w(l),wm=w(m);\n"
"vec3 col=e*we*.125+(a*wa+c*wc+g*wg+i*wi)*.03125+(b*wb+d*wd+f*wf+h*wh)*.0625+(j*wj+k*wk+l*wl+m*wm)*.125;\n"
"float total=we*.125+(wa+wc+wg+wi)*.03125+(wb+wd+wf+wh)*.0625+(wj+wk+wl+wm)*.125;\n"
"col=max(col,vec3(0.))/max(total,1e-5);\n"
"if(karis==1)col=max(col-vec3(.55),vec3(0.));\n"
"fragColor=vec4(col,1.);}\n";

/* 9-tap tent upsample, added into the next finer level (blend ONE,ONE). */
static const char *bh_post_up_fs =
"#version 300 es\nprecision highp float;\n"
"uniform sampler2D source;uniform vec2 size;uniform vec2 dst_size;uniform float weight;out vec4 fragColor;\n"
"void main(){vec2 uv=gl_FragCoord.xy/dst_size,t=1./size;\n"
"vec3 c=texture(source,uv).rgb*4.;\n"
"c+=texture(source,uv+vec2(-1,0)*t).rgb*2.+texture(source,uv+vec2(1,0)*t).rgb*2.;\n"
"c+=texture(source,uv+vec2(0,-1)*t).rgb*2.+texture(source,uv+vec2(0,1)*t).rgb*2.;\n"
"c+=texture(source,uv+vec2(-1,-1)*t).rgb+texture(source,uv+vec2(1,-1)*t).rgb;\n"
"c+=texture(source,uv+vec2(-1,1)*t).rgb+texture(source,uv+vec2(1,1)*t).rgb;\n"
"fragColor=vec4(max(c,vec3(0.))*(weight/16.),1.);}\n";

/* Composite: exposure, bloom, tone map by mode, gamma, contrast toe, grade
 * (vignette + deterministic grain, weaker in the blacks), dither, fade.
 * Modes match the tonemap option: 0 classic, 1 luminance, 2 aces, 3 agx. */
static const char *bh_post_composite_fs =
"#version 300 es\nprecision highp float;\n"
"uniform sampler2D hdr;uniform sampler2D bloomTex;\n"
"uniform vec2 size;uniform int tonemap;uniform float exposure,contrast,fade,grade,bloomAmount,frame,dither;\n"
"out vec4 fragColor;\n"
"float luma(vec3 c){return dot(max(c,vec3(0.)),vec3(.2126,.7152,.0722));}\n"
"vec3 aces(vec3 x){const float a=2.51,b=.03,c=2.43,d=.59,e=.14;return clamp((x*(a*x+b))/(x*(c*x+d)+e),0.,1.);}\n"
"vec3 agx(vec3 c){const float p=.18;vec3 x=max(c,vec3(0.));\n"
"vec3 y=mix(x,p+(1.-p)*(1.-exp(-(x-p)/(1.-p))),step(p,x));\n"
"float l=luma(y);\n"
"y=mix(y,vec3(l),.35*smoothstep(.5,1.,l));return clamp(y,0.,1.);}\n"
"float hash(vec2 p){return fract(sin(dot(p,vec2(12.9898,78.233)))*43758.5453);}\n"
"void main(){vec2 uv=gl_FragCoord.xy/size;vec3 c=max(texture(hdr,uv).rgb,vec3(0.))*exposure;\n"
"if(bloomAmount>0.)c+=max(texture(bloomTex,uv).rgb,vec3(0.))*bloomAmount;\n"
"float r2=0.;\n"
"if(grade>0.){vec2 edge=uv-.5;r2=dot(edge,edge)*4.;c*=1.-.22*grade*smoothstep(.35,1.4,r2)*smoothstep(0.,.3,luma(c));}\n"
"if(tonemap==0){c=c/(1.+c);}\n"
"else if(tonemap==2){c=aces(c);}\n"
"else if(tonemap==3){c=agx(c);}\n"
"else{float L=luma(c);vec3 d=c/(1.+L);float mc=max(d.r,max(d.g,d.b));if(mc>1.)d/=mc;c=mix(d,vec3(1.),smoothstep(2.5,14.,L)*.55);}\n"
"c=pow(max(c,vec3(0.)),vec3(1./2.2));\n"
"float k=clamp(contrast,.85,1.35);c=(c-.5)*k+.5;c=max(c-vec3(.018),vec3(0.));\n"
"if(grade>0.){float g=hash(gl_FragCoord.xy+vec2(frame*13.17,frame*7.31))*2.-1.;\n"
"c+=g*grade*.05*(.15+.85*smoothstep(0.,.35,luma(c)));}\n"
"c+=dither*(hash(gl_FragCoord.xy+vec2(31.,17.))-.5)/255.;\n"
"fragColor=vec4(clamp(c*fade,0.,1.),1);}\n";

/* Log-luminance encode into a small target for the exposure histogram. The
 * 0..1 byte is -14..+6 EV of scene luminance, which covers the black sky to
 * the beamed inner disk without assuming a display curve. gl_FragCoord is in
 * DESTINATION pixels (the 64x36 histogram target), so uv divides by dst_size,
 * not the HDR scene size. */
static const char *bh_post_luma_fs =
"#version 300 es\nprecision highp float;\n"
"uniform sampler2D source;uniform vec2 dst_size;out vec4 fragColor;\n"
"float luma(vec3 c){return dot(max(c,vec3(0.)),vec3(.2126,.7152,.0722));}\n"
"void main(){vec3 c=max(texture(source,gl_FragCoord.xy/dst_size).rgb,vec3(0.));\n"
"float L=luma(c);float ev=log2(max(L,1e-6));float t=clamp((ev+14.)/20.,0.,1.);\n"
"fragColor=vec4(t,t,t,1.);}\n";
#endif
