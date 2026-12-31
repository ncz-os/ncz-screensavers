/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_FLIGHT_FILM_H
#define BH_FLIGHT_FILM_H
/* One display-space optical pass: bounded taps, no additional traced rays. */
static const char *bh_flight_film_fs=
"#version 300 es\nprecision highp float;\n"
"uniform highp sampler2D source;uniform vec2 size;uniform vec4 optics;uniform float clock;out vec4 fragColor;\n"
"vec3 bright(vec2 uv){vec3 c=texture(source,clamp(uv,vec2(0),vec2(1))).rgb;return max(c-.7,0.);}\n"
"void main(){vec2 uv=gl_FragCoord.xy/size,edge=uv-.5;float r2=dot(edge,edge)*4.;"
"vec2 ca=edge*r2*optics.z/size;vec3 c=texture(source,uv).rgb;"
"c.r=texture(source,uv+ca).r;c.b=texture(source,uv-ca).b;vec3 glow=vec3(0);"
"if(optics.x>0.)for(int i=0;i<8;i++){float a=float(i)*.7853981634;vec2 v=vec2(cos(a),sin(a));"
"glow+=bright(uv+v*4./size)+.5*bright(uv+v*12./size);}"
"c+=optics.x*glow/12.;"
"if(optics.y>0.)for(int i=1;i<=4;i++){vec2 dx=vec2(float(i)*12.,0)/size;"
"c+=optics.y*(bright(uv+dx)+bright(uv-dx))*.125;}"
"fragColor=vec4(clamp(c,0.,1.),1.);}\n";
#endif
