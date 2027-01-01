/* SPDX-License-Identifier: Apache-2.0 */
/* The gas of the exotic binary scenes (bh_exotic_binaries.h) for the cell
 * renderer. Included once, by bh_voxel_points.c, after its drawing helpers.
 *
 * Three kinds of cells: gas that left a source and flies straight (winds,
 * jets, dust), gas on a path that turns with the orbit (the stream, the bow
 * shock), and a nebula that only drifts. Where noise at bake time leaves no
 * gas there are no cells, so every flow is made of filaments and clumps. The
 * stars are the one thing with a surface: a small ray march of the Roche shape
 * inside the star's outline on screen. */
#ifndef BH_VOXEL_BINARIES_H
#define BH_VOXEL_BINARIES_H

enum { BIN_FLOW, BIN_FLOW_LINE, BIN_PATH, BIN_PATH_LINE, BIN_CLOUD, BIN_BODY, BIN_PROGRAMS };
enum { BIN_UNIFORMS = 40, BIN_PATH_POINTS = 24 };
/* The scenes use none of the layers these stand in for. */
enum { L_FLOW = L_GALAXY, L_PATH = L_STREAM, L_NEBULA = L_COMPANION };
/* With the disk, jets and stars, a frame stays under 1.5 million vertices. */
enum { N_XRAY_WIND = 150000, N_XRAY_STREAM = 90000, N_JETS_FLOW = 330000, N_NEBULA = 210000,
       N_DUST = 430000, N_SHOCK = 60000 };

struct BhVoxelBinaries {
    unsigned program[BIN_PROGRAMS];
    const char *name[BIN_PROGRAMS][BIN_UNIFORMS];
    int location[BIN_PROGRAMS][BIN_UNIFORMS], count[BIN_PROGRAMS];
    float path[BIN_PATH_POINTS * 4];
};

/* ---- shaders ------------------------------------------------------------ */

#define BIN_COMMON \
"uniform vec4 u_star;\n"   /* a star that hides what is behind it: center, radius; 0 = none */ \
"uniform vec4 u_level;\n"  /* brightness, reference distance, flux cap, color set */ \
/* The drawn star is a sphere with a tip toward the origin: two balls. */ \
"bool ball(vec3 d,float l,vec3 c,float r){float a=dot(c,d);return a>0.&&a<l&&dot(c,c)-a*a<r*r;}\n" \
"bool covered(vec3 P){\n" \
" if(u_star.w<=0.)return false;\n" \
" vec3 d=P-u_cam,c=u_star.xyz-u_cam;float l=length(d);d/=l;\n" \
" return ball(d,l,c,u_star.w*.98)||ball(d,l,c-normalize(u_star.xyz)*(u_star.w*.45),u_star.w*.80);}\n" \
/* Smooth displacement, one sine field bending the next. */ \
"vec3 swirl(vec3 q){\n" \
" vec3 a=sin(q.yzx*1.3+vec3(.3,2.1,4.4));\n" \
" a+=.6*sin(q.zxy*2.7+a.yzx*1.9+vec3(1.7,.4,3.1));\n" \
" return a+.36*sin(q.yzx*5.9+a.zxy*2.3);}\n" \
/* Glowing dust and gas from 0 (cold, deep red) to 1 (white hot). */ \
"vec3 heat(float t){\n" \
" return mix(mix(vec3(.34,.030,.012),vec3(1.,.21,.035),smoothstep(0.,.42,t)),\n" \
"            mix(vec3(1.,.55,.17),vec3(1.,.93,.80),smoothstep(.62,1.,t)),smoothstep(.34,.72,t));}\n" \
"void show(vec3 P,vec3 col,float size){\n" \
" vec3 dir,k;float mu;\n" \
" if(covered(P)||!image(P,u_nholes>0?0:-1,dir,k,mu)){hide();return;}\n" \
" float d=length(P-u_cam),g=min(u_level.y*u_level.y/(d*d),u_level.z);\n" \
" emit(dir,col*(g*mu*u_level.x),size*clamp(u_level.y/d,1.,2.6));\n" \
/* w is the cosine of the angle from the line of sight. Near 90 degrees 1/w \
 * changes so fast along a short trail that it passes zero within a pixel of \
 * the end; the color there is infinite and bloom spreads it over the frame. \
 * So cut trails at a cosine of .2, still far outside the picture. */ \
" if(u_streak>0.&&gl_Position.z>-1e6)gl_Position.z=gl_Position.w-.4;}\n"

static const char FS_BIN_LINE[] =
"#version 300 es\n"
"precision highp float;\n"
"in vec4 v_color;\n"
"out vec4 o;\n"
"void main(){if(v_color.a<.999)discard;o=vec4(clamp(v_color.rgb,0.,100.),1.);}\n";

/* p0: direction, birth (0..1 of a life). p1: brightness, color, random, size. */
static const char VS_BIN_FLOW[] =
BIN_COMMON
"uniform vec4 u_source;\n"  /* position the gas leaves from, start radius */
"uniform vec4 u_flow;\n"    /* speed, life (s), speed / c, time to reach full speed */
"uniform vec4 u_flow2;\n"   /* swirl size, swirl frequency, fade-in radius, turn rate of the source */
"uniform vec4 u_flow3;\n"   /* source phase, radius around the hole kept clear, fade length, unused */
BH_JET_KNOTS_GLSL
"void main(){\n"
" float age=fract(u_time/u_flow.y-a_p0.w)*u_flow.y;\n"
" age=max(age-float(gl_VertexID&1)*u_streak*(.4+a_p1.z),0.);\n"
" vec3 n=a_p0.xyz;\n"
" float turn=u_flow3.x-u_flow2.w*age,c=cos(turn),s=sin(turn);\n"
" if(u_flow3.y>0.)n.xy=vec2(c*n.x-s*n.y,s*n.x+c*n.y);\n"
/* Light from the near side arrives earlier in the gas's life than light from
 * the far side: at one moment we see the approaching gas farther out. */
" vec3 kc=normalize(u_cam-u_source.xyz);float bk=u_flow.z*dot(n,kc);\n"
" float path=u_flow.x*age*(age/(age+u_flow.w+1e-4));\n"
" float r=u_source.w+path/(1.-bk);\n"
" vec3 P=n*r;\n"
" float grow=smoothstep(0.,1.,r/70.);\n"
" P+=swirl(n*r*u_flow2.y+vec3(0.,0.,a_p0.w*9.))*u_flow2.x*(.12+grow)*min(1.,r/12.);\n"
" P+=u_source.xyz;\n"
" if(u_flow3.y>0.&&length(P)<u_flow3.y*(.8+.5*a_p1.z)){hide();return;}\n"
" float last=1.-smoothstep(.86,1.,age/u_flow.y);\n"
" float on=smoothstep(u_flow2.z*.6,u_flow2.z*1.5,r)*last*exp(-r/u_flow3.z);\n"
" vec3 col;\n"
" if(u_level.w<.5){\n"                          /* infrared dust */
"  float t=1.05*pow(u_flow2.z*1.4/max(r,u_flow2.z),.42)+.30*(a_p1.y-.5);\n"
"  col=heat(t)*(.45+.55*t);\n"
" }else if(u_level.w<1.5){\n"                   /* jets: hot at the root, then H-alpha, shifted by the motion */
"  float g=sqrt(1.-u_flow.z*u_flow.z)/(1.-bk);\n"
"  vec3 line=mix(vec3(1.,.16,.10),vec3(.60,.34,1.),smoothstep(.86,1.16,g+.10*(a_p1.y-.5)));\n"
"  col=mix(vec3(.62,.80,1.),line,smoothstep(3.,17.,r))*(pow(g,2.4)*(.35+.65*smoothstep(2.,22.,r)));\n"
"  col+=vec3(.5,.62,.9)*pow(a_p1.y,9.);\n"
/* Blobs by launch time, each side its own: they ride out with the gas. */
"  col*=.5+1.1*min(jk_train(u_time-age,5.,a_p0.x>0.?0x9e3779b9u:0x3c6ef372u).x,3.);\n"
" }else{\n"                                     /* the wind of a hot star */
"  col=mix(vec3(.30,.46,1.),vec3(.66,.42,1.),a_p1.y);\n"
"  col=mix(col,vec3(.75,.86,1.),1.-smoothstep(18.,34.,r));}\n"
" show(P,col*(a_p1.x*on),a_p1.w);}\n";

