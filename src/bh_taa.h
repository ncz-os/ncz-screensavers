/* SPDX-License-Identifier: Apache-2.0 */
/* Image-based Lucas-Kanade reprojection: bounded subpixel screen motion.
 * No assumed straight world ray through a gravitational lens. */
#ifndef BH_TAA_H
#define BH_TAA_H
static const char *bh_taa_fs =
"#version 300 es\nprecision highp float;\n"
"uniform highp sampler2D currentFrame,historyFrame;uniform vec2 size,jitterDelta;uniform float valid,shutter;out vec4 color;\n"
"vec3 yc(vec3 c){return vec3(dot(c,vec3(.25,.5,.25)),.5*(c.r-c.b),.5*c.g-.25*(c.r+c.b));}\n"
"vec3 rgb(vec3 c){return vec3(c.x+c.y-c.z,c.x+c.z,c.x-c.y-c.z);}\n"
"void main(){if(valid<.5){color=texelFetch(currentFrame,ivec2(gl_FragCoord.xy),0);return;}vec2 uv=gl_FragCoord.xy/size;vec3 c[9];float old[9];vec3 mean=vec3(0),square=vec3(0);\n"
"for(int y=0;y<3;y++)for(int x=0;x<3;x++){int k=y*3+x;vec2 p=uv+vec2(x-1,y-1)/size;c[k]=yc(texture(currentFrame,p).rgb);old[k]=yc(texture(historyFrame,p+jitterDelta/size).rgb).x;mean+=c[k];square+=c[k]*c[k];}\n"
"mean/=9.;vec3 sigma=sqrt(max(square/9.-mean*mean,vec3(0)));\n"
"mat2 A=mat2(.00001,0,0,.00001);vec2 b=vec2(0);\n"
"for(int y=0;y<3;y++)for(int x=0;x<3;x++){int k=y*3+x;vec2 g=vec2(c[y*3+min(x+1,2)].x-c[y*3+max(x-1,0)].x,c[min(y+1,2)*3+x].x-c[max(y-1,0)*3+x].x)*.5;A+=outerProduct(g,g);b+=g*(old[k]-c[k].x);}\n"
"vec2 motion=-inverse(A)*b;vec2 prev=uv+(motion+jitterDelta)/size;\n"
"vec3 history=yc(texture(historyFrame,prev).rgb);float error=abs(history.x-c[4].x);\n"
"float accept=float(length(motion)<2. && all(greaterThan(prev,vec2(0))) && all(lessThan(prev,vec2(1))) && error<max(.025,2.*sigma.x));\n"
"history=clamp(history,mean-1.25*sigma,mean+1.25*sigma);\n"
"float weight=accept*mix(.85,.5,clamp(length(motion),0.,1.));vec3 resolved=max(rgb(mix(c[4],history,weight)),vec3(0));if(shutter>0. && accept>0.){vec2 offset=.25*shutter*motion/size;resolved=.5*resolved+.25*(texture(currentFrame,uv-offset).rgb+texture(currentFrame,uv+offset).rgb);}color=vec4(resolved,1);}\n";
typedef struct {GLuint program, fbo, current, history, next;GLint size,delta,valid_loc,shutter;int w,h,valid,ready,fp;unsigned frame;double time;long cycle;float jitter[2];} BhTaa;
#endif
