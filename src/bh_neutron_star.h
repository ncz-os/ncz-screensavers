/* SPDX-License-Identifier: Apache-2.0 */
/* bh_neutron_star.h - the neutron star itself, for any cell scene.
 *
 * Shader text only, to follow VS_COMMON of bh_voxel_points.c. BNS_VS and BNS_FS
 * draw the surface at holes[0] as a small quad: each pixel's ray is bent back
 * to the surface with Beloborodov's (2002) relation
 *   1 - cos(alpha) = (1 - cos(psi)) (1 - r_s/R),
 * which is within a percent for R > 2 r_s, so the far side leans into view
 * around the limb. BNS_HIDE is the test the cells around the star use: light
 * that starts inward with an impact parameter below the star's hits it. */
#ifndef BH_NEUTRON_STAR_H
#define BH_NEUTRON_STAR_H

static const char BNS_HIDE[] =
"const float NS=2.9,NSB=3.5827;\n"
"bool behind(vec3 P,vec3 k){\n" /* P from the star's center, k where its light sets out */
" float r=length(P),c=dot(k,P)/r;if(c>=0.||r<=NS)return false;\n"
" return r*sqrt(max(0.,1.-c*c))/sqrt(1.-1./r)<NSB;}\n";

static const char BNS_VS[] =
"uniform vec4 u_star;\n" /* half size of the quad (tangent), star's tangent radius, unused */
"out vec2 v_at;\n"
"void main(){\n"
" vec2 p=vec2(float(gl_VertexID&1),float(gl_VertexID>>1))*2.-1.;v_at=p*u_star.x;\n"
" v_color=vec4(0.);\n"
" gl_Position=vec4(v_at*u_proj.xy+u_proj.zw,0.,1.);}\n";

static const char BNS_FS[] =
"#version 300 es\n"
"precision highp float;\n"
"in vec2 v_at;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"uniform vec4 u_star;\n"
"uniform mat3 u_view,u_basis;\n" /* camera; magnetic frame */
"uniform vec3 u_cam;\n"
"uniform vec4 u_look;\n"   /* gain, polar caps, fractures, ribbons */
"uniform vec4 u_site;\n"   /* flare site longitude, foot colatitude, halo, time */
"uniform vec3 u_cool,u_hot;\n"
"const float NS=2.9;\n"
"float h3(vec3 p){p=fract(p*vec3(.1031,.1030,.0973));p+=dot(p,p.yxz+33.33);return fract((p.x+p.y)*p.z);}\n"
"float n3(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);\n"
" return mix(mix(mix(h3(i),h3(i+vec3(1,0,0)),f.x),mix(h3(i+vec3(0,1,0)),h3(i+vec3(1,1,0)),f.x),f.y),\n"
"  mix(mix(h3(i+vec3(0,0,1)),h3(i+vec3(1,0,1)),f.x),mix(h3(i+vec3(0,1,1)),h3(i+vec3(1,1,1)),f.x),f.y),f.z);}\n"
"float vein(vec3 p){float n=1.-abs(2.*n3(p)-1.);n*=n;n*=n;n*=n;return n*n;}\n"
"void main(){\n"
" float D=length(u_cam);vec3 c=-u_cam/D;\n"
" vec3 dir=normalize(u_view*vec3(v_at,1.));\n"
" float ca=dot(dir,c);vec3 side=dir-ca*c;float s=length(side),b=s*D/sqrt(1.-1./D);\n"
" vec3 rgb=vec3(0.);float cover=0.,sa=b*sqrt(1.-1./NS)/NS;\n"
" float q=length(v_at)/u_star.y,edge=fwidth(sa)+1e-5;\n"
" if(sa<1.){\n"
"  float cosa=sqrt(1.-sa*sa),cosp=1.-(1.-cosa)/(1.-1./NS),sinp=sqrt(max(0.,1.-cosp*cosp));\n"
"  vec3 n=cosp*-c+(s>1e-6?sinp*side/s:vec3(0.)),m=n*u_basis;\n"
"  float th=acos(clamp(m.z,-1.,1.)),ph=atan(m.y,m.x),t=u_site.w;\n"
"  vec3 w=m*3.1+.55*vec3(n3(m*5.+3.),n3(m*5.+17.),n3(m*5.+41.));\n"
"  float plate=n3(w*1.7),grain=n3(m*38.)*.45+n3(m*90.)*.55,crack=vein(w*1.1)+.75*vein(w*2.7+7.)*n3(w*1.9+5.)*1.6+.5*vein(w*6.5+3.)*plate;\n"
/* Surface field: streaks of hot and cold crust along the magnetic meridians. */
"  float comb=n3(vec3(m.xy/max(length(m.xy),.05)*9.,th*1.3));\n"
"  float heat=.20+.20*plate*plate+.42*comb*comb*comb;\n"
"  float cap=min(th,3.14159265-th);\n"
"  float ring=(cap-.27)/.045;\n"
"  float rim=exp(-ring*ring)*(.1+1.5*pow(n3(vec3(m.xy*24.,t*.6)),2.));\n"
"  heat+=u_look.y*(1.5*exp(-cap*cap/.010)+.45*exp(-cap*cap/.09)*comb*2.+.7*rim);\n"
"  float dl=abs(mod(ph-u_site.x+3.14159265,6.2831853)-3.14159265);\n"
"  float near=exp(-dl*dl*.7);\n"
"  heat+=u_look.z*(smoothstep(.25,1.,crack)+.35*crack)*(.25+1.5*near);\n"
/* Two ribbons where the flaring field lines stand on the crust. */
"  float foot=min(abs(th-u_site.y),abs(3.14159265-th-u_site.y))+.10*(n3(m*7.+t*.2)-.5);\n"
"  heat+=u_look.w*near*(exp(-foot*foot/.006)*(.5+1.3*n3(m*30.+t))+.25*exp(-foot*foot/.06));\n"
"  heat*=.45+1.1*grain;\n"
"  rgb=(u_cool*heat*1.5+u_hot*1.7*pow(heat,2.4))*(.30+.70*pow(cosa,.8));\n"
"  rgb*=u_look.x;cover=1.-smoothstep(1.-edge,1.,sa);\n"
" }\n"
/* The glare around the star, all that is left of it from afar. */
" float h=max(0.,1.-length(v_at)/u_star.x);\n"
" vec3 halo=u_hot*u_site.z*h*h*h/(1.+q*q*1.6);\n"
" o=vec4(rgb*cover+halo*(1.-.8*cover),cover);}\n";
#endif