/* p0: place along the path, two offsets across it, random. p1: as above.
 * The path lies in the plane of the orbit and turns with it. */
static const char VS_BIN_PATH[] =
BIN_COMMON
"uniform vec4 u_path[24];\n" /* x, y, half width, brightness; in u_source units */
"uniform vec4 u_source;\n"   /* scale, orbit phase, flow (paths per second), length of the path */
"uniform vec4 u_flow2;\n"    /* swirl size, frequency, 1 = a cone around the path, unused */
"uniform vec4 u_flow,u_flow3;\n" /* hot and cold color when u_flow3.w>0 */
"void main(){\n"
" float s=fract(a_p0.x+u_time*u_source.z*(.8+.4*a_p0.w));\n"
" s=max(s-float(gl_VertexID&1)*u_streak*(.5+a_p1.z),0.);\n"
" float q=s*22.999;int i=int(q);\n"
" vec4 a=mix(u_path[i],u_path[i+1],q-float(i));\n"
" vec2 t=normalize(u_path[i+1].xy-u_path[i].xy+vec2(1e-6,0.));\n"
" vec3 P=vec3(a.xy,0.);\n"
" vec2 o=a_p0.yz*a.z;\n"
" P+=vec3(-t.y*o.x,t.x*o.x,o.y);\n"
" P+=swirl(P*u_flow2.y+vec3(-u_time*.5,0.,s*3.))*u_flow2.x*a.z;\n"
" P*=u_source.x;\n"
" float c=cos(u_source.y),n=sin(u_source.y);\n"
" P.xy=vec2(c*P.x-n*P.y,n*P.x+c*P.y);\n"
" vec3 cold=u_level.w<.5?vec3(.42,.58,1.):vec3(.50,.34,1.);\n"
" vec3 hot=u_level.w<.5?vec3(1.,.66,.36):vec3(.86,.90,1.);\n"
" vec3 col=mix(cold,hot,clamp((u_level.w<.5?s*1.15:1.-s*1.6)+.35*(a_p1.y-.5),0.,1.));\n"
" if(u_flow3.w>0.)col=mix(u_flow3.rgb,u_flow.rgb,clamp(s*s+.25*(a_p1.y-.5),0.,1.));\n"
" show(P,col*(a_p1.x*a.w),a_p1.w);}\n";

/* p0: place, random. p1: color, size. */
static const char VS_BIN_CLOUD[] =
BIN_COMMON
"void main(){\n"
" vec3 P=a_p0.xyz+swirl(a_p0.xyz*.07+u_time*.02)*1.1;\n"
" show(P,a_p1.rgb*(.75+.25*sin(u_time*.4+a_p0.w*40.)),a_p1.w);}\n";

/* A star: u_star, its tip toward the companion, and the light bending of a
 * hole in front of it. Output covers what is behind (premultiplied alpha). */
static const char FS_BIN_BODY[] =
"#version 300 es\n"
"precision highp float;\n"
"uniform vec3 u_cam;uniform mat3 u_view;uniform vec4 u_proj;\n"
"uniform vec4 u_star,u_hole;\n"
"uniform vec4 u_tip;\n"    /* unit vector toward the companion, strength of the tidal shape */
"uniform vec3 u_axis;\n"  /* orbit normal, square to u_tip at every phase */
"uniform vec4 u_color;\n"  /* rgb, gain */
"uniform vec3 u_dark;\n"    /* tint of the darker granules */
"uniform vec4 u_shape;\n"  /* halo reach (radii), halo gain, time, softness of the edge */
"in vec2 v_uv;out vec4 o;\n"
"float hash(vec3 p){p=fract(p*.1031);p+=dot(p,p.zyx+31.32);return fract((p.x+p.y)*p.z);}\n"
"float noise(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);\n"
" return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x),mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),\n"
"  mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x),mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);}\n"
"float ridge(vec3 p){float s=0.,a=.5;for(int i=0;i<4;i++){float n=1.-abs(2.*noise(p)-1.);s+=a*n*n;p=p*2.07+vec3(5.2,1.3,7.7);a*=.5;}return s;}\n"
"float radius(vec3 n){float c=max(dot(n,u_tip.xyz),0.);c*=c;\n"
" return u_star.w*(1.+u_tip.w*(.09*c+.13*c*c*c+.06*c*c*c*c*c*c));}\n"
"void main(){\n"
" vec2 p=v_uv*2.-1.;\n"
" vec3 d=normalize(u_view*vec3((p-u_proj.zw)/u_proj.xy,1.));\n"
" vec3 sv=u_star.xyz-u_cam;float Ds=length(sv);\n"
" if(u_hole.w>0.){\n"
"  vec3 hv=u_hole.xyz-u_cam;float Dl=length(hv);vec3 hd=hv/Dl;float Dls=dot(sv,hd)-Dl;\n"
"  if(Dls>0.){\n"
"   float ct=clamp(dot(d,hd),-1.,1.),th=acos(ct);vec3 e=d-ct*hd;float el=length(e);\n"
"   if(th<2.6*u_hole.w/Dl||el<1e-5){o=vec4(0.);return;}\n"
"   float b=th-2.*u_hole.w*Dls/(Dl*(Dl+Dls)*th)*exp(-max(th-.7,0.)*3.);\n"
"   d=hd*cos(b)+e/el*sin(b);}}\n"
" float along=dot(sv,d);if(along<0.){o=vec4(0.);return;}\n"
" float R=u_star.w,reach=R*(1.+u_shape.x*4.);\n"
" vec3 near=u_cam+d*along-u_star.xyz;float miss=length(near);\n"
" if(miss>max(reach,R*1.4)){o=vec4(0.);return;}\n"
/* March to the surface; a ray that misses is judged by where it passes the center. */
" float t=along-sqrt(max(1.96*R*R-miss*miss,0.)),gap=0.;vec3 q=near;bool hit=false;\n"
" for(int i=0;i<28;i++){\n"
"  q=u_cam+d*t-u_star.xyz;float l=length(q),h=l-radius(q/l);\n"
"  if(h<.002*R){hit=true;break;}\n"
"  t+=h*.72;if(t>along+1.4*R)break;}\n"
" vec3 T=normalize(cross(u_axis,u_tip.xyz)),Z=cross(u_tip.xyz,T);\n"
" if(!hit){q=near;gap=miss-radius(near/miss);}\n"
" vec3 n=normalize(q);vec3 s=vec3(dot(n,u_tip.xyz),dot(n,T),dot(n,Z));\n"
" float time=u_shape.z;\n"
" if(hit){\n"
"  vec3 w=s*3.7+.7*vec3(noise(s*6.+time*.05),noise(s*6.+7.+time*.04),noise(s*6.+13.-time*.05));\n"
"  float soft=.6*noise(w*1.3+time*.02)+.4*noise(w*3.1-time*.03);\n"
"  float fine=ridge(s*17.+2.5*w-time*.05),grain=noise(s*46.+3.*w+time*.12);\n"
"  float mu=clamp(-dot(n,d),0.,1.);\n"
"  float limb=.34+.66*pow(mu,.55);\n"
"  float tip=smoothstep(.55,1.,s.x)*u_tip.w;\n"
"  float level=(.42+.62*soft+.75*fine*fine*soft+.30*grain)*limb*(1.-.16*tip);\n"
"  vec3 col=mix(u_color.rgb*u_dark,u_color.rgb*.50+.55,smoothstep(.30,1.25,level));\n"
"  col=mix(col,vec3(1.,.86,.74),.22*tip);\n"
"  col+=u_color.rgb*pow(1.-mu,3.)*.35;\n"
"  o=vec4(col*level*u_color.w,1.);return;}\n"
/* Outside: a halo broken into plumes, longer where the field is open. */
" float h=max(gap,0.)/R;\n"
" float plume=ridge(vec3(s*3.3)+vec3(0.,0.,h*.8-time*.035));\n"
" float fall=exp(-h/(u_shape.x*(.35+1.5*plume*plume)));\n"
" float edge=exp(-h*h/(u_shape.w*u_shape.w));\n"
" vec3 halo=u_color.rgb*(u_shape.y*fall*(.12+1.5*plume*plume)*(1.-smoothstep(.3,1.,h/(u_shape.x*4.))));\n"
" o=vec4((halo+u_color.rgb*.45*edge)*u_color.w,edge);}\n";

/* ---- cells -------------------------------------------------------------- */

static float *bin_cells(int n) { return malloc(sizeof(float) * 8 * (size_t)n); }

/* The wind of the supergiant: denser toward the hole, clumped, star on -x of
 * the wind's frame turned by the phase; +x points from the star to the hole. */
static float *bake_xray_wind(uint32_t seed, int *count)
{
    float *v = bin_cells(N_XRAY_WIND);
    if (!v) return NULL;
    Rng r = {seed * 805459861u + 21u};
    int n = 0;
    for (long guard = 0; n < N_XRAY_WIND && guard < 60L * N_XRAY_WIND; ++guard) {
        float z = 2.f * rnd(&r) - 1.f, a = 6.2831853f * rnd(&r), s = sqrtf(1.f - z * z), birth = rnd(&r);
        float d[3] = {s * cosf(a), s * sinf(a), z};
        float focus = smooth(.55f, .97f, d[0]);
        if (rnd(&r) > .13f + .87f * focus) continue;
        float w = 6.2831853f * birth; /* the pattern closes on itself after one life */
        float f = ridged(d[0] * 2.9f + 3.4f * cosf(w), d[1] * 2.9f + 3.4f * sinf(w), d[2] * 2.9f, seed ^ 0x201u, 5);
        float keep = smooth(.50f, .84f, f);
        if (rnd(&r) > keep * keep * keep + .004f) continue;
        put(v, n++, d[0], d[1], d[2], birth, (.4f + 1.5f * keep) * (.6f + .8f * rnd(&r)) * (1.f + focus),
            rnd(&r), rnd(&r), 1.f + .8f * rnd(&r));
    }
    *count = n;
    return v;
}

/* Gas that spills over the inner Lagrange point: the restricted three-body
 * problem in the frame that turns with the pair, hole at the origin, star at
 * (1, 0). path gets the center line to a place
 * inside the disk, where the gas is lost in the glow. */
static void xray_stream_path(float *path)
{
    const double star = BHX_XRAY_STAR_MASS, hole = 1. - star, rim = .62 * BHX_XRAY_DISK / BHX_XRAY_SEPARATION;
    double lo = .05, hi = .95;
    /* L1 between the two. The companion at x = 1 pulls toward +x for x < 1,
     * the same force as the -star*(x-1)/r^3 term of the path below. */
    for (int i = 0; i < 60; ++i) {
        double x = .5 * (lo + hi);
        double pull = -hole / (x * x) + star / ((1. - x) * (1. - x)) + (x - star);
        if (pull > 0.) hi = x; else lo = x;
    }
    enum { STEPS = 6000 };
    double x = lo - .004, y = 0., vx = -.06, vy = 0., dt = .001;
    static const int last = BIN_PATH_POINTS - 1;
    double tx[STEPS], ty[STEPS], length[STEPS];
    int n = 0;
    while (n < STEPS) {
        tx[n] = x; ty[n] = y;
        length[n] = n ? length[n - 1] + hypot(x - tx[n - 1], y - ty[n - 1]) : 0.;
        ++n;
        double rh = hypot(x, y), rs = hypot(x - 1., y);
        if (rh < rim) break;
        double ax = -hole * x / (rh * rh * rh) - star * (x - 1.) / (rs * rs * rs) + (x - star) + 2. * vy;
        double ay = -hole * y / (rh * rh * rh) - star * y / (rs * rs * rs) + y - 2. * vx;
        vx += dt * ax; vy += dt * ay; x += dt * vx; y += dt * vy;
    }
    /* The first points lie inside the star's tip, so the gas seems to well up
     * from the surface. */
    for (int i = 0, at = 0; i <= last; ++i) {
        float s = (float)i / (float)last, *o = path + 4 * i;
        if (i < 3) {
            o[0] = (float)(lo + .09 * (3 - i) / 3.); o[1] = 0.f;
        } else {
            double want = length[n - 1] * (i - 3) / (last - 3);
            while (at < n - 1 && length[at] < want) ++at;
            o[0] = (float)tx[at]; o[1] = (float)ty[at];
        }
        o[2] = .040f - .022f * s + .010f * sinf(6.f * s);
        o[3] = smooth(0.f, .10f, s) * (.75f + .35f * smooth(.5f, .8f, s)) * smooth(1.f, .80f, s);
    }
}

static float *bake_path(uint32_t seed, int total, int cone, int *count)
{
    float *v = bin_cells(total);
    if (!v) return NULL;
    Rng r = {seed * 1640531527u + 31u};
    int n = 0;
    for (long guard = 0; n < total && guard < 60L * total; ++guard) {
        float s = rnd(&r), a, b;
        if (cone) { /* the wall of a cone, not its inside */
            float w = 6.2831853f * rnd(&r), k = 1.f + .10f * gauss(&r);
            a = k * cosf(w); b = k * sinf(w);
        } else {
            a = .62f * gauss(&r); b = .62f * gauss(&r);
        }
        float w = 6.2831853f * s;
        float f = cone ? ridged(a * 2.2f + 1.4f * cosf(w), b * 2.2f + 1.4f * sinf(w), 4.f, seed ^ 0x301u, 3)
                       : ridged(a * 3.1f, b * 3.1f, 2.f + .9f * cosf(w), seed ^ 0x302u, 4);
        float keep = smooth(.42f, .80f, f);
        if (rnd(&r) > keep * keep + .02f) continue;
        put(v, n++, s, a, b, rnd(&r), (.35f + 1.4f * keep) * (.6f + .8f * rnd(&r)), rnd(&r), rnd(&r),
            1.f + .7f * rnd(&r));
    }
    *count = n;
    return v;
}

/* The jets: each blob keeps the direction the axis had when it left, so the
 * directions are fixed at bake time and the shader does not turn them. */
static float *bake_jets_flow(uint32_t seed, int *count)
{
    float *v = bin_cells(N_JETS_FLOW);
    if (!v) return NULL;
    Rng r = {seed * 2971215073u + 41u};
    int n = 0;
    for (long guard = 0; n < N_JETS_FLOW && guard < 60L * N_JETS_FLOW; ++guard) {
        float birth = rnd(&r), side = rnd(&r) < .5f ? -1.f : 1.f;
        int spine = rnd(&r) < .72f;
        float w = 6.2831853f * BHX_JET_TURNS * birth;
        /* Blobs, on a circle so that the first and the last life join. */
        float c = 9.f * cosf(6.2831853f * birth), s = 9.f * sinf(6.2831853f * birth);
        float blob = noise3(c * 3.1f, s * 3.1f, 5.f + 3.f * side, seed ^ 0x401u);
        float lump = noise3(c * 9.f, s * 9.f, 9.f + 3.f * side, seed ^ 0x402u);
        float keep = smooth(.22f, .74f, .62f * blob + .38f * lump);
        if (rnd(&r) > .05f + .95f * keep * keep) continue;
        float nod = (.014f + .030f * lump) * sinf(w * 26.f + 2.f * blob); /* the 6.3 day nodding, rounded to a whole number a turn */
        float off = spine ? .010f + .014f * (1.f - keep) : .055f;
        /* Two draws on purpose: the cells scatter both ways across the jet. */
        float cone = BHX_JET_CONE + nod + off * gauss(&r), turn = -w + (nod + off * gauss(&r)) / sinf(BHX_JET_CONE);
        float d[3] = {cosf(cone), sinf(cone) * cosf(turn), sinf(cone) * sinf(turn)};
        float lum = (spine ? 1.f : .34f) * (.35f + 1.5f * keep) * (.6f + .8f * rnd(&r));
        if (rnd(&r) < .012f) lum *= 5.f;
        put(v, n++, side * d[0], side * d[1], side * d[2], birth, lum, rnd(&r), rnd(&r), 1.f + .9f * rnd(&r));
    }
    *count = n;
    return v;
}

/* W50: a round remnant that the jets have pushed out into two ears. Its gas is
 * laid down as threads that wander over the wall, bundled where a noise field
 * says so, with open sky between them. */
static float nebula_wall(float x, float a, uint32_t seed)
{
    float ax = fabsf(x), body = ax < 44.f ? sqrtf(44.f * 44.f - x * x) : 0.f;
    float ear = ax < 102.f ? 25.f * powf(1.f - ax / 102.f, .45f) * (.8f + .35f * noise3(x * .06f, 3.f, 1.f, seed)) : 0.f;
    return fmaxf(body, ear) * (.78f + .44f * noise3(x * .035f + 9.f, 1.7f * cosf(a), 1.7f * sinf(a), seed ^ 0x501u));
}
static float *bake_nebula(uint32_t seed, int *count)
{
    float *v = bin_cells(N_NEBULA);
    if (!v) return NULL;
    Rng r = {seed * 433494437u + 51u};
    int n = 0;
    for (int tries = 0; n < N_NEBULA && tries < 40000; ++tries) {
        float x = 196.f * (rnd(&r) - .5f), a = 6.2831853f * rnd(&r), wall = nebula_wall(x, a, seed);
        if (rnd(&r) * 48.f > wall) continue;
        float f = ridged(x * .034f, 1.5f * cosf(a), 1.5f * sinf(a), seed ^ 0x503u, 3);
        float keep = smooth(.40f, .74f, f);
        if (rnd(&r) > keep * keep) continue;
        float o3 = smooth(.42f, .60f, noise3(x * .03f, 1.3f * cosf(a) + 7.f, 1.3f * sinf(a), seed ^ 0x504u));
        float rgb[3] = {1.f - .80f * o3, .17f + .33f * o3, .13f + .45f * o3};
        float far_part = .6f * smooth(38.f, 92.f, fabsf(x));
        rgb[0] += far_part * (.52f - rgb[0]); rgb[1] += far_part * (.40f - rgb[1]); rgb[2] += far_part * (1.f - rgb[2]);
        float in = 1.f - .30f * rnd(&r) * rnd(&r), lum = (.25f + 1.2f * keep) * (.4f + 1.1f * rnd(&r));
        float wide = .10f + .5f * rnd(&r) * rnd(&r), own = 40.f * rnd(&r);
        int steps = 90 + (int)(260.f * rnd(&r));
        for (int i = 0; i < steps && n < N_NEBULA; ++i) {
            float s = (float)i / (float)steps, turn = 9.f * noise3(x * .045f, 2.2f * cosf(a), 2.2f * sinf(a), seed ^ 0x502u) +
                      1.5f * noise3((float)i * .035f, own, 0.f, seed ^ 0x505u);
            x += .17f * cosf(turn);
            a += .17f * sinf(turn) / fmaxf(wall, 4.f);
            wall = nebula_wall(x, a, seed);
            if (wall < 1.f) break;
            float rho = wall * in, fade = sinf(3.1415927f * s) * (.55f + .9f * noise3((float)i * .09f, own, 5.f, seed));
            float glow = lum * fade * (.5f + rnd(&r));
            put(v, n++, x + wide * gauss(&r), rho * cosf(a) + wide * gauss(&r), rho * sinf(a) + wide * gauss(&r), rnd(&r),
                rgb[0] * glow, rgb[1] * glow, rgb[2] * glow, 1.f + .8f * rnd(&r));
        }
    }
    /* Threads were laid one after another. Lower quality draws only the first
     * part of the cells, so put them in random order. */
    for (int i = n - 1; i > 0; --i) {
        int j = (int)(rnd(&r) * (float)(i + 1));
        if (j > i) j = i;
        float cell[8];
        memcpy(cell, v + 8 * i, sizeof cell);
        memcpy(v + 8 * i, v + 8 * j, sizeof cell);
        memcpy(v + 8 * j, cell, sizeof cell);
    }
    *count = n;
    return v;
}

/* Dust from the wall of the shock cone behind the lighter star. Its direction
 * is the line between the stars at the time it left and stays fixed. In a circular orbit it
 * forms all the time, in an eccentric one only near the closest approach. */
static float *bake_dust(uint32_t seed, int variant, int *count)
{
    float *v = bin_cells(N_DUST);
    if (!v) return NULL;
    Rng r = {seed * 1500450271u + 61u};
    float open = variant ? .62f : .26f; /* half angle of the cone */
    int n = 0;
    for (long guard = 0; n < N_DUST && guard < 80L * N_DUST; ++guard) {
        int turn = (int)(rnd(&r) * BHX_WIND_TURNS) % BHX_WIND_TURNS;
        float f = 6.2831853f * rnd(&r), birth, weight = 1.f;
        if (variant) {
            if (f > 3.1415927f) f -= 6.2831853f;
            weight = smooth(2.35f, 1.5f, fabsf(f)) * (.45f + .55f * smooth(0.f, .7f, fabsf(f)));
            float e = (float)BHX_WR140_ECC, E = 2.f * atan2f(sqrtf(1.f - e) * sinf(.5f * f), sqrtf(1.f + e) * cosf(.5f * f));
            birth = (E - e * sinf(E)) / 6.2831853f;
        } else birth = f / 6.2831853f;
        if (rnd(&r) > weight) continue;
        float w = 6.2831853f * rnd(&r), cw = cosf(w), sw = sinf(w), g = 7.f * (float)turn + 3.f;
        int inside = rnd(&r) < .16f;
        float k = inside ? sqrtf(rnd(&r)) : 1.f + .07f * gauss(&r);
        /* Ragged along the arm and around the cone; every turn differs. */
        float cf = cosf(f), sf = sinf(f);
        float broad = noise3(cf * 2.3f + g, sf * 2.3f, .9f * cw + 5.f * sw * .2f, seed ^ 0x601u);
        float thread = ridged(cf * 6.5f + g, sf * 6.5f + 1.7f * cw, 1.7f * sw, seed ^ 0x602u, 4);
        float keep = smooth(.40f, .78f, thread) * smooth(.18f, .58f, broad);
        /* The pinwheel is one unbroken arm with clumps; the eccentric pair's
         * shells are ragged. */
        float floor_ = variant ? (inside ? .10f : .02f) : (inside ? .10f : .34f);
        if (rnd(&r) > keep * keep + floor_) continue;
        float c = cosf(open * k), s = sinf(open * k);
        float d[3] = {c * cf - s * cw * sf, c * sf + s * cw * cf, s * sw};
        float lum = (inside ? .4f : 1.f) * (.25f + 1.6f * keep) * (.55f + .9f * rnd(&r));
        if (rnd(&r) < .006f) lum *= 5.f;
        birth = ((float)turn + birth) / BHX_WIND_TURNS;
        put(v, n++, d[0], d[1], d[2], birth - floorf(birth), lum, rnd(&r), rnd(&r), 1.f + .9f * rnd(&r));
    }
    *count = n;
    return v;
}

/* Hands baked cells to the GPU; v was filled together with p->count[layer]. */
static int keep_cells(BhVoxelPoints *p, int layer, float *v, int trails)
{
    int n = p->count[layer];
    return upload(p, layer, v, n, trails ? n / 2 + 1 : 0);
}

/* ---- drawing ------------------------------------------------------------ */

static GLint bin_uniform(BhVoxelBinaries *b, int program, const char *name)
{
    int n = b->count[program];
    for (int i = 0; i < n; ++i)
        if (b->name[program][i] == name) return b->location[program][i];
    GLint found = glGetUniformLocation(b->program[program], name);
    if (n < BIN_UNIFORMS) {
        b->name[program][n] = name;
        b->location[program][n] = found;
        b->count[program] = n + 1;
    }
    return found;
}
#define B(name) bin_uniform(b, program, name)

static void binaries_free(BhVoxelPoints *p);

int bvp_binaries_prepare(BhVoxelPoints *p)
{
    if (p->binaries) return 0;
    BhVoxelBinaries *b = calloc(1, sizeof *b);
    if (!b) return -1;
    p->binaries = b;
    static const char *const vs[BIN_BODY] = {VS_BIN_FLOW, VS_BIN_FLOW, VS_BIN_PATH, VS_BIN_PATH, VS_BIN_CLOUD};
    for (int i = 0; i < BIN_BODY; ++i)
        if (!(b->program[i] = link(VS_COMMON, vs[i], i == BIN_FLOW_LINE || i == BIN_PATH_LINE ? FS_BIN_LINE : FS_POINT)))
            goto fail;
    if (!(b->program[BIN_BODY] = link(VS_SCREEN, NULL, FS_BIN_BODY))) goto fail;
    return 0;
fail:
    binaries_free(p); /* a later call starts over */
    return -1;
}

static void binaries_free(BhVoxelPoints *p)
{
    if (!p->binaries) return;
    for (int i = 0; i < BIN_PROGRAMS; ++i)
        if (p->binaries->program[i]) glDeleteProgram(p->binaries->program[i]);
    free(p->binaries);
    p->binaries = NULL;
}

typedef struct {
    int program, layer;
    float star[4], level[4], source[4], flow[4], flow2[4], flow3[4];
    float gain, line_gain, streak;
    const float *path; /* BIN_PATH points, NULL: the scene's own */
} Gas;

/* Half of the cells as dots, half as short trails along their motion. */
static void gas(BhVoxelPoints *p, const Frame *f, const Gas *g, int orders)
{
    BhVoxelBinaries *b = p->binaries;
    int all = p->count[g->layer], n = (int)((float)all * f->quality);
    int trails = g->line_gain > 0.f ? n / 2 : 0;
    if (n < 2) return;
    float full = (float)all / (float)n; /* fewer cells, each brighter: the same light */
    for (int pass = trails ? 0 : 1; pass < 2; ++pass) {
        int program = g->program + (pass ? 0 : 1), first = pass ? all / 2 * (trails > 0) : 0;
        int count = pass ? n - trails : trails;
        glUseProgram(b->program[program]);
        glUniform1i(B("u_lens"), 0);
        glUniform1i(B("u_deflection"), 1);
        glUniform3fv(B("u_cam"), 1, f->position);
        glUniformMatrix3fv(B("u_view"), 1, GL_FALSE, f->view);
        glUniform4fv(B("u_proj"), 1, f->proj);
        glUniform4fv(B("u_holes"), 3, f->holes);
        glUniform1i(B("u_nholes"), f->nholes);
        glUniform1f(B("u_px"), f->px);
        glUniform1f(B("u_time"), (float)f->time);
        /* Unset this reads as zero, and every dot is drawn one pixel wide. */
        glUniform1f(B("u_grow"), f->grow > 0.f ? f->grow : 1.f);
        glUniform1f(B("u_gain"), (pass ? g->gain : g->line_gain) * f->exposure * (p->half_float ? 1.f : .25f) * full);
        glUniform1f(B("u_streak"), pass ? 0.f : g->streak);
        glUniform4fv(B("u_star"), 1, g->star);
        glUniform4fv(B("u_level"), 1, g->level);
        glUniform4fv(B("u_source"), 1, g->source);
        glUniform4fv(B("u_flow"), 1, g->flow);
        glUniform4fv(B("u_flow2"), 1, g->flow2);
        glUniform4fv(B("u_flow3"), 1, g->flow3);
        if (g->program == BIN_PATH) glUniform4fv(B("u_path"), BIN_PATH_POINTS, g->path ? g->path : b->path);
        p->lines = !pass;
        for (int order = 0; order < orders; ++order) {
            glUniform1i(B("u_order"), order);
            points(p, g->layer, first, order ? count / 2 : count);
        }
    }
    p->lines = 0;
}

typedef struct { float star[4], tip[4], axis[3], rgb[3], gain, reach, halo, soft; int warm; } Body;

static void body(BhVoxelPoints *p, const Frame *f, const Body *s, int w, int h)
{
    BhVoxelBinaries *b = p->binaries;
    enum { program = BIN_BODY };
    /* Only the part of the screen the star can reach. */
    float d[3], q[3];
    for (int i = 0; i < 3; ++i) d[i] = s->star[i] - f->position[i];
    for (int i = 0; i < 3; ++i) q[i] = d[0] * f->view[3 * i] + d[1] * f->view[3 * i + 1] + d[2] * f->view[3 * i + 2];
    float range = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    float R = s->star[3] * fmaxf(1.4f, 1.f + 4.f * s->reach);
    if (q[2] < -R) return;
    int x0 = 0, y0 = 0, x1 = w, y1 = h;
    if (q[2] > 1.05f * R) {
        float cx = q[0] / q[2] * f->proj[0], cy = q[1] / q[2] * f->proj[1];
        float half = R / sqrtf(range * range - R * R) * range / q[2] * 1.12f;
        if (f->nholes && range > 0.f) half += .30f; /* light bent around the hole */
        x0 = (int)(((cx - half * f->proj[0]) * .5f + .5f) * (float)w);
        x1 = (int)(((cx + half * f->proj[0]) * .5f + .5f) * (float)w) + 1;
        y0 = (int)(((cy - half * f->proj[1]) * .5f + .5f) * (float)h);
        y1 = (int)(((cy + half * f->proj[1]) * .5f + .5f) * (float)h) + 1;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > w) x1 = w;
        if (y1 > h) y1 = h;
        if (x1 <= x0 || y1 <= y0) return;
    }
    glUseProgram(b->program[program]);
    glUniform3fv(B("u_cam"), 1, f->position);
    glUniformMatrix3fv(B("u_view"), 1, GL_FALSE, f->view);
    glUniform4fv(B("u_proj"), 1, f->proj);
    glUniform4fv(B("u_star"), 1, s->star);
    glUniform4fv(B("u_hole"), 1, f->holes);
    glUniform4fv(B("u_tip"), 1, s->tip);
    glUniform3fv(B("u_axis"), 1, s->axis);
    glUniform4f(B("u_color"), s->rgb[0], s->rgb[1], s->rgb[2], s->gain * f->exposure * (p->half_float ? 1.f : .25f));
    glUniform3f(B("u_dark"), s->warm ? .80f : .50f, s->warm ? .52f : .70f, s->warm ? .36f : 1.f);
    glUniform4f(B("u_shape"), s->reach, s->halo, (float)f->time, s->soft);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0, y0, x1 - x0, y1 - y0);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(p->empty_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBlendFunc(GL_ONE, GL_ONE);
    glDisable(GL_SCISSOR_TEST);
}

/* The camera, and which holes bend light in the scene. */
static void binaries_camera(BhVoxelPoints *p, Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look, float tilt,
                            BhxView *v, int w, int h, float jx, float jy)
{
    bhx_view(cfg, look->variant, f->time, tilt, v);
    if (look->touring) {
        BhSceneFrame scene;
        bh_scene_frame(cfg, f->time, &scene);
        BhTourPose base = {v->azimuth, 1.5707963267948966 - v->tilt, v->distance}, pose;
        bha_resolve(&look->tour, cfg, &scene, 0., 0., (double)w / h, &base, &pose);
        v->azimuth = (float)pose.az;
        v->tilt = (float)(1.5707963267948966 - pose.el);
        v->distance = (float)pose.dist;
    }
    camera(f, v->distance, v->tilt, v->azimuth, w, h, jx, jy);
    p->view_unit = f->proj[1] / v->distance;
    for (int i = 0; i < 3; ++i) f->position[i] += v->target[i];
    if (cfg->scene != BH_SC_XRAY) { f->nholes = 0; f->holes[3] = 0.f; }
}

static float behind(const Frame *f, const float *a)
{
    float s = 0.f;
    for (int i = 0; i < 3; ++i) s += (a[i] - f->position[i]) * (a[i] - f->position[i]);
    return sqrtf(s);
}

static void stellar_disk(Disk *d, const BhVoxelLook *look)
{
    int v = look->stellar_look;
    if (!v) return;
    d->fil[0] = v == 3 ? .45f : .95f;
    d->fil[1] = v >= 2 ? 1.f : 0.f;
    d->fil[2] = v == 3 ? 1.f : 0.f;
    d->streak = .24f;
    d->life = 30.f;
}

static int xray_scene(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look,
                      const BhxView *v, Disk *d, int w, int h)
{
    if (!p->count[L_FLOW]) {
        xray_stream_path(p->binaries->path);
        if (keep_cells(p, L_FLOW, bake_xray_wind(cfg->seed, &p->count[L_FLOW]), 1) ||
            keep_cells(p, L_PATH, bake_path(cfg->seed, N_XRAY_STREAM, 0, &p->count[L_PATH]), 1))
            return -1;
    }
    static const float origin[3] = {0, 0, 0};
    float turn = (float)(2. * M_PI / BHX_XRAY_PERIOD);
    Body star = {.star = {v->star[0], v->star[1], v->star[2], v->star[3]},
                 .tip = {-cosf(v->phase), -sinf(v->phase), 0.f, 1.f}, .axis = {0.f, 0.f, 1.f}, .rgb = {.34f, .52f, 1.f},
                 .gain = 1.55f, .reach = .16f, .halo = .5f, .soft = .012f};
    d->outer = BHX_XRAY_DISK; d->share = .50f; d->life = 34.f; d->brightness = .62f;
    int star_first = behind(f, v->star) > behind(f, origin);
    if (star_first) body(p, f, &star, w, h);
    stellar_disk(d, look);
    disk(p, f, d);
    if (look->jet > 0.f) jets(p, f, cfg, .20f * look->jet, bh_jet_length(BHJ_STELLAR), .26f, BHJ_STELLAR);
    if (!star_first) body(p, f, &star, w, h);
    Gas wind = {.program = BIN_FLOW, .layer = L_FLOW, .star = {v->star[0], v->star[1], 0.f, v->star[3]},
                .level = {1.f, 100.f, 1.2f, 2.f}, .source = {v->star[0], v->star[1], 0.f, v->star[3] * 1.12f},
                .flow = {12.f, 9.f, 0.f, 1.1f}, .flow2 = {3.6f, .15f, .1f, turn},
                .flow3 = {v->phase + 3.1415927f, 10.f, 38.f, 0.f}, .gain = .45f};
    gas(p, f, &wind, 1);
    Gas stream = {.program = BIN_PATH, .layer = L_PATH, .star = {v->star[0], v->star[1], 0.f, v->star[3]},
                  .level = {1.f, 100.f, 1.5f, 0.f}, .source = {BHX_XRAY_SEPARATION, v->phase, .085f, 0.f},
                  .flow2 = {.55f, 14.f, 0.f, 0.f}, .gain = .16f, .line_gain = .055f, .streak = .03f};
    gas(p, f, &stream, 2);
    return 0;
}

static int jets_scene(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look,
                      const BhxView *v, Disk *d, int w, int h)
{
    if (!p->count[L_FLOW] &&
        (keep_cells(p, L_FLOW, bake_jets_flow(cfg->seed, &p->count[L_FLOW]), 1) ||
         keep_cells(p, L_NEBULA, bake_nebula(cfg->seed, &p->count[L_NEBULA]), 0)))
        return -1;
    Gas nebula = {.program = BIN_CLOUD, .layer = L_NEBULA, .level = {1.f, 130.f, 2.5f, 0.f}, .gain = .22f};
    gas(p, f, &nebula, 1);
    /* The disk is square to the jets, so it swings with them. */
    double life = BHX_JET_TURNS * BHX_JET_PERIOD;
    float turn = (float)fmod(-2. * M_PI * f->time / BHX_JET_PERIOD, 2. * M_PI);
    float c = cosf(BHX_JET_CONE), s = sinf(BHX_JET_CONE);
    float axis[3] = {c, s * cosf(turn), s * sinf(turn)};
    float ax[3] = {-axis[1], axis[0], 0.f}, l = sqrtf(ax[0] * ax[0] + ax[1] * ax[1]);
    ax[0] /= l; ax[1] /= l;
    float basis[9] = {ax[0], ax[1], 0.f, axis[1] * ax[2] - axis[2] * ax[1], axis[2] * ax[0] - axis[0] * ax[2],
                      axis[0] * ax[1] - axis[1] * ax[0], axis[0], axis[1], axis[2]};
    d->own = -1; d->basis = basis; d->center[3] = .34f; d->inner = 3.f; d->outer = 14.f; d->share = .30f;
    d->thickness = .10f; d->brightness = .15f; d->life = 20.f; d->reference = 5.f;
    /* The star goes round in the plane x = 0, square to the mean jet axis. */
    float at[4] = {0.f, 9.5f * cosf(v->phase), 9.5f * sinf(v->phase), 4.f};
    Body star = {.star = {at[0], at[1], at[2], at[3]}, .tip = {0.f, -cosf(v->phase), -sinf(v->phase), 1.f}, .axis = {1.f, 0.f, 0.f},
                 .rgb = {.76f, .85f, 1.f}, .gain = 1.5f, .reach = .22f, .halo = .4f, .soft = .02f};
    static const float origin[3] = {0, 0, 0};
    int star_first = behind(f, at) > behind(f, origin);
    if (star_first) body(p, f, &star, w, h);
    stellar_disk(d, look);
    disk(p, f, d);
    if (!star_first) body(p, f, &star, w, h);
    float zoom = v->distance / 132.f; /* trails keep their length on screen */
    if (look->jet > 0.f) {
        Gas flow = {.program = BIN_FLOW, .layer = L_FLOW, .star = {at[0], at[1], at[2], at[3]},
                    .level = {1.f, 130.f, 2.2f, 1.f}, .source = {0.f, 0.f, 0.f, .5f},
                    .flow = {BHX_JET_PITCH / (float)BHX_JET_PERIOD, (float)life, BHX_JET_BETA, 0.f},
                    .flow2 = {.35f, .16f, .4f, 0.f}, .flow3 = {0.f, 0.f, 100.f, 0.f}, /* little swirl: the gas is ballistic */
                    .gain = .42f * fminf(look->jet, 2.f), .line_gain = .09f * fminf(look->jet, 2.f), .streak = 1.1f * zoom};
        gas(p, f, &flow, 1);
    }
    return 0;
}

/* A point of the scene on screen; 0 when it is behind the camera. */
static int winds_mark(const Frame *f, float x, float y, float z, float *at)
{
    float d[3] = {x - f->position[0], y - f->position[1], z - f->position[2]}, q[3];
    for (int i = 0; i < 3; ++i) q[i] = d[0] * f->view[3 * i] + d[1] * f->view[3 * i + 1] + d[2] * f->view[3 * i + 2];
    if (!(q[2] > 1e-3f)) { at[0] = at[1] = 9.f; return 0; }
    at[0] = q[0] / q[2] * f->proj[0];
    at[1] = q[1] / q[2] * f->proj[1];
    return 1;
}

/* Where the two stars, a flank of the shock cone and one piece of dust are, so
 * the overlay can name them. The dust point follows the flow of bake_dust and
 * VS_BIN_FLOW: gas born at orbit angle g has flown for its age along g. */
static void winds_marks(BhVoxelPoints *p, const Frame *f, const Body *wolf, const Body *blue,
                        float a, float phase, float close, int variant)
{
    float c = cosf(phase), s = sinf(phase), x = 1.16f * .62f * a, y = .57f * .62f * a;
    /* Dust a full turn out in the wide view, half a turn out in the near one. */
    float g = variant ? 1.f : close > .5f ? phase - 3.1415927f : phase;
    float u = (float)(f->time / BHX_WIND_PERIOD - floor(f->time / BHX_WIND_PERIOD)), age;
    if (variant) {
        float e = (float)BHX_WR140_ECC, E = 2.f * atan2f(sqrtf(1.f - e) * sinf(.5f * g), sqrtf(1.f + e) * cosf(.5f * g));
        age = u - (E - e * sinf(E)) / 6.2831853f;
        age -= floorf(age);
        if (age < (close > .5f ? .25f : .75f)) age += 1.f;
    } else age = close > .5f ? .5f : 1.f;
    float r = 1.2f + BHX_WIND_PITCH * age;
    winds_mark(f, wolf->star[0], wolf->star[1], wolf->star[2], p->mark[0]);
    winds_mark(f, blue->star[0], blue->star[1], blue->star[2], p->mark[1]);
    winds_mark(f, c * x - s * y, s * x + c * y, 0.f, p->mark[2]);
    winds_mark(f, r * cosf(g), r * sinf(g), 0.f, p->mark[3]);
    p->mark_n = 4;
}

static int winds_scene(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look,
                       const BhxView *v, int w, int h)
{
    if (!p->count[L_FLOW]) {
        /* The bow shock wraps around the lighter star and opens behind it. */
        for (int i = 0; i < BIN_PATH_POINTS; ++i) {
            float s = (float)i / (BIN_PATH_POINTS - 1), *o = p->binaries->path + 4 * i, x = 3.4f * s * s;
            float bend = -.16f * x * x; /* it trails the orbit */
            o[0] = .62f + x; o[1] = bend; o[2] = .78f * sqrtf(x * (x + .55f)) + .02f;
            o[3] = smooth(0.f, .05f, s) * expf(-2.3f * s) * smooth(1.f, .7f, s);
        }
        if (keep_cells(p, L_FLOW, bake_dust(cfg->seed, look->variant, &p->count[L_FLOW]), 1) ||
            keep_cells(p, L_PATH, bake_path(cfg->seed, N_SHOCK, 1, &p->count[L_PATH]), 1))
            return -1;
    }
    float period = (float)BHX_WIND_PERIOD, a = v->star[3], c = cosf(v->phase), s = sinf(v->phase);
    /* The heavier Wolf-Rayet wind wins: its star sits near the center. */
    Body wolf = {.star = {-.35f * a * c, -.35f * a * s, 0.f, .30f}, .tip = {c, s, 0.f, 0.f}, .axis = {0.f, 0.f, 1.f},
                 .rgb = {.62f, .80f, 1.f}, .gain = 2.4f, .reach = .5f, .halo = .9f, .soft = .12f};
    Body blue = {.star = {.65f * a * c, .65f * a * s, 0.f, .42f}, .tip = {-c, -s, 0.f, 0.f}, .axis = {0.f, 0.f, 1.f},
                 .rgb = {.36f, .55f, 1.f}, .gain = 1.9f, .reach = .25f, .halo = .5f, .soft = .04f};
    winds_marks(p, f, &wolf, &blue, a, v->phase, v->close, look->variant);
    int wolf_first = behind(f, wolf.star) > behind(f, blue.star);
    body(p, f, wolf_first ? &wolf : &blue, w, h);
    body(p, f, wolf_first ? &blue : &wolf, w, h);
    Gas shock = {.program = BIN_PATH, .layer = L_PATH, .level = {1.f, 100.f, 9.f, 1.f},
                 .source = {.62f * a, v->phase, .16f, 0.f}, .flow2 = {.16f, 2.4f, 1.f, 0.f},
                 .gain = .05f, .line_gain = .014f, .streak = .05f};
    gas(p, f, &shock, 1);
    Gas dust = {.program = BIN_FLOW, .layer = L_FLOW, .level = {1.f, 118.f, 3.f, 0.f},
                .source = {0.f, 0.f, 0.f, 1.2f},
                .flow = {BHX_WIND_PITCH / period, BHX_WIND_TURNS * period, 0.f, 0.f},
                .flow2 = {look->variant ? 2.1f : .9f, .17f, 3.2f, 0.f}, .flow3 = {0.f, 0.f, 44.f, 0.f},
                .gain = .40f, .line_gain = .07f, .streak = .8f * v->distance / 118.f};
    gas(p, f, &dust, 1);
    return 0;
}

/* The companion of a single stellar-mass hole with what it gives the hole: a
 * thin stream from its near point to a hot spot at the disk edge, or a wind.
 * Sizes and the orbit are an illustration, not to scale. */
static int xrb_draw(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look,
                    Disk *d, float spin, float t, float distance, int w, int h)
{
    if (!p->binaries && bvp_binaries_prepare(p)) return -1;
    float size = look->companion_size > 0.f ? look->companion_size : 1.f;
    float outer = d->outer, radius = 2.6f * size, separation = outer + radius + 4.5f;
    float angle = spin * .045f * t + 1.9f + look->companion_phase;
    float c = cosf(angle), s = sinf(angle);
    float at[3] = {separation * c, separation * s, 0.f};
    int roche = look->companion_feed == BHC_FEED_ROCHE, wind = look->companion_feed == BHC_FEED_WIND;
    float rgb[3];
    kelvin_rgb(look->companion_kelvin > 0.f ? look->companion_kelvin : 9000.f, rgb);
    for (int i = 0; i < 3; ++i) rgb[i] = .12f + .88f * powf(rgb[i], .7f);
    Body star = {.star = {at[0], at[1], 0.f, radius}, .tip = {-c, -s, 0.f, roche ? 1.f : 0.f}, .axis = {0.f, 0.f, 1.f},
                 .rgb = {rgb[0], rgb[1], rgb[2]}, .gain = 1.25f * look->companion, .reach = .22f, .halo = .55f,
                 .soft = .02f, .warm = look->companion_kelvin > 0.f && look->companion_kelvin < 7000.f};
    static const float origin[3] = {0, 0, 0};
    int star_first = behind(f, at) > behind(f, origin);
    if (star_first) body(p, f, &star, w, h);
    stellar_disk(d, look);
    disk(p, f, d);
    if (!star_first) body(p, f, &star, w, h);
    if (look->dormant) return 0;
    if (wind) {
        if (!p->count[L_WIND] && keep_cells(p, L_WIND, bake_xray_wind(cfg->seed, &p->count[L_WIND]), 1))
            return -1;
        Gas gust = {.program = BIN_FLOW, .layer = L_WIND, .star = {at[0], at[1], 0.f, radius},
                    .level = {1.f, distance, 1.2f, 2.f}, .source = {at[0], at[1], 0.f, radius * 1.1f},
                    .flow = {6.5f, 9.f, 0.f, 1.1f}, .flow2 = {1.8f, .3f, .1f, spin * .045f},
                    .flow3 = {angle + 3.1415927f, outer * .8f, separation * .8f, 0.f},
                    .gain = .40f * look->companion};
        gas(p, f, &gust, 1);
        return 0;
    }
    /* The stream leaves the star's near point, sweeps ahead of the orbit as it
     * falls and lands in the outer disk: a drawn curve, not an integration. */
    /* In the star's frame (star on +x); BIN_PATH turns it by u_source.y, once.
     * Mirroring y for spin reverses the sweep. */
    float path[BIN_PATH_POINTS * 4];
    float from = 1.f - radius * (roche ? 1.22f : .98f) / separation, rim = .74f * outer / separation;
    for (int i = 0; i < BIN_PATH_POINTS; ++i) {
        float u = (float)i / (BIN_PATH_POINTS - 1), *o = path + 4 * i;
        float reach = from + (rim - from) * u, turn = 1.05f * u * u;
        float land = smooth(.80f, .93f, u);
        o[0] = reach * cosf(turn);
        o[1] = spin * reach * sinf(turn);
        o[2] = (.020f - .015f * u) * (1.f - land) + .024f * land; /* tapers, then splashes */
        o[3] = smooth(0.f, .05f, u) * (.55f + .45f * u + 1.6f * land) * smooth(1.f, .90f, u);
    }
    if (!p->count[L_STREAM] &&
        keep_cells(p, L_STREAM, bake_path(cfg->seed, N_XRAY_STREAM, 0, &p->count[L_STREAM]), 1))
        return -1;
    Gas stream = {.program = BIN_PATH, .layer = L_STREAM, .level = {1.f, distance, 1.5f, 0.f},
                  .source = {separation, angle, .11f, 0.f}, .flow2 = {.20f, 14.f, 0.f, 0.f},
                  .flow = {1.f, .74f, .48f, 0.f}, .flow3 = {rgb[0], rgb[1] * .8f, rgb[2] * .65f, 1.f},
                  .path = path, .gain = .055f * look->companion, .line_gain = .024f * look->companion,
                  .streak = .045f};
    gas(p, f, &stream, 2);
    return 0;
}

static int binaries_draw(BhVoxelPoints *p, const Frame *f, const BhSceneCfg *cfg, const BhVoxelLook *look,
                         const BhxView *v, Disk *d, int w, int h)
{
    if (!p->binaries && bvp_binaries_prepare(p)) return -1;
    p->mark_n = 0;
    switch (cfg->scene) {
    case BH_SC_XRAY: return xray_scene(p, f, cfg, look, v, d, w, h);
    case BH_SC_JETS: return jets_scene(p, f, cfg, look, v, d, w, h);
    default: return winds_scene(p, f, cfg, look, v, w, h);
    }
}
#undef B

#endif
