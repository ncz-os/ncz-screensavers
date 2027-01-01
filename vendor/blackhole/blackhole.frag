#version 300 es
precision highp float;
precision highp int;
// Observer sightline to static tetrad.
vec3 flightAberration(vec3 n,vec3 beta,out float doppler){
 float b2=dot(beta,beta),g=inversesqrt(max(1.-b2,1e-6)),bn=dot(beta,n);
 doppler=1./(g*(1.-bn));
 return (n+((g-1.)*bn/max(b2,1e-20)-g)*beta)/(g*(1.-bn));
}

// The thermal palette: color-coded temperature, not true color. The five
// colors of BH_THERMAL_CODE (src/blackhole_thermal.h), deep red at 1800 K
// through orange and white to blue-white at 6500 K. Linear light.
vec3 thermalCode(float kelvin){
 float x=4.*clamp(log(max(kelvin,1.)/1800.)/log(6500./1800.),0.,1.);
 vec3 c=mix(vec3(.30,.004,.002),vec3(.72,.045,.002),clamp(x,0.,1.));
 c=mix(c,vec3(1.,.30,.01),clamp(x-1.,0.,1.));
 c=mix(c,vec3(1.,.90,.74),clamp(x-2.,0.,1.));
 return mix(c,vec3(.46,.64,1.),clamp(x-3.,0.,1.));
}

// Analytic blackbody colour over approximately 1000 to 40000 K.
vec3 blackbodyRGB(float kelvin){
 float t=clamp(kelvin,1000.,40000.)/100.;
 float r,g,b;
 if(t<=66.) r=1.; else r=clamp(1.292936186*pow(t-60.,-0.1332047592),0.,1.);
 if(t<=66.) g=clamp(0.3900815788*log(max(t,1.))-0.6318414438,0.,1.);
 else       g=clamp(1.129890861*pow(t-60.,-0.0755148492),0.,1.);
 if(t>=66.)      b=1.;
 else if(t<=19.) b=0.;
 else            b=clamp(0.5432067892*log(t-10.)-1.196254089,0.,1.);
 return vec3(r,g,b);
}

vec3 g_photon=vec3(0.);
vec3 g_eyeR=vec3(1.,0.,0.),g_eyeU=vec3(0.,0.,1.);
float g_observer=1.;
/* Schwarzschild critical impact parameter, sqrt(27)/2. Rays at this impact
 * parameter graze the photon sphere; it anchors the critical curve and the
 * higher-order images of the disk. */
const float BH_CRITICAL_IMPACT=2.598076211353316;
uniform highp sampler2DArray u_tr_forward,u_tr_inverse;
uniform highp sampler2D u_tr_ends;
float trTex(highp sampler2DArray atlas,int x,int row){
 return texelFetch(atlas,ivec3(x,row%2048,row/2048),0).r;
}
float trSample(highp sampler2DArray atlas,float x,float row){
 vec2 q=vec2(clamp(x,0.,1.)*511.,row);
 ivec2 a=ivec2(floor(q));vec2 w=fract(q);
 int y1=min(a.y+1,a.y<2048?2047:4095);
 return mix(mix(trTex(atlas,a.x,a.y),trTex(atlas,min(a.x+1,511),a.y),w.x),
            mix(trTex(atlas,a.x,y1),trTex(atlas,min(a.x+1,511),y1),w.x),w.y);
}
vec2 trEnds(float row){
 int y=int(floor(row)),y1=min(y+1,y<2048?2047:4095);
 return mix(texelFetch(u_tr_ends,ivec2(y%2048,y/2048),0).rg,texelFetch(u_tr_ends,ivec2(y1%2048,y1/2048),0).rg,fract(row));
}
float trRow(float b){
 float delta=b/BH_CRITICAL_IMPACT-1.;
 float t=(log(max(abs(delta),exp(-16.)))+16.)/(delta>0.?23.6246189861594:15.999999);
 return (delta>0.?2048.:0.)+clamp(t,0.,1.)*2047.;
}
// Shared bolometric Liouville transport (static Schwarzschild observer).
float transportG4(float doppler,float metric){
 float g=doppler*sqrt(max(metric,0.)/g_observer);float g2=g*g;return g2*g2;
}
#ifdef BH_AMBIENT_VOLUMES
uniform highp sampler2D u_nucleus_noise;
uniform vec4 u_nucleus; // disk radius, sin(half-thickness), density, sample count
uniform vec2 u_dust_seed;
uniform float u_cluster_dust;

vec2 dustChord(vec3 o, vec3 d, float radius){
 float mid=-dot(o,d);
 vec3 nearest=o+mid*d;
 float h=sqrt(max(0.,radius*radius-dot(nearest,nearest)));
 return vec2(mid-h,mid+h);
}

float dustClump(vec3 p){
 // Oblique projection of the seeded disk fBm bake. Explicit LOD also
 // gives the same field in the particle vertex pass.
 vec2 uv=(mat3(1.,.2,.3,-.2,1.,.5,.6,-.4,1.)*p).xy;
 uv=uv*.047+u_dust_seed;
#if BH_SCENE==4 || BH_SCENE==6
 // One projection is constant along its own axis. Seen from inside the dust
 // those columns converge into dark spokes, so a second, crossed projection
 // displaces the first by a few cells and breaks them into clouds.
 vec2 cross_=(mat3(.4,1.,-.3,1.,.1,-.5,-.6,.7,1.)*p).xy*.047+u_dust_seed.yx;
 uv+=.10*(textureLod(u_nucleus_noise,cross_,0.).rg-.5);
#endif
 return textureLod(u_nucleus_noise,uv,0.).g;
}

void dustSegment(vec3 o,vec3 d,vec3 axis,vec2 span,int count,
                 inout vec3 transmission,inout vec3 glow){
 float ds=(span.y-span.x)/float(count);
 if(ds<=0.)return;
 const vec3 extinction=vec3(.82,1.16,1.65);
 for(int i=0;i<8;i++){
  if(i>=count)break;
  vec3 p=o+d*(span.x+(float(i)+.5)*ds);
  float r=length(p),z=dot(p,axis);
  float angular=smoothstep(0.,.26,1.-abs(z)/max(r*u_nucleus.y,.0001));
  float rim=smoothstep(3.,3.65,r)*(1.-smoothstep(5.15,6.,r));
  float density=u_nucleus.z*angular*rim;
  if(density>.0001){
   float n=dustClump(p);
   density*=mix(.26,1.55,smoothstep(.25,.73,n));
   vec3 stepT=exp(-ds*3.4*density*extinction);
   vec3 warm=mix(vec3(.003,.005,.009),vec3(.052,.020,.008),
                 (1.-smoothstep(3.15,4.65,r))*(.45+.55*n));
   glow+=transmission*(1.-stepT)*warm;
   transmission*=stepT;
  }
 }
}

void ambientVolumes(vec3 camera,vec3 ray,vec3 axis,float limit,
                    out vec3 transmission,out vec3 glow){
 transmission=vec3(1.);glow=vec3(0.);
 vec3 o=camera/u_nucleus.x;
 float stop=limit/u_nucleus.x;
 if(u_nucleus.z>0.){
  vec2 outer=dustChord(o,ray,6.);
  vec2 inner=dustChord(o,ray,3.);
  outer=clamp(outer,0.,stop);
  inner=clamp(inner,outer.x,outer.y);
  dustSegment(o,ray,axis,vec2(outer.x,inner.x),int(u_nucleus.w),transmission,glow);
  dustSegment(o,ray,axis,vec2(inner.y,outer.y),int(u_nucleus.w),transmission,glow);
 }
 // A thin structured layer outside the bright disk supplies dust lanes
 // across the cluster even with the thick torus switched off.
 float dz=dot(ray,axis);
 if(u_cluster_dust>0.&&abs(dz)>.002){
  float t=-dot(o,axis)/dz;
  if(t>0.&&t<stop){
   vec3 p=o+t*ray;
   float r=length(p);
   float band=smoothstep(1.4,2.2,r)*(1.-smoothstep(5.8,7.,r));
   if(band>0.){
    float clump=dustClump(p+axis*.74);
    vec3 across=normalize(cross(axis,abs(axis.z)<.9?vec3(0,0,1):vec3(0,1,0)));
    vec3 along=cross(axis,across);
    float wave=1.1*dot(p,across)+6.28*u_dust_seed.x;
    wave+=.48*sin(.8*dot(p,along))+clump;
    float lane=1.-smoothstep(.12,.52,abs(sin(wave)));
    float tau=.34*band*lane*clump/max(.32,abs(dz));
    transmission*=exp(-tau*vec3(.82,1.16,1.65));
   }
  }
 }
}
#endif

// Scene specialization (defined by blackhole_gles3 after the #version line):
// BH_SCENE 0 single, 1 binary, 2 merger, 3 tidal-disruption, 4 galaxy-zoom,
// 5 three-body, 6 quasar, 7..14 cell or short-shader scenes, 15 birth-collapse, 16 birth-neutron. BH_LIGHT uses coarser steps for disks and thin lenses for volumes.
// The defaults sit here, above every scene branch: a GLES driver refuses an
// undefined macro inside a #if expression, and the driver compile gate reads
// this file without the driver's defines.
#ifndef BH_SCENE
#define BH_SCENE 0
#endif
#define BH_BIRTH (BH_SCENE==15||BH_SCENE==16)
#ifndef BH_LIGHT
#define BH_LIGHT 0
#endif
#ifndef BH_HOST_GALAXY
#define BH_HOST_GALAXY 0
#endif
#ifndef BH_INFALL_SPRITE
/* Ember and frost are hybrid thermal palettes. u_pal_ember / u_pal_frost are 1
 * only when a configured palette needs that transport, and u_ember_transport /
 * u_frost_transport carry its exponent. Deciding this at run time instead of at
 * build time keeps every palette on one compiled program, so changing the
 * palette or the launch-day season never starts a cold compile. */
#ifndef BH_THERMAL
#define BH_THERMAL 1
#endif
const float BH_PALETTE_FROST = 11.;
uniform float u_frost_exposure;
uniform float u_pal_ember, u_pal_frost;
uniform float u_ember_transport, u_frost_transport;
#ifndef BH_DISK_STREAKS
#define BH_DISK_STREAKS 0
#endif
#if BH_DISK_STREAKS
#define BH_RADIAL_FREQ(x) ((x)*BH_STREAK_RADIAL)
#define BH_AZIMUTH_FREQ(x) ((x)*BH_STREAK_AZIMUTH)
#else
#define BH_RADIAL_FREQ(x) x
#define BH_AZIMUTH_FREQ(x) x
#endif
const float BH_PALETTE_EMBER = 10.;
uniform float u_ember_exposure;
#ifndef BH_INFALL_CAMERA
#define BH_INFALL_CAMERA 0
#endif
#if BH_SCENE==1 || BH_SCENE==2 || BH_SCENE==5
#define BH_MULTI 1
#else
#define BH_MULTI 0
#endif
out vec4 fragColor;
// Audio (docs/AUDIO-REACTIVITY.md): the driver maps the shared bus onto the
// saver's own uniforms - u_exposure for the disk and glow, u_jet_duty for the
// jet envelope - and both factors are exactly 1.0 when the layer is off or the
// intensity is 0, so no audio term is evaluated here and this shader needs no
// audio uniform of its own.
// Time-driven palette state: phase + rate are randomised per-launch.
uniform float u_observer_probe, u_close_distance;
uniform float u_stars, u_temperature_profile, u_disk_detail, u_framing;
uniform float u_time, u_seed, u_radius, u_temperature, u_density, u_rotation;
uniform float u_inclination, u_orbit_rate, u_jet, u_star_density;
uniform float u_camera_mode, u_palette, u_approach, u_periapsis;
uniform float u_palette_phase, u_palette_rate, u_palette_contrast;
// Disk colour model. 0 = stylized palette, 1 = public default.
// Kipthorne uses an artistic amber fit. Thermal looks up visible Planck
// radiance at the observed colour temperature in a CPU-baked linear RGB table.
// Palettes (ids): 0 stylized, 1 kipthorne, 2 thermal, 3 singularity,
// 4 slingshot, 5 whitehole. u_pal_a/u_pal_b/u_pal_mix cross-fade two palettes
// (mix = 0 renders only palette a). Ember and frost are ids 10 and 11.
uniform float u_pal_a, u_pal_b, u_pal_mix;
// Options (see docs/BLACKHOLE-OPTIONS.md). All default to the previous look.
uniform highp sampler2D u_thermal;
uniform float u_hardening,u_shear,u_delay_on,u_radio;
uniform float u_thermal_exposure;
uniform vec4 u_shear_phase[16];
uniform highp sampler2DArray u_delay;
float g_delay=0.;
#ifdef BH_KERR
uniform highp sampler2DArray u_kerr_atlas;
uniform vec2 u_kerr_geometry; // radius in M, inclination in radians
uniform float u_kerr_inclination; // negative uses the resolved spin axis
uniform float u_kerr_edge,u_kerr_direction;
uniform float u_kerr_grid;
// x: the share of pixels drawn from the table (a dissolve in and out).
// y: above 0 in a live automatic run, where the host, not this shader, decides
// when a table no longer fits; 1 also takes the disk's normal as the spin axis.
uniform vec2 u_kerr_blend;
float g_kerr_g=0.,g_kerr_lapse=1.,g_sky_coverage=1.;
#endif

uniform float u_spin, u_isco, u_exposure, u_beaming, u_bloom, u_fringe;
uniform float u_doppler, u_doppler_shift, u_jet_axis, u_jet_opening, u_jet_asymmetry;
float dopplerStrength(){
 if(u_doppler<.5)return 0.;       // off: suppress the palette Doppler shift
 if(u_doppler<1.5)return 1.;      // on: full palette Doppler shift
 return .25;                      // cinematic: one quarter strength
}
uniform vec4 u_flight_view;
uniform vec3 u_flight_beta,u_flight_velocity;
uniform float u_flight_dust;
uniform vec2 u_flight_film;
uniform float u_lensing, u_nebula_amt, u_hot_sector, u_fade;
// 0 = luminance (hue-preserving) tone map, 1 = classic per-channel Reinhard.
// Disk structure: amplitude of the orbiting hot spots and the spiral wave.
uniform float u_tonemap, u_structure;
// Hard bound of every ray march: a literal, so no uniform can make one draw run away. u_max_steps
// can only stop the loop earlier. 4000 is the top of the capture-steps range.
#define BH_MARCH_CAP 4000
// BH_LITE 1 is the weak-GPU class: the extra effects are dropped (see docs/BLACKHOLE-QUALITY.md).
#ifndef BH_LITE
#define BH_LITE 0
#endif
// 1 when a full-class GPU has tripped the frame budget three times. It only thins the small plane
// fragments (26 to 12). The victim, its solid pieces and the disk are never removed mid-scene.
uniform float u_lite; // 1 trims debris; 2 also skips optional solid chunks and the TDE jet
uniform vec2 u_xrb;                // stellar-mass disk extras: hot spots, tidal arms
uniform float u_disk_swirl; /* galactic-swirl phase wind; 0 keeps the flat disk bit-identical */
/* Cinematic disk (FB1640). Every one is its own option, and 0 / single-mode
 * reproduces the pre-option shading exactly (each term below is guarded). */
uniform float u_disk_blackbody;   /* on: colour a crossing by the Planck spectrum at g*T */
uniform float u_disk_core;        /* 0..2: extra emissivity + steeper T near the ISCO */
uniform float u_pr_glow;          /* 0..2: brighter, narrower n>=2 photon-ring images */
uniform float u_noise_dual;       /* dual: a second cross-faded layer, same clock */
uniform float u_thickness_floor;  /* finite slab thickness / density floor when grazing */
uniform highp sampler2D u_bb_lut; /* 512-entry Planck x CIE -> linear sRGB, unit luma */
// Jet duty envelope (0..1, from C: jets come and go on a slow cycle).
uniform float u_jet_duty;
// Opt-in looks (style=enhanced or set individually): photon ring and bright
// star layer brightness; u_enh = 1 enables jet precession and occlusion.
uniform float u_photon_ring, u_bright_stars, u_enh;
// Artistic gain on physically located orders k >= 2; never duplicate a crossing.
uniform float u_images;
// Twin-jet shaping. u_jet_beaming: Doppler-beaming asymmetry of the two lobes
// (0 = identical, higher = the lobe pointing at the camera brighter). u_jet_
// precess: amplitude multiplier of the slow axis wobble (0 = fixed axis).
// u_jet_width: multiplier on the collimation width. u_jet_color: 0 auto / 1
// palette (palette-tracking), 2 blue, 3 white, 4 orange, 5 cyan.
uniform float u_jet_beaming, u_jet_precess, u_jet_width, u_jet_color;
// Quasar glare (quasar scene only): luminosity gain on disk-core and jet-base
// radiance as the camera approaches. 1 = the pre-option look; C clamps it.
uniform float u_quasar_glare;
uniform float u_jet_sweep_rate, u_jet_sweep_amp; // lighthouse sweep (quasar scene): rad/s and cone half-angle; 0 = the slow default wobble
// Director camera (xyz position, w = 1 when active; up = disk normal),
// burn-in drift of the framing. Legacy spin options do not alter propagation.
// Historical outline coordinates (no longer used): radius in r_s vs
// position angle, 32 columns, rows = inclination 0..90 degrees).
uniform vec4 u_camo;
// Capture-quality mode: sub-pixel jitter (pixels) and output dither switch.
uniform vec2 u_jitter;
uniform float u_dither;
uniform vec2 u_drift;
// Scene extras (presets): outer disk radius, jet length scale, dusty torus
// (opacity, ring radius), companion star with a gas stream (0..1).
// Share of the half frame a jet ends at. Positive: a lobed radio galaxy;
// negative: the quasar's beams, held inside the frame; 0: neither.
uniform float u_jet_end;
uniform float u_disk_out, u_jet_len, u_torus, u_torus_r, u_comp;
// Accretion-flow selector: 0 disk (legacy), 1 torus, 2 RIAF, 3 spherical.
uniform float u_flow, u_flow_extent, u_turbulence;
#ifdef BH_NO_DISK_EMISSION
const float u_disk_emission=0.;
#else
uniform float u_disk_emission;
#endif
// Per-launch VISUAL VARIANCE (maintainer, 2026-10-29: "can we also get more random
// variance in the accretion disc and the shadow/event horizon"). Set once in
// main() from u_seed; every launch differs in the disk's texture contrast and
// filament scale, and in the photon ring's brightness and thickness, instead of
// only in palette and camera. Kept as global knobs so the hot paths just read a
// constant-like value.
float g_diskTurb=1., g_diskFreq=1.;
// Corona: the hot optically thin gas above the disk is its OWN component -
// not part of the disk and not a post-process bloom. u_corona 0 disables the
// whole term (the default image is unchanged); u_corona_extent is the radial
// extent in ISCO units; u_corona_temp is the colour-temperature multiplier.
// It is evaluated where the inner flow is: in-plane at the ray/disk crossings
// (so the disk occludes it and it transmits through the disk's attenuation)
// and off-plane in the integrator steps (so the halo extends vertically).
uniform float u_corona, u_corona_extent, u_corona_temp;
// Camera path selector: 0 = legacy per-launch path, 1..8 = orbit, slow-orbit,
// equatorial, polar, plunge, slingshot, drift, sweep. u_fly_t is time in
// cycles, u_fly_var a 0..1 per-cycle variation, u_dmin/u_dmax the distance
// range, u_incl the orbit-plane inclination in radians (<0 = per-type
// default). u_sweep_range / u_sweep_phase (degrees) parameterize the
// inclination sweep (type 8); ignored by every other path.
uniform float u_flyby, u_fly_t, u_fly_var, u_dmin, u_dmax, u_incl, u_sweep_range, u_sweep_phase;
// Per-launch flight-path parameters. Drawn per-launch in C; replace the
// previously-hardcoded curve coefficients so each run traces a distinct
// path shape (not a rescaled version of one).
//   d_base   : base distance (was the 10.5 / 9.8 / 10.8 / 18 literals).
//   d_swing  : amplitude of the cos(phase) radial swing.
//   d_harm_a : secondary dist harmonic amplitude (modes 0, 1, 2).
//   d_harm_f : secondary dist harmonic frequency multiplier.
//   o_rate   : orbital rate multiplier on the phase ramp.
//   o_harm_a : secondary orbital harmonic amplitude (the .28 / .34 / .55).
//   o_harm_f : secondary orbital harmonic frequency multiplier.
//   o_count  : how many orbits before phase wraps; combined with orbit_rate
//              this sets the visible duration of a coherent arc.
//   sign     : +1 prograde, -1 retrograde (flips orbit direction and roll).
//   e_swing  : elevation swing amplitude (the .48..78).
//   e_freq   : elevation swing frequency multiplier on phase.
//   ph_jit   : deterministic per-launch phase offset so launches aren't
//              phase-locked at t=0.
uniform float u_path_d_base, u_path_d_swing, u_path_d_harm_amp, u_path_d_harm_freq;
uniform float u_path_o_rate, u_path_o_harm_amp, u_path_o_harm_freq;
uniform float u_path_o_count, u_path_sign;
uniform float u_path_e_swing, u_path_e_freq, u_path_phase_jitter;
uniform vec2 u_resolution;
// hue, spatial scale, cloud coverage, yaw; tilt and bounded noise offset.
uniform vec4 u_nebula;
uniform vec2 u_nebula_axis;
// Which decorrelation scheme the nebula was given this run (0..2).
uniform float u_nebula_scheme;
// Per-launch disk-axis orientation. xyz is a unit vector along the BH's
// spin axis, drawn uniformly on the sphere (not via naive lat/long, which
// clusters at the poles). w is a half-angle wobble term in [-1,1]: the
// disk normal is the spin axis plus a small in-cone tilt. The disk stays
// near-perpendicular to the spin axis at w=0; |w|=1 lets the disk tilt up
// to ~90° away from the axis. This is what makes edge-on views reachable
// independently of where the camera is.
uniform vec4 u_disk_axis;
// Slow procedural disk precession. The disk normal
// swings around u_disk_precess.xyz at rate u_disk_precess.w rad/s. Typical
// launches run 0.02..0.08 rad/s so a minute of capture shows visible but
// unhurried change. Automatic tilts precess about the spin axis; explicit
// tilts use the per-launch precession axis.
uniform vec4 u_disk_precess;
// Handoff viewing geometry (docs/BLACKHOLE-OPTIONS.md). x = observer
// inclination to the disk plane in degrees (0 face-on, 90 edge-on), y = sky
// position angle in degrees (east from north). The host resolves the automatic
// (-1) values to the camera's own angles for the frame it is drawing, so a
// default launch is exactly the pre-handoff image.
uniform vec2 u_view_geom;
// Disk orientation, resolved by the host:
//   xyz = unit spin axis (auto: the per-launch draw),
//   w   = the angle between the spin axis and the disk normal in radians
//         (auto: the per-launch wobble term, still swinging with precession).
// The disk plane is built from this; jets, the shadow and the lensing stay on
// the spin axis, so a misaligned (Lense-Thirring) disk decouples from them.
uniform vec4 u_spin_axis;
// Per-launch trajectory family: 0 = zoom-whirl (bound), 1 = hyperbolic
// flyby (unbound). Drawn 50/50 so both families actually appear.
uniform float u_camera_family;
// Zoom-whirl ratio of angular to radial frequency per radial cycle.
// Rational q -> exactly periodic closed rosette. Irrational q ->
// precesses and NEVER retraces. Drawn per-launch; defaults to a
// value just above 1 for the flyby family (where it is unused).
uniform float u_orbit_q;
// Orbital eccentricity (zoom-whirl: 0.15..0.7; flyby: > 1).
uniform float u_orbit_e;
// Argument of periapse (radians). The orbit's periapse direction;
// rotates the swept arc around the focus. Drawn [0, 2pi] per launch.
uniform float u_orbit_omega;
uniform float u_max_steps;
// ---- scene state (see src/blackhole_scenes.h; unused uniforms are compiled out)
uniform vec4 u_holes[3];   // xyz position in the orbital plane z = 0, w = r_s (0 = absent)
uniform vec4 u_scn;        // minidisk outer radius (own r_s), circumbinary inner, outer, brightness
uniform vec4 u_gw;         // ripple amplitude, orbital omega0, t_c, phase0
uniform vec4 u_gw2;        // scene time, merge time (<0 none), wave speed, ringdown omega
uniform vec4 u_fx;         // reserved, reserved, minidisk visibility, remnant r_s
uniform vec4 u_tde;        // star position, star radius
uniform vec4 u_tde2;       // time since pericenter, r_p, pericenter angle, orbit sense
#ifdef BH_TIDAL
uniform vec4 u_tidal;      // enabled, debris fraction, stream length, transverse scale
#endif
uniform vec4 u_tde3;       // tidal stretch, flare, disk outer radius, disk brightness
uniform vec4 u_gal;        // winding, counterjet fraction, disk scale length, rotation phase
#if BH_SCENE==0 || BH_SCENE==6 || BH_SCENE==4 || BH_MULTI
uniform vec4 u_fold;       // folded disk: strength, pericenter radius, flow phase, seed
float foldStrength(){
#ifdef BH_NO_DISK_FOLDS
 return 0.;
#else
 return u_fold.x;
#endif
}
#endif
uniform vec4 u_gal2;       // elevation roll, dust or jet PA, bulge sigma, thickness roll
uniform vec2 u_closing;    // zoom: height it ends at (radians, 0 = automatic), 0 wide view .. 1 nucleus
uniform vec4 u_zoom;       // camera distance (0 = path), star scale, nebula scale, galaxy brightness
#define PI 3.14159265358979323846
// The quasar and the nucleus of the galaxy zoom draw the same inflow and jets.
#define BH_FEEDING (BH_SCENE==6||BH_SCENE==4)
float g_dout=12.;          // outer disk radius used by disk_color (per disk in the scenes)
float g_cov=0.;
#if BH_SCENE==2
bool g_cavityTrace=false;
bool remnantDisk(){
 return !g_cavityTrace&&u_flow<.5&&u_gw2.y>0.&&u_gw2.x>=u_gw2.y+.8;
}
#endif
// Each disk uses its own R_s. The display clock and the physical exposure
// are separate so slowing the animation never resolves fast stellar orbits.
uniform vec4 u_disk_model[3]; // ISCO, spin magnitude, clock, temperature multiplier
uniform vec4 u_disk_exposure; // 22 ms / (2 pi t_g) per slot, relative supply
uniform vec4 u_mini_light[3]; // each hole's own disk: tint times light per area, and
                              // in w its size against u_scn.x; w = 0 when unset
float miniSize(int i){return u_mini_light[i].w>0.?u_mini_light[i].w:1.;}
vec4 g_model=vec4(0.,0.,1.,1.);
float g_turns=0.,g_supply=1.,g_smear=0.,g_beam=1.,g_shift=1.;
float diskInner(){return g_model.x>0.?g_model.x:u_isco;}
void selectDisk(int i){
 g_model=u_disk_model[i];
 g_turns=u_disk_exposure[i];
 g_supply=u_disk_exposure.w;
 // A neutral model also lets standalone probes shade an unscaled disk.
 if(g_model.x<=0.){g_model=vec4(u_isco,u_spin,1.,1.);g_supply=1.;}
}
float signedSpin(){return u_rotation<0.?-g_model.y:g_model.y;}
float orbitDenom(float r){
 float R=2.*max(r,diskInner());
 return max(R*sqrt(R)+signedSpin(),1.);
}
float diskAverage(float r){
 return smoothstep(.32,1.6,g_turns/orbitDenom(r));
}
// Locally measured equatorial circular speed relative to a zero-angular-
// momentum observer. The exact Kerr ray shift still takes precedence.
float orbitBeta(float r){
 float R=2.*max(r,diskInner()),a=signedSpin();
 float delta=max(R*R-2.*R+a*a,.001);
 return clamp((R*R-2.*a*sqrt(R)+a*a)/(sqrt(delta)*orbitDenom(r)),0.,.68);
}
float g_soft=1.;           // softness of the disk's outer edge (TDE: diffuse)
vec3 g_cam=vec3(0.);       // camera position (scene helpers)
float g_fw=.002;
float g_dz=1.;             // |z| of the ray direction at the current plane crossing           // angular size of a pixel (radians), for scene anti-aliasing            // set by shadePlane when a crossing lands on some disk
// Keep seeded spatial offsets small before adding fractional coordinates.
// A uint32-sized float seed times .01 erases sub-cell detail (ulp up to 4).
float noiseSeed(){return mod(u_seed,8191.);}
// Fine spiral streaks in the manner of the quasar disk, for one hole's own
// disk: taken across the disk's width instead of in r_s so a disk of any size
// carries them, turning rigidly so they never wind into rings. Sums of sines,
// not lattice noise: nothing to show cell edges at any magnification. px is a
// screen pixel in the units of width; streaks finer than a few pixels are left
// out, or they would break up into grain.
float quasarStreaks(vec2 dir,float r,float u,float width,float px,float t){
 float ph=atan(dir.y,dir.x)+3.2*log(max(r,.4))-t+noiseSeed()*.01;
 float k=min(34.,.45*width/max(px,1e-4));
 float q=u*k;
 float a=sin(q+1.7*sin(ph*2.+q*.13)+1.3*sin(q*.37+ph));
 float b=sin(q*2.31+2.*sin(ph*3.-q*.11)+4.)*smoothstep(10.,20.,k);
 float c=sin(q*.53+2.2*sin(ph+q*.07)+1.);
 float n=.5+.2*a+.14*b+.2*c*(.6+.4*sin(ph*4.+q*.29));
 return .18+2.1*smoothstep(.2,.85,n);
}
// White-hot inside, then the hole's own color outward. tint.w=0 keeps the
// disk's own color.
vec3 miniShade(vec3 c,vec4 tint,float u){
 if(tint.w<=0.||tint.x+tint.y+tint.z<=0.)return c;
 float l=dot(c,vec3(.2126,.7152,.0722));
 float gain=dot(tint.rgb,vec3(.2126,.7152,.0722));
 return l*mix(vec3(1.25*gain),tint.rgb,smoothstep(0.,.5,u));
}
float hash21(vec2 p){p=fract(p*vec2(123.34,345.45));p+=dot(p,p+34.345+noiseSeed()*.00001);return fract(p.x*p.y);}
// ---- Shared disk-structure model (2026-12-20) ----
// One density/emission structure used by every disk path: orbiting clumps,
// spiral streams, radial streaks, inner turbulence and sparse debris beyond
// the disk edge. Physics (lensing, Doppler beaming, gravitational redshift,
// temperature profile, palettes) is untouched; only the density changes.
// Full tier (rich/standard): all terms. Lite tier: clumps, spiral streams and
// debris only - cheaper, never a flat smooth torus. Per-hole seed so the
// disks of a binary, merger or three-body scene never look cloned.
float g_foldSeed=0.;      // per-disk seed offset set by the scene helpers
// The theta parameter is the disk-local azimuthal angle atan(pL.y,pL.x)
// computed by disk_color() right after toDiskLocal(p,diskN).
// Reduce u_seed with mod FIRST (it can be a uint32-sized float whose ULP
// is up to 4); adding g_foldSeed before reducing would let large seeds
// round the offset away and collide distinct disks onto one seed.
float diskSeed(){return mod(noiseSeed()+g_foldSeed,8191.);}
float diskStructClumps(float r,float theta,float seed,float orbit_rate,float flowTime){
 // Zero-centred (no +1 DC bias); every term rides the disk's own angular
 // rate so a static disk carries static structure and a reversed disk
 // shears the other way.
 float ang=orbit_rate*flowTime*.25;
 return .32*(sin(3.*(theta-ang)+seed*.011)+.5*sin(5.*(theta-2.*ang)-seed*.017));
}
float diskStructStreams(float r,float theta,float seed,float orbit_rate,float flowTime){
 float ang=orbit_rate*flowTime*.15;
 return .22*sin(4.*(theta-ang)+1.8*log(max(r,.5))+seed*.013);
}
// End shared voxel disk density.
// Radial streaks: fine radial filaments whose phase advances with radius
// (sin(11*theta+r*6)), not concentric rings; slow outward drift.
float diskStructStreaks(float r,float theta,float seed,float orbit_rate,float flowTime){
 float ang=orbit_rate*flowTime*.09;
 return .16*sin(11.*theta+6.*r+seed*.021+ang);
}
// Inner turbulence, strongest near the inner edge (radial envelope),
// sheared in azimuth (theta-ang), drifting with orbit_rate: a static disk
// (orbit_rate=0) carries a static pattern.
float diskStructTurbulence(float r,float theta,float seed,float disk_outer,float orbit_rate,float flowTime){
 float ang=orbit_rate*flowTime*.21;
 float innerBand=max(.35*disk_outer,1.);
 float env=exp(-(r-1.)/innerBand);
 return .13*env*sin(7.*(theta-ang)-seed*.019+4.*r);
}
// Sparse debris speckle beyond the disk edge: hash cells derived from
// integer wrapped azimuthal bins, so the lattice closes on itself across
// theta = +-PI (a raw floor(theta*17.) hash split one cell at the branch
// cut and drew a hard radial seam). The slow drift rides orbit_rate so a
// static disk carries static debris.
float diskStructDebris(float r,float theta,float disk_outer,float seed,float ang){
 float m=smoothstep(disk_outer-g_soft,disk_outer,r)*
         (1.-smoothstep(disk_outer+.5*g_soft,disk_outer+g_soft,r));
 // Center a cell on the branch cut at zero drift. Its edges move with ang.
 float turn=(theta-ang+PI)*(17./(2.*PI))+.5;
 float bin=mod(floor(turn),17.);
 float speck=hash21(vec2(bin,floor(r*13.)+seed*.011));
 return m*.07*smoothstep(.78,1.,speck);
}
// Returns the in-disk density multiplier (x, mean 1.0) and the debris
// sparse, nonnegative debris density (y). The sheet and debris taper
// independently because the debris extends beyond the disk edge.
vec2 diskStructureFull(float r,float theta,float seed,float disk_outer,float orbit_rate,float flowTime){
 float s=1.+diskStructClumps(r,theta,seed,orbit_rate,flowTime)+diskStructStreams(r,theta,seed,orbit_rate,flowTime)
        +diskStructStreaks(r,theta,seed,orbit_rate,flowTime)+diskStructTurbulence(r,theta,seed,disk_outer,orbit_rate,flowTime);
 return vec2(clamp(s,.35,1.9),diskStructDebris(r,theta,disk_outer,seed,orbit_rate*flowTime*.15));
}
vec2 diskStructureLite(float r,float theta,float seed,float disk_outer,float orbit_rate,float flowTime){
 float s=1.+1.25*diskStructClumps(r,theta,seed,orbit_rate,flowTime)+1.2*diskStructStreams(r,theta,seed,orbit_rate,flowTime);
 return vec2(clamp(s,.45,1.8),diskStructDebris(r,theta,disk_outer,seed,orbit_rate*flowTime*.15));
}
vec2 diskStructLayered(float r,float theta,float seed,float disk_outer,float orbit_rate,float flowTime){
#if BH_LITE
 return diskStructureLite(r,theta,seed,disk_outer,orbit_rate,flowTime);
#else
 return diskStructureFull(r,theta,seed,disk_outer,orbit_rate,flowTime);
#endif
}
// BAKED NOISE (2026-10-29). The value-noise fbm used to be evaluated per
// pixel from hash21 above: sixteen hash evaluations per fbm call, and the
// disk's turbulence path calls fbm nine times per sample. The four octaves
// are now baked once on the CPU (src/bh_noise_bake.h) into a tileable RGBA8
// texture, and the shader reads them with one fetch instead.
//
// Channels: R = the base value-noise octave, G = the four-octave fbm sum,
// B = the base octave at twice the frequency, A = the base octave at four
// times the frequency.
//
// u_noise_on is 0 when the host could not bake the texture (or the user
// turned the baked path off), and the procedural path below is used
// unchanged. The two paths are numerically different but statistically
// equivalent, so the fallback renders the same look, just slower.
//
// NOTE: only the 2D PLANE noise is baked. The direction-space noise
// (skyNoise, below) stays procedural on purpose: it is sampled over the
// whole sphere, and a 2D texture would put a longitude seam and a pole
// singularity back into the sky, exactly what that function's comment
// warns about.
uniform sampler2D u_noise_tex;
#ifdef BH_ZOOM_BAKED_NOISE
const float u_noise_on=1.;
#else
uniform float u_noise_on; /* u_noise_size removed: declared here but never read (baked map is UV-addressed in texture space) */
#endif
// The tile spans `cells` base lattice cells; the baked field's period is
// that many cells, so a UV coordinate of p means p/cells tiles.
#define BH_NOISE_CELLS 64.0
// Five-fetch tent -> the baked fbm sum. p is in BASE LATTICE CELLS (the unit
// the procedural noise() took); the bake's octave 0 has exactly that period.
// The wrap-around tent (centre + the four axis neighbours at one texel)
// smooths the bake's 8-bit dither/quantisation residual; without it the
// baked path shows radial luma steps the seam gate (pass3) rejects, while
// the unquantised procedural path passes. The bake tile repeats, so the
// taps wrap seamlessly wherever the sampler is set to GL_REPEAT.
vec4 bakedFetch(vec2 uv){
 vec2 e=1./vec2(textureSize(u_noise_tex,0));
 vec4 t=texture(u_noise_tex,uv)*.2;
 t+=(texture(u_noise_tex,uv+vec2(e.x,0.))+texture(u_noise_tex,uv-vec2(e.x,0.)))*.2;
 t+=(texture(u_noise_tex,uv+vec2(0.,e.y))+texture(u_noise_tex,uv-vec2(0.,e.y)))*.2;
 return t;
}
float bakedFbm(vec2 p){
 vec2 uv=p/BH_NOISE_CELLS+0.5;                       // the tile is one unit across
 return bakedFetch(uv).g;
}
// One bakedFetch -> a single value-noise octave at the given frequency
// multiple (1, 2 or 4). The higher multiples come from the baked B and A
// channels.
float bakedNoise(vec2 p,float freq){
 vec2 uv=p/BH_NOISE_CELLS+0.5;
 vec4 t=bakedFetch(uv);
 if(freq>3.)return t.a;
 if(freq>1.5)return t.b;
 return t.r;
}
float noise(vec2 p){
 if(u_noise_on>0.5)return bakedNoise(p,1.);
 vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);return mix(mix(hash21(i),hash21(i+vec2(1,0)),f.x),mix(hash21(i+vec2(0,1)),hash21(i+1.),f.x),f.y);}
float fbm(vec2 p){
 if(u_noise_on>0.5)return bakedFbm(p);
 float v=0.,a=.5;for(int i=0;i<4;i++){v+=a*noise(p);p=p*2.03+vec2(17.13,-11.7);a*=.5;}return v;}

vec3 hsl2rgb(vec3 c){vec3 rgb=clamp(abs(mod(c.x*6.+vec3(0.,4.,2.),6.)-3.)-1.,0.,1.);return c.z+c.y*(rgb-.5)*(1.-abs(2.*c.z-1.));}
// Each palette is a list of (hue_offset, sat, lum) stops. u_palette selects
// the family; the active hue rotates with u_time via u_palette_phase + rate.
struct Stop{float h,s,l;};
// Hue interpolation along the SHORT arc so wrapping never produces a jump.
float hueLerp(float a,float b,float k){float d=b-a;d-=floor(d+.5);return a+d*k;}
Stop stopAHue(Stop a,Stop b,float k){return Stop(hueLerp(a.h,b.h,k),a.s+(b.s-a.s)*k,a.l+(b.l-a.l)*k);}

// Five named palettes + a sixth "psychedelic" used when u_palette>=5.
// Each is a 4-stop ramp. Stops chosen to span temperature hot->cool with
// at least two clearly different hues so a single disk carries several
// colours at once. Saturation is high but not maxed out so the disk does
// not crush to neon; one named palette (3, ultraviolet) is intentionally
// restrained for the "classical" look.
void paletteStops(float idx,out Stop s0,out Stop s1,out Stop s2,out Stop s3){
 if(idx<.5){                              // solar gold (warm, restrained)
  s0=Stop(.085,.85,.10); s1=Stop(.085,.90,.42);
  s2=Stop(.07,.95,.72);  s3=Stop(.04,.75,.98);
 }else if(idx<1.5){                       // blue-hot
  s0=Stop(.62,.80,.08);  s1=Stop(.55,.95,.34);
  s2=Stop(.48,.85,.66);  s3=Stop(.52,.60,.98);
 }else if(idx<2.5){                       // ember (deep red->orange->yellow)
  s0=Stop(.97,.95,.06);  s1=Stop(.05,.98,.32);
  s2=Stop(.10,.95,.62);  s3=Stop(.13,.80,.97);
 }else if(idx<3.5){                       // ultraviolet (classical, restrained)
  s0=Stop(.72,.90,.06);  s1=Stop(.78,.80,.30);
  s2=Stop(.82,.70,.58);  s3=Stop(.86,.55,.96);
 }else if(idx<4.5){                       // exotic mint -> magenta split
  s0=Stop(.42,.65,.10);  s1=Stop(.50,.95,.36);
  s2=Stop(.86,.85,.62);  s3=Stop(.92,.90,.96);
 }else{                                   // psychedelic: 4 widely-separated hues
  s0=Stop(.00,.90,.10);  s1=Stop(.18,.95,.40);
  s2=Stop(.55,.95,.66);  s3=Stop(.82,.90,.98);
 }
}
vec3 palette(float t){
 // Active hue offset: drifts continuously over time, randomised per-launch.
 float active_h=u_palette_phase+u_time*u_palette_rate;
 Stop s0,s1,s2,s3;paletteStops(u_palette,s0,s1,s2,s3);
 // Map the 4 stops into a hue-rotated frame so each stop's hue advances by
 // active_h (mod 1). Keeps relative relationships, adds global drift.
 s0.h=fract(s0.h+active_h); s1.h=fract(s1.h+active_h);
 s2.h=fract(s2.h+active_h); s3.h=fract(s3.h+active_h);
 // 4-stop ramp interpolated with hue-space lerp (no grey midpoint).
 // Branches on t so each segment interpolates only between adjacent stops.
 Stop r;
 if(t<.33)r=stopAHue(s0,s1,t/.33);
 else if(t<.66)r=stopAHue(s1,s2,(t-.33)/.33);
 else if(t<.90)r=stopAHue(s2,s3,(t-.66)/.24);
 else r=s3;
 return hsl2rgb(vec3(r.h,r.s,r.l));
}

// Direction-space noise has no longitude seam or pole singularity.
float flightStreak(float speed){return .035*clamp(speed,0.,2.);}
float skyHash(vec3 p){p=fract(p*.1031);p+=dot(p,p.yzx+33.33);return fract((p.x+p.y)*p.z);}
float skyNoise(vec3 p){
 vec3 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(mix(skyHash(i),skyHash(i+vec3(1,0,0)),f.x),
                mix(skyHash(i+vec3(0,1,0)),skyHash(i+vec3(1,1,0)),f.x),f.y),
            mix(mix(skyHash(i+vec3(0,0,1)),skyHash(i+vec3(1,0,1)),f.x),
                mix(skyHash(i+vec3(0,1,1)),skyHash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
// Linear radiance scaled by four in RGBA8; alpha is linear transmission.
// No procedural cloud work survives in the per-frame sky path.
uniform samplerCube u_sky_tex;
uniform float u_sky_ready;
uniform float u_lens_boost;
uniform float u_ejecta, u_ejecta_rate, u_ejecta_burst;
uniform float u_wind; /* wind of a quasar without jets */
uniform sampler2D u_galaxy_tex, u_galaxy_near_tex;
uniform sampler2D u_galaxy_stars_tex;
uniform float u_galaxy_kind, u_galaxy_nucleus;
uniform float u_gal_eye; // true-size dive: the galaxy's own camera distance over the hole's; 1 or <= 0: no scaling
uniform vec2 u_gal_off; // from the screen center to the galaxy center: right, up
// Artistic gain on the escaped background only. Identity returns the original
// vector without normalization, preserving the exact GR result at gain <= 1.
vec3 boostSky(vec3 original,vec3 escaped){
 if(u_lens_boost<=1.)return escaped;
 vec3 axis=cross(original,escaped);float sine=length(axis);
 if(sine<1e-6)return escaped;
 axis/=sine;float a=atan(sine,dot(original,escaped))*(u_lens_boost-1.);
 return escaped*cos(a)+cross(axis,escaped)*sin(a)+axis*dot(axis,escaped)*(1.-cos(a));
}
vec4 skySample(vec3 d){
 if(u_sky_ready<.5)return vec4(0.,0.,0.,1.);
 vec4 sky=texture(u_sky_tex,d);sky.rgb*=.25;return sky;
}
// B-V proxy ramp: blue O/B, neutral A/F, warm G/K, red M. Linear RGB.
vec3 spectralStar(float bv){
 return bv<.45?mix(vec3(.45,.62,1.),vec3(1.),clamp((bv+.4)/.85,0.,1.)):
 mix(vec3(1.),vec3(1.,.32,.10),clamp((bv-.45)/1.55,0.,1.));
}
// Star placement hashes. hash21 (fract(p*const) then a dot-product fold) leaves lattice correlations between the
// independent jitter lookups, which showed up as rows/columns of identical dots ("old Atari" look, maintainer 2026-11-08).
float sh1(vec2 p){vec3 q=fract(vec3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return fract((q.x+q.y)*q.z);}
vec2 sh2(vec2 p){vec3 q=fract(vec3(p.xyx)*vec3(.1031,.1030,.0973));q+=dot(q,q.yzx+33.33);return fract((q.xx+q.yz)*q.zy);}
// One star layer on an equal-angle cube-map grid of K x K cells per face. dens = probability a cell holds a star;
// magnitudes follow a steep power law (many faint, few bright); radius grows with brightness; colour comes from a
// B-V proxy, with faint stars pulled toward white. Returns linear RGB and, in spike, a 0..1 diffraction-cross weight.
vec3 starLayer(vec2 fuv,float fid,float K,float dens,float seedOff,float rMin,float rMax,float amp,float arcStretch,vec2 screenT,out float spike){
 vec2 g=(fuv*.5+.5)*K;
 vec2 cell=floor(g),f=fract(g);
 vec2 hc=cell+vec2(fid*37.1,fid*91.7)+seedOff+mod(u_seed,8191.);
 spike=0.;
 if(sh1(hc)>dens)return vec3(0.);
 float u=sh1(hc+17.3);
 float mag=u*u*u;                                   // P(mag>.5) = 12.5 percent
 vec2 sp=sh2(hc+3.1)*.7+.15;
 vec2 delta=f-sp;
 vec2 tangent=vec2(1.,0.);
 if(arcStretch>0.)tangent=normalize(dFdx(g)*screenT.x+dFdy(g)*screenT.y+vec2(1e-5));
 float along=dot(delta,tangent),across=dot(delta,vec2(-tangent.y,tangent.x));
 float dist=length(vec2(along/(1.+arcStretch),across));
 float rad=mix(rMin,rMax,sqrt(mag));
#if BH_SCENE==4
 // Outside the point footprint both the star and its spike product are zero.
 if(dist>=rad)return vec3(0.);
#endif
 float s=1.-smoothstep(0.,rad,dist);
 vec3 c=spectralStar(2.4*sh1(hc+7.)-.4);
 c=mix(vec3(1.),c,.45+.55*mag);
 float tw=.94+.06*sin(u_time*.35+u*40.);
 // a few of the brightest stars get a faint 4-point diffraction cross in the lens-stretched tangent frame
 if(mag>.72){
  float a=abs(along),b=abs(across);
  spike=(exp(-b*46.)*exp(-a*9.)+exp(-a*46.)*exp(-b*9.))*smoothstep(.72,1.,mag);
 }
 return c*s*s*tw*amp*(.10+1.9*mag);
}
#if BH_SCENE==2
// Sine of the latitude the camera looks along, so the sky band below always
// passes behind the pair.
float g_skyBandZ=0.;
#endif
uniform vec3 u_sky_tint; // the object's own sky color; all zero: untinted
vec3 stars(vec3 d,float fw,float arcStretch,vec2 screenT){
 if(u_stars<.5||u_star_density<=0.)return vec3(0.);
 // Star field hashed in DIRECTION space (equal-angle cube map), not a lat/long grid (poles packed cells into
 // searchlight patches). Three layers: fine faint dust, a main field, and sparse bright stars; stars are denser
 // along a per-launch galactic band so the sky has structure instead of an even sprinkle.
 vec3 ad=abs(d);
 float m=max(max(ad.x,max(ad.y,ad.z)),1e-6);
 vec2 fuv;float fid;
 if(ad.x>=ad.y&&ad.x>=ad.z){fuv=d.yz/m;fid=d.x>0.?0.:1.;}
 else if(ad.y>=ad.z){fuv=d.xz/m;fid=d.y>0.?2.:3.;}
 else{fuv=d.xy/m;fid=d.z>0.?4.:5.;}
 fuv=atan(fuv)*(4./PI);                       // equal-angle, [-1,1]
 vec3 bn=normalize(vec3(sh1(vec2(mod(u_seed,8191.),1.))-.5,sh1(vec2(mod(u_seed,8191.),2.))-.5,sh1(vec2(mod(u_seed,8191.),3.))-.5)+vec3(1e-4));
 float off=dot(d,bn)/.24,band=exp(-off*off);   // no pow(): its base may not be negative       // 1 on the band's great circle, ~0 away from it
 float dens=u_star_density*(.55+2.4*band);
 float sp1,sp2,sp3;
 float cloud=0.;
#if BH_SCENE==2
 // A vacuum merger emits no light: the holes show only against what is behind
 // them, so give them a distant galaxy to bend.
 if(u_disk_emission<=0.){
  float lon=atan(d.y,d.x);
  float lat=asin(clamp(d.z,-1.,1.))-asin(g_skyBandZ)-.05*sin(3.*lon); // radians off its mid line
  // Structure from coordinates on the sphere itself, so there is no seam.
  float n=fbm(d.xy*17.+vec2(3.1,lat*19.)),m=fbm(d.yx*47.-vec2(lat*33.,7.7));
  float lanes=(1.-.85*exp(-pow((lat+.09*(n-.5))/.028,2.)))*(1.-.6*smoothstep(.5,.72,m)*exp(-lat*lat/.012));
  float spread=exp(-lat*lat/.04);
  cloud=spread*lanes*(.18+1.9*smoothstep(.28,.72,n))*(.45+1.1*m);
  dens*=1.+7.*spread*lanes;
 }
#endif
 vec3 col=starLayer(fuv,fid,420.,.018*dens,501.,.07,.11,1.15,arcStretch,screenT,sp1);   // dust
 vec3 tint=u_sky_tint.r+u_sky_tint.g+u_sky_tint.b>0.?u_sky_tint:vec3(1.);
 col+=cloud*vec3(.085,.074,.072)*tint*tint; // the distant galaxy shows the tint most
 col+=starLayer(fuv,fid,208.,.013*dens,0.,.09,.17,3.0,arcStretch,screenT,sp2);          // main field
 if(u_bright_stars>0.)
  col+=u_bright_stars*starLayer(fuv,fid,48.,.12*min(u_star_density,1.5),311.,.030,.052,3.2,arcStretch,screenT,sp3)*(1.+2.2*sp3);
 return col*(u_sky_tint.r+u_sky_tint.g+u_sky_tint.b>0.?u_sky_tint:vec3(1.));
}
// ---- Disk axis tilt ----
// Build the world-space disk normal at the current time. Two contributions:
//   1. Per-launch spin axis drawn uniformly on the sphere (u_disk_axis.xyz).
//      w is a half-angle wobble term in [-1,1] which tilts the disk up to
//      ~90° away from the axis at |w|=1.
//   2. Slow precession about u_disk_precess.xyz at rate u_disk_precess.w.
// Both motions are physically motivated: a BH's spin axis is fixed on a
// human time scale; the DISK misaligns with the spin axis and precesses
// in the procedural precession model. Keeping the precession slow means a
// viewer notices it over a minute, not as a tumble.
vec3 diskNormalAtTime(float t){
 // The resolved spin axis (u_spin_axis.xyz) and the resolved tilt between the
 // disk normal and that axis (u_spin_axis.w). With the automatic values these
 // use a small seeded tilt; explicit options can set a larger tilt.
 vec3 spin=u_spin_axis.xyz;
 vec3 ref=abs(spin.z)>.97?vec3(1.,0.,0.):vec3(0.,0.,1.);
 vec3 perp=cross(spin,ref);
 float pl=length(perp);
 vec3 perpN=pl>1e-4?perp/pl:vec3(1.,0.,0.);
 // Tilt away from the axis. A pinned spin axis (from --disk-tilt or the
 // spin-axis options) fixes the azimuth of the tilt in the plane of the sky:
 // the tilted normal leans toward north (up), which is how a position angle
 // is drawn on the sky. With the automatic axis the reference is a fixed
 // world +Z, as before, so the draw reproduces the original frame.
 float tilt=u_spin_axis.w;
 vec3 lean=perpN;
 if(u_view_geom.y>=0.){
  vec3 axisN=spin/max(length(spin),1e-5);            // exact as drawn, never 0
  vec3 north=vec3(0.,0.,1.)-axisN*dot(axisN,vec3(0.,0.,1.));
  float nl=length(north);
  if(nl>1e-4)lean=north/nl;
 }
 float cw=cos(tilt),sw=sin(tilt);
 vec3 tilted=cw*spin+sw*lean;
 // Precession: swing tilted about u_disk_precess.xyz. Rodrigues rotation.
 vec3 pAxis=u_disk_precess.xyz;
 float pa=length(pAxis);
 // If pAxis is degenerate (essentially zero), skip the precession and
 // return the tilted vector. The probability of this from a uniform draw
 // is exactly zero; the guard is here for safety only.
 if(pa<1e-4)return normalize(tilted+vec3(0.,0.,1e-4));
 vec3 pN=pAxis/pa;
 float ang=t*u_disk_precess.w;
 float c=cos(ang),sang=sin(ang);
 float dotN=dot(pN,tilted);
 vec3 swung=tilted*c+cross(pN,tilted)*sang+pN*(dotN*(1.-c));
 return normalize(swung);
}
// ---- Observing geometry: inclination and position angle ------------------
// The remaining two handoff controls describe where the OBSERVER stands, so
// they are applied to the view, never to the disk: the disk, its spin axis and
// its lensed images stay fixed in the world and the observer moves around
// them. That is what makes the options mean what they say:
//   * inclination: 0 looks down the disk normal (a round ring), 90 looks
//     along the disk plane (a thin line), and in between the lensed far side
//     of the disk arches over the shadow - the same ray path produces the
//     far-side image, so it follows automatically;
//   * position angle: turns the whole image about the shadow in the sky;
//   * the disk plane stays independent of the spin axis (disk tilt), while
//     the jets, the shadow and the photon ring ride the spin axis.
// The hole is at the origin and both angles only move the eye on a sphere
// about it, so the composition never changes - the image turns underneath.
//
// The observer basis is built directly from the two angles (rather than by
// composing two rotations), which keeps it well conditioned at every angle
// including the exact pole and the exact edge-on view:
//   lineOfSight = (cos(el) cos(pa), cos(el) sin(pa), sin(el)),  el = 90 - inc
//   right = normalize(los x +Z)        (horizontal in the sky)
//   up    = right x los
// A ray cast in this basis reaches the world point right*ndc.x + up*ndc.y
// + los (the eye is toward the camera), so world vectors are recovered with
// the matrix whose ROWS are right, up, -los - that is the world -> observer
// map (eye space: +X right, +Y up, +Z toward the eye).
struct ViewXform { vec3 right, up, los; vec3 cam; };
float wrapDeg(float d){return fract(d/360.)*360.;}   // continuous, bounded
ViewXform viewXform(vec3 camWorld){
 float inc=radians(wrapDeg(u_view_geom.x));            // from the disk plane
 float pa =radians(wrapDeg(u_view_geom.y));            // east of north
 float el=1.5707963-inc;                               // elevation above it
 vec3 los=vec3(cos(el)*cos(pa),cos(el)*sin(pa),sin(el));
 // Nail the two degenerate cases: exactly face-on (los = +-Z) needs a stable
 // "right", and exactly edge-on leaves the projection of the disk a segment.
 if(abs(los.z)>0.99999){
  los=normalize(vec3(sign(los.z)*cos(el),0.,sin(el)));
 }
 vec3 right=cross(los,vec3(0.,0.,1.));
 if(length(right)<1e-6)right=vec3(cos(pa),sin(pa),0.);   // face-on: keep the PA
 right=normalize(right);
 vec3 up=cross(right,los);
 ViewXform v;
 v.right=right;v.up=up;v.los=los;
 // The eye keeps the path's distance and sits along the new line of sight. The
 // rays are built in this basis, so only the eye's distance matters for the
 // projection; the hole stays at the origin.
 v.cam=los*max(length(camWorld),1e-4);
 return v;
}
// An eye-basis direction (right, up, toward the eye) back in the world. This
// is the only eye->world map the frame needs: the view ray is built in the
// eye basis and everything downstream stays in world space.
vec3 toWorld(ViewXform v,vec3 e){return v.right*e.x+v.up*e.y-v.los*e.z;}
#ifdef BH_TOUCH_VIEW
// The viewer's own turn on a touch screen, like a turntable: yaw about the
// world's vertical (+Z) and pitch about the picture's horizontal, in radians,
// both through the subject, so the horizon stays level. Then a zoom. It is
// a rigid turn after the path, the aim and the flight attitude are settled, so
// none of them can pull the view back. (0,0,1) leaves the picture as it was,
// but on a screen held upright the scene is drawn smaller to fit its width.
// u_touch: the turn (yaw, pitch, zoom, roll), a piloted eye (place, weight)
// and where it looks, and a pan of the gaze. See src/bh_touch.h.
uniform vec4 u_touch[4];
float touchZoom(){return u_touch[0].z*min(1.,u_resolution.x/u_resolution.y);}
vec3 touchTurn(vec3 v,vec3 axis){
 float c=cos(u_touch[0].y),s=sin(u_touch[0].y);
 v=v*c+cross(axis,v)*s+axis*dot(axis,v)*(1.-c);
 c=cos(u_touch[0].x);s=sin(u_touch[0].x);
 return vec3(c*v.x-s*v.y,s*v.x+c*v.y,v.z);
}
void touchView(vec3 focus,inout vec3 cam,inout ViewXform vx,inout vec3 beta){
 vec3 axis=vx.right;
 cam=focus+touchTurn(cam-focus,axis);
 vx.right=touchTurn(vx.right,axis);vx.up=touchTurn(vx.up,axis);vx.los=touchTurn(vx.los,axis);
 beta=touchTurn(beta,axis);
 float w=u_touch[1].w;
 if(w>0.){
  // Between the two eyes go round the hole and not through it.
  vec3 own=cam-focus,to=u_touch[1].xyz-focus;
  float r0=max(length(own),1e-4),r1=max(length(to),1e-4);
  cam=focus+normalize(mix(own/r0,to/r1,w)+vec3(0.,0.,1e-5))*mix(r0,r1,w);
  vx.los=normalize(mix(vx.los,-u_touch[2].xyz,w));
  vec3 side=cross(vx.los,vec3(0.,0.,1.));
  if(dot(side,side)<1e-8)side=vx.right;
  side=normalize(mix(vx.right,normalize(side),w));
  vx.right=normalize(side-vx.los*dot(side,vx.los));
  vx.up=cross(vx.right,vx.los);
  beta*=1.-w;
 }
 float c=cos(u_touch[0].w),s=sin(u_touch[0].w);
 vec3 right=vx.right,up=vx.up;
 vx.right=c*right+s*up;vx.up=c*up-s*right;
#if BH_SCENE==2
 // The sky band passes behind the pair from wherever the viewer turns to.
 if(u_touch[0].x!=0.||u_touch[0].y!=0.||w>0.)g_skyBandZ=-vx.los.z;
#endif
 // The pan turns the gaze, so what it looked at moves that far on the screen.
 vec2 pan=u_touch[3].xy/(u_radius*touchZoom());
 vx.los=normalize(vx.los+vx.right*pan.x);
 vx.right=normalize(vx.right-vx.los*dot(vx.right,vx.los));
 vx.los=normalize(vx.los+vx.up*pan.y);
 vx.up=cross(vx.right,vx.los);
}
#endif
// Rotate a world-space point into the frame where the disk sits in the XY
// plane (normal +Z). Equivalent to applying the inverse of the rotation
// that maps +Z to diskNormal. Implemented as Rodrigues' rotation about the
// axis (diskNormal x +Z).
vec3 toDiskLocal(vec3 p,vec3 n){
 vec3 cz=cross(n,vec3(0.,0.,1.));
 if(length(cz)<1e-5)return n.z<0.?vec3(p.x,-p.y,-p.z):p; // antipode: half-turn about X
 vec3 axis=normalize(cz);
 float ang=acos(clamp(n.z,-1.,1.));    // angle from world +Z
 float c=cos(ang),s=sin(ang);
 return p*c + cross(axis,p)*s + axis*dot(axis,p)*(1.-c);
}

float g_hit=0.;   // index of the disk crossing being shaded (0 = primary image)
vec3 srgbLin(vec3 c){return pow(c,vec3(2.2));}
// Piecewise-linear color ramp with 5 stops (already linear light), x in 0..1.
vec3 ramp5(float x,vec3 c0,vec3 c1,vec3 c2,vec3 c3,vec3 c4){
 float t=clamp(x,0.,1.)*4.;
 if(t<1.)return mix(c0,c1,t);
 if(t<2.)return mix(c1,c2,t-1.);
 if(t<3.)return mix(c2,c3,t-2.);
 return mix(c3,c4,t-3.);
}
// Saturation about luma. The analytic blackbody fit is pale in sRGB and the
// tonemap pulls it further toward white, so the physical modes boost it.
vec3 satBoost(vec3 c,float k){float l=dot(c,vec3(.299,.587,.114));return max(mix(vec3(l),c,k),vec3(0.));}
// Disk color and brightness factor for one palette. Everything the palette
// contributes lives here so two palettes can be cross-faded.
// OKLab (Ottosson 2020) for palette cross-fades: a straight mix in linear RGB
// between, e.g., magenta and cyan passes through grey; OKLab keeps lightness
// and chroma along the way.
vec3 lin2oklab(vec3 c){
 vec3 l=vec3(.4122214708*c.r+.5363325363*c.g+.0514459929*c.b,.2119034982*c.r+.6806995451*c.g+.1073969566*c.b,.0883024619*c.r+.2817188376*c.g+.6299787005*c.b);
 l=pow(max(l,vec3(0.)),vec3(1./3.));
 return vec3(.2104542553*l.x+.7936177850*l.y-.0040720468*l.z,1.9779984951*l.x-2.4285922050*l.y+.4505937099*l.z,.0259040371*l.x+.7827717662*l.y-.8086757660*l.z);
}
vec3 oklab2lin(vec3 c){
 vec3 l=vec3(c.x+.3963377774*c.y+.2158037573*c.z,c.x-.1055613458*c.y-.0638541728*c.z,c.x-.0894841775*c.y-1.2914855480*c.z);
 l=l*l*l;
 return vec3(4.0767416621*l.x-3.3077115913*l.y+.2309699292*l.z,-1.2684380046*l.x+2.6097574011*l.y-.3413193965*l.z,-.0041960863*l.x-.7034186147*l.y+1.7076147010*l.z);
}
vec3 mixOk(vec3 a,vec3 b,float k){
 // OKLab is defined on display-range values; normalize by the larger
 // component first so over-range emission does not skew the blend.
 float m=max(max(max(a.r,a.g),max(a.b,b.r)),max(max(b.g,b.b),1e-4));
 return max(oklab2lin(mix(lin2oklab(a/m),lin2oklab(b/m),k)),vec3(0.))*m;
}
// Two parameter rows, one for each endpoint of the existing palette transition.
// Always declared: whether an endpoint is a new palette is a run-time property
// of u_pal_a/u_pal_b, not of the shader build, so one program serves every
// palette the saver can select.
uniform vec4 u_palette_data[18];
const float BH_FIRST_NEW_PALETTE=12.;
/* New palettes (>=BH_FIRST_NEW_PALETTE) read their parameters from
 * u_palette_data. The host uploads the block of each endpoint that is a new
 * palette and zeroes the other, so a selection without data renders a defined
 * black ramp instead of reading uninitialised memory. */
/* Row 0 holds u_pal_a, row 9 holds u_pal_b (each is a 9-entry block: indices
 * 0-8 and 9-17). The selection is a run-time test, so one compiled program
 * serves every palette the saver can select.
 * `which` is only ever 0. (u_pal_a) or 9. (u_pal_b); everything else clamps to
 * row 0 so an out-of-range selector can never read the other endpoint.
 * GLSL ES 3.0 forbids dynamic uniform-array indices, so the callers compare
 * against row 9 directly and read constant-index entries. */
/* A new palette's own color ramp at full brightness, x = 1 at the hot end, for
 * the gas that is not colored through palTint. The row is picked as palTint's. */
vec3 newPaletteHue(float mode,float x){
 vec3 c=mode==u_pal_b?ramp5(x,u_palette_data[9].rgb,u_palette_data[10].rgb,u_palette_data[11].rgb,
                            u_palette_data[12].rgb,u_palette_data[13].rgb)
                     :ramp5(x,u_palette_data[0].rgb,u_palette_data[1].rgb,u_palette_data[2].rgb,
                            u_palette_data[3].rgb,u_palette_data[4].rgb);
 return c/max(max(c.r,max(c.g,c.b)),1e-3);
}
vec3 newPaletteTint(float mode,float row,float dop,float grav,float r,float a,float sector){
 float isB=row>8.5?1.:0.;
 vec4 params=isB>.5?u_palette_data[16]:u_palette_data[7];
 vec4 spark=isB>.5?u_palette_data[15]:u_palette_data[6];
 float radial=clamp((r-diskInner())/max(g_dout-diskInner(),.001),0.,1.);
 float transverse=sqrt(1.-.5/max(r-1.,2.));
 float projection=(1.-transverse/max(dop,1e-6))*(params.y>0.?1.2:1.);
 float limitedDop=transverse/(1.-clamp(projection,-1./3.,1./3.));
 float clump=(1.-g_smear)*pow(.5+.5*cos(9.*a+5.*r),12.)*(.35+.65*sector);
 vec3 rgb=isB>.5?ramp5(1.-radial,u_palette_data[9].rgb,u_palette_data[10].rgb,
                    u_palette_data[11].rgb,u_palette_data[12].rgb,u_palette_data[13].rgb)
             :ramp5(1.-radial,u_palette_data[0].rgb,u_palette_data[1].rgb,
                    u_palette_data[2].rgb,u_palette_data[3].rgb,u_palette_data[4].rgb);
 const vec3 weights=vec3(.2126,.7152,.0722);
 /* params.y > 0 marks the thermal new palettes; no build switch needed. */
 if(params.y>0.){
  float colorDop=pow(max(.001,mix(1.,limitedDop,u_doppler_shift*dopplerStrength())),params.x);
  float kelvin=mix(params.y,params.z,radial)+1900.*(colorDop-1.)+2000.*(pow(grav,params.x)-1.);
  float width=max(float(textureSize(u_thermal,0).x),1.);
  float coord=(.5+(width-1.)*clamp(clamp(kelvin,params.z,params.y)/40000.,0.,1.))/width;
  rgb=texture(u_thermal,vec2(coord,.5)).rgb;
  rgb=mix(vec3(dot(rgb,weights)),rgb*(isB>.5?u_palette_data[17]:u_palette_data[8]).rgb,.25+.75*radial);
 }
 rgb=mix(rgb,spark.rgb,spark.a*clump);
 float y=min(.85,(.045+.955*pow(1.-radial,1.65))*pow(limitedDop*grav,4.*params.x)
                 *params.w*(1.+spark.a*clump));
 return rgb*(y/max(dot(rgb,weights),1e-6));
}
// Continuous piecewise quadratic least-squares fit to all 256 sRGB
// samples of ehtplot's afmhot_10us. Max channel error below .002.
// https://github.com/liamedeiros/ehtplot/blob/master/ehtplot/color/ctabs/afmhot_10us.ctab
vec3 ehtSrgb(float level){
 const vec4 knots[17]=vec4[17](
  vec4(.000000,.092633,.067057,.061824),
  vec4(2.000000,.140308,.050531,.033357),
  vec4(5.000000,.205400,-.000569,-.000172),
  vec4(20.000000,.294926,-.001143,-.000354),
  vec4(46.000000,.425039,.059304,.023466),
  vec4(56.000000,.477967,.074946,.032137),
  vec4(78.000000,.598746,.104032,.003404),
  vec4(80.000000,.607130,.114356,.004456),
  vec4(124.000000,.788789,.289130,.001356),
  vec4(176.000000,.996556,.502351,.022284),
  vec4(178.000000,1.000010,.516059,.016037),
  vec4(208.000000,1.000029,.728796,.228702),
  vec4(234.000000,1.000170,.898804,.398204),
  vec4(249.000000,.995270,.993534,.583447),
  vec4(250.000000,.998300,.998505,.596729),
  vec4(251.000000,1.000000,1.000000,.671264),
  vec4(255.000000,1.000000,1.000000,.999969));
 const vec3 curve[16]=vec3[16](
  vec3(-.011206,.012945,.015798),
  vec3(.017740,-.004862,-.022954),
  vec3(.000653,.004721,.001455),
  vec3(-.002349,-.005084,-.006285),
  vec3(-.000512,-.000501,.001516),
  vec3(-.004820,.009341,.024464),
  vec3(-.000956,.000364,-.000400),
  vec3(.004196,.005679,.006878),
  vec3(.000563,-.009398,-.040114),
  vec3(.003140,-.002792,-.015913),
  vec3(-.000073,.016584,.016937),
  vec3(-.000484,.003059,.004810),
  vec3(-.008804,.005365,-.013533),
  vec3(.000000,.000000,.000000),
  vec3(.000000,.000000,.000000),
  vec3(-.000006,.000002,.061649));
 float x=255.*clamp(level,0.,1.);
 int lo=0,hi=16;
 for(int k=0;k<4;k++){
  int mid=(lo+hi)/2;
  if(x<knots[mid].x)hi=mid;else lo=mid;
 }
 vec4 a=knots[lo],b=knots[hi];
 float t=(x-a.x)/(b.x-a.x);
 return clamp(mix(a.yzw,b.yzw,t)+t*(1.-t)*curve[lo],0.,1.);
}
// Map combined gas intensity before adding the sky. Zero emission
// stays black even though afmhot_10us starts slightly above black.
vec3 radioColor(vec3 gas){
 float weight=mix(float(u_pal_a==6.),float(u_pal_b==6.),u_pal_mix);
 if(weight<=0.)return gas;
 float power=max(0.,dot(gas,vec3(.2126,.7152,.0722)));
 float level=1.-exp(-2.1*sqrt(power));
 vec3 rgb=srgbLin(ehtSrgb(level))*smoothstep(0.,.10,level);
 return mix(gas,rgb*(1.+min(power,3.)),weight);
}

vec3 thorneColor(float heat){
 float h=clamp(heat,0.,1.);
 return srgbLin(mix(vec3(1.,.49,.14),vec3(1.,.96,.85),h));
}
vec3 palTint(float mode,float hm,float dop,float grav,float r,float a,float paletteT,float sector,float drama){
 /* Row 9 is u_pal_b's block; every other endpoint (including u_pal_a) is row 0.
  * palTint is only ever called with u_pal_a or u_pal_b, so comparing against
  * u_pal_b picks the right block; anything else clamps to row 0. */
 if(mode>=BH_FIRST_NEW_PALETTE)return newPaletteTint(mode,mode==u_pal_b?9.:0.,dop,grav,r,a,sector);
 float dopE=1.;
 if(mode<.5){
  // stylized: unchanged look, hot sector gated by the option (default 0.22)
  float boost=1.+u_hot_sector*drama*sector*(1.-smoothstep(4.,8.,r));
  return palette(paletteT)*dopE*dopE*boost;
 }
 if(mode<1.5){
  // kipthorne: symmetric warm tint before bolometric transport
  return thorneColor(hm)*(.85+.35*hm);
 }
 // Colour response receives the same local Doppler factor as transport.
 float D=dop;
 float Dcolor=mix(1.,D,u_doppler_shift*dopplerStrength());
 // Extrapolation at shift > 1 can cross zero on the receding side.
 Dcolor=max(Dcolor,.001);
 if(mode<2.5){
  float hardening=max(u_hardening,1.);
  float kelvin=6500.*hm*Dcolor*grav*hardening;
  float width=float(textureSize(u_thermal,0).x);
  float coord=(.5+(width-1.)*clamp(kelvin/40000.,0.,1.))/width;
  float f2=hardening*hardening;
  // Color-coded temperature at the Planck spectrum's brightness.
  vec3 code=thermalCode(kelvin);
  float luma=dot(texture(u_thermal,vec2(coord,.5)).rgb,vec3(.2126,.7152,.0722));
  return code*(luma/dot(code,vec3(.2126,.7152,.0722)))*u_thermal_exposure/(f2*f2);
 }
 if(u_pal_ember>.5&&mode==BH_PALETTE_EMBER){
  // Visual temperature ramp and reduced transport, mirrored in bh_hybrid_sample.
  float radial=clamp((r-diskInner())/max(g_dout-diskInner(),.001),0.,1.);
  float transverse=sqrt(1.-.5/max(r-1.,2.));
  float projected=clamp(1.-transverse/dop,-1./3.,1./3.);
  float limitedDop=transverse/(1.-projected);
  float lapse=pow(grav,u_ember_transport);
  float colorDop=pow(max(.001,mix(1.,limitedDop,u_doppler_shift*dopplerStrength())),u_ember_transport);
  float kelvin=6500.-3500.*radial+1800.*(colorDop-1.)+2000.*(lapse-1.);
  float width=float(textureSize(u_thermal,0).x);
  float coord=(.5+(width-1.)*clamp(kelvin,3000.,6500.)/40000.)/width;
  vec3 rgb=texture(u_thermal,vec2(coord,.5)).rgb;
  float y=(.045+.955*pow(1.-radial,1.65))*pow(limitedDop*grav,4.*u_ember_transport)*u_ember_exposure;
  const vec3 weights=vec3(.2126,.7152,.0722);
  return (rgb/dot(rgb,weights))*y;
 }
 if(u_pal_frost>.5&&mode==BH_PALETTE_FROST){
  // Visual temperature ramp and reduced transport, mirrored in bh_hybrid_sample.
  float radial=clamp((r-diskInner())/max(g_dout-diskInner(),.001),0.,1.);
  float transverse=sqrt(1.-.5/max(r-1.,2.));
  float projected=clamp((1.-transverse/dop)*1.2,-1./3.,1./3.);
  float limitedDop=transverse/(1.-projected);
  float lapse=pow(grav,u_frost_transport);
  float colorDop=pow(max(.001,mix(1.,limitedDop,u_doppler_shift*dopplerStrength())),u_frost_transport);
  float kelvin=12000.-5500.*radial+1900.*(colorDop-1.)+2000.*(lapse-1.);
  float width=float(textureSize(u_thermal,0).x);
  float coord=(.5+(width-1.)*clamp(kelvin,6500.,12000.)/40000.)/width;
  vec3 rgb=texture(u_thermal,vec2(coord,.5)).rgb;
  float y=(.045+.955*pow(1.-radial,1.65))*pow(limitedDop*grav,4.*u_frost_transport)*u_frost_exposure;
  const vec3 weights=vec3(.2126,.7152,.0722);
  rgb=mix(vec3(dot(rgb,weights)),rgb*vec3(.62,.82,1.),.25+.75*radial);
  return (rgb/dot(rgb,weights))*y;
 }
 if(mode<3.5){
  // singularity: the Singularity desktop look, white on black. Sampled from
  // its default wallpaper: background #000000, mark #ffffff, neutral greys.
  float d3=1.;
  vec3 c=mix(vec3(.985,.99,1.),vec3(1.),hm);
  return c*mix(.5,1.,hm)*1.25*d3*d3;
 }
 if(mode<4.5){
  // slingshot: brick/rust disk, orange -> gold -> near white where beaming is
  // strongest, blue-white limb on the secondary (lensed) image.
  float g=Dcolor*grav;
  float x=clamp(pow(g,1.15)*(.30+.70*hm)*.95,0.,1.);
  vec3 c=ramp5(x,srgbLin(vec3(.365,.125,.078)),srgbLin(vec3(.69,.29,.165)),srgbLin(vec3(1.,.70,.28)),srgbLin(vec3(1.,.88,.54)),srgbLin(vec3(1.,.953,.784)));
  if(g_hit>.5)c=mix(c,srgbLin(vec3(.812,.890,1.)),.5);
  return c*(.85*(.6+.8*hm));
 }
 if(mode>6.5&&mode<7.5){
  // psychedelic: rainbow bands flowing with the orbit and radius, cycling
  // through the whole spectrum over time. Angle enters only through sin()
  // (periodic), so there is no seam at a = +-PI.
  float hh=fract(.16*sin(a)+.08*sin(2.*a+u_time*.21)+.85*hm+(r-3.)*.055-u_time*.03+u_palette_phase);
  vec3 c=hsl2rgb(vec3(hh,1.,.30+.36*hm));
  float d7=1.;
  return c*(.85+1.1*hm)*d7*d7*1.5;
 }
 if(mode>8.5){
  // cygnus (NCZ-OS 26.10 identity): hot magenta #E0309E and cyan #22D3EE on
  // violet-black. The approaching side runs cyan, the receding side magenta,
  // blended in OKLab (no grey midpoint), and only the hottest inner light
  // pales toward white.
  vec3 mg=srgbLin(vec3(.878,.188,.620)),cy=srgbLin(vec3(.133,.827,.933));
  float k=smoothstep(.80,1.30,mix(1.,dop,max(u_beaming,.35)*dopplerStrength()*u_doppler_shift));
  vec3 c=mixOk(mg,cy,k);
  c=mix(c,vec3(1.),.45*hm*hm*hm);
  float d9=1.;
  return c*(.30+1.25*hm)*d9*d9*1.35;
 }
 if(mode>7.5){
  // synthwave: cyan rim -> violet -> hot magenta -> sunset orange and gold.
  float x=clamp(.10+.95*pow(hm,.8)*mix(1.,dop,.35*u_beaming*dopplerStrength()*u_doppler_shift),0.,1.);
  vec3 c=ramp5(x,srgbLin(vec3(.0,.48,.63)),srgbLin(vec3(.48,.15,.86)),srgbLin(vec3(1.,.15,.77)),srgbLin(vec3(1.,.57,.15)),srgbLin(vec3(1.,.91,.38)));
  float d8=1.;
  return c*1.25*d8*d8;
 }
 if(mode>5.5){
  // False color is applied to the combined image intensity in radioColor.
  return vec3(.42+.58*hm);
 }
 // whitehole: icy, symmetric and calm. Ramp from deep teal-navy at the outer
 // glow through steel blue, teal/seafoam and ice blue to a pure white core.
 float x=clamp(.12+1.05*pow(hm,.9),0.,1.);
 vec3 c=ramp5(x,srgbLin(vec3(.063,.20,.29)),srgbLin(vec3(.227,.427,.561)),srgbLin(vec3(.31,.816,.784)),srgbLin(vec3(.812,.91,1.)),vec3(1.));
 // faint chromatic fringe: cyan on the inner edge, magenta on the outer edge
 float ein=1.-smoothstep(0.,.7,r-diskInner()),eout=smoothstep(g_dout-4.,g_dout-1.5,r)*(1.-smoothstep(g_dout-1.5,g_dout+.5,r));
 c+=u_fringe*(vec3(-.05,.30,.36)*ein+vec3(.36,-.04,.38)*eout);
 float d5=1.;
 return max(c,vec3(0.))*1.15*d5;
}
float shearAngle(float a,float r){
 if(u_shear<=0.)return a;
 float radius=max(r,1.1);
 float band=64./(radius*sqrt(radius));
 int i=int(band+.5);
 float remainder=(band-float(i))*(.3/64.)*u_rotation*u_shear*u_time;
 return a-u_shear_phase[i/4][i%4]-remainder+u_shear*u_rotation*(.3/64.)*band*g_delay;
}
// Galactic swirl noise lookup (disk-swirl > 0 only). Returns the texture
// coordinate for a base sampling point with the azimuthal component replaced
// by a logarithmic-spiral phase phi' = phase + pitch*log(r): the noise is
// stretched 2.03x along the orbit direction (galactic arms wind up, they do
// not average into rings). drift offsets the y-component to keep the two
// noise copies (phA/phB windows) decorrelated. Global because GLSL ES 3.00
// forbids nested function definitions; called only from the swirl branch of
// disk_color, so at u_disk_swirl == 0 the shader is bit-identical.
vec2 swirl_tex(vec2 base,float phase,float drift,float pitch,float logR,float stretch){
 float ang=phase+pitch*logR;
 float ax=cos(ang)*BH_AZIMUTH_FREQ(5.)*stretch;
 float ay=sin(ang)*(BH_AZIMUTH_FREQ(5.)*stretch*2.03)+drift;
 return base+vec2(ax,ay);
}
// Page-Thorne Schwarzschild flux shape, x=sqrt(r/M)=sqrt(2r/rs).
// Normalised to unit peak (r/rs approximately 4.775); zero torque at 3 rs.
/* Observed blackbody colour from the baked 512-entry Planck/CIE table. The
 * entry is normalised to unit luminance, so it supplies chromaticity only and
 * the existing transport keeps the brightness law (beaming and redshift). */
vec3 bbLut(float kelvin){
 const float lo=9.813781191217037, hi=14.965784284662087; /* log2 900 .. log2 32000 */
 float t=(log2(clamp(kelvin,900.,32000.))-lo)/(hi-lo);
 return max(texture(u_bb_lut,vec2(clamp(t,0.,1.),.5)).rgb,vec3(0.));
}
/* Gain on a lensed disk crossing. Orders below the second are untouched; the
 * photon-ring-glow option brightens the n>=2 images and narrows their bright
 * band toward the inner edge. It multiplies real lensed emission, so the ring
 * stays a physical image feature and no outline is ever drawn.
 *
 * `k` is the crossing index the callers count in an `int`, so the comparison
 * stays integral here; the base gain below is the documented attenuation
 * contract and is pinned once, for both integrators. */
float imageGain(int k,float r){
 float orderGain=k<2?1.:1.+u_photon_ring+.25*u_images;
 if(k>1&&u_pr_glow>0.){
  float w=exp(-max(r-u_isco,0.)/max(.45,.10*max(g_dout-u_isco,1.)));
  orderGain+=u_pr_glow*(1.+1.5*w);
 }
 return orderGain;
}
float pageThorneFlux(float r){
 // Enforce the zero-torque boundary before subtracting nearly equal fp32
 // terms; AMD can otherwise leave a positive residual at exactly 3 rs.
 if(r<=3.)return 0.;
 float x=sqrt(2.*max(r,3.)),x0=sqrt(6.),a=sqrt(3.);
 float integral=x-x0-.5*a*log(((x-a)/(x+a))*((x0+a)/(x0-a)));
 return max(integral,0.)/(x*x*x*x*x*(x*x-3.))/.0001146;
}
vec3 disk_color(vec3 p,vec3 diskN,float drama){
 // Rotate into the disk's local frame (z = disk normal at this instant).
 // Everything below runs in plane-polar (r, a) where a is the orbital
 // angle around the disk axis. The seam rule still applies: a is atan(...)
 // and discontinuous, so anything driven by it (bandHue here) MUST be
 // periodic in it.
 vec3 pL=toDiskLocal(p,diskN);
 float r=length(pL.xy),a=atan(pL.y,pL.x);
#ifdef BH_KERR
 float diskEdge=g_kerr_g>0.?u_kerr_edge:diskInner();
#else
 float diskEdge=diskInner();
#endif
 // Differential (Keplerian) rotation winds any texture tighter without end:
 // after tens of minutes the disk turned into fine concentric stripes that
 // shimmered from frame to frame (30-minute captures, 2026-09-29). The shear
 // restarts every TW seconds; around each restart a second copy (offset by
 // TW/2, so it is mid-window then) cross-fades in over FW seconds and hides
 // the reset. Outside those windows only one copy is evaluated, so the cost
 // stays that of the original texture about 90 percent of the time.
 float emitTime=u_time*g_model.z-g_delay;
 g_smear=diskAverage(r);
 const float TW=80.,FW=4.;
 float omr=g_model.x>0.?u_rotation*.84852814/orbitDenom(r):u_rotation*.3/pow(max(r,1.1),1.5);
#ifdef BH_KERR
 if(g_kerr_g>0.)
  omr=u_rotation*.3/(r*sqrt(r)+u_kerr_direction*u_spin*.35355339);
#endif
 float uA=mod(emitTime,TW),uB=mod(emitTime+.5*TW,TW);
 float wA=smoothstep(.5*FW,1.5*FW,min(uA,TW-uA));
 float phA=a-omr*uA+1.7*floor(emitTime/TW),phB=a-omr*uB+1.7*floor(emitTime/TW+.5)+.9;
 float n,s3ph;
#if BH_MULTI
 // Both the density variation and band hue vanish at full exposure.
 // Avoid fetching their noise just to mix it away.
 if(g_smear>=1.){
  n=.5;s3ph=0.;
 }else
#endif
 if(u_disk_swirl<=0.){
  // Scale disk noise frequencies without adding samples.
  float detail=u_disk_detail>.5?BH_RADIAL_FREQ(4.):BH_RADIAL_FREQ(1.);
  float originalR=r;
  r*=detail;
  if(wA>.999){
   n=mix(fbm(vec2(r*2.7+cos(phA)*BH_AZIMUTH_FREQ(5.),sin(phA)*BH_AZIMUTH_FREQ(5.)+emitTime*.08+noiseSeed()*.01)),fbm(vec2(r*9.+cos(phA)*BH_AZIMUTH_FREQ(13.),sin(phA)*BH_AZIMUTH_FREQ(13.)-emitTime*.17)),.42);
   s3ph=sin(phA*3.);
  }else{
   float nA=mix(fbm(vec2(r*2.7+cos(phA)*BH_AZIMUTH_FREQ(5.),sin(phA)*BH_AZIMUTH_FREQ(5.)+emitTime*.08+noiseSeed()*.01)),fbm(vec2(r*9.+cos(phA)*BH_AZIMUTH_FREQ(13.),sin(phA)*BH_AZIMUTH_FREQ(13.)-emitTime*.17)),.42);
   float nB=mix(fbm(vec2(r*2.7+cos(phB)*BH_AZIMUTH_FREQ(5.),sin(phB)*BH_AZIMUTH_FREQ(5.)+emitTime*.08+noiseSeed()*.01+3.1)),fbm(vec2(r*9.+cos(phB)*BH_AZIMUTH_FREQ(13.),sin(phB)*BH_AZIMUTH_FREQ(13.)-emitTime*.17+5.3)),.42);
   n=.5+(wA*nA+(1.-wA)*nB-.5)/sqrt(wA*wA+(1.-wA)*(1.-wA));   // variance-preserving blend
   s3ph=wA*sin(phA*3.)+(1.-wA)*sin(phB*3.);
  }
  r=originalR;
 }else{
  // Galactic swirl: logarithmic-spiral phase phi' = phi + k*ln(r) - omega(r)*t
  // (t bounded to the TW window, so the Keplerian term never loses fp32
  // precision at large u_time). The noise is sampled at that azimuthally
  // stretched phase, so filaments wind up like galactic arms instead of
  // averaging to rings.
  float swirlPitch=u_disk_swirl*1.8,swirlStretch=u_disk_swirl*2.5;
  float logR=log(max(r,diskEdge));
  vec2 tA=vec2(r*2.7,emitTime*.08+noiseSeed()*.01),tB=vec2(r*9.,-emitTime*.17);
  if(wA>.999){
   n=mix(fbm(swirl_tex(tA,phA,0.,swirlPitch,logR,swirlStretch)),fbm(swirl_tex(tB,phA,-5.3,swirlPitch,logR,swirlStretch)),.42);
  }else{
   float nA=mix(fbm(swirl_tex(tA,phA,0.,swirlPitch,logR,swirlStretch)),fbm(swirl_tex(tB,phA,-5.3,swirlPitch,logR,swirlStretch)),.42);
   float nB=mix(fbm(swirl_tex(tA,phB,3.1,swirlPitch,logR,swirlStretch)),fbm(swirl_tex(tB,phB,0.,swirlPitch,logR,swirlStretch)),.42);
   n=.5+(wA*nA+(1.-wA)*nB-.5)/sqrt(wA*wA+(1.-wA)*(1.-wA));   // variance-preserving blend
  }
  // Phase-weighted harmonic (kept for continuity with the legacy path).
  float pS=swirlPitch*logR;
  s3ph=wA*sin(phA*3.+3.*pS)+(1.-wA)*sin(phB*3.+3.*pS);
 }
 /* disk-noise-mode=dual: a second noise layer on the same restart clock (the
  * TW window above), with its own radial band and azimuthal drift, averaged
  * with the first by variance. Two independent layers cannot shear into thin
  * concentric rings the way a single layer can over a long run, and because
  * both layers restart inside the same window the reset stays hidden. */
 if(u_noise_dual>.5){
  float phC=a-omr*uB+.37*floor(emitTime/TW+.5)+2.1;
  float nC;
  if(u_disk_swirl<=0.){
   float detail=u_disk_detail>.5?BH_RADIAL_FREQ(4.):BH_RADIAL_FREQ(1.);
   nC=mix(fbm(vec2(r*detail*1.7+cos(phC)*BH_AZIMUTH_FREQ(7.),sin(phC)*BH_AZIMUTH_FREQ(7.)-emitTime*.11+noiseSeed()*.017)),
          fbm(vec2(r*detail*6.1+cos(phC)*BH_AZIMUTH_FREQ(17.),sin(phC)*BH_AZIMUTH_FREQ(17.)+emitTime*.23+7.7)),.42);
  }else{
   float swirlPitch=u_disk_swirl*1.8,swirlStretch=u_disk_swirl*2.5;
   float logR=log(max(r,diskEdge));
   vec2 tC=vec2(r*4.3,emitTime*.11+noiseSeed()*.013+2.7),tD=vec2(r*11.,-emitTime*.21+4.1);
   nC=mix(fbm(swirl_tex(tC,phC,2.4,swirlPitch,logR,swirlStretch)),
          fbm(swirl_tex(tD,phC,-1.7,swirlPitch,logR,swirlStretch)),.42);
  }
  n=.5+(n+nC-1.)/sqrt(2.);      // variance-preserving average of the two layers
 }
 bool photoDisk=u_pal_a>1.5&&u_pal_a<2.5;
 float innerWidth=max(.24,1.6*g_fw*length(g_cam));
 float inner=photoDisk?smoothstep(diskEdge,diskEdge+innerWidth,r):smoothstep(diskEdge,diskEdge+.7,r);
 float edge=inner*(1.-smoothstep(g_dout-1.5*g_soft,g_dout+.5*g_soft,r));
 // Shared particulate disk structure (clumps, spiral streams, radial streaks,
 // inner turbulence, debris outside the disk edge). Feature-layered per tier.
 float theta=a; // disk-local azimuth, defined above as atan(pL.y,pL.x)
 vec2 dsl=vec2(1.,0.);
#if BH_MULTI
 if(g_smear<1.)
#endif
#if BH_MULTI && BH_LITE
 // The folded pass supplies clumps, streams and debris at this same
 // crossing. Avoid evaluating the second particulate field underneath.
 if(foldStrength()<=0.
#if BH_SCENE==2
    ||remnantDisk()
#endif
 )
#endif
  dsl=diskStructLayered(r,theta,diskSeed(),g_dout,u_rotation,emitTime);
 dsl=mix(dsl,vec2(1.,0.),g_smear);
 edge*=dsl.x;
 // Structure that moves legibly: a few hot spots riding Keplerian orbits
 // (angular speed ~ r^-1.5, the same flow as the texture, so they shear with
 // it) and a two-armed spiral density wave turning at one pattern speed. The
 // angle enters only through sin/cos, so there is no seam at a = +-PI.
 float spots=0.;
 if(u_structure>0.){
  for(int i=0;i<4;i++){
   float fi=float(i);
   float ri=diskEdge+1.3+fi*1.9*(g_dout-diskEdge)/9.;
   float phi=fract(sin(fi*12.9898+u_seed*.001)*43758.5453)*6.2831853+u_rotation*emitTime*.3/pow(max(ri,1.1),1.5);
   float ch=2.*ri*sin(.5*(a-phi));             // chord length along the orbit
   float dr=r-ri,w=.35+.09*ri;
   spots+=exp(-(dr*dr+ch*ch)/(w*w))*(.7+.3*sin(emitTime*.4+fi*2.1));
  }
  float wave=.5+.5*cos(2.*a-u_rotation*emitTime*.3/pow(6.,1.5)*2.-3.2*log(max(r,1.)));
  spots=u_structure*(1.1*spots+.35*(wave-.5));
 }
 // Rescale the Schwarzschild profile to this disk's zero-torque edge.
 float sourceFlux=u_temperature_profile>.5?pageThorneFlux(3.*r/diskEdge):1.;
 float temperatureShape=u_temperature_profile>.5?pow(sourceFlux,.25):pow(3./max(r,diskEdge),.75);
 /* disk-core steepens the radial temperature profile near the ISCO (a
  * Page-Thorne-like flux shape raised toward the rim), so the innermost gas
  * runs white-hot through yellow and orange to red outward. */
 if(u_disk_core>0.)
  temperatureShape=pow(max(temperatureShape,1e-4),1.+.35*clamp(u_disk_core,0.,2.));
 float heat=clamp(temperatureShape*u_temperature*g_model.w,0.,1.);
 float beta=g_model.x>0.?orbitBeta(r):sqrt(.5/max(r-1.,2.));
 vec3 velocity=normalize(cross(diskN,normalize(p)))*(u_rotation<0.?-beta:beta);
 float dop=sqrt(1.-beta*beta)/max(1.-dot(velocity,g_photon),.001);
 float grav=sqrt(max(1.-1./max(r,1.001),.02)/g_observer);
#ifdef BH_KERR
 if(g_kerr_g>0.){
  grav=g_kerr_lapse;
  dop=g_kerr_g/grav;
 }
#endif
 float shift=dop*grav;
 g_shift=mix(1.,dop,u_doppler_shift*dopplerStrength())*grav;
 // Only the additive, illustrative filament light needs a separate boost.
 // The sheet below already transports its own radiance.
 g_beam=clamp(1.+u_beaming*(dop*dop-1.),.23,3.5);
 // Oil-slick iridescence: hue shifts with orbital angle and Doppler term so
 // a single frame carries several bands. Slow radius offset avoids the hue
 // fighting the temperature ramp.
 // NOTE: `a` is atan(p.y,p.x) and therefore JUMPS from +PI to -PI along one
 // radial line. Driving hue LINEARLY from it (previously (a/(2.*PI))*.18)
 // stepped bandHue by a full 0.18 across that seam, which rendered as a hard
 // straight colour boundary splitting the disk - observed live on a T2 MacBook Pro as a
 // teal/gold edge down the middle. Use a periodic function of the angle
 // instead: sin/cos are continuous across the wrap and keep comparable
 // amplitude (+/-.09 here vs the old 0.18 peak-to-peak), so the disk gets the
 // same oil-slick banding with no discontinuity.
 float dopColor=mix(1.,dop,u_doppler_shift*dopplerStrength());
 float bandHue=.09*sin(a)+.045*sin(2.*a)+0.06*s3ph+0.04*(dopColor-.35)/1.45;
 bandHue*=1.-g_smear;
 float radiusHue=(r-3.)*.012;
 float paletteT=clamp(heat*dopColor*grav,0.,1.)+bandHue+radiusHue;
 // A real disk-space hot sector also appears in the lensed disk images.
 // Hot sector. Previously cos^4 at 0.65 amplitude, which rotated as a hard
 // narrow lobe and read as a searchlight sweeping the disk (reported on
 // an Intel + NVIDIA laptop 2026-09-28, visible in ALL colour modes). Widened to cos^2 and
 // cut to 0.22 so it is a broad brightening rather than a spotlight.
 float sector=max(cos(a-(.22*emitTime+.00001*u_seed)),0.);
 sector*=sector*(1.-g_smear);
 // The physical colour modes derive their asymmetry from Doppler beaming
 // (dop) which is already applied; an artistic hot sector on top of that is
 // double-counting, so it is stylised-only.
 float hm=clamp(heat,0.,1.);
 vec3 cA=palTint(u_pal_a,hm,dop,grav,r,a,paletteT,sector,drama);
 float transport=sourceFlux*transportG4(dop,max(1.-1./max(r,1.001),.02));
#ifdef BH_KERR
 if(g_kerr_g>0.){
  float g2=g_kerr_g*g_kerr_g;
  transport=sourceFlux*g2*g2;
 }
#endif
#if BH_THERMAL
 /* Which endpoints need thermal transport is decided at run time. */
 bool thermalA=u_pal_a==2.||(u_pal_ember>.5&&u_pal_a==BH_PALETTE_EMBER)||
               (u_pal_frost>.5&&u_pal_a==BH_PALETTE_FROST)||u_pal_a>=BH_FIRST_NEW_PALETTE;
 bool thermalB=u_pal_mix>.001&&(u_pal_b==2.||(u_pal_ember>.5&&u_pal_b==BH_PALETTE_EMBER)||
               (u_pal_frost>.5&&u_pal_b==BH_PALETTE_FROST)||u_pal_b>=BH_FIRST_NEW_PALETTE);
 if(thermalA||thermalB){
  if(u_pal_mix>.001){
   vec3 cB=palTint(u_pal_b,hm,dop,grav,r,a,paletteT,sector,drama);
   float emittedT=clamp(heat,0.,1.)+bandHue-.04*(dopColor-1.)/1.45+radiusHue;
   const vec3 weights=vec3(.2126,.7152,.0722);
   if(!thermalA||!thermalB){
    vec3 art=thermalA?cB:cA;
    float emitted=u_temperature_profile>.5?1.:dot(palTint(thermalA?u_pal_b:u_pal_a,hm,1.,1.,r,a,emittedT,sector,drama),weights);
    float lum=dot(art,weights);
    art=transport*(lum>1e-8?art*(emitted/lum):vec3(emitted));
    if(thermalA)cB=art;else cA=art;
   }
   cA=mixOk(cA,cB,u_pal_mix);
  }
  // Planck(T_obs) already includes the spectral shift.
  transport=1.;
 }else
#endif
 {
 if(u_pal_mix>.001){
  vec3 cB=palTint(u_pal_b,hm,dop,grav,r,a,paletteT,sector,drama);
  cA=mixOk(cA,cB,u_pal_mix);
 }
 // Chromatic shifts must not smuggle another intensity law into g^4.
 // Preserve the source palette's emitted bolometric luminance while changing
 // its observed chromaticity. Both palette endpoints use the same rule.
 float emittedT=clamp(heat,0.,1.)+bandHue-.04*(dopColor-1.)/1.45+radiusHue;
 const vec3 bolometricWeights=vec3(.2126,.7152,.0722);
 float emittedLuma=1.,observedLuma=dot(cA,bolometricWeights);
 if(u_temperature_profile<=.5){
  vec3 emittedTint=palTint(u_pal_a,hm,1.,1.,r,a,emittedT,sector,drama);
  if(u_pal_mix>.001)emittedTint=mixOk(emittedTint,palTint(u_pal_b,hm,1.,1.,r,a,emittedT,sector,drama),u_pal_mix);
  emittedLuma=dot(emittedTint,bolometricWeights);
 }
 cA=observedLuma>1e-8?cA*(emittedLuma/observedLuma):vec3(emittedLuma);
 }
 /* disk-blackbody: replace the palette's chromaticity with the Planck
  * spectrum at the observed temperature g*T (Doppler and gravitational shift
  * already folded into `shift`), keeping the emitted luminance so the
  * transport still carries beaming and redshift brightness. */
 if(u_disk_blackbody>.5){
  /* Log interpolation keeps the bulk of the flow in the orange/yellow
   * range with only the hot inner gas reaching blue-white, the way a
   * real accretion disk photographs, instead of washing out to white. */
  float kelvin=900.*pow(32000./900.,clamp(heat,0.,1.))*shift;
  float lum=dot(cA,vec3(.2126,.7152,.0722));
  cA=bbLut(kelvin)*lum;
 }
 float turbulent=1.;
 if(u_turbulence>0.){
  // Bounded, advected domain-warped noise; procedural variability, not fluid dynamics.
  float phase=g_model.x>0.?a-omr*u_shear*emitTime:shearAngle(a,r);
  vec2 q=vec2(r*BH_RADIAL_FREQ(.73)+cos(phase)*BH_AZIMUTH_FREQ(2.1),sin(phase)*BH_AZIMUTH_FREQ(2.1));
  vec2 qv=q*g_diskFreq;
  vec2 warp=vec2(fbm(qv+vec2(emitTime*.037,noiseSeed()*.013)),fbm(qv.yx+vec2(-emitTime*.029,noiseSeed()*.021)))-.5;
  float n0=fbm(qv+2.2*warp+vec2(emitTime*.071,0.));
  float n1=fbm(qv*2.03+3.4*warp+vec2(0.,-emitTime*.053));
  float n2=fbm(qv*4.11+5.1*warp+vec2(emitTime*.031,emitTime*.019));
  float variation=clamp((.5*n0+.32*n1+.18*n2-.5)*2.4,-.65,.65);
  turbulent=clamp(1.+u_turbulence*variation,.35,1.65);
 }
 float streak=1.;
 if(u_pal_a>1.5&&u_pal_a<2.5)streak=.86+.28*n+.055*sin(34.*a+3.2*r-.09*emitTime*u_rotation);
 float material=1.;
 /* disk-core: extra emissivity in the innermost region of the flow. */
 if(u_disk_core>0.)
  material*=1.+.8*clamp(u_disk_core,0.,2.)*exp(-max(r-diskEdge,0.)/max(.30*max(g_dout-diskEdge,1.),.5));
 /* disk-thickness-floor: a thin slab seen nearly edge-on has a finite path
  * length and never empties completely, so grazing shots lose the hard-edged
  * holes without gaining a volume integration. Kept as its own factor, which
  * every return below multiplies, so it reaches the flat-disk path too. */
 float slabPath=1.;
 vec3 slabGlow=vec3(0.);
 if(u_thickness_floor>0.){
  float f=clamp(u_thickness_floor,0.,2.);
  slabPath=1.+.9*f*exp(-abs(dot(diskN,g_photon))/max(f*.25,.02));
  slabGlow=f*.06*edge*transport*u_density*u_disk_emission*vec3(max(dot(cA,vec3(.2126,.7152,.0722)),0.));
 }
 if(u_ejecta>0.&&u_ejecta_rate>0.){
  float stream=exp(-18.*pow(sin(3.*a+2.*sqrt(r)+emitTime*u_ejecta_rate*.3),2.));
  float grazing=1.-smoothstep(.06,.3,abs(dot(diskN,g_photon)));
  float heatUp=exp(-max(r-3.,0.)*.22);
  material=(1.+.35*u_ejecta*stream*heatUp)*
           (1.-.35*min(u_ejecta,1.5)*grazing*stream*(1.-heatUp));
 }
 float lanes=1.,armGain=1.,swirlCore=0.;
 if(u_disk_swirl>0.){
  float lr=log(max(r,diskEdge));
  float k=clamp(u_disk_swirl,0.,1.);
  // Logarithmic-spiral dust lanes riding the same swirl phase wind. Every azimuthal term is an
  // integer harmonic of a: a half-angle term here drew a straight seam across the disk at a = +-PI.
  float sAng=a+u_disk_swirl*1.8*lr;
  lanes=1.-u_disk_swirl*.62*.5*(1.+cos(3.*lr+sAng));
  // Bright spiral arms: a two-armed log spiral on the orbital phase with dark gaps between the arms,
  // its edges torn by the disk noise, plus a fainter three-armed set wound tighter. The pattern turns
  // rigidly (continuous in a, no window seam) and its phase is wrapped before it reaches the cosine,
  // so it keeps its precision at large u_time.
  float armPh=2.*sAng-mod(.32*emitTime,6.2831853)+1.5*(n-.5);
  float arm=pow(.5+.5*cos(armPh),2.6);
  float arm3=pow(.5+.5*cos(3.*(a+u_disk_swirl*2.6*lr)+mod(.21*emitTime,6.2831853)+1.3),4.);
  // Filaments: fine strands wound along the arms, braided and broken by the noise, so the disk
  // reads as streams of gas spiralling in and not as a smooth painted surface.
  float f1=.5+.5*sin(31.*lr+3.*a+2.6*n-mod(.5*emitTime,6.2831853));
  float f2=.5+.5*sin(57.*lr+4.*a+5.*n+1.7);
  float f3=.5+.5*sin(76.*lr+7.*a+6.5*n+mod(.3*emitTime,6.2831853));
  // Each strand set fades to its mean once a pixel spans more than about a quarter of its period
  // (far side of the disk, grazing views), where it would only alias into dots.
  float px=g_fw*length(g_cam)/max(r,1.)/max(abs(dot(diskN,g_photon)),.06);
  float strands=.55*mix(.3125,f1*f1*f1,1.-smoothstep(.5,1.6,31.*px))
               +.32*mix(.2734,f2*f2*f2*f2,1.-smoothstep(.5,1.6,57.*px))
               +.20*mix(.2734,f3*f3*f3*f3,1.-smoothstep(.5,1.6,76.*px));
  float broken=smoothstep(.15,.75,n);
  // Dark dust mottling toward the rim, a hot core, dim outskirts.
  float span=max(g_dout-diskEdge,1.);
  float outer=smoothstep(.30,.95,(r-diskEdge)/span);
  float dust=1.-k*.80*outer*smoothstep(.42,.72,fbm(vec2(cos(sAng)*2.3+lr*4.+noiseSeed()*.01,sin(sAng)*2.3-lr*2.)));
  float fall=mix(1.,.10+2.4*pow(diskEdge/max(r,diskEdge),1.15),k);
  armGain=mix(1.,(.08+1.95*arm+.50*arm3)*(.30+1.75*strands*(.55+.45*broken)),k)*dust*fall;
  // A stellar-mass hole's disk: orbiting hot spots (x) and the two arms its companion's tide raises (y).
  if(u_xrb.x>0.){
   float d1=r-diskEdge*1.6,d2=r-diskEdge*2.5;
   float h1=max(cos(a-2.4*emitTime),0.),h2=max(cos(a-1.3*emitTime+2.6),0.);
   armGain*=1.+u_xrb.x*(7.*exp(-d1*d1*1.5)*pow(h1,24.)+5.*exp(-d2*d2)*pow(h2,30.));
  }
  if(u_xrb.y>0.)armGain*=mix(1.,.25+3.*pow(.5+.5*cos(2.*a+6.5*lr-mod(.22*emitTime,6.2831853)),5.),u_xrb.y);
  swirlCore=k*.8*exp(-(r-diskEdge)/(.16*span+.6));
 }
 // The flat disk returns here, exactly as before the swirl existed. The
 // thickness floor's additive grazing emission belongs to this return too,
 // because this path never reaches the tail below.
 // Quasar glare (quasar scene only): the disk-core radiance carries the
 // distance gain on the inner disk, weighted toward the core. At gain 1
 // (the pre-option look, or any other scene) the factor is exactly 1.
 float qgain=1.;
 if(u_quasar_glare>0.)
  qgain*=mix(1.,u_quasar_glare,exp(-max(r-diskEdge,0.)/max(.35*max(g_dout-diskEdge,1.),.5)));
 float dens=max(.32+(1.2*g_diskTurb+u_disk_swirl*1.8)*n*lanes+spots*(.6+.8*n),.05);
 float sheet=edge*mix(dens*armGain*streak*turbulent,1.,g_smear)*material*slabPath;
 vec3 res=qgain*transport*cA*u_density*u_disk_emission*(sheet+dsl.y);
 if(u_disk_swirl<=0.)return res+slabGlow;
 // The swirl keeps the hue of the palette: deeper in the arms, and the hot core runs to a pale tint of
 // the same hue instead of a neutral white (which turned every palette grey toward the middle).
 if(u_disk_swirl>0.){
  const vec3 W=vec3(.2126,.7152,.0722);
  float k=clamp(u_disk_swirl,0.,1.);
  float lum=dot(res,W);
  vec3 deep=max(mix(vec3(lum),res,1.+.9*k),0.);
  deep*=lum/max(dot(deep,W),1e-6);
  float pale=.45;
  // Ember is a pale blackbody ramp by design; in the swirl it burns orange, yellow-white only at the core.
  if(u_pal_a>9.5&&u_pal_a<10.5&&u_pal_mix<.001){
   float radial=clamp((r-diskEdge)/max(g_dout-diskEdge,1.),0.,1.);
   vec3 fire=mix(srgbLin(vec3(1.,.66,.22)),srgbLin(vec3(.95,.30,.06)),smoothstep(0.,.7,radial));
   deep=mix(deep,fire*(lum/dot(fire,W)),.92*k);
   pale=.18;
  }
  res=mix(deep,mix(deep,vec3(dot(deep,W)),pale)*1.25,swirlCore);
 }
 /* The floor's additive grazing emission, precomputed with slabPath. */
 res+=slabGlow;
 return res;
}
#if BH_SCENE==0 || BH_SCENE==6 || BH_SCENE==4 || BH_MULTI
float g_foldTime=40.;
float g_foldR=6.; // pericenter radius of the disk being shaded (g_foldSeed lives with the shared disk structure)
// Folded disk (the late tidal-disruption look, made steady). The debris of a disrupted star
// circularizes into a thick, flared, lopsided disk of folded filaments; the single scene can wear
// the same structure. A quasi-steady port of the circularized part of tdeStream(): the stream
// geometry is frozen at a late stage and only its flow phase (u_fold.z) advances, so the folds
// drift along the orbit. u_fold: x strength (0 = off), y pericenter radius, z flow phase, w seed.
float foldNoise(vec2 p){
 vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(hash21(i),hash21(i+vec2(1,0)),f.x),mix(hash21(i+vec2(0,1)),hash21(i+1.),f.x),f.y);
}
// Every scene uses the fractal fold field and the palette tint. A plain two-octave field shows its
// value-noise cells as straight-edged panels when the camera comes close to the disk.
// Fractal noise for the folded disc. Octaves are rotated and offset so the value-noise grid never lines up,
// which removes the faceted look and the single repeating feature size; weak GPUs keep two octaves.
#if BH_LITE
#define FOLD_OCT 2
#else
#define FOLD_OCT 4
#endif
float foldFbm(vec2 p){
#if BH_MULTI
 // Reuse the periodic bake for the repeated stream samples.
 if(u_noise_on>.5
#if BH_SCENE==2
    &&!remnantDisk()
#endif
 )return textureLod(u_noise_tex,p/BH_NOISE_CELLS+.5,0.).g*(1./.9375);
#endif
 const mat2 R=mat2(.8,.6,-.6,.8);
 float s=0.,a=.5,n=0.;
 for(int o=0;o<FOLD_OCT;o++){
  s+=a*foldNoise(p);n+=a;
  p=R*p*2.03+vec2(17.1,9.7);a*=.5;
 }
 return s/n;
}
// Ridged variant: sharp bright crests where the fractal field crosses its middle, for filament cores.
float foldRidge(vec2 p){
 float v=foldFbm(p);
 return 1.-abs(2.*v-1.);
}
// Debris: scattered grains and knots, the same field the tidal scene strews along its stream.
float foldGrains(vec2 gp,float salt){
 float g=0.;
 for(int l=0;l<(BH_LITE==1?1:2);l++){
  vec2 q=l==0?gp:gp.yx*1.73+vec2(gp.x*.31,5.2);
  vec2 gc=floor(q)+vec2(salt,float(l)*37.);
  float gh=hash21(gc);
  vec2 go=vec2(hash21(gc+3.1),hash21(gc+7.7))-.5;
  float gr=.05+.17*gh*gh;
  g+=(1.-smoothstep(gr*.35,gr,length(fract(q)-.5-.8*go)))*step(.52,fract(gh*7.31))*(.5+1.2*gh);
 }
 return g;
}
float g_foldHeat=.5;
float foldDens(vec2 X){
 float tauS=40.,tauF=g_foldTime,rp=max(g_foldR,2.);
 float sd=mod(g_foldSeed,977.)*.37;
 float R=length(X);
 float ph=atan(X.y,X.x);ph-=6.2831853*floor(ph/6.2831853);
 float e=mix(.95,.25,smoothstep(0.,50.,tauS));
 float wrap=6.2831853*1.4*(1.-exp(-tauS/14.))+1.1;
 float hot=.8*exp(-R/(1.3*rp));
 float dens=0.,hsum=0.;
 for(int k=0;k<3;k++){
  float ang=ph+6.2831853*float(k-1);
  if(ang<-.6)continue;
  if(ang>wrap)break;
  float rs=rp*(1.+e)/(1.+e*cos(ang));
  rs=rs/(1.+rs/(14.*rp));
  float a01=clamp(ang/wrap,0.,1.);
  float w=(.42+.045*rs)*1.7*(1.+1.1*a01);
  float flare=smoothstep(1.05,1.95,R/rp);
  w*=(.55+.45*sqrt(g_supply))*(1.+.26*flare*(1.-g_dz));
  float uf=ang*2.6-tauF*.22;
  float v=(R-rs)/w;
  vec2 mp=vec2(uf*.8+sd,v*.45+tauF*.021);
#if   BH_LITE
  float mean=foldFbm(mp)-.5;
#else
  // Domain warp: the filament field is bent by its own larger-scale noise, so folds wrap into each other.
  vec2 wq=mp+1.1*(vec2(foldFbm(mp*.6+vec2(5.2,1.3)),foldFbm(mp*.6+vec2(1.7,9.2)))-.5);
  float mean=foldFbm(wq)-.5;
#endif
  float wv=v+mean*2.6*(.5+a01);
  float core=exp(-wv*wv*4.5),halo=exp(-wv*wv*.5);
  vec2 sp=vec2(uf*.55+sd*.3,wv*3.2+mean*3.);
#if   BH_LITE
  float st=smoothstep(.32,.70,foldFbm(sp));
#else
  float st=smoothstep(.30,.72,mix(foldFbm(sp),foldRidge(sp*1.3+vec2(3.1,7.7)),.5));
#endif
  vec2 cp=vec2(uf*1.2-7.,wv*1.6+sd);
  float cl=foldFbm(cp);
  cl=cl*cl*3.4;
#if BH_LITE
  float gap=1.;
#else
  float gap=smoothstep(.30,.62,foldNoise(vec2(uf*.9+sd*1.7,wv*.35+tauF*.05)));
#endif
  float fade=(1.-smoothstep(wrap*.78,wrap,ang))*smoothstep(-.6,0.,ang);
  vec2 gp=vec2((ang-tauF*.085)*rp*2.4,(R-rs)*2.1+mean*5.);
  float grain=foldGrains(gp,float(k)*0.)*smoothstep(.55*rp,1.1*rp,R);
  float dn=fade*(core*(.10+1.8*st)*(.06+1.35*cl)*(.08+1.05*gap)+halo*(.015+.14*st*cl)+1.1*grain*exp(-wv*wv*.16));
  dens+=dn;hsum+=dn*clamp(hot*1.3+.10*core,0.,1.);
 }
 g_foldHeat=hsum/max(dens,1e-4);
 return dens*.8;
}
vec3 foldGas(float heat){
 heat=clamp(heat,0.,1.);
 vec3 c=blackbodyRGB(mix(1400.,11500.,pow(heat,2.4)));
 c/=max(max(c.r,max(c.g,c.b)),1e-3);
 return c*c*(.30+1.7*heat);
}
// Gas ramp that keeps the palette's hue: the blackbody heat ramp sets brightness and whitens the hot core,
// the active palette sets the colour, so each run's palette still shows through the fold.
vec3 foldTint(float heat,float r){
 vec3 gas=foldGas(heat);
 float gl=dot(gas,vec3(.2126,.7152,.0722));
 vec3 pc=palette(clamp(.95-r*.03,.3,.95));
 pc/=max(max(pc.r,max(pc.g,pc.b)),1e-3);
 pc=max(mix(vec3(dot(pc,vec3(.3333))),pc,1.45),vec3(0.));
 pc=mix(pc,vec3(1.),smoothstep(.7,.95,heat)*.35);
 return mix(gas,pc*gl*1.25,.95);
}
vec3 foldEndpoint(float mode,float r){
 vec3 gas=foldGas(g_foldHeat);
 float glow=.45+1.1*g_foldHeat;
 if(mode==1.)return thorneColor(g_foldHeat*1.45)*glow;
 if(mode==6.)return vec3(glow*.72);
 if(mode>=9.5&&mode<10.5)return mixOk(srgbLin(vec3(1.,.42,.14)),srgbLin(vec3(1.,.85,.55)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(mode>=10.5&&mode<11.5)return mixOk(srgbLin(vec3(.42,.60,.95)),srgbLin(vec3(.80,.90,1.)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(mode>8.5&&mode<9.5)return mixOk(srgbLin(vec3(.878,.188,.620)),srgbLin(vec3(.133,.827,.933)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(mode>2.5&&mode<3.5)return vec3(glow);
 if(mode>=BH_FIRST_NEW_PALETTE)return newPaletteHue(mode,clamp(1.3-r*.06,0.,1.))*1.8*glow;
 // psychedelic and synthwave: their own hues, or they look like stylized here
 if(mode>6.5&&mode<7.5)return mixOk(srgbLin(vec3(.10,.75,.45)),srgbLin(vec3(.80,.40,1.)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(mode>7.5&&mode<8.5)return mixOk(srgbLin(vec3(1.,.10,.65)),srgbLin(vec3(1.,.70,.12)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(mode<.5||mode>6.5)return foldTint(g_foldHeat,r)*1.6;
 return gas*1.6;
}
vec3 foldColor(float r){
 vec3 c=foldEndpoint(u_pal_a,r);
 if(u_pal_mix>.001)c=mixOk(c,foldEndpoint(u_pal_b,r),u_pal_mix);
 return c;
}
// Compress UV through X-ray color temperatures into the visible range.
// Preserve the chosen art palette unless a thermal mode is active.
vec3 streamColor(float r,float heat){
 g_foldHeat=heat;
 vec3 tint=foldColor(r);
 float thermal=mix(float(u_pal_a==2.),float(u_pal_b==2.),u_pal_mix);
 if(u_disk_blackbody>.5||thermal>0.){
  float t=clamp(u_temperature*g_model.w*(.75+heat),.05,1.8);
  vec3 rgb=blackbodyRGB(clamp(11000.*t*g_shift,1200.,26000.));
  rgb*=rgb;
  if(u_disk_blackbody>.5)rgb=bbLut(900.*pow(32000./900.,min(t,1.))*g_shift);
  vec3 lit=rgb/max(max(rgb.r,rgb.g),max(rgb.b,.001));
  if(u_disk_blackbody<=.5){
   // The temperature code at the brightness of the blackbody color it replaces.
   vec3 code=thermalCode(1800.*pow(6500./1800.,min(t,1.))*g_shift),w=vec3(.2126,.7152,.0722);
   lit=code*(dot(lit,w)/dot(code,w));
  }
  tint=mix(tint,lit*(.45+heat),max(thermal,u_disk_blackbody));
 }
 return tint*g_beam;
}
vec2 turnDisk(vec2 d,float phase){
 float c=cos(phase),s=sin(phase);
 return vec2(c*d.x-s*d.y,s*d.x+c*d.y);
}
// Periodic in azimuth. Twist the sampling frame with radius to
// stretch a turbulent field into short sheared spirals.
float diskFray(vec2 dir,float u,float phase){
 vec2 q=turnDisk(dir,.71*u-phase);
 return foldFbm(q*3.85+vec2(g_foldSeed*.31,1.1*u))-.5;
}
// Re-shade the thin-disk emission `de` at plane point p (normal n, radius r) with the folded look.
vec3 foldDisk(vec3 de,vec3 p,vec3 n,float r,float patches,float knots){
 float fs=foldStrength();
 g_foldTime=40.+(u_fold.z-40.)*g_model.z;
 if(fs<=0.)return de;
 float lum=dot(de,vec3(.2126,.7152,.0722));
 if(u_pal_a<.5||u_pal_a==7.||u_pal_a==8.){g_foldHeat=clamp(.84-r/(1.9*g_foldR),.16,.72);de=mix(de,foldTint(g_foldHeat,r)*lum,.95*fs);}
 // The plain disk gives way to the debris: it stays near the hole and thins out irregularly with
 // radius and azimuth, so the rim is torn arms and not a round plate.
 vec3 t1=normalize(cross(n,abs(n.y)<.9?vec3(0.,1.,0.):vec3(1.,0.,0.)));
 vec3 t2=cross(n,t1);
 vec2 X=vec2(dot(p,t1),dot(p,t2));
 vec2 ad=normalize(X+vec2(1e-6));
 float torn=.35+.65*foldNoise(ad*2.4+vec2(g_foldSeed*.37,r*.22+g_foldTime*.01));
 float keep=exp(-pow(max(r-.7*g_foldR,0.)/(.9*g_foldR*torn+.3),1.6));
 de*=mix(1.,.40*mix(keep,.8,g_smear),fs);
 // Orbital swirl: the debris shears around the hole, inner gas faster than outer (Keplerian, r^-1.5).
 // Two copies of the pattern, half a cycle apart, are wound forward and cross-faded, so the swirl
 // never stops and never winds up into a tight spiral.
 const float FOLD_CYCLE=45.;
 float p1=fract(g_foldTime/FOLD_CYCLE),p2=fract(g_foldTime/FOLD_CYCLE+.5);
 float sh=pow(g_foldR/max(r,.5*g_foldR),1.5);
 float a1=-1.5*p1*sh,a2=-1.5*p2*sh;
 vec2 Xa=vec2(cos(a1)*X.x-sin(a1)*X.y,sin(a1)*X.x+cos(a1)*X.y);
 vec2 Xb=vec2(cos(a2)*X.x-sin(a2)*X.y,sin(a2)*X.x+cos(a2)*X.y);
#if BH_MULTI
 // Only sample the second winding near the phase reset. The other
 // winding is halfway through its orbit as the first wraps.
 float wa=smoothstep(.015,.155,min(p1,1.-p1));
#if BH_SCENE==2
 if(remnantDisk()){wa=sin(PI*p1);wa*=wa;}
#endif
#else
 float wa=sin(3.14159265*p1);wa*=wa;
#endif
 float fd=0.,energy=0.;
 // Skip both filament samples inside the fully averaged core.
 for(int j=g_smear>=1.?2:(wa==0.?1:0);j<(wa==1.?1:2);j++){
  float density=foldDens(j==0?Xa:Xb)*(j==0?wa:1.-wa);
  fd+=density;
  energy+=density*g_foldHeat;
 }
 g_foldHeat=energy/max(fd,1e-4);
 // Azimuthal mean of unresolved orbits. Average emissivity before
 // applying the observer shift, retaining a smooth, filled inner flow.
 float mean=1./(1.+pow(r/(1.16*g_foldR),4.));
 fd=mix(fd,mean,g_smear);
 float heat=mix(g_foldHeat,.18+.55*mean,g_smear);
 float light=patches*fd*.75;
#if BH_MULTI
 float extra=knots; // shadePlane has already averaged the orbiting component
#else
 float extra=knots*(1.-g_smear);
#endif
 heat=mix(heat,.44,extra/max(light+extra,.001));
 de=patches*de+u_disk_emission*(light+extra)*fs*streamColor(r,heat);
 return de;
}

#endif
#if BH_SCENE==0 || BH_SCENE==2 || BH_SCENE==6 || BH_SCENE==4
// Every later disk_color() call in the single scene reads through the fold.
vec3 disk_color_folded(vec3 p,vec3 diskN,float drama){
 g_foldR=u_fold.y;g_foldSeed=u_fold.w;
#if BH_SCENE==2
 selectDisk(2);
#elif BH_SCENE==0
 if(u_flow<.5){
  selectDisk(0);
#ifdef BH_KERR
  if(g_kerr_g>0.)g_model.x=u_kerr_edge;
#endif
 }
#endif
 vec3 c=disk_color(p,diskN,drama);
 float r=length(p);
 g_dz=abs(dot(g_photon,diskN));
#if BH_SCENE==0 || BH_SCENE==2
 {
  vec2 d=toDiskLocal(p,diskN).xy/max(r,.001);
  float width=max(g_dout-diskInner(),.1);
  // Orbits too fast to resolve average out, streaks and all.
  // The factor keeps the exposure the looks were tuned at.
  // The folded filaments keep the disk's colors and light. Where the orbits
  // are slow enough to resolve every clump, they are averaged instead, so that
  // nothing tears, and the streaks carry the motion. The streaks fade where
  // orbits are too fast to resolve; their mean is about one.
  float resolved=diskAverage(r);
  g_smear=max(resolved,1.-smoothstep(0.,.1,resolved));
  if(u_flow<.5&&foldStrength()>0.)c=foldDisk(c,p,diskN,r,1.,0.);
  // An averaged disk has no dark gaps between clumps; keep the tuned exposure.
  c*=mix(1.,.55,g_smear-resolved);
  c*=mix(.62+.33*quasarStreaks(d,r,(r-diskInner())/width,width,g_fw*length(g_cam-p),(u_fold.z-40.)*g_model.z*.5),1.,resolved);
 }
#else
 if(u_flow<.5&&foldStrength()>0.)c=foldDisk(c,p,diskN,r,1.,0.);
#endif
#if BH_SCENE==0 || BH_SCENE==2 || BH_SCENE==4 || BH_SCENE==6
 g_cov=1.;
 if(u_flow<.5){
  // Only disturb the two edges. A fully opaque crossing out to the
  // last grain cut a black circle out of the background sky.
  float width=max(g_dout-diskInner(),.1);
  float u=(r-diskInner())/width;
  if(u<.18||u>.58){
   vec2 dir=toDiskLocal(p,diskN).xy/max(r,.001);
   // A time-averaged disk has a time-averaged rim: no torn edge on a smooth
   // interior.
   float fray=diskFray(dir,u,(u_fold.z-40.)*g_model.z*.059)*(1.-g_smear);
   float inner=smoothstep(0.,min(.13*width,.84)*(.85+fray),r-diskInner());
   float outer=1.-smoothstep(.58,.74+.26*smoothstep(-.22,.25,fray),u);
   // Return premultiplied radiance for the same coverage used by transmission.
   g_cov=inner*outer;
   c*=g_cov;
  }
#if BH_SCENE==2
  // Refill the single-hole sheet from outside in. The weak, trailing
  // pair of streams vanishes completely when the cavity closes.
  float age=u_gw2.x-u_gw2.y;
  float fill=smoothstep(1.5,12.,age);
  vec2 xy=p.xy/max(r,.001);
  vec2 arm=turnDisk(xy,(u_rotation<0.?-1.:1.)*(2.3*log(max(r,1.))-.24*age));
  float streams=pow(abs(arm.x),8.);
  float front=mix(min(.68*g_dout,u_scn.y/u_fx.w),diskInner(),fill);
  float wake=1.-smoothstep(1.5,14.,age);
  float mask=mix(smoothstep(front-1.9,front+.9,r),1.,fill);
  mask=mix(mask,1.,.23*streams*wake);
  g_cov*=mask;
  c*=mask*(1.+wake*(.22*streams+.08*arm.y));
#endif
  c*=sqrt(g_supply);
 }
#endif
 return c;
}
#if BH_SCENE!=2
#define disk_color(p,n,d) disk_color_folded(p,n,d)
#endif
#endif
// Convert a world-space sample to the local Schwarzschild-radius units used
// by flow_sample. Keep this shared by both integrators.
vec3 flow_local_position(vec3 world,vec3 center,float rs){
 return (world-center)/max(rs,1e-6);
}
// Optional volumetric flows are sampled only in the rich integrator. The
// legacy disk path remains the plane-crossing code above, unchanged.
vec3 flow_sample(vec3 p,float rs,float dt,float drama){
 if(u_flow<.5)return vec3(0.);
 float r=length(p);
 float isco=max(u_isco,1e-4);
 if(r<isco||r>g_dout+g_soft)return vec3(0.);
 if(u_flow>2.5){
  // Quasi-spherical emission follows an inverse-square radial profile.
  float radial=1./max(r*r,1.);
  radial=pow(radial,mix(1.5,.5,u_flow_extent)); // extent .5 preserves inverse square
  return disk_color(vec3(r,0.,0.),vec3(0.,0.,1.),drama)*radial*dt*2.2;
 }
 float h=max(.12, u_flow_extent* (u_flow>1.5 ? .9 : .48) * r);
 float vertical=exp(-p.z*p.z/(h*h));
 float radial=pow(3./max(r,isco),u_flow>1.5?.35:1.15);
 float dim=(u_flow>1.5?.20:.60);
 vec3 emitted=disk_color(p,vec3(0.,0.,1.),drama)*vertical*radial*dim*dt*2.0;
 if(u_flow>1.5){
  // A RIAF is intentionally less efficiently radiating and less strongly
  // Doppler-brightened on the approaching (+y) side than the thin disk.
  float approach=clamp(p.y/max(length(p.xy),.001),-1.,1.);
  emitted*=1.-.30*max(approach,0.);
 }
 return emitted;
}
// Jet picks up the palette so it tracks the rest of the scene instead of a
// fixed blue. Sampled at a hot temperature so it sits at the bright stop.
vec3 jet_tint(){
 if(u_pal_a==1.)return thorneColor(.86);
 Stop s0,s1,s2,s3;paletteStops(u_palette,s0,s1,s2,s3);
 Stop hot=stopAHue(s2,s3,.85);
 float active_h=u_palette_phase+u_time*u_palette_rate*1.5;
 hot.h=fract(hot.h+active_h);
 vec3 c=hsl2rgb(vec3(hot.h,.9,.58));
 // Physical colour modes: relativistic jets are non-thermal synchrotron
 // emission, cool blue-white, not part of the blackbody disk palette.
 // Ember (10) and frost (11) keep their own warm / steel-blue identity;
 // the Cygnus test is bounded so it cannot swallow the higher ids. Ranges
 // are contiguous (>=9.5, >=10.5) so no value falls into a gap, and frost
 // is capped at <11.5 so a future id does not inherit its tint.
 if(u_pal_a>=9.5&&u_pal_a<10.5)return srgbLin(vec3(1.,.62,.30))*1.3;
 if(u_pal_a>=10.5&&u_pal_a<11.5)return srgbLin(vec3(.62,.78,1.))*1.2;
 if(u_pal_a>8.5&&u_pal_a<9.5)return srgbLin(vec3(.133,.827,.933))*1.3;
 if(u_pal_a>7.5)return vec3(.35,.95,1.);
 if(u_pal_a>6.5)return hsl2rgb(vec3(fract(u_time*.05+u_palette_phase),.95,.6));
 return (u_pal_a<.5)?c:(u_pal_a<3.5&&u_pal_a>2.5)?vec3(1.):(u_pal_a>5.5)?vec3(1.,.72,.42):vec3(.55,.72,1.);
}
// Optically thin phenomenological synchrotron outflow, units rs and rs/c.
// beta=.65 (Gamma=1.316); knot pattern travels with the same bulk speed.
// Gaussian spine + faint sheath, parabolic collimation becoming conical.
const float JET_BETA=.65;
#if BH_SCENE==6
// Quasar: the jet-forward scene. Brighter and wider at the base, with fewer,
// softer knots (the quadrature below takes 16-32 samples along a long path, so
// the single-scene spacing of 5 aliased into rings).
const float JET_EMISSIVITY=.12;
// Gain for views away from the jet axis; a jet seen end-on (blazar) integrates a
// long path and keeps the single-scene emissivity so it does not white out.
const float JET_SIDE_GAIN=15.;
const float JET_KNOT_CONTRAST=.9;
const float JET_WIDTH_EXTRA=.39;
#else
const float JET_EMISSIVITY=.12;
const float JET_KNOT_CONTRAST=1.8;
const float JET_WIDTH_EXTRA=0.;
#endif
const float JET_HELIX_AMPLITUDE=.10;
const float JET_FILAMENT_AMPLITUDE=.12;
const float JET_COLLIMATION=8.;
const float JET_BASE=1.5;
float jet_width(float h){
 float opening=tan(radians(u_jet_opening));
 return .16+opening*sqrt(h*(h+JET_COLLIMATION));
}
// Ejection events, as in the cell renderer (src/bh_jet_knots.h; keep in step).
// A knot is a function of its launch time q = t - h/v alone, so it only travels
// outward, whatever the camera does. Each stretch of launch time holds one
// event of its own moment, strength and size, about one in sixteen a larger
// outburst. The two jets have their own salts and speeds, and nothing repeats.
// Negative q is fine: int to uint keeps the bit pattern (GLSL ES 3.00 5.4.1).
uint jk_hash(uint x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);}
float jk_r(uint x){return float(x>>8)*(1./16777216.);}
vec2 jk_train(float q,float cad,uint salt){ // x: light, y: how much it swells
 float c=floor(q/cad);vec2 o=vec2(0.);
 for(int j=-1;j<=1;j++){
  uint h=jk_hash(uint(int(c)+j)*2654435761u^salt),g=jk_hash(h),m=jk_hash(g);
  bool burst=(m&15u)==0u;
  float p=jk_r(g),w=cad*(.07+.09*jk_r(m))*(burst?2.:1.);
  float d=(q-(c+float(j)+.2+.6*jk_r(h))*cad)/w;
  o+=exp(-d*d)*vec2(burst?6.:.5+3.*p*p,burst?1.2:.1+.5*p);}
 return o;
}
uint jk_salt(float side){return uint(mod(u_seed,65521.))*40503u^(side<0.?0x5bd1e995u:0x27d4eb2fu);}
float g_jetReach=0.; // height of a lobed jet's end; 0: no lobes
float g_jetFrame=0.; // the quasar beams' longest end in this frame; 0: no limit
vec3 jet_emission(vec3 p,vec3 axis,vec3 photon){
 float signedHeight=dot(p,axis),h=abs(signedHeight),r=length(p);
 if(h<JET_BASE||r<=1.||h>4.*u_jet_len)return vec3(0.);
 vec3 e=normalize(cross(axis,abs(axis.z)<.9?vec3(0,0,1):vec3(0,1,0)));
 vec3 f=cross(axis,e);
#if BH_SCENE==6
 float sideView=smoothstep(.3,.55,1.-abs(dot(photon,axis)));
 float width=jet_width(h)+JET_WIDTH_EXTRA*sideView;
#else
 float width=jet_width(h);
#endif
 // Knots and their swelling, by launch time; the far jet is a little slower.
 float side=signedHeight<0.?-1.:1.;
 // Most samples of a bent path pass far from the jet: no knots to draw there.
 vec2 kn=length(p-axis*signedHeight)<3.*width+.3?jk_train(u_time-h/(side<0.?6.5:7.4),1.1,jk_salt(side)):vec2(0.);
 width*=1.+.25*min(kn.y,1.2);
 float phase=h*.45-u_time*.18+mod(u_seed,1021.)*.01+(side<0.?2.4:0.);
 vec2 q=vec2(dot(p,e),dot(p,f))/width-JET_HELIX_AMPLITUDE*vec2(cos(phase),sin(phase));
 float rho=length(q),spine=exp(-3.*rho*rho);
 float sheath=.16*exp(-12.*(rho-.85)*(rho-.85));
#if BH_SCENE==6
 float knotContrast=mix(1.8,JET_KNOT_CONTRAST,sideView);
#else
 const float knotContrast=JET_KNOT_CONTRAST;
#endif
 float knots=.9+.6*knotContrast*min(kn.x,3.)*exp(-rho*rho);
 float filaments=1.+JET_FILAMENT_AMPLITUDE*sin(q.x*9.+phase)*sin(q.y*7.-phase*.7);
 float fade=smoothstep(JET_BASE,4.,h)*exp(-h/max(u_jet_len,.01))*(.3+.7/(1.+h*.12));
 fade*=1.-smoothstep(3.*u_jet_len,4.*u_jet_len,h);
 vec3 tip=vec3(0.);
 if(g_jetReach>0.){
  // A radio galaxy: the beam stops at a hot spot inside the lobe it inflates.
  float reach=g_jetReach,wide=.17*reach;
  float across=length(p-axis*signedHeight);
  vec2 l=vec2(across,h-.86*reach)/vec2(wide,1.4*wide),c=vec2(across,h-reach)/(.05*reach);
  float shell=exp(-dot(l,l)*dot(l,l))*(.55+.45*smoothstep(.35,1.,dot(l,l)));
  tip=JET_EMISSIVITY*(jet_tint()*.035*shell+vec3(.95,.97,1.)*1.6*exp(-dot(c,c)));
  fade*=1.-smoothstep(.97*reach,1.03*reach,h);
 }
 vec3 velocity=axis*(signedHeight<0.?-JET_BETA:JET_BETA);
 float doppler=sqrt(1.-JET_BETA*JET_BETA)/max(1.-dot(velocity,photon),.001);
 float asymmetry=mix(1.,signedHeight>=0.?1.5:.5,u_jet_asymmetry);
 vec3 tint=mix(jet_tint(),vec3(1.),.8*spine*exp(-h/max(u_jet_len,.01)));
 // Sparse launch events with a finite ballistic lifetime. The monotone
 // trajectory h=base+v0*age-a*age^2/2 is inverted to find ONE nearest
 // launch, so particle count does not add a loop to the ray quadrature.
 // Acceleration is an artistic constant over this short outflow segment;
 // particles fade before their turning point (not a GR orbit integrator).
#if BH_SCENE==6
 float jetGain=mix(1.,JET_SIDE_GAIN,sideView);
#else
 const float jetGain=1.;
#endif
 vec3 base=jetGain*JET_EMISSIVITY*tint*(spine+sheath)*knots*filaments*fade*asymmetry*
           transportG4(doppler,1.-1./r);
 // Quasar glare (quasar scene only): the jet-base radiance carries the same
 // distance gain as the disk core, concentrated near the base. Gain 1 leaves
 // this factor at exactly 1.
 if(u_quasar_glare>0.)
  base*=mix(1.,u_quasar_glare,exp(-h/max(4.,.25*u_jet_len)));
 base+=tip;
 if(u_ejecta<=0.||u_ejecta_rate<=0.)return base;
 const float launchSpeed=.8, deceleration=.003, cadence=8., lifetime=96.;
 float travel=(launchSpeed-sqrt(max(launchSpeed*launchSpeed-
              2.*deceleration*(h-JET_BASE),.0001)))/deceleration;
 float time=u_time*u_ejecta_rate;
 float event=floor((time-travel)/cadence+.5);
 float age=time-event*cadence;
 float alive=smoothstep(0.,4.,age)*(1.-smoothstep(72.,lifetime,age));
 float height=JET_BASE+launchSpeed*age-.5*deceleration*age*age;
 float speed=max(0.,launchSpeed-deceleration*age);
 float random=skyHash(vec3(mod(event,65521.),mod(u_seed,8191.),signedHeight<0.?7.:3.));
 // A compact clump with finite support is zero at event-cell boundaries.
 // Its transverse offset expands with the existing jet opening angle.
 vec2 offset=q-vec2(random-.5,fract(random*17.)-.5)*1.4;
 float axial=(h-height)/1.1;
 float clump=max(0.,1.-dot(offset,offset)*5.-axial*axial);
 clump*=clump*alive/(1.+.025*max(age,0.));
 // Sparse support: empty samples need no second Doppler/transport evaluation.
 if(clump<=0.)return base;
 vec3 ejectVelocity=axis*(signedHeight<0.?-speed:speed);
 float ed=sqrt(max(1.-speed*speed,.01))/max(1.-dot(ejectVelocity,photon),.001);
 float shift=clamp(.15*(ed-1.),-.2,.35);
 vec3 ejectTint=jet_tint()*vec3(1.-shift,1.,1.+shift);
 return base+JET_EMISSIVITY*ejectTint*clump*u_ejecta*(1.+u_ejecta_burst)*
             fade*asymmetry*transportG4(ed,1.-1./r);
}
#if BH_SCENE==6||BH_SCENE==4
// Wind of a quasar without jets: gas lifted off the disk on both sides in a
// wide hollow cone, in threads that move out and trail the rotation. Speed and
// opening after the absorption lines of such quasars; the brightness is
// scaled for display. Units rs.
const float WIND_REACH=34.,WIND_FLARE=.72,WIND_BETA=.2;
vec3 quasarWind(vec3 p,vec3 axis,vec3 photon){
 float z=dot(p,axis),h=abs(z),r=length(p);
 if(h<.3||r>WIND_REACH)return vec3(0.);
 vec3 q=p-axis*z;
 float R=max(length(q),1e-3),foot=R-WIND_FLARE*h;
 float sheet=smoothstep(3.,5.,foot)*(1.-smoothstep(7.,13.,foot));
 if(sheet<=0.)return vec3(0.);
 vec3 e=normalize(cross(axis,abs(axis.z)<.9?vec3(0,0,1):vec3(0,1,0)));
 float turn=atan(dot(q,cross(axis,e)),dot(q,e))+1.5*log(1.+.3*h)-.12*u_time;
 vec2 c=vec2(cos(turn),sin(turn))*(z<0.?1.:1.07)+(z<0.?17.:3.);
 float path=1.23*h,flow=path-1.6*u_time*u_ejecta_rate;
 float ridge=1.-abs(2.*noise(c*6.+vec2(foot*.19,path*.03))-1.);
 float threads=ridge*ridge*ridge*ridge;
 float clumps=noise(vec2(flow*.17+c.x*2.3,foot*.33+c.y*2.3));
 float density=sheet*(.04+threads*threads)*(.25+1.9*clumps*clumps);
 density*=smoothstep(.3,2.,h)*exp(-path/17.)*(1.-smoothstep(.6*WIND_REACH,WIND_REACH,r))
          *smoothstep(8.,18.,distance(p,g_cam)); // clear air round the camera
 vec3 heading=normalize(axis*(z<0.?-1.:1.)+WIND_FLARE*q/R);
 float shift=sqrt(1.-WIND_BETA*WIND_BETA)/(1.-WIND_BETA*dot(heading,photon));
 vec3 tint=mix(vec3(1.,.80,.58),vec3(.36,.58,1.),smoothstep(2.,20.,path));
 return tint*density*shift*shift*shift;
}
#endif
// Corona colour: the thermal bremsstrahlung peak of a hot corona sits at the
// hard X-ray edge and lands at the short end of the visible band, so
// u_corona_temp shifts a blue-white base toward the cool end of the blackbody
// locus using the artistic colour fit. Independent of the
// disk temperature option: the corona is a separate component.
vec3 corona_color(float r){
 float k=mix(9500.,2400.,.8*(1.-clamp(.5*u_corona_temp,0.,1.)));
 return mix(blackbodyRGB(k),vec3(1.),.35)*(1.+.15*smoothstep(1.2,3.,u_corona_temp));
}
// Corona emission at a local (r_s units) point p inside a bounded step dt.
// Optically thin: brightness is proportional to u_corona and to the path
// length, and it falls off radially (hot gas concentrated at the ISCO) with
// a vertical Gaussian so the halo extends above and below the disk plane.
// The caller supplies the local frame: world->hole position, the hole's r_s.
// The caller must gate on if(u_corona>0.) so the default costs nothing.
vec3 corona_sample(vec3 p,float dt){
 float isco=max(u_isco,1e-4);
 float r=length(p.xy);
 float rmax=u_isco+u_corona_extent*u_isco;   // ISCO-unit extent
 if(r<isco||r>rmax)return vec3(0.);
 float radial=exp(-max(r-isco,0.)/max(u_corona_extent*u_isco,1e-3));
 float h=max(.35,u_corona_extent*u_isco*.4);
 float vertical=exp(-p.z*p.z/(h*h));
 float radial2=1./max(r*r,1.);
 return corona_color(r)*u_corona*radial*radial2*vertical*dt*1.8;
}
// Jet colour. u_jet_color is a float id: 0 auto / 1 palette (both track the
// disk palette via jet_tint()), 2 blue, 3 white, 4 orange, 5 cyan (fixed,
// non-thermal, and CONSISTENT across palettes). The fixed colours are
// multiplied by 1.3 so they sit at the same linear radiance as the palette
// branch instead of reading as a dim, desaturated smear.
vec3 jet_color(){
 float id=floor(u_jet_color+.5);
 if(id<1.5)return jet_tint();
 if(id<2.5)return srgbLin(vec3(.20,.55,1.0))*1.3;
 if(id<3.5)return vec3(.92,.96,1.0);
 if(id<4.5)return srgbLin(vec3(1.0,.55,.18))*1.3;
 return srgbLin(vec3(.133,.827,.933))*1.3;
}
// Two thin collimated beams along +-axis (the disk normal), rendered from the
// ray's closest approach to the axis line (unlensed straight-ray approximation).
// This replaces a screen-fixed cone test (smoothstep on |dot(ray,axis)|) that
// painted a large ellipse wherever the view direction was within ~13 degrees of
// the axis, textured by screen-space noise: the "searchlight with large dots"
// artifact reported on laptop-b (an Intel + NVIDIA laptop) 2026-09-28 in ALL
// colour modes.
//
// Closest approach selects one pole. Summing opposite velocities at the
// same position would cancel the linear beaming term.
// Pure: no side effects, no dependence on main()'s state.
vec3 jet_lobes(vec3 cam,vec3 ray,vec3 axis0){
 // slow precession of the jet around the disk normal (option-controlled now:
 // u_jet_precess==0 keeps the axis fixed, 1 is the ~5-degree wobble)
 vec3 e1=normalize(cross(axis0,abs(axis0.x)<.9?vec3(1.,0.,0.):vec3(0.,1.,0.))),e2=cross(axis0,e1);
 float sw_r=u_jet_sweep_rate>0.?u_jet_sweep_rate:.045,sw_a=u_jet_sweep_amp>0.?u_jet_sweep_amp:.09*u_jet_precess;
 vec3 axis=normalize(axis0+sw_a*(cos(u_time*sw_r)*e1+sin(u_time*sw_r)*e2));
 vec3 uc=normalize(cam);               // direction from the hole to the camera
 vec3 col=jet_color();
 float b=dot(ray,axis);
 float den=1.-b*b;
 if(den<1e-4)return vec3(0.);
 float pole=smoothstep(.01,.18,den);   // gentler floor: a view within ~15 deg of the axis still shows both lobes
 float d=dot(ray,cam),e=dot(axis,cam);
 float t=(b*e-d)/den;                  // distance along the ray to closest approach
 if(t<0.)return vec3(0.);
 float sa=(e-b*d)/den;                 // signed height along the jet axis at closest approach
 float h=abs(sa);
 if(h<3.2||h>max(60.,u_jet_len*4.))return vec3(0.);
 vec3 q=cam+t*ray-sa*axis;
 float w=max(.22+.07*h,tan(radians(u_jet_opening))*h)*u_jet_width; // configured conical half-angle x width multiplier
 w*=(1.0+0.6*(1.0-pole));                  // widen slightly near pole-on views
 vec3 acc=vec3(0.);
 {
  float sf=sign(sa);
  float toward=dot(normalize(sf*axis),uc);  // +1 = this lobe points at the camera
  float beam=clamp(1.0+u_jet_beaming*0.55*toward,0.30,1.90);
  float prof=exp(-dot(q,q)/(w*w));
  if(u_enh>.5){
   // enhanced: a spine inside a wider, fainter sheath, so a jet seen from
   // the side has a cross-section instead of reading as a flat bar
   float w2=w*2.6;
   prof=.75*prof+.35*exp(-dot(q,q)/(w2*w2));
  }
  // Ejections streaming outward, each jet with its own.
  float knots=.45+.45*min(jk_train(u_time-h/(sf<0.?6.5:7.4),1.1,jk_salt(sf)).x,2.5);
  float fade=smoothstep(3.2,5.5,h)*exp(-h/u_jet_len);
  float near=smoothstep(1.,7.,t);           // no hard cut where the closest approach passes the camera
  float poleBrightness=mix(1.,sf>0.?1.5:.5,u_jet_asymmetry);
  acc+=col*prof*knots*fade*pole*near*beam*poleBrightness;
 }
 return acc;
}
// Legacy name kept for the traceMulti light path, which resolves to the two-
// lobe evaluator now.
vec3 jet_glow(vec3 cam,vec3 ray,vec3 axis0){return jet_lobes(cam,ray,axis0);}
// Zero velocity and acceleration at each envelope endpoint.
float ease5(float a,float b,float x){float t=clamp((x-a)/(b-a),0.,1.);return t*t*t*(t*(t*6.-15.)+10.);}


// ---- scene extras (presets): dusty torus, companion star and gas stream ----
// Straight-ray approximations (no lensing): artistic, not geodesic.
// Dusty torus: an elliptical-section ring around the disk axis; returns
// (emission rgb, optical depth in .w) accumulated along the ray.
vec4 torusAlong(vec3 cam,vec3 ray,vec3 axis){
 float tmax=length(cam)*2.+u_torus_r*2.;
 float dt=tmax/20.,tau=0.;vec3 em=vec3(0.);
 for(int i=0;i<20;i++){
  vec3 p=cam+ray*(dt*(float(i)+.5));
  float z=dot(p,axis);float rho=length(p-axis*z);
  float dr=(rho-u_torus_r)/(.17*u_torus_r),dz=z/(.13*u_torus_r);
  float d=exp(-(dr*dr+dz*dz));
  tau+=d*dt*.06;
  em+=d*dt*.032*vec3(.62,.30,.16)*(.6+.4*exp(-rho/(u_torus_r*.9)));
 }
 return vec4(em,tau);
}
// ---- Companion star and its Roche-lobe-overflow stream (microquasar look) ----
// Both are traced along the SAME bent ray the disk uses (they are tested on each
// integration step of the geodesic loop), so the star is lensed like everything
// else: it smears into arcs and forms a secondary image near the photon ring
// when it is behind the hole, is hidden by the hole, and is dimmed by the disk
// it is seen through. Cost is paid only when u_comp > 0. Everything is a pure
// function of u_time and u_seed: no state, no per-frame allocation.
//   star   : hot blue supergiant, a prolate ellipsoid stretched toward the hole
//            (tidal elongation), limb darkened, gravity darkened at the inner
//            Lagrange point, with a soft glow in the scene's bloom colour.
//   stream : a continuous tube that leaves the star's inner Lagrange point, is
//            swept ahead of the orbit as it falls inward (angular momentum is
//            conserved, so it winds forward faster than the star moves), tapers,
//            and ends in a hot impact region at the disk edge.
vec3 g_cEx=vec3(1.,0.,0.),g_cEy=vec3(0.,1.,0.),g_cEz=vec3(0.,0.,1.),g_cC=vec3(0.),g_cA=vec3(1.,0.,0.);
vec3 g_cStar=vec3(0.),g_cMid=vec3(0.),g_cGas=vec3(0.),g_cHot=vec3(0.),g_cGlow=vec3(0.),g_cP1=vec3(0.);
float g_cRs=1.,g_cR0=1.,g_cR1=1.,g_cTh=0.,g_cSig=1.,g_cPix=0.,g_cFade=1.,g_cRmin=0.,g_cZmax=1.;
const float COMP_LEAD=1.5;       // how far ahead of the star the stream lands on the disk edge (rad)
float g_cElong=1.14;             // semi-axis of the star toward the hole / its radius (per launch)
uniform vec2 u_star;             // companion star: colour temperature (K), radius scale; 0 = pick from the seed
float g_cT=6000.;                // star colour temperature (K), used for surface texture strength
// Inverse of toDiskLocal: disk-local vector -> world.
vec3 fromDiskLocal(vec3 q,vec3 n){
 vec3 cz=cross(n,vec3(0.,0.,1.));
 if(length(cz)<1e-5)return n.z<0.?vec3(q.x,-q.y,-q.z):q;
 vec3 ax=normalize(cz);
 float ang=acos(clamp(n.z,-1.,1.)),c=cos(ang),s=sin(ang);
 return q*c-cross(ax,q)*s+ax*dot(ax,q)*(1.-c);
}
// The companion lives in the disk plane, so it is built there from the disk
// frame. Basis vectors must be mapped FROM disk space into world space;
// the inverse transform would reflect the tilt and detach the stream.
void compInit(vec3 cam,vec3 diskN){
 float R=u_disk_out*1.7;
 g_cEx=fromDiskLocal(vec3(1.,0.,0.),diskN);g_cEy=fromDiskLocal(vec3(0.,1.,0.),diskN);g_cEz=cross(g_cEx,g_cEy);
 g_cSig=u_rotation<0.?-1.:1.;                         // orbits the way the disk turns
 float ph0=6.2831853*fract(sin(mod(u_seed,6283.185)*12.9898)*43758.5453);
 g_cTh=ph0+g_cSig*u_time*.035;
 // Per-launch star: radius and colour temperature both vary, and the tidal
 // stretch is stronger than the old fixed 1.14 so the star reads as being
 // pulled apart rather than as a slightly squashed ball.
 float hSz=fract(sin(mod(u_seed,7919.)*45.233)*19117.31);
 float hTk=fract(sin(mod(u_seed,4423.)*78.233)*37139.73);
 float hEl=fract(sin(mod(u_seed,6151.)*31.717)*21499.37);
 g_cRs=R*(.085+.105*hSz)*(u_star.x>0.?u_star.y:1.);                    // 0.65x .. 1.8x of the old .13
 g_cElong=1.22+.55*hEl;                      // 1.22 .. 1.77 toward the hole
 float starT=u_star.x>0.?u_star.x:3100.+21400.*hTk;   // catalog or class temperature, else 3,100 K .. 24,500 K
 g_cT=starT;
 g_cC=R*(cos(g_cTh)*g_cEx+sin(g_cTh)*g_cEy);
 g_cA=-normalize(g_cC);
 g_cR0=R-g_cRs*1.0;                                   // stream leaves the star's near side
 g_cR1=u_disk_out*.97;                                // and lands on the disk edge
 float ph1=g_cTh+g_cSig*(COMP_LEAD+.14);
 g_cP1=g_cR1*(cos(ph1)*g_cEx+sin(ph1)*g_cEy);
 g_cRmin=g_cR1-g_cRs*1.3;g_cZmax=g_cRs*1.5;
 g_cPix=g_fw*max(length(cam-g_cC),1.);
 g_cFade=smoothstep(.5,3.,length(cam-g_cC)/g_cRs)*clamp(u_comp,0.,1.);   // option strength; fades out if a camera path passes close
 // colours: the star stays a hot blue-white supergiant tinted by the active palette;
 // the gas runs from the star's colour to the palette's hot colour and is kept saturated.
 vec3 bluish=srgbLin(vec3(.56,.74,1.));
 if(u_pal_a>8.5&&u_pal_a<9.5){
  vec3 cy=srgbLin(vec3(.133,.827,.933)),mg=srgbLin(vec3(.878,.188,.620));
  g_cStar=mixOk(blackbodyRGB(starT),cy,.35);g_cGas=mg;
  g_cHot=satBoost(mixOk(mg,srgbLin(vec3(1.,.55,.80)),.35),1.2);
 }else if(u_pal_a>=9.5&&u_pal_a<10.5){
  // ember: warm amber star tint, gas and hot stop on the palette's warm ramp
  vec3 warm=srgbLin(vec3(1.,.62,.30));
  g_cStar=mixOk(blackbodyRGB(starT),warm,.35);g_cGas=warm;
  g_cHot=satBoost(mixOk(warm,srgbLin(vec3(1.,.88,.60)),.45),1.2);
 }else if(u_pal_a>=10.5&&u_pal_a<11.5){
  // frost: steel-blue star tint, gas and hot stop on the palette's cool ramp
  vec3 cool=srgbLin(vec3(.62,.78,1.));
  g_cStar=mixOk(blackbodyRGB(starT),cool,.35);g_cGas=cool;
  g_cHot=satBoost(mixOk(cool,srgbLin(vec3(.88,.94,1.)),.45),1.2);
 }else{
  // the gas takes the colour of the disk it falls onto: sample that palette's own disk
  // colour (receding side, mid heat) and keep only its hue and saturation
  vec3 warm=palTint(u_pal_a,.55,1.,.85,u_disk_out*.75,-.6,.55,0.,0.);
  vec3 hotc=palTint(u_pal_a,1.,1.,.85,u_disk_out*.75,-.6,.9,0.,0.);
  if(u_pal_mix>.001){warm=mixOk(warm,palTint(u_pal_b,.55,1.,.85,u_disk_out*.75,-.6,.55,0.,0.),u_pal_mix);hotc=mixOk(hotc,palTint(u_pal_b,1.,1.,.85,u_disk_out*.75,-.6,.9,0.,0.),u_pal_mix);}
  // Temperature dominates; a little palette mix keeps it in the scene, but not
  // so much that every star comes out the same white.
  g_cStar=mixOk(blackbodyRGB(starT),jet_tint(),.16);
  g_cGas=satBoost(warm/max(max(warm.r,max(warm.g,warm.b)),1e-3)*.85,(u_pal_a>2.5&&u_pal_a<3.5)?1.:2.);
  g_cHot=satBoost(hotc/max(max(hotc.r,max(hotc.g,hotc.b)),1e-3)*1.1,1.25);
 }
 g_cMid=mixOk(g_cStar,g_cGas,(u_pal_a>8.5&&u_pal_a<9.5)?.5:.7);
 g_cGlow=g_cStar*(.10+.22*min(u_bloom,1.2));
}
// One integration step a->b of the bent ray. Adds the star's glow, its limb-darkened
// surface and the stream, attenuated by what the ray already passed (disk, stream).
// Returns true when the star blocks the ray.
bool compSeg(vec3 a,vec3 b,inout vec3 color,inout float trans){
 vec3 sg=b-a;float sl=length(sg);
 if(sl<1e-5)return false;
 // --- star: ellipsoid -> unit sphere (stretch removed along the hole axis)
 vec3 o=(a-g_cC)/g_cRs,d=sg/g_cRs;
 o+=g_cA*dot(o,g_cA)*(1./g_cElong-1.);d+=g_cA*dot(d,g_cA)*(1./g_cElong-1.);
 float dd=dot(d,d),bq=dot(o,d);
 float h=clamp(-bq/dd,0.,1.);
 vec3 q=o+d*h;float dq=length(q);
 if(dq<4.5){
  color+=trans*g_cFade*g_cGlow*(exp(-max(dq-1.,0.)*3.)+.45*exp(-max(dq-1.,0.)*.95))*min(sl/g_cRs,2.)*.5;
  float pw=g_cPix/g_cRs;
  float cov=1.-smoothstep(1.-pw,1.+pw,dq);
  if(cov>.002){
   vec3 n=q/max(dq,1e-4);
   if(dq<1.){float t=clamp((-bq-sqrt(max(bq*bq-dd*(dot(o,o)-1.),0.)))/dd,0.,1.);n=normalize(o+d*t);}
   float mu=clamp(dot(n,-d/sqrt(dd)),0.,1.);
   // A star is a self-lit disc, not a lit ball: the Sun's limb keeps about a third of the centre brightness
   // (linear law), and the limb is cooler and redder because the line of sight only sees the upper layers.
   float limb=1.-.68*(1.-mu);
   float nose=1.-.30*smoothstep(.55,1.,dot(n,g_cA));             // gravity darkening toward L1
   // Surface: convection granulation everywhere, strongest on cool stars, plus dark spot groups on cool ones.
   // The pattern is fixed to the star (the sphere normal) and drifts slowly as it rotates.
   float cool=clamp((9000.-g_cT)/6000.,0.,1.);
   vec2 sp=vec2(atan(n.y,n.x)*2.4+u_time*.012,n.z*5.);
#if BH_SCENE==0 || BH_MULTI
   float gran=foldFbm(sp*3.+vec2(3.7,1.1))-.5;
   float spots=smoothstep(.60,.78,foldFbm(sp*.9+vec2(9.1,4.3)));
#else
   float gran=hash21(floor(sp*6.))-.5;
   float spots=0.;
#endif
   float tex=1.+(.10+.34*cool)*gran*2.-.55*cool*spots;
   vec3 core=g_cStar*5.0;                                        // HDR: the disc clips toward white at the centre
   vec3 rim=g_cStar*vec3(1.18,.80,.52)*3.4;                      // cooler, redder limb
   vec3 surf=mix(rim,core,mu*mu)*limb*nose*tex;
   surf=mix(surf,vec3(dot(surf,vec3(.3333)))*1.25,.30*mu*mu*mu);  // hot centre desaturates
   color+=trans*g_cFade*cov*surf;
   trans*=1.-cov*g_cFade;
   if(cov>.995&&g_cFade>.99){trans=0.;return true;}
  }
 }
 // --- stream: only when the segment is near the orbital plane and inside the shell
 float za=dot(a,g_cEz),zb=dot(b,g_cEz);
 float zmin=(za*zb<0.)?0.:min(abs(za),abs(zb));
 if(zmin<g_cZmax){
  vec3 m=.5*(a+b);
  float rm=length(m-g_cEz*dot(m,g_cEz));
  if(rm-.5*sl<g_cR0+g_cRs*.2&&rm+.5*sl>g_cRmin){
   float dl=sl/6.;                               // 6 samples per step: small beads alias at 4
   float box=dl*dl*.1667;                        // box prefilter, so a thin tube never falls between samples
   float r01=g_cR0-g_cR1;
   for(int j=0;j<6;j++){
    vec3 X=a+sg*((float(j)+.5)/6.);
    vec3 lp=vec3(dot(X,g_cEx),dot(X,g_cEy),dot(X,g_cEz));
    float r=length(lp.xy);
    float s=(g_cR0-r)/r01,sc=clamp(s,0.,1.);
    float edge=smoothstep(-.02,.07,s)*(1.-smoothstep(.97,1.06,s));
    // One unbroken stream with brightness waves running down it: separate
    // beads read as artifacts (maintainer, 2026-12-25).
    float flow=sc*23.-u_time*2.4;
    float beadGain=.86+.09*sin(flow)+.05*sin(flow*2.73+1.3);
    float w=g_cRs*mix(.15,.045,sc);
    float we2=w*w+box;
    vec3 em=vec3(0.);float kab=0.;
    if(edge>.001){
     float ph=g_cTh+g_cSig*(COMP_LEAD*pow(sc,1.7)+.14*sc);
     float dph=g_cSig*(COMP_LEAD*1.7*pow(sc,.7)+.14)*(-1./r01);          // d(phase)/dr along the path
     vec2 u=lp.xy/max(r,1e-3);vec2 cv=vec2(cos(ph),sin(ph));
     float f=atan(u.y*cv.x-u.x*cv.y,dot(u,cv));
     float dperp=r*f/sqrt(1.+r*r*dph*dph);                                // distance to the path
     float dens=exp(-(dperp*dperp*2.2+lp.z*lp.z*1.6)/we2)*(w*w/we2)*edge*beadGain;
     // Cool where it leaves the star, hot where it hits: the gradient runs the
     // whole length now (it used to flatten out at 0.72 and read as one colour).
     vec3 col=satBoost(mix(mix(g_cStar,g_cMid,smoothstep(0.,.18,sc)),g_cGas,smoothstep(.10,.45,sc)),1.35);
     em=col*dens*(.28+.90*pow(sc,1.3));
     kab=dens*.30;
    }
    // hot impact region where the stream meets the disk edge
    // (a flattened splash in the disk plane, longer along the orbit than across it)
    vec3 dp=X-g_cP1;
    vec3 rh=normalize(g_cP1),th=cross(g_cEz,rh)*g_cSig;
    float wr=g_cRs*.30,wt=g_cRs*.62,wz=g_cRs*.17;
    float er=wr*wr+box,et=wt*wt+box,ez=wz*wz+box;
    float hx=dot(dp,rh),hy=dot(dp,th),hz=dot(dp,g_cEz);
    float hd=exp(-(hx*hx/er+hy*hy/et+hz*hz/ez))*sqrt(wr*wr*wt*wt*wz*wz/(er*et*ez));
    em+=g_cHot*hd*1.6;
    color+=trans*g_cFade*em*dl;
    trans*=exp(-kab*dl*g_cFade);
   }
  }
 }
 return false;
}
// Sky constants per palette: nebula scale, base sky color, star tint,
// nebula tint, and interior haze amount.
void palSky(float mode,out float neb,out vec3 base,out vec3 stint,out vec3 ntint,out float haze){
 neb=1.;base=vec3(.002,.003,.007);stint=vec3(1.);ntint=vec3(1.);haze=0.;
 if(mode>=BH_FIRST_NEW_PALETTE){
  float isB=mode==u_pal_b?1.:0.;
  neb=0.;base=isB>.5?u_palette_data[14].rgb:u_palette_data[5].rgb;
  return;
 }
 if(mode==1.){neb=.24;return;}
 if(mode<2.5)return;
 if(u_pal_ember>.5&&mode==BH_PALETTE_EMBER){neb=0.;base=vec3(0.);return;}
 if(u_pal_frost>.5&&mode==BH_PALETTE_FROST){neb=0.;base=vec3(.0002,.0006,.0018);return;}
 if(mode<3.5){neb=0.;base=vec3(0.);stint=vec3(1.);return;}
 if(mode<4.5){neb=.30;base=vec3(.0035,.0055,.0135);stint=vec3(.85,.92,1.15);ntint=vec3(.55,.75,1.3);return;}
 if(mode>8.5){neb=.7;base=vec3(.0034,.0021,.0070);stint=vec3(.85,.95,1.15);ntint=vec3(1.1,.45,1.5);return;}
 if(mode>7.5){neb=.85;base=vec3(.006,.001,.012);stint=vec3(1.,.8,1.1);ntint=vec3(1.4,.45,1.2);return;}
 if(mode>6.5){neb=1.6;base=vec3(.004,.002,.008);stint=vec3(1.1,1.,1.2);ntint=vec3(1.3,1.1,1.5);return;}
 if(mode>5.5){neb=0.;base=vec3(0.);stint=vec3(.6,.55,.5);return;}
 neb=.55;base=vec3(.0016,.0042,.0100);stint=vec3(.9,1.,1.1);ntint=vec3(.35,.65,1.);haze=1.;
}
// ======================= scenes (compiled only when selected) =======================
#if BH_MULTI
// Thick-gas modes only: dim light gathered by a captured ray so the hole
// still reads through the volume. This is a contrast choice, not physics.
// Disk sheets are never dimmed: a near-side disk really is in front.
vec3 shadowSheet(vec3 gas){ return gas*.2; }
#if BH_SCENE==2
// A captured ray contributes no background. Keep the escaping direction
// when only one trace escapes, and fade its transmission with the handoff.
float blendMergerSky(float settled,bool captured,bool remnantCaptured,
                     vec3 remnantSky,float remnantTrans,inout vec3 sky,inout float trans){
 trans=mix(captured?0.:trans,remnantCaptured?0.:remnantTrans,settled);
 if(captured)sky=remnantSky;
 else if(!remnantCaptured){
  vec3 blended=mix(sky,remnantSky,settled);
  if(dot(blended,blended)>1e-10)sky=normalize(blended);
 }
 return mix(float(captured),float(remnantCaptured),settled);
}
#endif
// Finite-eye approximation to the high-spin critical curve. Displace
// the image toward the retrograde side and compress its prograde limb.
// Change the incident ray so capture, gas and sky move together.
vec3 spinRay(vec3 eye,vec3 ray,vec3 axis,float spin){
 float R=length(eye);
 vec3 los=eye/R;
 vec3 side=cross(axis,los);
 float s=length(side);
 if(s<1e-5||spin<=0.||dot(los,ray)>=0.)return ray;
 side/=s;
 float a=spin*s;
 float scale=sqrt(max(1.-1./R,.001))/R;
 vec3 b=(ray-dot(ray,los)*los)/scale;
 float nearLens=1.-smoothstep(3.8,8.,length(b));
 if(nearLens<=0.)return ray;
 float h=dot(b,side)-a;
 float flattening=.16*a*a*a*smoothstep(.0,2.6,-h);
 b+=side*nearLens*(flattening*h-a);
 vec3 t=b*scale;
 return normalize(t-los*sqrt(max(1.-dot(t,t),0.)));
}
// Orbital phase of the binary at emission time tr (scene seconds). Inspiral:
// phase = phi0 + w0 (8/5) t_c (1 - (1 - t/t_c)^(5/8)); a steady binary (no
// merge time) uses phase = phi0 + w0 (tr - now); after the merger the remnant
// rings at the ringdown frequency.
float gwPhase(float tr){
 if(u_gw2.y<0.)return u_gw.w+u_gw.y*(tr-u_gw2.x);
 if(tr<=0.)return u_gw.w+u_gw.y*tr;
 float tm=u_gw2.y,tc=u_gw.z;
 float te=min(tr,tm);
 float ph=u_gw.w+u_gw.y*1.6*tc*(1.-pow(max(1.-te/tc,1e-5),.625));
 return tr>tm?ph+.5*u_gw2.w*(tr-tm):ph;
}
// Strain amplitude envelope: ~1/a during the inspiral (normalized to 1 at the
// merger), exponential decay in the ringdown.
float gwAmp(float tr){
 if(u_gw2.y<0.)return 1.;
 float tm=u_gw2.y,tc=u_gw.z;
 if(tr>tm)return exp(-(tr-tm)/2.2);
 return .15+.85*pow(max(1.-tm/tc,1e-5)/max(1.-max(tr,0.)/tc,1e-5),.25);
}
// Quadrupole wave field in the orbital plane at X: two spiral arms moving
// outward at the wave speed (a retarded-time pattern cos 2(theta - phi(t - R/c))).
float gwField(vec2 X){
 float R=length(X);
 float tr=u_gw2.x-R/u_gw2.z;
 float th=atan(X.y,X.x);                          // enters only via cos(2 th): no seam
 float h=cos(2.*(th-gwPhase(tr)));
 return u_gw.x*gwAmp(tr)*h*smoothstep(2.,9.,R)/(1.+R*.045);
}
// Volume counterpart of shadePlane: preserve the scene's minidisk visibility
// and circumbinary/refilling ring in both quality modes.
vec3 sceneFlow(vec3 X,float dt,float drama){
 vec3 emitted=vec3(0.);
 if(u_disk_emission<=0.)return emitted;
 if(u_fx.z>.001){
  for(int k=0;k<3;k++){
   float rs=u_holes[k].w;
   if(rs<=0.)continue;
   g_dout=u_scn.x;
   g_foldSeed=u_fold.w+float(k)*211.;
   emitted+=u_fx.z*flow_sample(flow_local_position(X,u_holes[k].xyz,rs),rs,dt/rs,drama);
  }
 }
 if(u_scn.w>0.&&u_scn.y>0.){
  float k=3.2/u_scn.y;
  g_dout=u_scn.z*k;
  g_foldSeed=u_fold.w;
  emitted+=u_scn.w*flow_sample(X*k,1.,dt*k,drama);
 }
 return emitted;
}
#if BH_SCENE!=5
// Two narrow streams leave the eccentric cavity wall. Anchor their
// inner ends to the moving holes. After coalescence the endpoints move
// to the remnant and the spirals wind inward as the cavity drains.
float cavityStreams(vec2 x,float wall,float phase,float fill){
 float sum=0.;
 for(int j=0;j<2;j++){
  vec2 center=u_holes[j].xy;
  vec2 dx=x-center;
  float r=length(dx),dist=length(center);
  float root=mix(u_scn.x*u_holes[j].w,1.55*g_model.x*u_fx.w,fill);
  float u=(r-.6*root)/max(wall-dist-.6*root,1.);
  if(u<-.15||u>1.6)continue;
  vec2 axis=dist>.01?center/dist:vec2(1.,0.);
  if(fill>0.)axis=turnDisk(vec2(j==0?1.:-1.,0.),phase*1.8);
  float twist=mix(.96,3.65,fill);
  vec2 local=vec2(dot(dx,axis),dot(dx,vec2(-axis.y,axis.x)));
  vec2 q=turnDisk(local,twist*u*(u_rotation<0.?-1.:1.));
  float w=.031*wall*(.6+.4*sqrt(g_supply))*(.68+.54*u+fill*.8);
  if(q.x<-.25*root||abs(q.y)>5.*w)continue;
  float f=.5;
  float v=q.y/w+2.7*(f-.5);
  float strand=exp(-v*v*2.7)+.21*exp(-v*v*.39);
  float feed=.78+.22*dot(axis,turnDisk(vec2(1.,0.),phase));
  sum+=strand*(.09+1.9*f*f)*feed*smoothstep(-.15,.18,u)*(1.-smoothstep(.72,1.6,u))*smoothstep(-.25*root,.25*root,q.x);
 }
 return sum;
}
#endif

// A tilted ring satisfies dot(p,n(|p|))=0. The inner plateau follows
// the spin. Smooth interpolation to the precessing rim changes both
// inclination and node, with no motion for coplanar initial conditions.
uniform vec4 u_tide[9]; // core, rim and planar tidal harmonics per hole
vec3 annulusNormal(int i,float r){
 vec4 core=u_tide[3*i],rim=u_tide[3*i+1];
 float lock=max(core.w,u_disk_model[i].x);
 float f=smoothstep(lock,max(u_scn.x,lock+.8),r);
 return normalize(mix(core.xyz,rim.xyz,f));
}

// Intersect the current bent-ray segment, clipped to this disk's support.
// A grazing chord can have same-sign endpoints. Bracket from front to
// back across the transition and refine the first emitting crossing.
float sheetHit(int i,vec3 x,vec3 d,float end){
 bool sharedGas=BH_SCENE!=5&&i==2;
 if(sharedGas){
  if(abs(d.z)<1e-7)return -1.;
  float t=-x.z/d.z;
  return t>0.&&t<=end?t:-1.;
 }
 vec4 hole=u_holes[i];
 if(hole.w<=0.||u_fx.z<=.001)return -1.;
 vec3 o=(x-hole.xyz)/hole.w;
 float limit=2.2*u_scn.x;
 float reach=limit+end/hole.w;
 if(dot(o,o)>reach*reach)return -1.;
 float mid=-dot(o,d);
 vec3 foot=o+mid*d;
 float disc=limit*limit-dot(foot,foot);
 if(disc<=0.)return -1.;
 float halfChord=sqrt(disc);
 float a=max(0.,mid-halfChord),b=min(end/hole.w,mid+halfChord);
 if(a>=b)return -1.;
 // Outside the warp the normal is constant. The foot of the clipped
 // segment gives a lower bound on every radius along it. Inside the
 // locked core the maximum radius is at one of the two endpoints.
 float lock=max(u_tide[3*i].w,u_disk_model[i].x);
 float rim=max(u_scn.x,lock+.8);
 vec3 nearest=o+clamp(mid,a,b)*d;
 bool outer=dot(nearest,nearest)>=rim*rim;
 vec3 pa=o+a*d,pb=o+b*d;
 if(outer||max(dot(pa,pa),dot(pb,pb))<=lock*lock){
  vec3 n=outer?u_tide[3*i+1].xyz:u_tide[3*i].xyz;
  float den=dot(n,d);
  if(abs(den)<1e-7)return -1.;
  float t=-dot(n,o)/den;
  return t>max(a,1e-5)&&t<=b&&length(o+t*d)>u_disk_model[i].x?t*hole.w:-1.;
 }
 vec3 p=pa;
 float fa=dot(p,annulusNormal(i,length(p)));
 int steps=int(clamp(ceil((b-a)*3./u_scn.x),1.,12.));
 float stride=(b-a)/float(steps);
 for(int k=0;k<steps;k++){
  float t=k==steps-1?b:a+stride;
  p=o+t*d;
  float fb=dot(p,annulusNormal(i,length(p)));
  if((fa<0.)!=(fb<0.)){
   float lo=a,hi=t,y=fa,z=fb;
   for(int j=0;j<11;j++){
    float u=mix(lo,hi,clamp(y/(y-z),.08,.92));
    vec3 q=o+u*d;
    float v=dot(q,annulusNormal(i,length(q)));
    if((v<0.)==(y<0.)){lo=u;y=v;}else{hi=u;z=v;}
   }
   float root=mix(lo,hi,y/(y-z));
   if(root>1e-5&&length(o+root*d)>u_disk_model[i].x)return root*hole.w;
  }
  a=t;fa=fb;
 }
 return -1.;
}

// One shading call per active slot, shared by the light and marched rays.
// Slots 0 and 1 are minidisks. Slot 2 is a third hole or the shared gas.
vec3 shadePlane(vec3 X,float drama,int i){
 vec3 c=vec3(0.);g_cov=0.;
 if(u_flow>.5||u_disk_emission<=0.)return c;
 bool ring=BH_SCENE!=5&&i==2;
 float weight=ring?u_scn.w:u_fx.z;
 if(weight<=.001)return c;
 selectDisk(i);
 float rs=ring?u_holes[0].w+u_holes[1].w:u_holes[i].w;
 if(rs<=0.)return c;
 vec3 p=ring?X/rs:(X-u_holes[i].xyz)/rs;
 float r=length(p);
 vec3 n=ring?vec3(0.,0.,1.):annulusNormal(i,r);
 g_dz=abs(dot(g_photon,n));
 float inner=g_model.x;
 g_foldSeed=u_fold.w+(ring?0.:float(i)*211.);
 float phase=(u_fold.z-40.)*g_model.z;
 // Pattern speeds are slower than the gas. Use a common reference
 // radius per pattern so a long run cannot wind it up into rings.
 float pattern=ring?.067:.097*22.627417/orbitDenom(4.);
 float rimPhase=phase*pattern+g_foldSeed*.071;
 float coverage=1.;
 float wave=1.;
 vec2 dir=toDiskLocal(p,n).xy/max(r,.001);
 if(ring){
  coverage=smoothstep(.25,.7,length(X-g_cam)/max(length(g_cam),1e-3))*smoothstep(.02,.09,g_dz);
  if(coverage<=0.)return c;
  g_dout=u_scn.z/rs;
  inner=u_scn.y/rs;
#if BH_SCENE!=5
  float post=0.;
#if BH_SCENE==2
  post=smoothstep(0.,1.4,u_gw2.x-u_gw2.y);
#endif
  if(foldStrength()>0.&&r<inner*1.56){
   float feed=cavityStreams(X.xy,inner*rs,rimPhase,post);
   feed*=1.-smoothstep(1.3,1.56,r/inner);
   if(feed>0.){
    g_beam=1.;g_shift=1.;
    float vis=mix(u_fx.z,1.35,post);
    c+=coverage*vis*sqrt(g_supply)*u_disk_emission*feed*.72*streamColor(5.,.49);
   }
  }
  // The wall of the cavity is eccentric and turns with the pattern.
  float align=dot(dir,vec2(cos(rimPhase),sin(rimPhase)));
  float wall=inner*(1.+.17*align);
  wave+=.45*exp(4.*(align-1.))*exp(-pow((r-wall)/max(.3*inner,.1),2.));
  coverage*=smoothstep(.45,.76,r/inner);
  inner=wall;
#endif
 }else{
  // In-plane tides survive exact alignment: a gentle stretch of the edge
  // toward the perturbers.
  vec4 modes=u_tide[3*i+2];
  g_dout=max(u_scn.x*miniSize(i),2.6*inner)*(1.+.10*dot(modes.xy,dir));
#if BH_SCENE!=5
  // Two soft trailing spiral arms raised by the companion's tide (Ryan and
  // MacFadyen 2017; Bowen et al. 2017), drawn with more contrast than a
  // simulation's density would give. Shown for pairs only.
  if(dot(modes.zw,modes.zw)>1e-8){
   vec2 pair=vec2(dir.x*dir.x-dir.y*dir.y,2.*dir.x*dir.y);
   wave+=.38*dot(normalize(modes.zw),turnDisk(pair,4.8*log(max(r/u_scn.x,.02))*sign(u_rotation)));
  }
#endif
 }
 float width=max(g_dout-inner,ring?.15*g_dout:.38*g_dout);
 float u=(r-inner)/width;
 if(r<=g_model.x||u<-.5||u>1.15)return c;
 // Smooth edges on both sides.
 coverage*=ring?smoothstep(-.3,.3,u)*(1.-smoothstep(.45,1.12,u))
              :smoothstep(0.,.3*width,r-g_model.x)*(1.-smoothstep(.62,1.12,u));
 if(coverage<=0.)return c;
 float turns=g_turns;g_turns=1e9; // time-averaged gas
 vec3 sheet=disk_color(p,n,drama);
 g_turns=turns;
 wave*=quasarStreaks(dir,r,u,width,g_fw*length(g_cam-X)/rs,phase*(ring?.35:1.2)+g_foldSeed);
 if(!ring)sheet=miniShade(sheet,u_mini_light[i],u);
 c+=sqrt(g_supply)*weight*coverage*wave*sheet;
 g_cov=max(g_cov,coverage*(ring?1.:weight));
 return c;
}
#if BH_SCENE==2
// The gas that surrounded the pair, as the remnant sees it. Both traces of
// the handoff shade this one sheet, so the gas field stays in place while the
// lens changes, then drains inward with the scene clock. g_cov returns the
// coverage of the sheet at X.
vec3 remnantGas(vec3 X,float drama){
 g_cavityTrace=true;
 vec3 c=shadePlane(X,drama,2);
 g_cavityTrace=false;
 return c;
}
#endif
// Sort the local sheets and the circumbinary gas on this ray segment.
// Apply transmission in travel order, before advancing to the next lens.
void crossSheets(vec3 x,vec3 d,float end,float drama,inout vec3 color,inout float trans){
 if(u_flow>.5||u_disk_emission<=0.||end<=0.)return;
 vec3 hits=vec3(-1.);
 for(int i=0;i<3;i++)hits[i]=sheetHit(i,x,d,end);
 for(int j=0;j<3;j++){
  int slot=-1;
  float t=end+1.;
  for(int i=0;i<3;i++)if(hits[i]>0.&&hits[i]<t){slot=i;t=hits[i];}
  if(slot<0)break;
  hits[slot]=-1.;
  g_photon=-d;
#if BH_SCENE==2
  // Without lensing there is no second trace: the refilling inner disk is
  // drawn here, in front of the gas that still surrounds it.
  if(slot==2&&remnantDisk()){
   vec3 p=(x+t*d)/u_fx.w;
   float r=length(p);
   selectDisk(2);g_dout=u_disk_out;
   if(r>g_model.x&&r<g_dout){
    color+=trans*disk_color_folded(p,vec3(0.,0.,1.),drama);
    trans*=1.-.46*g_cov*u_disk_emission;
   }
   color+=trans*remnantGas(x+t*d,drama);
   trans*=1.-.46*g_cov*u_disk_emission;
   continue;
  }
#endif
  color+=trans*shadePlane(x+t*d,drama,slot);
  trans*=1.-.46*g_cov*u_disk_emission;
 }
}
#if BH_LIGHT
// Light mode for volume flows: thin-lens approximation. The ray is straight between holes and
// bends once at its closest approach to each hole (nearest first) by the
// Schwarzschild weak-field angle 2 r_s / b plus a steep term near the critical
// impact parameter, which draws the photon ring and the lensed far side of
// each disk. A capture inside the critical impact parameter ends the ray.
void traceVolumeLight(vec3 cam,vec3 ray,float drama,inout vec3 color,inout float trans,out bool cap,out vec3 dOut,out vec3 oOut){
 vec3 x=cam,d=ray;cap=false;
 int used=0;
 for(int pass=0;pass<3;pass++){
  int best=-1;float bt=1e9;
  for(int k=0;k<3;k++){
   if(u_holes[k].w<=0.||((used>>k)&1)==1)continue;
   float t=dot(u_holes[k].xyz-x,d);
   if(t>0.&&t<bt){bt=t;best=k;}
  }
  if(best<0)break;
  used|=1<<best;
  vec3 c=u_holes[best].xyz;float rs=u_holes[best].w;
  vec3 P=x+d*bt;
  if(u_flow>.5){
   // Fixed four-sample volume estimate keeps the weak-GPU tier bounded.
   g_dout=u_scn.x;
   for(int j=0;j<4;j++){
    float f=(float(j)+.5)*.25;
    vec3 sampleP=mix(x,P,f);
    vec3 emitted=sceneFlow(sampleP,bt*.25,drama);
    color+=trans*emitted;
    trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
   }
  }
  if(u_corona>0.){
   // Light mode: one fixed-volume corona sample along the same straight
   // segment, bounded cost; occluded by the capture test (the ray never
   // reaches inside the shadow) and attenuated by the plane crossings.
   vec3 sampleP=x+d*(.5*bt);
   vec3 emitted=corona_sample(flow_local_position(sampleP,c,rs),bt/rs);
   color+=trans*emitted;
   trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
  }
  vec3 bv=P-c;float b=length(bv),bc=BH_CRITICAL_IMPACT*rs;
  if(b<bc){cap=true;x=P;break;}
  float al=u_lensing*(2.*rs/b+.62*exp(-(b-bc)/(.5*rs)));
  d=normalize(cos(al)*d-sin(al)*bv/b);
  x=P;
 }
 if(!cap&&u_flow>.5){
  float extent=max(u_scn.z*1.5,1.);
  for(int k=0;k<3;k++)extent=max(extent,length(u_holes[k].xyz)+u_holes[k].w*u_scn.x);
  float b=dot(x,d),disc=b*b-dot(x,x)+extent*extent;
  if(disc>0.){
   float lo=max(0.,-b-sqrt(disc)),hi=max(0.,-b+sqrt(disc));
   float dl=(hi-lo)*.25;
   for(int j=0;j<4;j++){
    vec3 emitted=sceneFlow(x+d*(lo+(float(j)+.5)*dl),dl,drama);
    color+=trans*emitted;
    trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
   }
  }
 }
 dOut=d;oOut=x;
}
#endif
// Rich mode and light sheets: integrate through the summed field. A
// discontinuous lens-plane kick can split a tilted disk into strips when
// neighboring pixels visit the two lenses in a different order.
// Per hole the photon acceleration is the Schwarzschild orbit equation in
// Cartesian form, a = -1.5 r_s |h|^2 x / r^5 (h = x cross v); superposing
// them is not general relativity, but it gives each hole its own shadow,
// photon ring and lensed disk, and lenses the neighbours' images.
void traceMulti(vec3 cam,vec3 ray,float drama,inout vec3 color,inout float trans,out bool cap,out vec3 dOut,out vec3 oOut){
 vec3 entry=color;
#if BH_LIGHT
 if(u_flow>.5){
  traceVolumeLight(cam,ray,drama,color,trans,cap,dOut,oOut);
  if(cap&&u_flow>.5)color=entry+shadowSheet(color-entry);
  return;
 }
#endif
 vec3 x=cam,v=ray;cap=false;
 float Rout=max(length(cam)+40.,1.6*u_scn.z);
 vec3 sheets=vec3(0.);
 float prevStep=0.;
 if(u_lensing>.5&&u_flow<.5){
  for(int k=0;k<3;k++){
   vec4 hole=u_holes[k];
   if(hole.w<=0.||u_fx.z<=.001)continue;
   v=spinRay((cam-hole.xyz)/hole.w,v,u_tide[3*k].xyz,u_disk_model[k].y*u_fx.z);
  }
  // The camera is a static observer. For a unit local direction, scaling
  // only the velocity along the radius by sqrt(1-Rs/R) gives the impact
  // parameter b=R*sin(theta)/sqrt(1-Rs/R). Each hole adds its share; as the
  // merger settles the remnant takes over, matching the single-lens atlas.
  float remnant=0.;
#if BH_SCENE==2
  if(u_gw2.y>0.)remnant=smoothstep(0.,.8,u_gw2.x-u_gw2.y);
#endif
  vec3 local=v;
  for(int k=0;k<3;k++){
   float rs=u_holes[k].w;
   if(rs<=0.)continue;
   vec3 away=cam-u_holes[k].xyz,radial=normalize(away);
   v+=radial*dot(radial,local)*(sqrt(max(1.-rs/length(away),1e-6))-1.)*(1.-remnant);
  }
  if(remnant>0.){
   vec3 radial=normalize(cam);
   v+=radial*dot(radial,local)*(sqrt(max(1.-u_fx.w/length(cam),1e-6))-1.)*remnant;
  }
 }
 for(int i=0;i<BH_MARCH_CAP;i++){
  if(i>=int(u_max_steps))break;
  vec3 acc=vec3(0.);float mr=1e9,pr=1e9,clearance=1e9;
  for(int k=0;k<3;k++){
   float rs=u_holes[k].w;
   if(rs<=0.)continue;
   vec3 q=x-u_holes[k].xyz;float r2=dot(q,q),r=sqrt(r2);
   if(r<rs*1.01){cap=true;break;}
   vec3 h=cross(q,v);
   acc-=1.5*rs*dot(h,h)*q/(r2*r2*r);
   mr=min(mr,r-rs*.8);
   pr=min(pr,abs(r/rs-1.5));
   clearance=min(clearance,r-rs*(2.2*u_scn.x));
  }
  if(cap)break;
  /* High-order photon rings: a ray that skims the photon sphere (r/rs ~ 1.5)
   * winds several times and returns images of the disk nested inside one another.
   * A step that is comfortable at r=10 jumps clean over whole rings there, so
   * shrink it near the photon sphere and let it recover outside. */
  float dt=clamp((BH_LIGHT==1?.29:.14)*mr,.003,6.)*mix(.46,1.,smoothstep(0.,.9,pr));
  vec3 xo=x;
  if(u_flow>.5){
   vec3 emitted=sceneFlow(x+v*(.5*dt),dt,drama);
   color+=trans*emitted;
   trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
  }
  if(u_corona>0.){
   // Corona sampled at the step midpoint in each hole's local frame, same
   // bounded dt as the flow: it transmits through the disk's attenuation.
   for(int k=0;k<3;k++){
    float rs=u_holes[k].w;
    if(rs<=0.)continue;
    vec3 mid=flow_local_position(x+v*(.5*dt),u_holes[k].xyz,rs);
    vec3 emitted=corona_sample(mid,dt/rs);
    color+=trans*emitted;
    trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
   }
  }
  // Staggered velocity (leapfrog). Renormalizing it here loses the
  // angular momentum that sets the Schwarzschild capture threshold.
  v+=u_lensing*acc*(.5*(dt+prevStep));
  prevStep=dt;
  x+=v*dt;
  // A segment shorter than the distance to every support sphere
  // cannot reach a minidisk. Only the shared plane can still cross.
  if(u_flow<.5&&u_disk_emission>0.){
   float speed=max(length(v),1e-6);
   if((u_fx.z>.001&&clearance<=dt*speed)||(BH_SCENE!=5&&xo.z*x.z<=0.))
    crossSheets(xo,v/speed,dt*speed,drama,sheets,trans);
  }
  if(dot(x,x)>Rout*Rout&&dot(x,v)>0.)break;
 }
 color=cap&&u_flow>.5?entry+shadowSheet(color-entry)+sheets:color+sheets;
 dOut=normalize(v);oOut=x;
}
#endif

#if BH_SCENE==3
// Tidal disruption. The star is a lensed sphere (tested against each ray
// segment of the integrator), stretched toward the hole. Its debris lies in
// the disk plane, so it is shaded at the plane crossings and is lensed too.
// Fragment surface maps (tools/bh-fragment-maps.py): R height, GB normal xy. Linear, repeating, no
// mip chain, and always read with an explicit LOD: these lookups sit inside the integrator loop, where
// implicit derivatives are undefined (that is what printed the dash lattice from the baked disk noise).
// They are used on the star and on discrete fragments only, never on the disk.
uniform mediump sampler2DArray u_frag_maps;
#define TDE_CHUNKS 10
vec4 g_chP[TDE_CHUNKS];   // centre xyz, radius (0 = absent)
vec4 g_chQ[TDE_CHUNKS];   // spin angle, material (0 rock, 1 ice, 2 molten, 3 burning planet), erosion 0..1, orbital radius
// BH_TDE_SOLID 1: the big fragments are irregular solid bodies sphere-traced from baked signed-distance
// volumes (tools/bh-body-volumes.py), the star is a smooth union of blobs that necks and tears, and
// bodies shed volumetric tails. 0 (weak GPUs, quality=low): the ellipsoid fragments and the ellipsoid star.
#ifndef BH_TDE_SOLID
#define BH_TDE_SOLID 0
#endif
float g_chSlab=0.;        // the bodies lie within this height of the orbital plane
#if BH_TDE_SOLID
uniform mediump sampler3D u_body_vol;   // eight 40^3 volumes side by side along x; .5 = surface
vec4 g_chA[TDE_CHUNKS];   // spin axis xyz, shape index
vec4 g_chT[TDE_CHUNKS];   // tail direction xyz, tail length (0 = none)
vec4 g_chField=vec4(0.);  // one sphere round every body and tail (w 0 = no bodies); see g_chSlab
const float TDE_VOLS=8.,TDE_VOL_N=40.,TDE_VOL_RANGE=.30;
#endif
vec3 tdeGas(float heat);
float tdeNoise(vec2 p);
// The victim of this event, chosen on the CPU from the seed: x kind (0 star, 1 rocky, 2 gas giant, 3 ice
// giant, 4 comet or icy body), y effective temperature in K (stars), z size scale, w type id (0 = none:
// the legacy look). The wake takes its colour and its bodies their size and material from it.
uniform vec4 u_victim;
// For giants: x cloud class (gas: 0 ammonia, 1 water, 2 cloudless blue, 3 alkali dark, 4 silicate hot,
// 5 methane dwarf; ice: 0 cyan, 1 deep blue, 2 green-teal, 3 hazy), y band count, z band contrast.
uniform vec4 u_victim2;
// The two band colours of a giant, display values (docs/BLACKHOLE-VICTIMS-NOTES-20261201.md).
void tdeGiantBands(out vec3 A,out vec3 B){
 float c=u_victim2.x;
 if(u_victim.w>6.5){
  if(c<.5){A=vec3(.45,.85,.90);B=vec3(.20,.60,.75);}
  else if(c<1.5){A=vec3(.20,.38,.80);B=vec3(.10,.20,.55);}
  else if(c<2.5){A=vec3(.62,.86,.78);B=vec3(.36,.66,.62);}
  else{A=vec3(.70,.80,.82);B=vec3(.45,.60,.66);}
 }else if(c<.5){A=vec3(.86,.76,.58);B=vec3(.58,.34,.18);}
 else if(c<1.5){A=vec3(.92,.93,.95);B=vec3(.66,.70,.76);}
 else if(c<2.5){A=vec3(.24,.42,.78);B=vec3(.10,.20,.50);}
 else if(c<3.5){A=vec3(.27,.23,.23);B=vec3(.46,.16,.12);}
 else if(c<4.5){A=vec3(1.,.50,.18);B=vec3(.70,.18,.30);}
 else{A=vec3(.62,.44,.34);B=vec3(.55,.20,.42);}
}
vec3 tdeBB(float kelvin){vec3 c=pow(blackbodyRGB(kelvin),vec3(2.2));return c/max(max(c.r,max(c.g,c.b)),1e-3);}
// Cool (far from the hole) and hot (near it) colours of what a planet sheds, display values.
void tdeVictimTint(out vec3 cool,out vec3 hot){
 float id=u_victim.w;
 if(id<7.5){vec3 A,B;tdeGiantBands(A,B);cool=B;hot=mix(A,vec3(1.),.30);}  // giants: their own band colours, dark band far, light band whitening near
 else if(id<8.5){cool=vec3(.26,.13,.08);hot=vec3(1.,.62,.26);}       // rocky: dark dust that reddens, then glows
 else if(id<9.5){cool=vec3(.24,.44,.74);hot=vec3(.90,.96,1.);}       // ocean: stripped air and water vapour
 else if(id<10.5){cool=vec3(.50,.08,.02);hot=vec3(1.,.76,.30);}      // lava world
 else{cool=vec3(.50,.60,.72);hot=vec3(.95,.98,1.);}                  // comet, icy body
}
vec3 tdePaletteGlow();
// Height (x) and bump slope (yz, 0..1) of one map at the unit direction d: three planar projections.
vec3 tdeMap(vec3 d,float layer,float scale,vec2 off){
 vec3 w=abs(d);w*=w;w*=w;w/=(w.x+w.y+w.z);
 vec3 a=textureLod(u_frag_maps,vec3(d.yz*scale+off,layer),0.).rgb;
 vec3 b=textureLod(u_frag_maps,vec3(d.zx*scale+off.yx+.37,layer),0.).rgb;
 vec3 c=textureLod(u_frag_maps,vec3(d.xy*scale-off+.71,layer),0.).rgb;
 return a*w.x+b*w.y+c*w.z;
}
vec3 tdeStarColorLegacy();
vec3 tdeStarColor(){
 if(u_victim.w>.5){
  if(u_victim.x<.5)return tdeBB(u_victim.y);                       // a star: its blackbody colour
  vec3 cool,hot;tdeVictimTint(cool,hot);return pow(mix(cool,hot,.6),vec3(2.2));
 }
 return tdeStarColorLegacy();
}
vec3 tdeStarColorLegacy(){
 // Maintainer, 2026-10-29: "the star is white, really should be variable color
 // and size". This used to be a fixed warm white (1,.86,.62), and tdeStar()
 // then applied a 3x gain that clipped every channel to 1.0 anyway -- the star
 // could not be anything BUT white. The temperature is now drawn per launch
 // and the star keeps its colour because the surface gain is ~1 instead of 3.
 float hT=fract(sin(mod(u_seed,5717.)*93.917)*31337.13);
 float starT=2900.+23000.*hT;                 // 2,900 K .. 25,900 K
 vec3 c=blackbodyRGB(starT);
 // Keep it saturated: normalise to the brightest channel so a red star stays
 // red instead of glowing out to white.
 c/=max(max(c.r,max(c.g,c.b)),1e-3);
 return mix(c,mix(c,palette(.85),.22),.35);
}
// Procedural value noise for the tidal scene. The baked noise texture is sampled with implicit
// derivatives, and these lookups sit inside the integrator loop on coordinates that jump between
// neighbouring pixels (windings, fragments), which picked wrong mip levels and printed a lattice of
// dim dashes over the debris.
float tdeNoise(vec2 p){
 vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(hash21(i),hash21(i+vec2(1,0)),f.x),mix(hash21(i+vec2(0,1)),hash21(i+1.),f.x),f.y);
}
// The weak class takes one octave everywhere: the noise is the cost of the debris on an integrated GPU.
#if BH_LITE
float tdeFbm(vec2 p){return tdeNoise(p);}
#define TDE_N2(a,b) tdeNoise(a)
#else
float tdeFbm(vec2 p){return .57*tdeNoise(p)+.29*tdeNoise(p*2.03+vec2(17.13,-11.7))+.14*tdeNoise(p*4.12+vec2(-3.1,8.9));}
#define TDE_N2(a,b) (.62*tdeNoise(a)+.38*tdeNoise(b))
#endif
// Returns (radiance, 1 if hit) for the segment a..b. A miss returns the glow of the star's
// envelope along the segment with w = 0.
// The star's size, axis and reach, worked out once per pixel: the test below runs on every step of every ray.
vec3 g_stC=vec3(0.),g_stEr=vec3(1.,0.,0.),g_stAB=vec3(0.);float g_stReach=0.;
void tdeStarSetup(){
 g_stReach=0.;
 float hS=fract(sin(mod(u_seed,8317.)*57.113)*27193.71);
 float hE=fract(sin(mod(u_seed,9133.)*41.717)*19391.37);
 float R=u_tde.w*(.72+.62*hS)*(u_victim.w>.5?u_victim.z:1.);               // 0.72x .. 1.34x, times the victim's size
 if(R<=.01)return;
 if(dot(u_tde.xyz,u_tde.xyz)<1e-6)return;
 vec3 C=u_tde.xyz,er=normalize(C);
 float A=max(R*u_tde3.x*(1.+0.45*hE),1e-4),B=R;   // stronger tidal elongation
#ifdef BH_TIDAL
 if(u_tidal.x>0.){A=max(R*u_tde3.x,1e-4);B=max(R*u_tidal.w,1e-4);}   // volume-preserving ellipsoid
#endif
 // The ellipsoid is a unit sphere in a space scaled by 1/A along the radial axis and 1/B across it.
 // The segment is intersected there exactly: shading from the closest point of each integrator step
 // drew the step boundaries on the surface as stripes.
 g_stC=C;g_stEr=er;g_stAB=vec3(A,B,R);g_stReach=3.2*max(A,B);
}
#if BH_TDE_SOLID
vec4 tdeStarSolid(vec3 a,vec3 b);
#endif
vec4 tdeStar(vec3 a,vec3 b){
#if BH_TDE_SOLID
#ifdef BH_TIDAL
 if(u_tidal.x<=0.)
#endif
 return tdeStarSolid(a,b);
#endif
 // Size and tidal stretch vary per launch, so the same scene does not open on
 // the same ball every time.
 if(g_stReach<=0.)return vec4(0.);
 vec3 C=g_stC,er=g_stEr;float A=g_stAB.x,B=g_stAB.y,R=g_stAB.z;
 vec3 ab=b-a,d0=a-C;
 // Far from the star this is the whole cost of the call: it runs on every step of every ray.
 {float reach=length(ab)+g_stReach;if(dot(d0,d0)>reach*reach)return vec4(0.);}
 float ar=dot(ab,er),dr=dot(d0,er);
 vec3 sa=(ab-er*ar)/B+er*(ar/A);
 vec3 sd0=(d0-er*dr)/B+er*(dr/A);
 float qa=max(dot(sa,sa),1e-8),qb=dot(sd0,sa),qc=dot(sd0,sd0)-1.;
 float disc=qb*qb-qa*qc;
 if(disc>0.){
  float t0=(-qb-sqrt(disc))/qa;
  if(t0<0.&&qc<0.)t0=0.;
  if(t0>=0.&&t0<=1.){
   vec3 n=sd0+sa*t0;
   float mu=clamp(-dot(n,sa)*inversesqrt(qa),0.,1.);
   // Boiling surface: two layers of granulation drifting over each other, a dark limb so the body
   // reads as a sphere, and the face turned to the hole heated by the tide.
#if BH_LITE
   float gran=.75;                                   // no surface map on the weak class
#else
   float gran=.62*tdeMap(n,6.,.30,vec2(u_tde2.x*.006,noiseSeed()*.003)).x
             +.38*tdeMap(n.zxy,6.,.62,vec2(.4,-u_tde2.x*.010)).x;
#endif
   float tide=smoothstep(-.2,1.,-dot(n,er))*clamp(u_tde3.x-1.,0.,1.5);
   vec3 c=tdeStarColor()*(.34+1.45*mu)*(1.+0.40*pow(mu,6.))*(.50+.85*gran);
   return vec4(c+vec3(1.,.82,.6)*tide*(.25+.5*gran),1.);
  }
 }
 if(BH_LITE==1)return vec4(0.);                   // no glow envelope on the weak class
 float tc=clamp(-qb/qa,0.,1.);
 vec3 qm=sd0+sa*tc;
 float m=dot(qm,qm);
 return vec4(tdeStarColor()*exp(-max(m-1.,0.)*1.5)*(length(ab)/max(R,.05))*.30,0.);
}
// Colour of shredded stellar gas by temperature: deep red where it has cooled far from the hole,
// orange and yellow in the stream, white to blue-white where it is compressed close to the hole.
float g_tdeHeat=.6,g_tdeStripe=.5;
vec3 tdeGas(float heat){
 heat=clamp(heat,0.,1.);
 if(u_victim.w>.5){
  // Tidal heating pushes everything hotter and whiter toward the hole; the far tail stays the victim's own colour.
  vec3 c;
  if(u_victim.x<.5)c=tdeBB(mix(.55*u_victim.y,max(1.7*u_victim.y,9000.),heat*heat));
  else{
   vec3 cool,hot;tdeVictimTint(cool,hot);
   if(u_victim.x>1.5&&u_victim.x<3.5){
    // a giant's wake is striped in its own two band colours, which whiten as they heat
    vec3 A,B;tdeGiantBands(A,B);
    c=pow(mix(B,A,smoothstep(.12,.88,g_tdeStripe)),vec3(2.2));c=mix(c,pow(hot,vec3(2.2)),.35*heat);
   }else c=pow(mix(cool,hot,heat),vec3(2.2));
   c=mix(c,tdeBB(9000.),smoothstep(.78,1.,heat)*.6);
  }
  return c*(.30+1.7*heat);
 }
 vec3 c=blackbodyRGB(mix(1400.,11500.,pow(heat,2.4)));
 c/=max(max(c.r,max(c.g,c.b)),1e-3);
 return c*c*(.30+1.7*heat);
}
// Orbit of fragment fi at scene time tau: its own conic (pericenter q, eccentricity ee, above 1 it is
// thrown clear on a hyperbola), true anomaly th and radius rh. h holds its four random numbers.
// False before the fragment is shed and after it is gone.
bool tdeFragment(float fi,float tau,float rp,out vec4 h,out float ee,out float q,out float th,out float rh,out float life,out float age){
 h=vec4(hash21(vec2(fi,3.7)),hash21(vec2(fi,9.1)),hash21(vec2(fi,5.3)),hash21(vec2(fi,33.3)));
 age=tau-(hash21(vec2(fi,21.9))*9.-.5)+((u_victim.w>.5&&((u_victim.x>.5&&u_victim.x<1.5)||u_victim.x>3.5))?7.:0.);
 ee=0.;q=0.;th=0.;rh=0.;life=0.;
 if(age<=0.)return false;
 ee=.2+1.15*h.x;
 q=rp*(.7+1.2*h.y);
 th=2.*atan(age*(.2+.44*h.z)*pow(rp/q,1.5));
 if(ee<1.)th+=age*.5*pow((1.-ee)*rp/q,1.5);          // bound pieces keep circling
 else th=min(th,acos(-1./ee)-.25);
 rh=q*(1.+ee)/max(1.+ee*cos(th),.04);
 life=smoothstep(0.,.8,age)*(1.-smoothstep(38.,62.,age))*(1.-smoothstep(34.,58.,rh));
 return life>0.;
}
// The first TDE_CHUNKS fragments are the big ones and are drawn as solid bodies (tdeChunks).
float tdeFragRadius(float fi,vec4 h,float age){
 float rb=fi<float(TDE_CHUNKS)?.55+.80*h.w:.10+.30*h.w*h.w*h.w;
 return rb*(1.-.55*smoothstep(8.,45.,age));
}
// Grains of debris: two jittered layers of dots of mixed size, about half the cells empty.
float tdeGrains(vec2 gp,float salt){
 float g=0.;
 for(int l=0;l<(BH_LITE==1?1:2);l++){
  vec2 q=l==0?gp:gp.yx*1.73+vec2(gp.x*.31,5.2);
  vec2 gc=floor(q)+vec2(salt,float(l)*37.);
  float gh=hash21(gc);
  vec2 go=vec2(hash21(gc+3.1),hash21(gc+7.7))-.5;
  float gr=.05+.17*gh*gh;
  g+=(1.-smoothstep(gr*.35,gr,length(fract(q)-.5-.8*go)))*step(.52,fract(gh*7.31))*(.5+1.2*gh);
 }
 return g;
}
// Debris density at plane point X; also sets g_tdeHeat, the density-weighted temperature there.
// All of it lies in the orbital plane and is shaded at the plane crossings, so it is lensed with the
// disk and costs nothing along the rest of the ray. Four parts:
//  - before pericenter, a tongue of gas pulled off the star, running ahead of it and down to the hole;
//  - the bound stream on the orbital conic r_p (1+e)/(1 + e cos ang), wrapping forward and
//    circularizing as e shrinks: a dense torn core, a wide halo, strands drawn out along the flow
//    and a field of grains;
//  - the unbound fan spreading along the parabola behind the pericenter;
//  - fragments of the star, each on its own conic (own pericenter, eccentricity and apsidal line,
//    some unbound) with a lumpy head and a trail laid along its own path.
float tdeStream(vec2 X){
 float tau=u_tde2.x,rp=u_tde2.y;
 g_tdeHeat=.6;
 if(tau<-9.||rp<=0.)return 0.;
#ifdef BH_TIDAL
 if(u_tidal.x>0.&&u_tidal.y<=0.)return 0.;
#endif
 float om=u_tde2.z,sg=u_tde2.w;
 float sd=mod(u_seed,977.)*.37;
 float R=length(X);
 float ph=sg*(atan(X.y,X.x)-om);
 ph-=6.2831853*floor(ph/6.2831853);                 // 0..2pi
 float phs=ph>3.14159265?ph-6.2831853:ph;           // -pi..pi
 float vk=u_victim.w>.5?u_victim.x:0.;
 bool vRock=(vk>.5&&vk<1.5)||vk>3.5,vFluid=vk>1.5&&vk<3.5;
 float dens=0.,hsum=0.;
 float hot=.8*exp(-R/(1.3*rp));
 if(tau<.3){
  vec2 C=u_tde.xy;
  float fa=sg*(atan(C.y,C.x)-om);fa-=6.2831853*floor(fa/6.2831853+.5);
  float pull=smoothstep(-9.,-1.5,tau);
  float span=.25+2.4*pull;
  float dphi=phs-fa;dphi-=6.2831853*floor(dphi/6.2831853+.5);
  float t=dphi/span;
  if(t>-.16&&t<1.){
   float rpar=2.*rp/(1.+cos(clamp(fa+dphi,-2.6,2.6)));
   float tp=max(t,0.),tn=max(-t,0.);
   float rc=rpar*(1.-.62*pull*tp*tp)*(1.+.9*tn*tn);
   float wB=max(u_tde.w,.9)*(.95*(1.-tp)*(1.-1.6*tn)+.16)+.12;
   float nb=tdeFbm(vec2(t*5.-tau*.5+sd,(R-rc)/wB*1.1))-.5;
   float d=R-rc+nb*wB*1.5*(tp+tn);
   float rag=.30+1.5*tdeFbm(vec2(t*11.-tau*.9,d*1.9+sd));
   float prof=exp(-d*d/(wB*wB))*(1.-smoothstep(.45,1.,tp))*(1.-6.*tn)*smoothstep(u_isco+.3,u_isco+3.5,R)*rag*pull*(1.-smoothstep(-.7,.3,tau));
   dens+=prof*1.25;hsum+=prof*1.25*mix(.42,.70,tp);
  }
 }
 if(tau>-.8){
  float grow=clamp((tau+.8)/1.7,0.,1.);
  float e=mix(.95,.25,smoothstep(0.,50.,tau));
  float wrap=6.2831853*1.4*(1.-exp(-max(tau,0.)/14.))+1.1*grow;
  for(int k=0;k<3;k++){
   // k=0 is the head just before the pericenter: the curve overlaps itself where the polar angle wraps.
   float ang=ph+6.2831853*float(k-1);
   if(ang<-.6)continue;
   if(ang>wrap)break;
   float rs=rp*(1.+e)/(1.+e*cos(ang));
   rs=rs/(1.+rs/(14.*rp));                           // smooth cap on the apocenter (a hard min() made corners)
   float a01=clamp(ang/max(wrap,.05),0.,1.);
   float w=(.42+.045*rs)*(1.+1.8*grow)*(1.+1.1*a01);
#ifdef BH_TIDAL
   if(u_tidal.x>0.)w/=max(u_tidal.z,1e-4);
#endif
   float uf=ang*2.6-tau*.22;                         // material streams forward along the curve
   float v=(R-rs)/w;
   vec2 mp=vec2(uf*.8+sd,v*.45+tau*.021);
   float mean=TDE_N2(mp,mp*2.03+3.7)-.5;
   float wv=v+mean*2.6*(.5+a01);                     // the band meanders and tears
   float core=exp(-wv*wv*4.5),halo=exp(-wv*wv*.5);
   vec2 sp=vec2(uf*.55+sd*.3,wv*(vFluid?8.5:3.2)+mean*3.);
   float st=smoothstep(.32,.70,TDE_N2(sp,sp*2.07+7.3));   // two octaves only: finer ones alias near the hole
   vec2 cp=vec2(uf*1.2-7.,wv*1.6+sd);
   float cl=TDE_N2(cp,cp*2.11+1.9);cl=cl*cl*3.4;
   vec2 gp=vec2((ang-tau*.085)*rp*2.4,(R-rs)*2.1+mean*5.);
   float grain=tdeGrains(gp,sd)*smoothstep(.55*rp,1.1*rp,R);   // none where a cell is a pixel
   float fade=(1.-smoothstep(wrap*.78,wrap,ang))*smoothstep(-.6,0.,ang);
#if BH_LITE
   float gap=1.;
#else
   float gap=smoothstep(.30,.62,tdeNoise(vec2(uf*.9+sd*1.7,wv*.35+tau*.05)));
#endif
   fade*=1.-.8*smoothstep(40.,75.,tau);                 // the stream drains into the disk
   float dn=fade*(core*(vRock?.55:1.)*(.30+1.6*st)*(.12+1.25*cl)*(.25+.95*gap)+halo*(.05+.34*st*cl)+(vRock?1.2:0.)*grain*exp(-wv*wv*.3)+grain*exp(-wv*wv*.16)*exp(-max(tau,0.)/12.));
   dens+=dn;hsum+=dn*clamp(hot*1.3+.10*core+.2*grain,0.,1.);
   if(dn>.02&&vFluid){
    float bw=tdeNoise(vec2(uf*.7+sd,wv*.5));                       // bands of uneven width, sheared along the flow
    g_tdeStripe=.5+.5*sin(wv*max(u_victim2.y,4.)*(.22+.22*bw)+mean*5.+ang*1.3+3.*bw);
   }
  }
  float lead=grow*(1.2+min(max(tau,0.)*.05,1.4));
#ifdef BH_TIDAL
  if(u_tidal.x>0.)lead*=u_tidal.z;
#endif
  if(phs<0.&&phs>-lead){
   float u=-phs/lead;
   float rc=2.*rp/(1.+cos(max(phs,-2.6)))*(1.+u*max(tau,0.)*.03);
   float w=(.5+.05*rc)*(1.+3.5*u)*(1.+grow);
   float v=(R-rc)/w;
   float uf=u*6.+tau*.12;
   float mean=tdeFbm(vec2(uf+sd+11.,v*.5))-.5;
   float wv=v+mean*2.4*u;
   vec2 sp=vec2(uf*.5+sd,wv*3.);
   float st=smoothstep(.34,.68,TDE_N2(sp,sp*2.07+7.3));
   vec2 gp=vec2(u*lead*rp*2.4+tau*.2,(R-rc)*1.6+mean*4.);
   float grain=BH_LITE==1?0.:tdeGrains(gp,91.+sd);
   float dn=pow(1.-u,1.5)*smoothstep(0.,.12,u)*grow*.7*
            (exp(-wv*wv*3.)*(.3+1.1*st)+exp(-wv*wv*.4)*(.05+.2*st)+grain*exp(-wv*wv*.15)*.8*exp(-max(tau,0.)/12.));
   dens+=dn;hsum+=dn*clamp(hot*1.1,0.,.8);
  }
  for(int i=0;i<(BH_LITE==1?5:26);i++){
   if(u_lite>.5&&i>=12)break;
   if(vFluid)break;                                   // a fluid body leaves no knots, only filaments
   float fi=float(i);
   vec4 hf;float ee,q,th,rh,life,age;
   if(!tdeFragment(fi,tau,rp,hf,ee,q,th,rh,life,age))continue;
   float h1=hf.x,h3=hf.z,h5=hf.w;
   bool solid=BH_LITE==0&&i<TDE_CHUNKS;          // the weak class has no solid bodies: every piece is a knot
   float s=th-(ph-(h5-.5)*1.9);                        // each piece has its own apsidal line
   s-=6.2831853*floor(s/6.2831853);                    // angle behind the head, 0..2pi
   float sh=s>3.14159265?s-6.2831853:s;
   float L=min((.35+2.6*h3*h3)*min(age*.22,1.),th+.2);
   float rb=tdeFragRadius(fi,hf,age);
   float dh=R-rh,arc=sh*rh;
#if BH_LITE
   float lump=1.;
#else
   float lump=.7+.6*tdeNoise(vec2(arc/rb*1.3+fi,dh/rb*1.3));
#endif
   // A small piece is a glowing knot. A big one is a solid body (tdeChunks); here it only gets the
   // dust it sheds around itself.
   float dn=solid?.22*exp(-(dh*dh+arc*arc*.45)/(rb*rb*3.2)*lump):1.5*exp(-(dh*dh+arc*arc*.45)/(rb*rb)*lump);
   if(s<L){
    float rc=q*(1.+ee)/max(1.+ee*cos(th-s),.04);
    float u=s/L;
    float wt=rb*(.55+2.4*u);
#if BH_LITE
    float d=R-rc;
#else
    float d=R-rc+(tdeNoise(vec2(s*7.+fi*3.,tau*.1))-.5)*wt*1.2;
#endif
    // Where the orbit runs nearly along the radius, a radial distance draws a
    // hair-thin ruled line across the picture. Fade the trail out there.
    float slope=abs(ee*sin(th-s))/max(1.+ee*cos(th-s),.04);
    dn+=exp(-d*d/(wt*wt))*pow(1.-u,1.4)*(1.-smoothstep(.8,1.8,slope))*
        smoothstep(0.,.8*rb/max(rh,rb),s)*
        (BH_LITE==1?1.:.25+1.5*tdeNoise(vec2(s*rc*1.6-tau*.6+fi*5.,d*3.)))*1.3;
   }
   dn*=life*(vRock?1.7:1.);
   dens+=dn;hsum+=dn*clamp(exp(-rh/(1.6*rp))*.85+.12+.28*h1,0.,1.);
  }
 }
#ifdef BH_TIDAL
 if(u_tidal.x>0.)dens*=u_tidal.y;
#endif
 g_tdeHeat=hsum/max(dens,1e-4);
 return dens*(.34+.46*exp(-max(tau,0.)/30.));
}
vec3 tdeStreamColor(float r){
 vec3 gas=tdeGas(g_tdeHeat);
 float glow=.45+1.1*g_tdeHeat;
 // ember/frost keep their own warm / steel-blue stream; Cygnus is id 9 only.
 // Contiguous ranges; frost capped at <11.5 for future ids.
 if(u_pal_a>=9.5&&u_pal_a<10.5)return mixOk(srgbLin(vec3(1.,.42,.14)),srgbLin(vec3(1.,.85,.55)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(u_pal_a>=10.5&&u_pal_a<11.5)return mixOk(srgbLin(vec3(.42,.60,.95)),srgbLin(vec3(.80,.90,1.)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(u_pal_a>8.5&&u_pal_a<9.5)return mixOk(srgbLin(vec3(.878,.188,.620)),srgbLin(vec3(.133,.827,.933)),clamp(1.3-r*.06,0.,1.))*1.8*glow;
 if(u_pal_a>2.5&&u_pal_a<3.5)return vec3(glow);
 if(u_pal_a>=BH_FIRST_NEW_PALETTE)return newPaletteHue(u_pal_a,clamp(1.3-r*.06,0.,1.))*1.8*glow;
 // Every other palette: the debris is hot gas and keeps its thermal colour, with a trace of the palette.
 if(u_pal_a<.5||u_pal_a>6.5)return mix(gas,palette(clamp(.95-r*.03,.3,.95))*dot(gas,vec3(.33)),.15)*1.6;
 return gas*1.6;
}
// What glows from inside a molten fragment: the palette's own colour.
vec3 tdePaletteGlow(){
 if(u_pal_a>=9.5&&u_pal_a<10.5)return srgbLin(vec3(1.,.50,.16));
 if(u_pal_a>=10.5&&u_pal_a<11.5)return srgbLin(vec3(.50,.70,1.));
 if(u_pal_a>8.5&&u_pal_a<9.5)return srgbLin(vec3(.878,.188,.620));
 if(u_pal_a>2.5&&u_pal_a<3.5)return vec3(1.);
 if(u_pal_a>=BH_FIRST_NEW_PALETTE)return newPaletteHue(u_pal_a,.75);
 if(u_pal_a<.5||u_pal_a>6.5)return palette(.8);
 return tdeGas(.5);
}
// Positions of the big fragments, once per pixel.
void tdeChunkSetup(){
 float tau=u_tde2.x,rp=u_tde2.y,om=u_tde2.z,sg=u_tde2.w;
 g_chSlab=0.;
#if BH_TDE_SOLID
 vec3 bmin=vec3(1e9),bmax=vec3(-1e9);g_chField=vec4(0.);
#else
 // These cases leave every ellipsoid absent.
 if(rp<=0.||tau<=-.5||(u_victim.w>.5&&u_victim.w<5.5))return;
#endif
 for(int i=0;i<TDE_CHUNKS;i++){
  g_chP[i]=vec4(0.);g_chQ[i]=vec4(0.);
#if BH_TDE_SOLID
  g_chA[i]=vec4(0.,0.,1.,0.);g_chT[i]=vec4(0.);
#endif
  if(rp<=0.||tau<=-.5)continue;
  float fi=float(i);vec4 h;float ee,q,th,rh,life,age;
  if(!tdeFragment(fi,tau,rp,h,ee,q,th,rh,life,age))continue;
  if(rh<1.7)continue;
  float ang=om+sg*(th+(h.w-.5)*1.9);
  // It crumbles close to the hole, with age, and as it fades out.
  float ero=clamp(.75*(1.-smoothstep(.55*rp,1.5*rp,rh))+.7*smoothstep(22.,50.,age)+(1.-life),0.,1.);
  float rb=tdeFragRadius(fi,h,age)*smoothstep(0.,1.5,age);
  g_chP[i]=vec4(rh*cos(ang),rh*sin(ang),(h.y-.5)*.9*rb,rb);
  float mat=floor(fract(h.x*17.3)*2.999);
  if(u_victim.w>.5){
   // What the victim is made of decides what its pieces are. Sizes follow a power law: many small, few large.
   float id=u_victim.w,pick=fract(h.x*17.3);
   rb*=mix(.45,1.9,pow(h.w,2.6))*clamp(u_victim.z,.5,1.5);
   if(id<5.5)rb=0.;                                             // a lone star sheds plasma only
   else if(id<6.5){if(i>2)rb=0.;mat=pick<.5?0.:1.;}             // gas giant: a few core chunks, rock or ice
   else if(id<7.5){if(i>3)rb=0.;mat=1.;}                        // ice giant: bright ice
   else if(id<8.5){mat=pick<.7?0.:2.;rb*=1.35;}                 // rocky world: dark chunks, some molten
   else if(id<9.5)mat=pick<.6?0.:1.;                            // ocean world: rock and ice
   else if(id<10.5)mat=2.;                                      // lava world
   else if(id<11.5){if(i>4)rb=0.;mat=1.;rb*=.6;}                // comet
  }
  g_chP[i].w=rb;
  if(rb<=0.)continue;
#if BH_TDE_SOLID
  // Two of the eight are small burning planets; the rest draw a shape from the asteroid, shard and crust volumes.
  bool planet=(i==0||i==4)&&(u_victim.w<.5||u_victim.w>11.5);   // only a planetary system carries whole planets
  if(planet){mat=3.;rb*=1.45;}
  float k1=hash21(vec2(fi,61.)),k2=hash21(vec2(fi,67.)),k3=hash21(vec2(fi,71.));
  g_chA[i]=vec4(normalize(vec3(k1-.5,k2-.5,k3-.2)),planet?7.:floor(k2*6.999));
  vec3 rad=vec3(cos(ang),sin(ang),0.),vel=sg*vec3(-rad.y,rad.x,0.);
  float tl=planet?9.+9.*h.z:(mat>1.5?4.+6.*h.z:0.);        // rock and ice shed their dust in the plane; only hot bodies carry a tail
  g_chT[i]=vec4(normalize(-vel+.30*rad+vec3(0.,0.,.25*(k3-.5))),rb*tl*smoothstep(.5,4.,age));
  g_chP[i].w=rb;
  {float reach=rb*2.6+g_chT[i].w;vec3 c=g_chP[i].xyz;bmin=min(bmin,c-reach);bmax=max(bmax,c+reach);g_chSlab=max(g_chSlab,abs(c.z)+reach);}
#else
  // The largest possible semiaxis is (1 + .9 * 1.6) * rb. Use the
  // stored center, which precedes the victim-specific radius adjustment.
  g_chSlab=max(g_chSlab,abs(g_chP[i].z)+2.6*rb);
#endif
  g_chQ[i]=vec4(6.2831853*h.x+age*(.25+.9*h.z)*(h.y<.5?-1.:1.),mat,ero,rh);
 }
#if BH_TDE_SOLID
 if(bmax.x>bmin.x)g_chField=vec4(.5*(bmin+bmax),.5*length(bmax-bmin));
#endif
}
// The big fragments: ellipsoids drawn out toward the hole, each wrapped in one of the surface maps with
// its own spin, scale and offset. Rock is dark, ice pale and glinting, molten pieces a dark crust
// whose cracks glow in the palette's colour. All are lit from the hole: the near face hot, the far
// side dark. Erosion eats the map from its low points, so a fragment gets a ragged rim and breaks
// into holes and grains as it nears the hole. Returns (radiance, 1 if hit) for the segment a..b.
vec4 tdeChunks(vec3 a,vec3 b){
 if(g_chSlab<=0.)return vec4(0.);
 if(min(a.z,b.z)>g_chSlab||max(a.z,b.z)<-g_chSlab)return vec4(0.);
 vec3 ab=b-a;float l2=max(dot(ab,ab),1e-8);
 for(int i=0;i<TDE_CHUNKS;i++){
  float rb=g_chP[i].w;
  if(rb<=0.)continue;
  vec3 C=g_chP[i].xyz;
  vec3 d0=a-C;
  vec3 cp=d0+ab*clamp(-dot(d0,ab)/l2,0.,1.);
  float d2=dot(cp,cp),reach=2.6*rb;
  if(d2>reach*reach)continue;
  float rh=g_chQ[i].w;
  float st=1.+.9*clamp(pow(u_tde2.y/rh,3.),0.,1.6);
  float A=rb*st;
  if(d2>A*A)continue;
  float B=rb*inversesqrt(st)*(.60+.40*hash21(vec2(float(i),67.)));   // no two the same shape
  vec3 er=normalize(vec3(C.xy,0.));
  float ar=dot(ab,er),dr=dot(d0,er);
  vec3 sa=(ab-er*ar)/B+er*(ar/A);
  vec3 s0=(d0-er*dr)/B+er*(dr/A);
  float qa=max(dot(sa,sa),1e-8),qb=dot(s0,sa),qc=dot(s0,s0)-1.;
  float disc=qb*qb-qa*qc;
  if(disc<=0.)continue;
  float t0=(-qb-sqrt(disc))/qa;
  if(t0<0.&&qc<0.)t0=0.;
  if(t0<0.||t0>1.)continue;
  vec3 n=s0+sa*t0;
  float mu=clamp(-dot(n,sa)*inversesqrt(qa),0.,1.);
  float fi=float(i);
  float k1=hash21(vec2(fi,61.)),k2=hash21(vec2(fi,67.)),k3=hash21(vec2(fi,71.));
  vec3 ax=normalize(vec3(k1-.5,k2-.5,k3-.2));
  float cs=cos(g_chQ[i].x),sn=sin(g_chQ[i].x);
  vec3 d=n*cs+cross(ax,n)*sn+ax*dot(ax,n)*(1.-cs);
  float mat=g_chQ[i].y;
  vec3 m=tdeMap(d,mat*2.+step(.5,k3),.13+.09*k1,vec2(k2,k3)*7.);
  if(m.x<g_chQ[i].z*.85+pow(1.-mu,1.5)*.78-.12)continue;
  vec3 N=normalize((n-er*dot(n,er))/B+er*(dot(n,er)/A));
  vec3 t1=normalize(cross(N,abs(N.z)<.9?vec3(0.,0.,1.):vec3(1.,0.,0.))),t2=cross(N,t1);
  vec2 g=m.yz*2.-1.;
  N=normalize(N+1.2*(g.x*t1+g.y*t2));
  vec3 Lh=-normalize(C);
  float diff=max(dot(N,Lh),0.);
  float prox=u_tde2.y/max(rh,1.);                          // 1 at the pericenter radius
  vec3 light=tdeGas(.62)*(2.6+3.4*prox)*(1.+.6*u_tde3.y);
  vec3 amb=vec3(.030,.027,.025)+.07*tdeGas(.4);
  float cav=.45+.55*m.x;
  vec3 col;
  if(mat<.5){
   col=mix(vec3(.085,.070,.060),vec3(.34,.29,.24),m.x)*(light*diff+amb)*cav;
  }else if(mat<1.5){
   vec3 V=-normalize(ab);
   float spec=pow(max(dot(reflect(-Lh,N),V),0.),22.);
   col=mix(vec3(.40,.52,.66),vec3(.90,.95,1.),m.x)*(light*diff+amb*1.6)*cav+light*spec*.18;
  }else{
   float crack=(1.-smoothstep(.10,.46,m.x));
   col=vec3(.10,.085,.075)*(light*diff+amb)*cav+tdePaletteGlow()*crack*(1.1+2.4*prox);
  }
  col+=tdeGas(.45+.25*min(prox,1.4))*diff*diff*smoothstep(.25,1.3,prox)*2.2;   // the near face runs hot
  return vec4(col*(.30+.70*mu),1.);
 }
 return vec4(0.);
}
#if BH_TDE_SOLID
// Signed distance, in cube units, to shape `shape` at p in [-1,1]^3.
float tdeVol(vec3 p,float shape){
 vec3 q=clamp(p*.5+.5,.5/TDE_VOL_N,1.-.5/TDE_VOL_N);
 return (textureLod(u_body_vol,vec3((q.x+shape)/TDE_VOLS,q.y,q.z),0.).r*255.-128.)*(2.*TDE_VOL_RANGE/255.);
}
// World offset q from the body centre -> the body's own unit frame: undo the tidal stretch along er, then spin.
vec3 tdeLocal(vec3 q,vec3 er,float A,float B,vec3 ax,float cs,float sn){
 float qr=dot(q,er);
 vec3 u=(q-er*qr)/B+er*(qr/A);
 return u*cs+cross(ax,u)*sn+ax*dot(ax,u)*(1.-cs);
}
// The shape with erosion: as ero rises the surface retreats unevenly, so the body pits, thins and comes apart.
float tdeShape(vec3 p,float shape,float ero){
 float d=tdeVol(p,shape);
 if(ero>0.)d+=ero*(.05+.22*tdeNoise(p.xy*3.1+p.z*2.3+shape));
 return d;
}
// The big fragments as solid bodies, intersected along the bent ray one integrator segment at a time:
// a bounding-sphere test, then at most 18 sphere-tracing steps inside it. The normal is the gradient of
// the volume; fine relief comes from the surface maps. `glow` collects what is not solid: the tail of gas
// and dust each body sheds down its wake, and the burning atmosphere of the planets.
vec4 tdeSolid(vec3 a,vec3 b,inout vec3 glow){
 // No bodies (a star), a segment wholly above or below them, or one that misses the sphere round them all: nothing to do.
 if(g_chField.w<=0.)return vec4(0.);
 if(min(abs(a.z),abs(b.z))>g_chSlab&&a.z*b.z>0.)return vec4(0.);
 vec3 ab=b-a;float len=length(ab);
 if(len<1e-5)return vec4(0.);
 vec3 rd=ab/len;
 {vec3 fo=a-g_chField.xyz;vec3 fc=fo+rd*clamp(-dot(fo,rd),0.,len);if(dot(fc,fc)>g_chField.w*g_chField.w)return vec4(0.);}
 for(int i=0;i<TDE_CHUNKS;i++){
  float rb=g_chP[i].w;
  if(rb<=0.)continue;
  vec3 C=g_chP[i].xyz;float rh=g_chQ[i].w,mat=g_chQ[i].y,ero=g_chQ[i].z;
  vec3 oc=a-C;float tb=-dot(oc,rd);
  float prox=u_tde2.y/max(rh,1.);
  vec4 T=g_chT[i];
  if(T.w>0.){
   vec3 m=oc+rd*(.5*len);float sT=dot(m,T.xyz);
   if(sT>-.3*rb&&sT<T.w){
    float u=clamp(sT/T.w,0.,1.);vec3 pr=m-T.xyz*sT;
    float w=rb*(.32+1.05*u);
    float dn=exp(-dot(pr,pr)/(w*w))*(1.-u)*(1.-u);
    if(dn>.004){
     float nz=tdeNoise(vec2(sT*1.9/rb-u_tde2.x*1.6+float(i)*7.,dot(pr,vec3(1.3,1.7,.9))*1.6/rb));
     float nz2=tdeNoise(vec2(sT*.6/rb-u_tde2.x*.5,dot(pr,vec3(-.8,1.1,1.9))*.7/rb+float(i)));
     vec3 tc=mat>2.5?mix(tdeGas(.66),tdeGas(.26),u)
            :mat>1.5?mix(tdeGas(.55),tdeGas(.22),u)
            :mat>.5?vec3(.55,.70,.90)*(.22+.5*prox):tdeGas(.30)*(.20+.6*prox)+vec3(.035,.03,.025);
     glow+=tc*dn*(.10+2.6*nz*nz*nz2)*(len/rb)*(mat>2.5?.75:.55)*(.35+.65*ero+(mat>1.5?.5:0.));
    }
   }
  }
  float st=1.+.9*clamp(pow(u_tde2.y/rh,3.),0.,1.6);
  float A=rb*st,B=rb*inversesqrt(st);
  vec3 cp=oc+rd*clamp(tb,0.,len);float d2=dot(cp,cp);
  if(mat>2.5&&d2<A*A*2.6){
   // the planet burns: a shell of fire hugging the limb, brightest on the face toward the hole
   float sh=sqrt(d2)/A;
   float face=.45+.55*clamp(dot(normalize(cp),-normalize(C)),0.,1.);
   glow+=tdeGas(.58)*pow(1.-smoothstep(.75,1.45,sh),2.)*face*(len/A)*(.22+.5*prox);
  }
  if(d2>A*A)continue;
  float hh=sqrt(A*A-d2),t0=max(tb-hh,0.),t1=min(tb+hh,len);
  if(t0>=t1)continue;
  vec3 er=normalize(vec3(C.xy,0.)),ax=g_chA[i].xyz;float shape=g_chA[i].w;
  float cs=cos(g_chQ[i].x),sn=sin(g_chQ[i].x);
  float t=t0;bool hit=false;vec3 p=vec3(0.);
  for(int k=0;k<18;k++){
   p=tdeLocal(oc+rd*t,er,A,B,ax,cs,sn);
   float d=tdeShape(p,shape,ero)*B;
   if(d<.012*rb){hit=true;break;}
   t+=max(d*.9,.02*rb);
   if(t>t1)break;
  }
  if(!hit)continue;
  const vec2 e=vec2(.07,-.07);
  vec3 g=normalize(e.xyy*tdeShape(p+e.xyy,shape,ero)+e.yyx*tdeShape(p+e.yyx,shape,ero)
                  +e.yxy*tdeShape(p+e.yxy,shape,ero)+e.xxx*tdeShape(p+e.xxx,shape,ero));
  vec3 gu=g*cs-cross(ax,g)*sn+ax*dot(ax,g)*(1.-cs);
  float gr=dot(gu,er);
  vec3 N=normalize((gu-er*gr)/B+er*(gr/A));
  float fi=float(i);
  float k1=hash21(vec2(fi,61.)),k2=hash21(vec2(fi,67.)),k3=hash21(vec2(fi,71.));
  float layer=mat>2.5?5.:min(mat,2.)*2.+step(.5,k3);
  vec3 m=tdeMap(p,layer,.34+.16*k1,vec2(k2,k3)*7.);
  vec3 t1v=normalize(cross(N,abs(N.z)<.9?vec3(0.,0.,1.):vec3(1.,0.,0.))),t2v=cross(N,t1v);
  vec2 bg=m.yz*2.-1.;
  N=normalize(N+.9*(bg.x*t1v+bg.y*t2v));
  float mu=clamp(-dot(N,rd),0.,1.);
  vec3 Lh=-normalize(C);
  float diff=max(dot(N,Lh),0.);
  vec3 light=tdeGas(.62)*(2.6+3.4*prox)*(1.+.6*u_tde3.y);
  vec3 amb=vec3(.030,.027,.025)+.07*tdeGas(.4);
  float cav=.45+.55*m.x;
  vec3 col;
  if(mat<.5){
   col=mix(vec3(.085,.070,.060),vec3(.34,.29,.24),m.x)*(light*diff+amb)*cav;
  }else if(mat<1.5){
   float spec=pow(max(dot(reflect(-Lh,N),-rd),0.),22.);
   col=mix(vec3(.40,.52,.66),vec3(.90,.95,1.),m.x)*(light*diff+amb*1.6)*cav+light*spec*.18;
  }else{
   // molten crust; on a planet the canyons of the volume run with lava too, and the whole day side burns
   float crack=(1.-smoothstep(.10,.46,m.x));
   if(mat>2.5)crack=max(crack,(1.-smoothstep(-.05,.02,tdeVol(p*.94,shape)-tdeVol(p*1.02,shape)+.035)));
   col=vec3(.10,.085,.075)*(light*diff+amb)*cav+tdePaletteGlow()*crack*(1.1+2.4*prox)*(mat>2.5?1.6:1.);
   if(mat>2.5)col+=tdeGas(.6)*diff*(.15+.5*prox)*(.4+.6*m.x);
  }
  col+=tdeGas(.45+.25*min(prox,1.4))*diff*diff*smoothstep(.25,1.3,prox)*2.2;
  return vec4(col*(.30+.70*mu),1.);
 }
 return vec4(0.);
}
// The star as one body that tears: four blobs strung along the tidal axis and joined by a smooth union.
// As the tear parameter runs from 0 to 1 the blobs move apart and the union tightens, so the body is first
// drawn out, then necks, then separates into pieces that shrink away while the stream takes their gas.
// Before pericenter the axis points at the hole; afterwards it swings round to the direction of travel.
float g_stTear=0.,g_stCrack=0.,g_stFrac=0.,g_stRho=1.;
// The victim as it is destroyed. Three kinds of body, three sequences (docs/BLACKHOLE-VICTIMS-NOTES-20261201.md):
//  - rocky, lava, ocean worlds and comets have strength, so they BREAK FIRST: while still compact the crust
//    cracks into a few large jagged blocks (g_stFrac), the cracks glowing, the interior showing; then the
//    pieces are drawn out, each into a streak, because the crack pattern is tied to the body's own length.
//    The dense core holds together longest.
//  - gas and ice giants are fluid: they STRETCH FIRST into a smooth spindle that thins from its ends, then
//    come apart everywhere at once into a spray of droplets (a fine noise field, not geometry), with a
//    small dense core left behind for a while.
//  - a star frays into the plasma stream and never breaks like rock.
// g_stTear is the stretch 0..1, g_stCrack the nearness to an opening crack, g_stRho the distance from the
// axis as a fraction of the body's original radius (below 1 on a broken face: interior). kk is unused.
float tdeStarField(vec3 x,vec3 ax,vec3 side,float R,float sep,float kk){
 float kind=u_victim.w>.5?u_victim.x:0.;
 bool rocky=(kind>.5&&kind<1.5)||kind>3.5,giant=kind>1.5&&kind<3.5;
 float s=dot(x,ax);
 float Lh=.04*R+1.7*max(sep-.28*R,0.);
 float el=clamp(Lh/R,0.,1.);                     // 0 a sphere, 1 fully drawn out
 float sd=mod(u_seed,613.)*.37;
 vec3 sideB=cross(ax,side);
 vec3 perp=x-ax*s;
 float sn=s/max(Lh,.5*R),u=clamp(s/Lh,-1.,1.);
 float tp=u*u*(2.-u*u);                           // taper with no slope at the ends: the caps join without a crease
 float rad0=R*(.92-(giant?.80*(.6+.4*g_stTear):.55)*tp*el);
 float rad=rad0*(1.-(rocky?.10:giant?.30:.52)*g_stTear);
 float over=max(abs(s)-Lh,0.),rl=length(perp);
 float d=sqrt(rl*rl+over*over)-rad;
 g_stRho=rl/max(rad0,1e-3);g_stCrack=0.;
 float q1=dot(perp,side)/R,q2=dot(perp,sideB)/R;
 // A star stays smooth: the same bumps on it read as rings turned in clay.
 if(rocky||giant)d+=R*(.08+.16*g_stTear)*(tdeNoise(vec2(sn*2.6+sd,q1*1.4+q2*.9))-.5);
 else d+=R*.10*g_stTear*(tdeNoise(vec2(s/R*.7+sd,q1*.8+q2*.5))-.5);
 if(rocky){
  float c1=tdeNoise(vec2(sn*3.3+sd*3.+q2*2.1,q1*2.9+7.3)),c2=tdeNoise(vec2(sn*6.9-sd+q1*3.3,q2*4.1+2.1));
  float f=g_stFrac;
  float held=1.-.85*(1.-smoothstep(.22,.52,g_stRho+abs(sn)*.8))*(1.-smoothstep(.75,1.,g_stTear));
  float open1=smoothstep(.52,.68,c1)*smoothstep(.15,.55,f),open2=smoothstep(.56,.72,c2)*smoothstep(.45,.95,f);
  g_stCrack=max(smoothstep(.48,.56,c1)*(1.-smoothstep(.56,.64,c1))*smoothstep(.05,.40,f),
                smoothstep(.53,.60,c2)*(1.-smoothstep(.60,.68,c2))*smoothstep(.30,.80,f));
  d+=R*.62*max(open1,open2)*held;
 }else if(giant){
  float brk=smoothstep(.50,.95,g_stTear);
  if(brk>0.){
   float sr=s/R;
   float dr=.6*tdeNoise(vec2(sr*5.+q2*4.3+sd,q1*5.7-sr*1.9))+.4*tdeNoise(vec2(sr*11.-q1*8.+sd,q2*10.+sr*3.+3.));
   d+=R*brk*(.60*smoothstep(.40,.60,dr)-.05);
  }
  if(g_stTear>.6){
   float core=length(x)-R*.07*smoothstep(.6,.8,g_stTear)*(1.-smoothstep(.92,1.,g_stTear));
   if(core<d){d=core;g_stRho=0.;}
  }
 }else{
  float brk=smoothstep(.70,1.,g_stTear);
  float f1=tdeNoise(vec2(s/R*.9+sd*3.,7.3));
  d+=R*.30*brk*smoothstep(.45,.80,f1);
 }
 return d*.7;                                    // a displaced field is not an exact distance
}
vec4 tdeStarSolid(vec3 a,vec3 b){
 float tau=u_tde2.x;
 if(tau<-14.||tau>19.||dot(u_tde.xyz,u_tde.xyz)<1e-6||u_tde2.y<=0.)return vec4(0.);
 float hS=fract(sin(mod(u_seed,8317.)*57.113)*27193.71);
 bool strong0=u_victim.w>.5&&((u_victim.x>.5&&u_victim.x<1.5)||u_victim.x>3.5);
 float fade=1.-smoothstep(strong0?9.:7.,strong0?19.:16.,tau);
 // A body with strength cracks while it is still compact and is drawn out afterwards; fluid bodies and stars stretch at once.
 bool strong=u_victim.w>.5&&((u_victim.x>.5&&u_victim.x<1.5)||u_victim.x>3.5);
 bool fluid=u_victim.w>.5&&u_victim.x>1.5&&u_victim.x<3.5;
 // Deformation starts about 6 s before pericenter, the fracture shows by about 3 s before, and the body is spaghetti by about 5 s after.
 float tear=strong?smoothstep(-6.,3.5,tau):fluid?smoothstep(-8.,1.5,tau):smoothstep(-6.,1.5,tau);
 g_stFrac=strong?smoothstep(-9.,-3.5,tau):0.;
 float R=2.*(.72+.62*hS)*(u_victim.w>.5?u_victim.z:1.)*(1.-.25*tear)*sqrt(fade);
 if(R<.03)return vec4(0.);
 vec3 C=u_tde.xyz,er=normalize(C);
 vec3 tang=u_tde2.w*vec3(-er.y,er.x,0.);
 vec3 ax=normalize(mix(er,tang,smoothstep(-1.,2.,tau)));
 vec3 side=vec3(0.,0.,1.);
 float sep=R*(.14*u_tde3.x+1.05*tear*tear)+.14*max(tau,0.);
 float kk=0.;
 g_stTear=tear;
 vec3 ab=b-a;float len=length(ab);
 if(len<1e-5)return vec4(0.);
 vec3 rd=ab/len,oc=a-C;
 float tb=-dot(oc,rd);
 vec3 cp=oc+rd*clamp(tb,0.,len);
 float Rb=1.35*R+1.7*sep;
 float d2=dot(cp,cp);
 if(d2>Rb*Rb*2.2)return vec4(0.);
 // glowing envelope: orange-red gas round a white-hot body, thicker as it tears
 float dm=tdeStarField(cp,ax,side,R,sep,kk);
 vec3 env=mix(tdeGas(.40),tdeStarColor(),.25+.35*exp(-max(dm,0.)/(.15*R)));
 // The envelope fades to nothing at the bound of this test (it used to stop there, as the edge of a flat disc),
 // and a solid world has none until it starts to break.
 float envK=(1.-smoothstep(Rb*Rb*1.1,Rb*Rb*2.2,d2))*(u_victim.x>.5?.35*clamp(g_stFrac*.7+tear,0.,1.):1.);
 vec4 outc=vec4(env*exp(-max(dm,0.)/(.38*R))*(len/R)*(.22+.55*tear)*fade*envK,0.);
 if(d2>Rb*Rb)return outc;
 float hh=sqrt(Rb*Rb-d2),t0=max(tb-hh,0.),t1=min(tb+hh,len);
 if(t0>=t1)return outc;
 float t=t0;bool hit=false;vec3 x=vec3(0.);
 for(int k=0;k<20;k++){
  x=oc+rd*t;
  float d=tdeStarField(x,ax,side,R,sep,kk);
  if(d<.01*R){hit=true;break;}
  t+=max(d*.9,.015*R);
  if(t>t1)break;
 }
 if(!hit)return outc;
 const vec2 e=vec2(.03,-.03);
 float h=R;
 vec3 n=normalize(e.xyy*tdeStarField(x+e.xyy*h,ax,side,R,sep,kk)+e.yyx*tdeStarField(x+e.yyx*h,ax,side,R,sep,kk)
                 +e.yxy*tdeStarField(x+e.yxy*h,ax,side,R,sep,kk)+e.xxx*tdeStarField(x+e.xxx*h,ax,side,R,sep,kk));
 float mu=clamp(-dot(n,rd),0.,1.);
 tdeStarField(x,ax,side,R,sep,kk);
 vec3 sp=x/R;
 float gran=.62*tdeMap(sp,6.,.30,vec2(tau*.006,noiseSeed()*.003)).x
           +.38*tdeMap(sp.zxy,6.,.62,vec2(.4,-tau*.010)).x;
 float tide=smoothstep(-.2,1.,-dot(n,er))*clamp(u_tde3.x-1.,0.,1.5);
 // the necks and the torn faces are the hottest: thin gas, freshly exposed
 float thin=(1.-smoothstep(.15*R,.55*R,length(x-ax*dot(x,ax))))*tear;
 // The light comes from the stream and the envelope; the surface itself is lit softly, with no bright round highlight.
 vec3 c;
 if(u_victim.x<.5){
  // A star is hot gas: faint granulation, limb darkening and more light than
  // the stream it feeds. Deep cell borders made it look like cracked rock.
  gran=mix(.5,gran,.22);
  c=tdeStarColor()*mix(vec3(.75,.50,.30),vec3(2.4),mu)*(.70+.60*gran);
 }else c=tdeStarColor()*(.55+.90*mu)*(.50+.85*gran);
 c+=vec3(1.,.82,.6)*tide*(.25+.5*gran)+vec3(1.,.93,.82)*thin*(.5+.8*gran);
 float crack=g_stCrack;                            // from the last field evaluation, at the surface
 if(u_victim.w>.5&&u_victim.x>.5){
  // A planet does not shine: it is lit by the hole, and only its torn and heated faces glow.
  float id=u_victim.w,lat=sp.z/max(length(sp),1e-3);
  vec3 alb;
  if(id<7.5){vec3 A,B;tdeGiantBands(A,B);float bw=.5+.5*sin(lat*max(u_victim2.y,4.)+gran*3.);alb=mix(mix(A,B,.5),mix(A,B,bw),clamp(u_victim2.z,.2,1.))*(.78+.35*gran);}   // banded giant, bands by class
  else if(id<8.5)alb=mix(vec3(.16,.13,.11),vec3(.50,.36,.26),gran);                                       // rock
  else if(id<9.5)alb=mix(mix(vec3(.05,.18,.42),vec3(.22,.30,.12),smoothstep(.55,.62,tdeMap(sp.yzx,0.,.25,vec2(3.1,.7)).x)),vec3(.92),smoothstep(.62,.80,gran)); // ocean, land, cloud
  else if(id<10.5)alb=vec3(.05,.04,.04);                                                                  // lava crust
  else alb=mix(vec3(.45,.50,.58),vec3(.90,.94,1.),gran);                                                  // ice
  alb=pow(alb,vec3(2.2));
  float diff=max(dot(n,-er),0.);
  vec3 cool,hot;tdeVictimTint(cool,hot);
  c=alb*(tdeBB(6000.)*(2.2+2.*tear)*(.25+.75*diff)+.16)*(.35+.65*mu);
  if(id>9.5&&id<10.5)c+=pow(hot,vec3(2.2))*(1.-smoothstep(.15,.45,gran))*2.2;                                   // lava rivers
  c+=pow(hot,vec3(2.2))*(tide*.5+thin*.45)*(.4+.8*gran);
  // glowing fault lines where it is about to part: the interior showing through the crust
  c+=pow(hot,vec3(2.2))*crack*.55+tdeBB(7000.)*crack*crack*.15;
  if((u_victim.x>.5&&u_victim.x<1.5)||u_victim.x>3.5){
   // A layered world: a broken face shows the interior. Mantle glows orange-red; the iron core is
   // incandescent when first exposed and cools to a grey metal that is only lit by the hole.
   float exposed=(1.-smoothstep(.55,.92,g_stRho))*smoothstep(.10,.50,g_stFrac);
   float rough=tdeMap(sp,1.,.45,vec2(2.3,5.1)).x;                 // fractured rock on every face, so nothing is flat
   c*=.55+.9*rough;
   vec3 mantle=pow(vec3(1.,.36,.08),vec3(2.2))*(.55+1.5*mu)*(.55+.9*rough);
   vec3 metal=pow(vec3(.42,.43,.46),vec3(2.2))*(tdeBB(6000.)*2.*diff+.12)+tdeBB(3200.)*.25;
   vec3 coreC=mix(tdeBB(5200.)*1.5,metal,smoothstep(3.,10.,tau));
   if(u_victim.x<3.5)c=mix(c*.6,mix(coreC*(.45+.6*mu),mantle,smoothstep(.06,.26,g_stRho)),exposed);   // dark crust, a mantle face, a small core
   else c=mix(c,vec3(.80,.90,1.)*(tdeBB(6000.)*1.6*diff+.25),exposed*.7);       // a comet is ice through and through
  }else if(g_stRho<.01)c=pow(vec3(.30,.26,.22),vec3(2.2))*(tdeBB(6000.)*2.*diff+.10)+pow(hot,vec3(2.2))*.15;   // a giant's dense core
 }
 return vec4(c,1.);
}
#endif
#endif

#if BH_SCENE==4
// The galaxy zoom traverses two nested emission maps and a star field.
vec3 galTint(vec3 c){
 if(u_pal_a>2.5&&u_pal_a<3.5)return vec3(dot(c,vec3(.3,.59,.11)));
 // ember warms the galaxy, frost cools it to steel blue; Cygnus is id 9 only.
 // Contiguous ranges; frost capped at <11.5 for future ids.
 if(u_pal_a>=9.5&&u_pal_a<10.5)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*srgbLin(vec3(1.,.62,.32)),.6);
 if(u_pal_a>=10.5&&u_pal_a<11.5)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*srgbLin(vec3(.62,.78,1.)),.6);
 if(u_pal_a>=BH_FIRST_NEW_PALETTE)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*newPaletteHue(u_pal_a,.6),.6);
 if(u_pal_a>8.5&&u_pal_a<9.5)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*mixOk(srgbLin(vec3(.878,.188,.620)),srgbLin(vec3(.133,.827,.933)),.35),.6);
 if(u_pal_a<.5||u_pal_a>6.5)return mix(c,c.g*1.3*palette(.7),.12);
 return c;
}
// The wide plate contains emission compressed by c/(.66+peak) and
// optical depth in alpha. A small reconstruction shoulder keeps sparse
// stellar peaks bright even at 8-bit precision.
float g_foot=1.,g_path=1.,g_span=1.;
vec2 g_layerOffset=vec2(0.);
vec3 galDisk(vec2 X){
 float rd=max(u_gal.z,1.);
 vec2 p=X/rd;
 const float outer=5.78;
 if(dot(p,p)>=outer*outer)return vec3(0.);
 vec2 uv=p/12.+.5;
 float texels=max(g_foot/rd*(2048./12.),1.e-5);
 float lod=max(0.,log2(texels)-.65);
 vec4 lightMap=textureLod(u_galaxy_tex,uv,lod);
 lightMap.rgb*=lightMap.rgb;
 // A thicker, older population extends above and below the dust sheet.
 // Integrate its two flanks only when the line of sight is oblique.
 if(g_path>1.8&&g_span>.28){
  vec2 shift=g_layerOffset/12.;
  vec3 flanks=textureLod(u_galaxy_tex,uv+shift,lod+1.6).rgb+
              textureLod(u_galaxy_tex,uv-shift,lod+1.6).rgb;
  lightMap.rgb+=mix(.15*lightMap.rgb,.042*flanks*flanks,
                    smoothstep(1.8,2.14,g_path)*smoothstep(.28,.56,g_span));
 }else lightMap.rgb*=1.+.15*smoothstep(1.32,1.63,g_path);
 vec2 nearUV=p/.375+.5;
 float nearTexels=texels*32.;
 float blend=(1.-smoothstep(.012,.181,length(p)))*(1.-smoothstep(.17,1.16,g_span));
 float nuclearStars=0.;
 if(blend>0.){
  // Rotate only the eight S-stars. The reference frame for the molecular
  // clouds remains fixed as the view moves.
  if(u_galaxy_nucleus>.5){
   vec2 nuclear=nearUV-.5;float radius=max(length(nuclear)*.375,.008);
   float orbitRadius=.012+.012*clamp(floor((radius-.012)/.012+.5),0.,7.);
   float phase=-u_time*.018*.008*inversesqrt(orbitRadius*orbitRadius*orbitRadius);
   float cs=cos(phase),sn=sin(phase);
   vec2 starUV=.5+mat2(cs,sn,-sn,cs)*nuclear;
   nuclearStars=texture(u_galaxy_near_tex,clamp(starUV,0.,1.)).a;
  }
  vec4 detail=texture(u_galaxy_near_tex,clamp(nearUV,0.,1.));
  if(u_galaxy_nucleus>.5)detail.a=0.;
  float over=clamp(-log2(max(nearTexels,1e-4)),0.,1.);
  // Let the finer stellar layer supply detail as diffuse gas resolves.
  detail.rgb*=1.-.26*over;
  lightMap=mix(lightMap,detail,blend);
 }
 // Stretch the dim outer field in linear light. One gain for all
 // channels preserves stellar colour. Absorb light after stretching.
 float peak=max(lightMap.r,max(lightMap.g,lightMap.b));
 float stretch=asinh(5.3*peak/max(.32,1.14-.81*peak))/max(peak,.0001);
 float depth=lightMap.a*sqrt(g_path);
 float diffuse=mix(.015,.92,smoothstep(.24,2.22,g_span));
 vec3 light=lightMap.rgb*stretch*mix(diffuse,.17,blend);
 bool elliptical=u_galaxy_kind==4.||u_galaxy_kind>=13.;
 if(elliptical&&u_gal.y<=0.)
  light+=vec3(6.,5.1,3.72)*exp(-dot(p,p)/.00068)*smoothstep(.62,2.18,g_span);
 light*=exp(-depth*vec3(2.72,3.78,5.12));
 // Intersect the stellar sheets at different heights. The projected
 // displacement and scale both change as the observer approaches.
 bool smoothHost=u_galaxy_kind==3.||elliptical;
 float weight=min(peak*9.,1.5);
 if(smoothHost)weight*=mix(1.,.085,smoothstep(.26,1.64,g_span));
 vec2 stars=vec2(0.);
 if(texels>.22){
  vec2 starP=p+.74*g_layerOffset;
  stars=textureLod(u_galaxy_stars_tex,starP/12.+.5,max(lod-1.26,0.)).rg;
  stars*=smoothstep(.22,.69,texels);
 }
 if(texels<.69&&texels>.026){
  vec2 nearP=p*(1.-.044/max(g_span,.09))+.23*g_layerOffset;
  vec2 finer=textureLod(u_galaxy_stars_tex,nearP*1.48+.5,max(0.,log2(texels*5.))).rg;
  stars+=finer*(1.-smoothstep(.18,.69,texels))*smoothstep(.026,.115,texels);
 }
 if(texels<.23&&texels>.012){
  vec2 farP=p*(1.+.026/max(g_span,.04))-.16*g_layerOffset;
  vec2 rear=textureLod(u_galaxy_stars_tex,farP*3.77+.73,max(0.,log2(texels*13.))).rg;
  stars+=rear*(1.-smoothstep(.08,.23,texels))*smoothstep(.012,.055,texels);
 }
 if(nearTexels<3.){
  vec2 innerP=p*(1.-.004/max(g_span,.009))+.032*g_layerOffset;
  vec2 inner=textureLod(u_galaxy_stars_tex,innerP*19.+.5,max(0.,log2(texels*85.))).rg;
  stars+=inner*(1.-smoothstep(.47,3.,nearTexels));
 }
 vec3 old=mix(vec3(2.32,1.21,.53),vec3(1.85,2.35,3.18),smoothstep(.58,2.,g_span));
 light+=weight*((stars.r-stars.g)*old+stars.g*vec3(.93,1.83,4.1));
 light+=nuclearStars*blend*vec3(1.4,2.8,5.);
 // Fade the entire population including resolved stars, after decompression.
 float taper=1.-smoothstep(smoothHost?2.45:3.87,outer,length(p));
 light*=taper*taper;
 return galTint(light);
}
vec3 galaxy(vec3 o,vec3 d){
 if(u_zoom.w<=0.||u_zoom.z>=1.)return vec3(0.);
 float rd=max(u_gal.z,1.),dist=length(o);
 vec3 sight=o/dist;
 float toward=-dot(sight,d);
 if(toward<=.03)return vec3(0.);
 // Parallel projection at galactic scales. Use the observer's ray on
 // the tangent plane to avoid a divergent near edge on inclined disks.
 vec3 plane=o+d*(dist/toward);
 g_foot=dist*g_fw;g_span=dist/rd;
 vec3 east=normalize(cross(sight,vec3(0.,0.,1.)));
 vec2 sky=vec2(dot(plane,east),dot(plane,cross(east,sight)));
 float kind=u_galaxy_kind,fade=smoothstep(60.,190.,dist);
 g_path=1.;g_layerOffset=.11*sight.xy;
 bool spheroid=kind==4.||kind>=13.;
 float mu=max(.066,abs(sight.z)),inside=1.-smoothstep(.08,.58,g_span);
 vec2 mid;
 if(spheroid){
  float ratio=kind==4.?.86:1.-.1*(kind-13.);
  sky.y/=mix(ratio,1.,smoothstep(.32,.84,u_zoom.z));
  mid=sky;
 }else{
  vec2 slope=sight.xy*(sign(sight.z)/mu);
  // Enter the bulge in the tangent plane to keep nuclear stars round.
  mid=mix(plane.xy-plane.z*slope,east.xy*sky.x-normalize(sight.xy)*sky.y,inside);
  g_path=inversesqrt(.048+.952*mu*mu);
  g_layerOffset=mix(slope*mix(.046,.089,u_gal2.w),.11*sight.xy,inside);
 }
 /* true size: the screen center is the hole, not the galaxy's center, which
  * lies u_gal_off to the right and up in the picture */
 float tip=max(abs(sight.z),.066);
 vec3 hub=u_gal_off.x*g_eyeR+u_gal_off.y*g_eyeU; /* on the picture plane */
 mid-=hub.xy-sight.xy*(hub.z/(sight.z<0.?-tip:tip));
 vec3 c=galDisk(mid)*mix(sqrt(g_path),1.,inside);
 if(spheroid||g_span<=.35)return c*fade*u_zoom.w;
 // Integrate the oblate bulge along the same line of sight. Its near
 // half spills out above the lane, particularly in a Sombrero-like view.
 float thick=kind==7.?.79:.59;
 float axis=sqrt(mu*mu+(1.-mu*mu)*thick*thick);
 vec2 b=(sky-vec2(dot(hub,east),dot(hub,cross(east,sight))))/vec2(rd,rd*axis);
 float r=length(b);
 float major=kind==7.||kind==3.?.63:.28;
 float gain=kind==5.||kind==12.?.045:kind==7.?2.35:.53;
 float front=gain*exp(-r/major)*smoothstep(.48,2.2,g_span);
 if(kind==7.){
  // A vertical section of the thick disk. An extended old stellar
  // population surrounds the much narrower, clumpy extinction lane.
  vec2 t=sky/rd;
  float edge=smoothstep(.35,1.26,g_span);
  float body=exp(-abs(t.x)*.71-abs(t.y)*6.4)*(1.-smoothstep(3.4,5.78,abs(t.x)));
  vec2 duv=t*vec2(.081,.58)+.5;
  vec4 gas=textureLod(u_galaxy_tex,duv,.65);
  float y=t.y+.039+.045*(gas.r-gas.b)+.023*sin(t.x*2.);
  float lane=exp(-y*y*205.-.058*t.x*t.x)*(.68+1.65*gas.a+.31*gas.b);
  vec3 trans=exp(-lane*vec3(3.55,4.7,6.3)*edge);
  float points=textureLod(u_galaxy_stars_tex,t/9.+.5,0.).r;
  c+=body*edge*(vec3(1.35,.94,.68)+points*vec3(5.,6.,8.));
  c=(c+front*vec3(1.,.71,.45))*trans;
 }else c+=front*vec3(1.,.71,.45);
 return c*fade*u_zoom.w;
}

// A single projected synchrotron component spans the whole zoom. Use disk
// scale lengths for the extended lobes and Schwarzschild radii at the base.
// The jet is a false-colour overlay, visible even against the optical disk.
vec3 radioOutflow(vec3 cam,vec3 ray,vec3 axis){
 float dist=length(cam),rd=max(u_gal.z,1.);
 vec3 eye=cam/dist,side=cross(eye,axis);
 if(dot(side,side)<1e-7)return vec3(0.);
 side=normalize(side);
 float scale=dist/(rd*max(-dot(ray,eye),.01));
 float x=dot(ray,side)*scale,y=dot(ray,cross(side,eye))*scale;
 float h=abs(y),px=dist*g_fw/rd;
 // The projected extent follows the source, independently of its optical
 // axis ratio. Only extended doubles have bright terminal working surfaces.
 bool m87=u_galaxy_nucleus==-1.,cen=u_galaxy_nucleus==-2.;
 bool quasar=u_galaxy_nucleus==-3.,ton=u_galaxy_nucleus==-4.;
 float end=m87?2.48:cen?3.52:ton?2.83:8.45;
 float wide=smoothstep(5100.,12500.,dist);
 if(h>10.||abs(x)>(m87?5.7:2.43))return vec3(0.);
 float r2=x*x+y*y;
 float hot=max(.0038,1.9*px);
 vec3 core=vec3(.78,.89,1.)*38.*exp(-r2/(hot*hot))*smoothstep(300.,1480.,dist);
 core+=vec3(.61,.76,1.)*(2.1*exp(-r2/.015)+.11*exp(-r2/.22))*smoothstep(1500.,8700.,dist);
 float sideGain=y>=0.?1.:(m87||quasar?0.:u_gal.y);
 vec3 jet=vec3(0.);
 // A subpixel spine remains visible across focal lengths. Advect the
 // compression knots slowly outwards while the larger bends stay put.
 float height=h*rd;
 float throat=.044+.016*height;
 float width=mix(min(.83,throat)/rd,max(.83/rd,.00028+(m87?.009:.0031)*h),
                 smoothstep(42.,128.,height));
 float blur=max(width,px*1.1); // two pixels across at least, or the edges break into steps
 if(abs(x)<12.*blur&&h<end+.19&&sideGain>0.){
  float phase=1.46*log(1.+h*102.)+h*.81+.19*sin(3.9*h+sign(y));
  float local=1.-smoothstep(14.,67.,height);
  // Increase phase monotonically outwards, including across the join.
  phase-=local*1.24*log(1.+9./(1.+height));
  float k=phase-.093*u_time;
  // Each compression knot has its own strength and place; none comes round.
  float kid=mod(floor(k),509.),kp=fract(sin(kid*12.9898+sign(y)*4.14)*43758.5453);
  float pulse=.74+.26*sin(5.61*phase-u_time*1.17);
  float knot=(.15+2.2*kp*kp)*exp(-73.*pow(abs(fract(k)-.5-.3*(fract(sin(kid*78.233+sign(y)*2.71)*24634.6345)-.5)),2.));
  float bend=width*(.81*sin(h*3.48)+.39*sin(7.5*h+sign(y)));
  bend+=local*width*.22*sin(2.7*height-.57*u_time);
  float beam=(x-bend)/(blur*(.86+.10*pulse+.06*knot));
  float strand=exp(-beam*beam),sheath=exp(-beam*beam*.12);
  // The shadow limb on the tangent plane of a static observer.
  float limb=2.598076*sqrt(max(0.,1.-1./dist));
  limb*=inversesqrt(max(.1,1.-limb*limb/(dist*dist)));
  float base=mix(smoothstep(limb-.06,limb+2.4,height),1.,smoothstep(280.,1280.,dist));
  float amp=base*(1.-smoothstep(end*(ton?.45:m87||cen?.72:.95),end+.09,h));
  if(m87){
   // HST-1 and knot A are stationary enhancements under the moving train.
   knot+=2.6*exp(-540.*(h-.18)*(h-.18))+3.3*exp(-218.*(h-1.59)*(h-1.59));
   amp*=.56;
  }
  if(quasar)amp*=.19+1.5*smoothstep(3.3,8.2,h);
  if(ton)amp*=exp(-.52*h);
  amp=mix(amp,base*1.72,local);
  jet=amp*((.51*pulse+3.4*knot)*strand*vec3(4.4,8.6,13.)+
           (.12*pulse+1.75*knot)*sheath*vec3(.29,.59,1.));
 }
 jet*=sideGain;
 if(m87&&dist>4200.){
  // Very low surface brightness, extended radio halo on both sides.
  vec2 halo=vec2(x+.51*sin(y*1.1),y*.73);
  float n=noise(halo*1.37);
  float body=exp(-.14*dot(halo,halo))*(1.-smoothstep(4.,5.6,length(halo)));
  jet+=vec3(.22,.41,.6)*(.017+.138*n*n)*body*smoothstep(4200.,14900.,dist);
 }else if(wide>0.&&!m87&&!ton&&!quasar&&h>.62&&h<(cen?5.3:9.8)){
  // Hot gas flowing back along the boundary of a turbulent cavity.
  // Vary displacement, breadth, cooling and light distribution by side.
  float pole=sign(y),z=h/(cen?4.18:8.68);
  float shift=.26*sin(h*1.09+pole)*sin(3.14*z)+.17*pole*(1.-z);
  vec2 q=vec2(x-shift,h);
  vec2 field=q+pole*vec2(12.3,28.7);
  float eddy=noise(field*vec2(2.8,1.24))-.5;
  float n=noise(field*vec2(9.,4.)+2.7*eddy);
  float threads=noise(field*vec2(37.,14.)+2.9*n);
  float breadth=(cen?.81:1.18)+.14*pole+.38*eddy;
  vec2 b=vec2((q.x+.42*eddy)/breadth,(z-.744-.05*pole)*3.37);
  float shell=length(b)+.32*eddy+.15*(n-.5);
  float ridges=exp(-48.*(shell-.81)*(shell-.81));
  float cocoon=exp(-1.75*shell*shell)+.25*ridges;
  float wake=exp(-q.x*q.x/(.07+1.29*z))*(1.-smoothstep(.38,.76,z));
  float density=(.13+2.27*n*n)*(.36+1.42*threads*threads);
  vec3 plasma=mix(vec3(.086,.28,.51),vec3(.44,.28,.19),smoothstep(.59,1.46,shell));
  float taper=smoothstep(.62,2.1,h)*(1.-smoothstep(.94,1.12,z))*(1.-smoothstep(1.68,2.4,abs(x)));
  jet+=wide*plasma*density*(cocoon+.28*wake)*taper*(cen?.49:1.)*sqrt(sideGain);
  if(!cen){
   float shock=(h-end)*(h-end)+x*x;
   jet+=wide*vec3(1.,.82,.64)*(22.*exp(-shock/.012)+.85*exp(-shock/.094))*sideGain;
  }
 }
 return (jet+core)*u_jet*u_jet_duty*u_zoom.w;
}
// The same host galaxy, seen from outside, behind a supermassive nucleus: the
// nucleus is the lens, so the galactic slab is sampled through it rather than
// drawn as a flat backdrop. The two gates below (this one and the slab sampler
// that follows) are the two trace paths that must agree.
#elif BH_HOST_GALAXY || BH_SCENE==6
vec3 galTint(vec3 c){
 if(u_pal_a>2.5&&u_pal_a<3.5)return vec3(dot(c,vec3(.3,.59,.11)));
 if(u_pal_a>=BH_FIRST_NEW_PALETTE)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*newPaletteHue(u_pal_a,.6),.35);
 if(u_pal_a>8.5)return mix(c,dot(c,vec3(.3,.59,.11))*1.3*mixOk(srgbLin(vec3(.878,.188,.620)),srgbLin(vec3(.133,.827,.933)),.35),.16);
 if(u_pal_a<.5||u_pal_a>6.5)return mix(c,c.g*1.3*palette(.7),.16);
 return c;
}
vec3 galDisk(vec2 X,float footprint,float cosineInclination){
 vec2 p=X/max(u_gal.z,1.);
 vec2 uv=p/12.+.5;
 // All three textures have a black margin before their square boundary.
 if(dot(p,p)>=36.)return vec3(0.);
 float texels=max(footprint*2048./(12.*max(u_gal.z,1.)),1e-5);
 float lod=max(log2(texels),0.);
 vec4 wide=textureLod(u_galaxy_tex,uv,lod);
 vec2 nearUV=p/.375+.5;
 float edge=max(abs(nearUV.x-.5),abs(nearUV.y-.5));
 float blend=(1.-smoothstep(.32,.48,edge))*(1.-smoothstep(2.,16.,texels));
 vec4 light=wide;
 float nuclearStars=0.;
 if(blend>0.){
  vec2 starUV=nearUV;
  if(u_galaxy_nucleus>.5){
   // Sgr A* retains its compressed Keplerian S-star orbits.
   vec2 nuclear=nearUV-.5;
   float radius=max(length(nuclear)*.375,.008);
   float orbitRadius=.012+.012*clamp(floor((radius-.012)/.012+.5),0.,7.);
   float phase=-u_time*.018*.008*inversesqrt(orbitRadius*orbitRadius*orbitRadius);
   float cs=cos(phase),sn=sin(phase);
   starUV=.5+mat2(cs,sn,-sn,cs)*nuclear;
  }
  float nearLod=max(log2(texels*32.),0.);
  vec4 detail=textureLod(u_galaxy_near_tex,nearUV,nearLod);
  light.rgb=mix(wide.rgb,detail.rgb,blend);
  if(u_galaxy_nucleus>.5)nuclearStars=textureLod(u_galaxy_near_tex,starUV,nearLod).a*blend;
  else light.a=mix(wide.a,detail.a,blend);
 }
 if(u_galaxy_kind!=4.&&u_galaxy_kind<13.&&dot(p,p)>.0576){
  // Only individual stars move. A flat rotation curve gives constant
  // angular speed outside the core (Omega ~ 1/r). Quantize the angle to
  // discrete rigid rings (like the nuclear S-star orbits above) so long
  // runs do not progressively shear each baked star into a tangential
  // streak; texels within a ring rotate together. The unclamped radius
  // keeps the differential rotation physical at every disk radius.
  float rr=max(length(p)/12.,.008); // p/12. in texture coordinates
  float angle=u_gal.x*u_time*.002/max(rr,.012);
  float cs=cos(angle),sn=sin(angle);
  vec2 starsUV=(mat2(cs,sn,-sn,cs)*p)/12.+.5;
  float stars=textureLod(u_galaxy_stars_tex,starsUV,max(lod-1.,0.)).r;
  light.rgb+=vec3(1.,.91,.78)*stars*.67;
 }
 // RGB is baked emission. Alpha stores lane optical depth.
 float path=inversesqrt(.04+.96*cosineInclination*cosineInclination);
 light.rgb*=exp(-light.a*u_gal2.y*path*vec3(.70,1.,1.48));
 return galTint(light.rgb*.5*clamp(1.-u_zoom.z,0.,1.)+nuclearStars*vec3(.48,.64,1.));
}
float lineGauss(vec3 o,vec3 d,float sig,float flat_){
 vec3 os=o*vec3(1.,1.,flat_),ds=d*vec3(1.,1.,flat_);
 float dl=length(ds);ds/=dl;
 float tc=-dot(os,ds);vec3 cp=os+ds*tc;
 float b2=dot(cp,cp);
 return exp(-b2/(sig*sig))*(.5+.5*tanh(1.13*tc/sig))*sig*1.772/dl;
}
vec3 galaxy(vec3 o,vec3 d){
 if(u_zoom.w<=0.)return vec3(0.);
 float Rd=max(u_gal.z,1.);
 float H=Rd*(u_galaxy_kind==7.?.043:mix(.055,.11,u_gal2.w));
 float mu=abs(d.z);
 if(u_galaxy_kind==4.||u_galaxy_kind>=13.){
#if BH_SCENE==4
  // A spheroid uses the projected impact vector in the sky plane.
  vec3 sight=normalize(o),east=cross(sight,vec3(0,0,1));
  if(dot(east,east)<1e-6)east=vec3(1,0,0);else east=normalize(east);
  vec3 north=cross(east,sight),closest=o-d*dot(o,d);
  vec2 projected=vec2(dot(closest,east),dot(closest,north)*1.15);
  float front=smoothstep(-Rd,Rd,-dot(o,d));
  return galDisk(projected,length(o)*g_fw,1.)*front*u_zoom.w;
#else
  // An observer in an elliptical nucleus sees a diffuse halo. Rays nearly
  // parallel to the disk poles (d.xy ~ 0) would project the nuclear cusp
  // onto both poles as mirrored spikes; fade the sample toward the pole.
  float poleFade=smoothstep(.10,.40,length(d.xy));
  return galDisk(d.xy*Rd*.55,Rd*g_fw,1.)*u_zoom.w*.18*poleFade;
#endif
 }
 vec3 c=vec3(0.);
#if BH_SCENE==4
 c+=galTint(vec3(1.,.80,.55))*lineGauss(o,d,max(u_gal2.z,1.),2.2)*
     (.43/max(u_gal2.z,1.))*clamp(1.-u_zoom.z,0.,1.);
#endif
 // Clip the finite-thickness stellar slab against a bound enclosing its disk.
 // The three oblique samples resolve a dust lane inside the brighter slab.
 if(mu<1e-5){
  if(abs(o.z)>=H)return c*u_zoom.w*.9;
 }
 float dz=d.z<0.?-max(mu,1e-5):max(mu,1e-5);
 vec2 slab=(vec2(-H,H)-o.z)/dz;
 // Bound the interval to the disk itself rather than to the parameter just
 // outside a sphere of radius 6*Rd around the closest approach. galDisk()
 // discards every footprint outside p^2 >= 36 (|x| >= 6*Rd), so clipping the
 // slab to x^2+y^2 < (6*Rd)^2 removes oblique samples that only run to the
 // sphere boundary for a ray that never enters the disk footprint.
 float bound=6.*Rd;
 // Intersect the ray with the x^2+y^2 < (6*Rd)^2 cylinder: |o.xy+t*d.xy|^2=R^2
 // is d_xy_sq*t^2+2*od*t+(o_xy_sq-R_sq)=0, so the chord is centred at
 // -od/d_xy_sq (the 2D xy-chord midpoint, not the 3D closest approach
 // -dot(o,d)) with half-chord sqrt(disc)/d_xy_sq. A vertical ray (d_xy_sq ~ 0)
 // never moves in xy: live inside the footprint everywhere, empty when born
 // outside it.
 float od=dot(o.xy,d.xy), dxy=dot(d.xy,d.xy), mid=-od/max(dxy,1e-9);
 if(dxy<1e-9){bound=(dot(o.xy,o.xy)<bound*bound)?1e6:-1.;}
 else{float disc=od*od-dxy*(dot(o.xy,o.xy)-bound*bound);
  bound=(disc<=0.)?-1.:min(sqrt(disc)/dxy,1e6);}
 float first=max(max(min(slab.x,slab.y),mid-bound),0.);
 float last=min(max(slab.x,slab.y),mid+bound);
 if(last>first){
  float chord=last-first, smid=(first+last)*.5;
  float foot=smid*g_fw/max(mu,.11);
  float column=min(chord/(2.*H),6.)*.5;
  // Near-origin observers (|o| << H) with u_zoom.z == 0 see the disk plane
  // through the center for both galactic poles: the 2D nuclear cusp is
  // sampled at p ~ 0 twice and mirrored to d = (0,0,+-1). Fade the slab
  // contribution toward the pole (direction near (0,0,+-1) or center near
  // the origin) so it reads as diffuse halo, not a duplicated central spike.
  vec2 centerPos=(o+d*smid).xy;
  float poleFade=smoothstep(.12,.45,max(length(centerPos)/Rd,length(d.xy)));
  vec3 center=galDisk(centerPos,foot,mu)*poleFade;
  if(mu<.32){
   float t0=mix(first,last,.19),t1=mix(first,last,.81);
   vec3 flank=(galDisk((o+d*t0).xy,t0*g_fw/max(mu,.11),mix(mu,1.,.25))+
               galDisk((o+d*t1).xy,t1*g_fw/max(mu,.11),mix(mu,1.,.25)))*.5;
   center=mix(center,flank,.60*(1.-smoothstep(.16,.32,mu)));
  }
  c+=center*column;
 }
 // A thin, diffuse midplane dust sheet becomes visible across the bulge
 // at grazing angles. The arm lanes still carry the clumpy extinction.
 if(mu<.24){
  vec3 closest=o-d*dot(o,d);
  float height=closest.z/(.28*H);
  float depth=.62*u_gal2.y*exp(-height*height-length(closest.xy)/(2.2*Rd))*
              (1.-smoothstep(.06,.24,mu));
  c*=exp(-depth*vec3(.70,1.,1.48));
 }
 return c*u_zoom.w*.9;
}
#endif

#if BH_SCENE==2
// Use the identical crossing, transfer, turbulence and opacity code once
// the two lenses have merged. Convert the camera to remnant Rs first.
#define disk_color(p,n,d) disk_color_folded(p,n,d)
#endif
#if BH_FEEDING
// ---- Feeding quasar -------------------------------------------------------
// Steady inflow (src/bh_feeding.h holds the same laws). Gas rides fixed
// logarithmic spirals and needs FEED_FALL*(r/10)^1.5 seconds to reach the hole,
// so its angular speed is Keplerian at every radius. A parcel is known by two
// labels that never change: when it arrives and which spiral it is on. Noise
// drawn in those labels moves inward with the gas and never winds up.
uniform vec4 u_feed;      // detail (0 = off), feeding clock (s), flare, outer radius
uniform vec4 u_victim[6]; // arrival time, spiral label, size (r_s), stretch; size 0 = none
const float FEED_FALL=12.,FEED_WIND=3.4,FEED_WIND_FAR=1.3,FEED_CIRCULAR=9.;
float feedFall(float r){float q=.1*r;return FEED_FALL*q*sqrt(q);}
float feedWindFar(float r){
 float q=FEED_CIRCULAR/r;
 return FEED_WIND_FAR*log(r)-.5*(FEED_WIND-FEED_WIND_FAR)*log(1.+q*q);
}
// Value noise, periodic in x: x counts turns times an integer period.
float feedNoise(vec2 p,float period){
 vec2 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 float x0=mod(i.x,period),x1=mod(i.x+1.,period),y0=mod(i.y,1021.),y1=mod(i.y+1.,1021.);
 return mix(mix(hash21(vec2(x0,y0)),hash21(vec2(x1,y0)),f.x),
            mix(hash21(vec2(x0,y1)),hash21(vec2(x1,y1)),f.x),f.y);
}
// Dull red far out, white and blue-white near the hole.
vec3 feedHeat(float kelvin){
 vec3 c=pow(blackbodyRGB(kelvin),vec3(2.2));
 return c/max(dot(c,vec3(.2126,.7152,.0722)),.08);
}
// Light and coverage of the gas at a disk-plane crossing (premultiplied).
vec4 feedGas(vec3 x,vec3 diskN,float r){
 vec3 local=toDiskLocal(x,diskN);
 float sense=u_rotation<0.?-1.:1.,a=sense*atan(local.y,local.x);
 float lr=log(r),edge=max(u_isco,1.6),age=feedFall(r)+u_feed.y;
 float lab=a+FEED_WIND*lr,far=a+feedWindFar(r);
 float turn=lab/6.2831853,seed=mod(u_seed,613.);
 // One pixel in the plane, to fade filaments before they alias.
 float px=g_fw*length(g_cam-x)/max(abs(dot(diskN,g_photon)),.12);
 float across=6.2831853*r/sqrt(1.+FEED_WIND*FEED_WIND);
 // Heavier holes show finer structure for their size on screen.
 vec3 fine=floor(vec3(23.,61.,173.)*u_feed.x+.5);
 float w=feedNoise(vec2(turn*7.,age*.21+seed),7.)-.5;
 float n1=feedNoise(vec2(turn*fine.x+1.5*w,age*.5+seed*1.7),fine.x);
 float n2=feedNoise(vec2(turn*fine.y+2.6*w,age*1.15+seed*.6),fine.y);
 float n3=mix(.5,feedNoise(vec2(turn*fine.z+4.*w,age*2.6),fine.z),1.-smoothstep(.25,.9,px*fine.z/across));
 float crest=1.-abs(2.*n1-1.);crest*=crest*crest;
 float strand=.55*crest+.65*smoothstep(.35,.85,n2)+.42*(n3-.35);
 // The disk proper, then the reservoir: broad arms and clumps falling in.
 float disk=1.-smoothstep(.55,1.,r/u_disk_out);
 float drift=.012*u_feed.y+seed;
 float arm=.5+.5*cos(2.*(far+drift)+1.6*w);arm*=arm;
 float arm3=.5+.5*cos(3.*(far-.6*drift)-2.2*w+1.);arm3*=arm3*arm3;
 float clump=feedNoise(vec2(far/6.2831853*11.+w,age*.17+seed*.31),11.);
 clump=smoothstep(.42,.86,clump+.18*(n2-.5));
 float rim=1.-smoothstep(.68,1.,r/u_feed.w);
 float feed=(1.-disk)*rim*(.03+(1.1*arm*arm+.5*arm3*arm)*(.15+1.2*strand)+.45*clump*clump*(.35+.65*strand));
 // Gas inside the last stable orbit plunges: it thins into threads.
 float plunge=smoothstep(1.,edge*1.12,r);
 float density=disk*(.62+1.25*strand)*mix(.55*smoothstep(.5,.9,n2+.25*crest),1.,plunge)+feed;
 // Bodies. In labels a body is a fixed point; tides draw it out along its spiral.
 float heat=0.,debris=0.;
 float slope=(FEED_WIND_FAR+(FEED_WIND-FEED_WIND_FAR)/(1.+r*r/(FEED_CIRCULAR*FEED_CIRCULAR)));
 float lean=sqrt(1.+slope*slope),fall=feedFall(r),pace=lean*r/max(1.5*fall,.05);
 for(int i=0;i<6;i++){
  vec4 v=u_victim[i];
  if(v.z<=0.)continue;
  float dt=age-v.x;                        // > 0: trails behind the center
  float reach=v.z/pace+v.w*(dt>0.?13.:3.5);
  if(abs(dt)>2.6*reach)continue;
  float dl=mod(far-v.y+3.14159265,6.2831853)-3.14159265;
  // The stream kinks and frays once it is debris.
  dl+=v.w*(.16*w+.05*(n2-.5));
  float width=v.z*mix(1.,.55,v.w)+v.w*.05*r;
  float side=r*dl/(lean*width);
  if(abs(side)>3.)continue;
  float along=dt/reach;
  float body=exp(-side*side-along*along);
  body*=mix(1.,.35+1.5*crest+.8*n3,v.w);
  debris+=body;heat+=body*(.35+.65*v.w);
 }
 heat/=max(debris,1e-4);
 debris*=rim;                             // no hard edge where the gas ends
 density+=2.6*debris*smoothstep(1.,2.2,r);
 // Observed temperature: a steep artistic profile, times the redshift factor.
 vec3 radial=x/r,orbit=cross(diskN,radial)*sense;
 float beta=sqrt(.5/max(r-1.,2.)),sink=mix(.55,.04,plunge);
 vec3 velocity=orbit*beta*sqrt(1.-sink*sink)-radial*sink;
 float dop=sqrt(max(1.-dot(velocity,velocity),.05))/max(1.-dot(velocity,g_photon),.05);
 float g4=transportG4(dop,1.-1./r),g=sqrt(sqrt(g4));
 float kelvin=15500.*pow(3./max(r,3.),1.28)*(1.+1.7*heat*clamp(debris,0.,1.)*smoothstep(3.,14.,r)+.2*(strand-.5));
 float mixT=clamp(kelvin*mix(1.,g,.8),1150.,26000.);
 vec3 tint=feedHeat(mixT);
 // Palettes keep their hue in the cooler gas; the thermal palettes are the ramp itself.
 bool thermal=(u_pal_a>.5&&u_pal_a<2.5)||u_disk_blackbody>.5;
 if(!thermal){
  g_shift=g;g_beam=1.;
  vec3 pal=streamColor(r,clamp(kelvin/15000.,.12,.95));
  float lum=dot(pal,vec3(.2126,.7152,.0722));
  float own=(u_pal_a>2.5&&u_pal_a<3.5)||(u_pal_a>5.5&&u_pal_a<6.5)?1.:.5;
  tint=mix(tint,pal/max(lum,.03),own*(1.-.55*smoothstep(7000.,13000.,kelvin)));
 }
 // Released energy rises steeply inward; g^4 beaming is softened to g^2.6.
 float power=4.6*pow(3./max(r,2.4),2.05)*(1.+.7*u_feed.z*exp(-.22*max(r-3.,0.)));
 power+=2.6*min(debris,1.5)*(.35+heat)*pow(9./max(r,4.),1.1);
 power*=mix(.35,1.,plunge)*pow(g4,.65);
 if(u_quasar_glare>0.)power*=mix(1.,sqrt(u_quasar_glare),exp(-max(r-edge,0.)/(.4*u_disk_out)));
 float cover=1.-exp(-1.9*density);
 cover*=smoothstep(1.02,1.5,r);
 float depth=.12+.62*density-.38*disk;               // thick strands shine, gaps go dark
 return vec4(u_disk_emission*u_density*power*depth*tint*cover,clamp(cover*mix(.72,.97,disk),0.,1.));
}
// The jets, after radio and optical images of real ones (docs/BLACKHOLE-FIDELITY.md):
// straight, narrow beams on a parabolic wall (r ~ h^0.56; Cygnus A, M87), a
// bright spine in a fainter sheath with slightly brighter edges, compact knots
// that travel outward, and at the far end a hot spot inside a diffuse lobe.
// Every part is a Gaussian across the axis, so the line of sight through it is
// integrated exactly. d = distance of the ray from the axis, h = height there.
const float JET_BETA_FLOW=.917;  // Lorentz factor 2.5, the fastest layer in Cygnus A
const float JET_KNOT_SPEED=2.5;  // r_s per feeding second: 0.3 c on the clock of the disk
float quasarJetWidth(float h){
 float near=min(h,40.);
 return (.17*pow(max(near,.05),.56)+.03*max(h-40.,0.))*mix(.7,1.3,clamp(.5*u_jet_width,0.,1.))*(.7+.0375*u_jet_opening);
}
vec3 quasarJetHue(){
 return u_jet_color<.5?vec3(.42,.60,1.25):jet_color();
}
// Doppler ratio of the two sides, ((1+b cos)/(1-b cos))^2.7 for a continuous
// jet with a synchrotron index of -0.7, split evenly between them. Near the axis
// the side that points at the camera is held back against overexposure.
float jetSide(float cosView){
 float beta=JET_BETA_FLOW*cosView,share=pow((1.+beta)/(1.-beta),1.35*u_jet_beaming);
 return min(share,2.);
}
vec3 quasarJetLight(float d,float h,float slant,float side,float cosView){
 // Looking down a jet the camera sits inside its haze, which then has no shape.
 float haze=.5*(1.-smoothstep(.80,.995,abs(cosView)));
 if(h<1.2)return vec3(0.);
 float end=max(u_jet_len,8.);
 // The quasar's own beams (u_jet_end below -1) run a fixed length far past
 // the frame, so zooming never moves their ends. Not to scale.
 if(g_jetFrame>0.)end=u_jet_end<-1.?110.:min(end,g_jetFrame);
 float width=quasarJetWidth(h)*clamp(sqrt(end/11.),1.,1.4),q=d/width,q2=q*q;
 float gain=u_jet*u_jet_duty*jetSide(cosView)*mix(1.,side>0.?1.5:.5,u_jet_asymmetry);
 if(u_quasar_glare>0.)gain*=mix(1.,sqrt(u_quasar_glare),exp(-h/14.));
 float beam=smoothstep(1.3,3.6,h)*exp(-.8*h/end)*(1.-smoothstep(.95,1.01,h/end));
 vec3 hue=quasarJetHue(),light=vec3(0.);
 if(beam>0.&&q<11.){
  // Knots: irregular ejections on the clock of the disk, about 8 r_s apart.
  float knot=min(.3*jk_train(u_feed.y-h/(side>0.?JET_KNOT_SPEED:.88*JET_KNOT_SPEED),3.2,jk_salt(side)).x,1.2);
  float thin=1./(pow(width,.45)*max(slant,.25));
  light=thin*beam*(vec3(1.,.985,.97)*(3.4*exp(-13.*q2)+12.*knot*exp(-7.*q2))
        +hue*(.85*exp(-2.1*q2)+.16*exp(-14.*(q-.95)*(q-.95))+2.*knot*exp(-2.6*q2))
        // Light scattered by thin gas around the jet.
        +haze*hue*(.11*exp(-.75*q)+.02*exp(-.22*q)));
 }
#if BH_SCENE!=4
 // Where the jet stops: a compact hot spot, and the lobe it has inflated.
 float spot=.022*end+.4*width,lobe=.17*end;
 vec2 c=vec2(d,h-end),l=vec2(d/lobe,(h-.80*end)/(1.55*lobe));
 light+=vec3(.95,.97,1.)*2.5*exp(-dot(c,c)/(spot*spot))+hue*(.9*exp(-dot(c,c)/(9.*spot*spot))
      +haze*.26*exp(-dot(l,l)*dot(l,l))*(1.+.5*smoothstep(.4,1.,dot(l,l))));
#endif
 return gain*light;
}
#endif

#if BH_SCENE==0 || BH_SCENE==2 || BH_SCENE==4 || (BH_SCENE==6 && defined(BH_AMBIENT_VOLUMES))
// Grey absorption and optically thin emissivity for spectral index one.
vec2 radioSegment(float density,float radialTemperature,float g,float lengthRs){
 float tau=.04*density*lengthRs;
 float opacity=tau<.001?tau*(1.-.5*tau):1.-exp(-tau);
 return vec2(opacity*25.*density*radialTemperature*g*g*g,1.-opacity);
}
#ifdef BH_KERR
vec3 kerrSkyDirection(vec2 oct){
 vec3 v=vec3(oct,1.-abs(oct.x)-abs(oct.y));
 if(v.z<0.)v.xy=(1.-abs(v.yx))*mix(vec2(-1.),vec2(1.),greaterThanEqual(v.xy,vec2(0.)));
 return normalize(v);
}
// Invert the ZAMO tetrad at the current eye to recover the Bardeen
// coordinates. Alpha is positive along the local increasing-phi direction.
bool traceKerr(vec3 cam, vec3 ray, vec3 axis, vec3 north, float drama,
               out vec3 color, out float trans, out bool captured,
               out float impact, out vec3 sky, out vec3 origin, inout float diskDepth){
 float r=2.*length(cam), theta=acos(clamp(dot(normalize(cam),axis),-1.,1.));
 if(u_kerr_blend.x<1. &&
    fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))))>=u_kerr_blend.x)return false;
 float slack=1.+7.*step(.25,u_kerr_blend.y);
 if(u_kerr_geometry.x<=0. || abs(r/u_kerr_geometry.x-1.)>.02*slack ||
    abs(theta-u_kerr_geometry.y)>.017453293*slack || dot(cam,ray)>=0.)return false;
 float a=u_spin, mu=cos(theta), si=sin(theta);
 vec3 radial=normalize(cam-axis*dot(cam,axis)), east=cross(axis,radial);
 float sigma=r*r+a*a*mu*mu, delta=r*r-2.*r+a*a;
 float area=pow(r*r+a*a,2.)-a*a*delta*si*si;
 float lapse=sqrt(sigma*delta/area), omega=2.*a*r/area;
 // The future-directed momentum points opposite the traced ray.
 float angular=-sqrt(area/sigma)*si*dot(ray,east);
 float energy=lapse+omega*angular;
 float lambda=angular/energy, beta=sqrt(sigma)*dot(ray,north)/energy;
 vec2 celestial=vec2(-lambda/si,beta);
 vec2 uv=.5+.5*asinh(celestial/4.)/u_kerr_grid;
 if(any(lessThan(uv,vec2(0.)))||any(greaterThan(uv,vec2(1.))))return false;
 int size=textureSize(u_kerr_atlas,0).x;
 vec2 grid=uv*float(size-1);
 ivec2 nearest=ivec2(round(grid));
 vec4 meta=texelFetch(u_kerr_atlas,ivec3(nearest,0),0);
 if(meta.y<0.)return false;

 color=vec3(0.);trans=1.;diskDepth=1e9;
 origin=cam;impact=length(celestial)*.5;
 ivec2 lo=min(ivec2(grid),ivec2(size-2));
 vec2 f=grid-vec2(lo);
 // Split each cell along its diagonal. The nearest corner lies in the
 // selected triangle, so the footprint needs two additional reads.
 bool upper=f.x+f.y>1.;
 ivec2 corner=upper?lo+ivec2(1):lo;
 ivec2 xCorner=lo+ivec2(1,0), yCorner=lo+ivec2(0,1);
 vec4 m0=all(equal(corner,nearest))?meta:texelFetch(u_kerr_atlas,ivec3(corner,0),0);
 vec4 mx=all(equal(xCorner,nearest))?meta:texelFetch(u_kerr_atlas,ivec3(xCorner,0),0);
 vec4 my=all(equal(yCorner,nearest))?meta:texelFetch(u_kerr_atlas,ivec3(yCorner,0),0);
 vec2 w=upper?1.-f.yx:f;
 vec3 weight=vec3(1.-w.x-w.y,w);
 float margin=dot(weight,vec3(m0.x,mx.x,my.x));
 vec2 slope=upper?vec2(m0.x-my.x,m0.x-mx.x):vec2(mx.x-m0.x,my.x-m0.x);
 vec2 spacing=8.*u_kerr_grid/float(size-1)*sqrt(1.+(celestial/4.)*(celestial/4.));
 float width=max(.00001,length(slope/spacing)*r*g_fw*.5);
 g_sky_coverage=1.-smoothstep(-width,width,margin);
 sky=ray;
 if(g_sky_coverage>0.){
  vec3 escape=vec3(m0.x<0.&&m0.y>0.,mx.x<0.&&mx.y>0.,my.x<0.&&my.y>0.);
  vec3 blend=max(weight,vec3(1e-5))*escape;
  if(dot(blend,vec3(1.))>0.){
   vec3 direction=blend.x*kerrSkyDirection(m0.zw)+blend.y*kerrSkyDirection(mx.zw)
                 +blend.z*kerrSkyDirection(my.zw);
   if(dot(direction,direction)>1e-12)
    sky=normalize(radial*direction.x+east*direction.y+axis*direction.z);
  }else g_sky_coverage=0.;
 }
 captured=g_sky_coverage<=0.;

 if(u_disk_emission>0.){
  for(int k=0;k<3;k++){
   vec4 hit=texelFetch(u_kerr_atlas,ivec3(nearest,k+1),0);
   if(hit.x<2.*u_kerr_edge||hit.x>2.*u_disk_out)continue;
   float re=hit.x;
   float orbit=u_kerr_direction/(re*sqrt(re)+u_kerr_direction*a);
   float gtt=-(1.-2./re), gtphi=-2.*a/re;
   float gphiphi=re*re+a*a+2.*a*a/re;
   g_kerr_lapse=sqrt(max(1.e-8,-gtt+gtphi*gtphi/gphiphi))/energy;
   g_kerr_g=sqrt(max(1.e-8,-gtt-orbit*(2.*gtphi+orbit*gphiphi)))/
            (energy*max(1.e-6,1.-orbit*lambda));
   if(u_delay_on>.5)
    g_delay=hit.z*.35355339/(.3*(abs(u_rotation)>1.e-6?abs(u_rotation):1.));
   g_hit=float(k);
   vec3 point=.5*re*(radial*cos(hit.y)+east*sin(hit.y));
   diskDepth=max(0.,dot(point-cam,ray));
   // Use the physical ISCO in the common thin-disk shading function.
   float orderGain=imageGain(k,length(point));
#if BH_SCENE==0
   // as in the traced disk: a faded rim lets the next image through
   color+=trans*orderGain*disk_color(point,axis,drama);
   g_kerr_g=0.;g_delay=0.;trans*=1.-g_cov;
   if(trans>.02)continue;
#else
   color=orderGain*disk_color(point,axis,drama);
   g_kerr_g=0.;g_delay=0.;trans=0.;
#endif
   break;
  }
 }
 return true;
}
#endif

vec3 sweptJetAxis(vec3 axis){
 vec3 e=normalize(cross(axis,abs(axis.z)<.9?vec3(0,0,1):vec3(0,1,0)));
 float sw_r=u_jet_sweep_rate>0.?u_jet_sweep_rate:.07,sw_a=u_jet_sweep_amp>0.?u_jet_sweep_amp:.06;
 return normalize(axis+sw_a*(e*cos(u_time*sw_r)+cross(axis,e)*sin(u_time*sw_r)));
}
#if BH_SCENE==4
// Share of the bent, occluded jet base in the zoom. The rest is the projected
// beam that spans the host galaxy.
float nearJet(float dist){return u_feed.x>.5?1.-smoothstep(70.,210.,dist):0.;}
#endif
void traceSingle(vec3 cam,vec3 ray,vec3 diskN,vec3 right,float closeFX,
                 out vec3 color,out float trans,out bool captured,
                 out float impact,out vec3 dsky,out vec3 osky,out vec3 dust){
 color=vec3(0.);trans=1.;dust=vec3(1.);g_cam=cam;
 // A static observer tetrad: Euclidean ray components are LOCAL directions.
 float R=length(cam),observerMetric=max(1.-1./R,1e-6);
 vec3 normal=cam/R,perp=ray-normal*dot(ray,normal);
 float tang=length(perp);vec3 tangent=tang>1e-7?perp/tang:right;
 bool inward=dot(ray,normal)<0.;
 impact=R*tang/sqrt(observerMetric);
 float row=trRow(impact);vec2 end=trEnds(row);
 bool scatter=end.x<.9999; // integrated turning endpoint versus horizon u=1
 float start=trSample(u_tr_forward,1.-sqrt(max(1.-1./(R*end.x),0.)),row);
 float phase0=scatter&&!inward?2.*end.y-start:start;
 float direction=(!scatter&&!inward)?-1.:1.;
 float finish=scatter?2.*end.y:inward?end.y:0.;
 float extent=abs(finish-phase0);
 // Critical strip cannot be assigned an escape direction. Black unresolved
 // coverage is a bounded angular approximation, never a fabricated sky ray.
 bool unresolved=inward&&abs(impact/BH_CRITICAL_IMPACT-1.)<exp(-16.);
 captured=(!scatter&&inward)||unresolved;
 g_observer=observerMetric;
 float visibleExtent=extent;
#ifdef BH_AMBIENT_VOLUMES
 float dustStop=captured?dot(-cam,ray):1e10;
#endif
 float crossing=atan(-dot(diskN,normal),dot(diskN,tangent));
 crossing=mod(crossing,PI);
 if(crossing<1e-6)crossing+=PI;
#if BH_FEEDING
 // Transmission left behind each crossing, for light emitted beyond it.
 vec3 feedPhi=vec3(1e9),feedTrans=vec3(1.);
#endif
 // Exactly coplanar rays use the empty-sheet limit; no arbitrary cutout.
 bool coplanar=abs(dot(diskN,normal))+abs(dot(diskN,tangent))<1e-7;
#if BH_SCENE==4
 // Skip inverse-atlas lookups when even periapsis is outside the gas.
 if(end.x*max(u_disk_out,u_feed.w)>=1.)
#endif
 for(int k=0;k<12;k++){
  float phi=crossing+float(k)*PI;
  if(u_radio>.5||phi>=extent||coplanar||unresolved)break;
  float phase=phase0+direction*phi;
  float folded=scatter?min(phase,2.*end.y-phase):phase;
  float u=trSample(u_tr_inverse,folded/end.y,row);
  float r=1./max(u,1e-10);
#if BH_FEEDING
  if(u_feed.x>.5){
   if(r>1.02&&r<u_feed.w&&u_disk_emission>0.){
    vec3 radial=normal*cos(phi)+tangent*sin(phi);
    vec3 angular=-normal*sin(phi)+tangent*cos(phi);
    float nt=clamp(impact*u*sqrt(max(1.-u,0.)),0.,1.);
    bool incoming=scatter?phase<end.y:inward;
    g_photon=-((incoming?-1.:1.)*sqrt(max(1.-nt*nt,0.))*radial+nt*angular);
    vec4 gas=feedGas(radial*r,diskN,r);
    float orderGain=imageGain(k,r);
    color+=trans*orderGain*gas.rgb;
    trans*=1.-gas.a;
    if(k<3){feedPhi[k]=phi;feedTrans[k]=trans;}
#ifdef BH_AMBIENT_VOLUMES
    if(k==0)dustStop=max(0.,dot(radial*r-cam,ray));
#endif
   }
   if(k>=2||trans<.004)break;
   continue;
  }
#endif
  // Count geometric crossings, including the central gap. The surface is
  // opaque: nothing is seen past the nearest intersection in the emitting
  // annulus, except where its faded rim covers only part of the pixel.
#if BH_SCENE==2
  float gasEdge=max(u_disk_out,1.83*u_scn.z/max(u_fx.w,1e-3));
#else
  float gasEdge=u_disk_out;
#endif
  if(r>=u_isco&&r<=gasEdge&&u_disk_emission>0.){
   vec3 radial=normal*cos(phi)+tangent*sin(phi);
   vec3 angular=-normal*sin(phi)+tangent*cos(phi);
   float nt=clamp(impact*u*sqrt(max(1.-u,0.)),0.,1.);
   bool incoming=scatter?phase<end.y:inward;
   vec3 backwards=(incoming?-1.:1.)*sqrt(max(1.-nt*nt,0.))*radial+nt*angular;
   g_photon=-backwards;
   g_hit=float(k);
   float orderGain=imageGain(k,r);
   if(u_delay_on>.5){
    float d0=trSample(u_delay,start/end.y,row);
    float d1=trSample(u_delay,folded/end.y,row);
    float t0=R+log(R-1.),t1=r+log(r-1.);
    float delay=abs(t1-t0)+abs(d1-d0);
    if(scatter&&inward&&phase>end.y){
     float turn=1./end.x;
     delay=t0+t1-2.*(turn+log(turn-1.))+2.*trSample(u_delay,1.,row)-d0-d1;
    }
    // Match the pattern clock to Omega=1/sqrt(2*r^3) in rs/c units.
    g_delay=delay*.70710678/(.3*(abs(u_rotation)>1e-6?abs(u_rotation):1.));
   }
#if BH_SCENE==2
   // The optically thinner near side can transmit the secondary image
   // from below the hole. Trace the next crossing through the real gap.
   vec3 light=vec3(0.);
   float sheet=0.;
   if(r<=u_disk_out){
    g_dout=u_disk_out;
    light=orderGain*disk_color(radial*r,diskN,closeFX);
    sheet=g_cov;
   }
   float front=k==0?smoothstep(.05,.55,dot(normal,radial)):0.;
   // At high prograde spin the local ISCO can be inside the
   // Schwarzschild atlas photon sphere. Suppress the unresolved
   // plunging light there so it cannot eclipse the critical curve.
   float escape=smoothstep(1.5,2.35,r);
   float opacity=mix(1.,.38,front)*escape;
   color+=trans*light*opacity;
   trans*=1.-opacity*sheet;
   // The surrounding gas shows wherever the new inner disk has not filled in.
   g_delay=0.;
   g_cam=cam*u_fx.w;
   color+=trans*remnantGas(radial*r*u_fx.w,closeFX);
   g_cam=cam;
   trans*=1.-.46*g_cov*u_disk_emission;
   g_delay=0.;
   if(trans>.01&&k<2)continue;
   visibleExtent=mix(phi,extent,trans);
#else
   color+=trans*orderGain*disk_color(radial*r,diskN,closeFX);
#ifdef BH_AMBIENT_VOLUMES
   dustStop=min(dustStop,max(0.,dot(radial*r-cam,ray)));
#endif
   g_delay=0.;
#if BH_SCENE==0 || BH_SCENE==4 || BH_SCENE==6
   // Ending the trace at a faded rim cut the far side's lensed arc off
   // along a hard edge, with a dark gap before the near side.
   trans*=1.-g_cov;
   visibleExtent=mix(phi,extent,trans);
   if(trans>.02&&k<2)continue;
#else
   visibleExtent=phi;trans=0.;
#endif
#endif
   break;
  }
 }
#if BH_SCENE==2
 // Apply the same transfer before blending the two independent traces.
#endif
#ifdef BH_AMBIENT_VOLUMES
 // At the dust radii a straight chord is cheap and preserves foreground
 // ordering. The bent path still determines where the opaque disk ends it.
 vec3 dustGlow;
 ambientVolumes(cam,ray,diskN,max(0.,dustStop),dust,dustGlow);
#if BH_SCENE==0 || BH_SCENE==4 || BH_SCENE==6
 // The holes in the fringe also reveal the far side of the dust cloud.
 if(trans>0.&&dustStop<1e9&&!captured){
  vec3 farDust,farGlow;
  ambientVolumes(cam,ray,diskN,1e10,farDust,farGlow);
  dustGlow=mix(dustGlow,farGlow,trans);
  dust=mix(dust,farDust,trans);
 }
#endif
 color=color*dust+u_disk_emission*dustGlow;
#endif
#if BH_FEEDING
 // Glare of the nucleus in the gas around it. It stops at the shadow's edge.
 if(u_feed.x>.5&&!captured){
  float out_=impact-BH_CRITICAL_IMPACT;
  color+=u_disk_emission*(1.+.6*u_feed.z)*(vec3(.95,.72,.50)*.26*exp(-.55*out_)+vec3(.42,.50,.80)*.022*exp(-.13*out_));
 }
#endif
 float halfFrame=length(cam)/max(u_radius,1e-4);
#ifdef BH_TOUCH_VIEW
 halfFrame/=clamp(u_resolution.x/u_resolution.y,.4,1.); // a tall frame holds longer jets
#endif
 g_jetReach=0.;
 g_jetFrame=0.;
 if(u_jet_end!=0.){
  // A jet leaning toward the eye looks longer than it is: solve for the
  // length whose near end still lands inside the frame.
  float dist=max(length(cam),1.),want=abs(u_jet_end)*halfFrame;
  float lean=abs(dot(cam/dist,u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN));
  float fit=want*dist/max(dist*sqrt(max(1.-lean*lean,0.))+want*lean,1e-3);
  if(u_jet_end>0.)g_jetReach=100.; // fixed: zooming never moves the lobes
  else g_jetFrame=max(fit,11.); // 11: never shorter than the unfitted beams were
 }
#if BH_FEEDING
 // The analytic beams need a view off the jet axis. The zoom hands over to the
 // projected host-scale beam (radioOutflow) with distance.
 bool feedJet=u_feed.x>.5&&u_jet>0.&&u_jet_duty>0.&&!unresolved&&abs(dot(normal,diskN))<.985;
#if BH_SCENE==4
 float jetShare=nearJet(R);
 feedJet=feedJet&&jetShare>0.;
#else
 const float jetShare=1.;
#endif
 if(feedJet){
  vec3 axis=u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN;
#if BH_SCENE==6
  if(u_enh>.5&&u_jet_sweep_amp>0.)axis=sweptJetAxis(axis);
#endif
  // Each jet meets the orbital plane of the ray once per half turn. There the
  // ray is as good as straight, so its closest approach to the axis is exact.
  float inPlane=length(vec2(dot(axis,normal),dot(axis,tangent)));
  float offPlane=min(abs(dot(axis,cross(normal,tangent))),1.);
  float along=atan(dot(axis,tangent),dot(axis,normal));
  for(int lobe=0;lobe<4;lobe++){
   float mid=along+float(lobe-1)*PI;
   if(mid<=.002||mid>=extent)continue;
   float phase=phase0+direction*mid;
   float u=trSample(u_tr_inverse,(scatter?min(phase,2.*end.y-phase):phase)/end.y,row),r=1./max(u,1e-8);
   if(r<1.2||r>2.*u_jet_len+40.)continue;
   float side=dot(axis,normal*cos(mid)+tangent*sin(mid))<0.?-1.:1.;
   float nt=clamp(impact*u*sqrt(max(1.-u,0.)),.02,1.),nr2=1.-nt*nt;
   float slant2=max(1.-nr2*inPlane*inPlane,1e-3);
   float h=r*inPlane*(1.-nr2*offPlane*offPlane/slant2),d=r*nt*offPlane/sqrt(slant2);
   // A jet that points toward or away from the camera leaves the path at one
   // end. Fade it there, so its glow has no edge across the frame.
   float open_=acos(min(abs(dot(axis,normal)),1.));
   float ends=smoothstep(0.,.6*open_,mid)*smoothstep(0.,.25,extent-mid);
   float through=ends*(mid<feedPhi.x?1.:mid<feedPhi.y?feedTrans.x:mid<feedPhi.z?feedTrans.y:feedTrans.z);
#if BH_SCENE==4
   // A host whose far jet is not seen keeps a single one here as well.
   if(side<0.)through*=smoothstep(0.,.22,u_gal.y);
#endif
   color+=jetShare*through*imageGain(mid>PI?1:0,r)*quasarJetLight(d,h,sqrt(slant2),side,side*dot(axis,normal));
  }
 }
#endif
#if BH_SCENE!=4
 // Integrate the bent path up to the first opaque disk crossing or horizon.
 // The zoom has the analytic beams and the projected one in radioOutflow.
 bool integrateJet=u_jet>0.&&u_jet_duty>0.&&!unresolved;
#if BH_SCENE==6
 integrateJet=integrateJet&&!feedJet;
#endif
 if(integrateJet){
  vec3 axis=u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN;
  if(u_enh>.5
#if BH_SCENE==6
     &&(u_feed.x<.5||u_jet_sweep_amp>0.)
#endif
    )axis=sweptJetAxis(axis);
  // Trim the infinite escaping tail to the finite emitting volume.
  float edgePhase=trSample(u_tr_forward,1.-sqrt(max(1.-1./(max(4.*u_jet_len,4.)*end.x),0.)),row);
  float begin=max(0.,inward?edgePhase-phase0:0.);
  float stop=min(visibleExtent,scatter?2.*end.y-edgePhase-phase0:inward?extent:phase0-edgePhase);
#if BH_LIGHT
  const int JET_SAMPLES=16;
#else
  const int JET_SAMPLES=32;
#endif
  float stepPhi=max(stop-begin,0.)/float(JET_SAMPLES);
  for(int j=0;j<JET_SAMPLES;j++){
#if BH_SCENE==6
   // Per-pixel stratified offset: trades banding along the long jet path for fine noise.
   float jetJit=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
   jetJit=mix(.5,jetJit,smoothstep(.3,.55,1.-abs(dot(ray,axis))));
   float phi=begin+(float(j)+jetJit)*stepPhi,phase=phase0+direction*phi;
#else
   float phi=begin+(float(j)+.5)*stepPhi,phase=phase0+direction*phi;
#endif
   float folded=scatter?min(phase,2.*end.y-phase):phase;
   float u=trSample(u_tr_inverse,folded/end.y,row),r=1./max(u,1e-8);
   vec3 radial=normal*cos(phi)+tangent*sin(phi);
   vec3 angular=-normal*sin(phi)+tangent*cos(phi);
   float nt=clamp(impact*u*sqrt(max(1.-u,0.)),0.,1.);
   bool incoming=scatter?phase<end.y:inward;
   vec3 photon=-((incoming?-1.:1.)*sqrt(max(1.-nt*nt,0.))*radial+nt*angular);
   float properLength=r*stepPhi/max(nt,1e-6);
   vec3 jetLight=jet_emission(radial*r,axis,photon);
#ifdef BH_AMBIENT_VOLUMES
   if(any(greaterThan(jetLight,vec3(0.))) && any(lessThan(dust,vec3(.999)))){
    // Use the path to this emitter, so a near jet can stand in front.
    vec3 jetT,unusedGlow;
    ambientVolumes(cam,ray,diskN,max(0.,dot(radial*r-cam,ray)),jetT,unusedGlow);
    jetLight*=jetT;
   }
#endif
   color+=u_jet*u_jet_duty*properLength*jetLight;
  }
 }
#endif
#if BH_SCENE==6||BH_SCENE==4
 // The wind along the bent path, up to the first opaque disk crossing.
 if(u_wind>0.&&!unresolved&&end.x*WIND_REACH>=1.){
  vec3 axis=u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN;
  float edgePhase=trSample(u_tr_forward,1.-sqrt(max(1.-1./(WIND_REACH*end.x),0.)),row);
  float begin=max(0.,inward?edgePhase-phase0:0.);
  float stop=min(visibleExtent,scatter?2.*end.y-edgePhase-phase0:inward?extent:phase0-edgePhase);
#if BH_LIGHT
  const int WIND_SAMPLES=14;
#else
  const int WIND_SAMPLES=28;
#endif
  float stepPhi=max(stop-begin,0.)/float(WIND_SAMPLES);
  float jit=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
  vec3 wind=vec3(0.);
  for(int j=0;j<WIND_SAMPLES;j++){
   float phi=begin+(float(j)+jit)*stepPhi,phase=phase0+direction*phi;
   float u=trSample(u_tr_inverse,(scatter?min(phase,2.*end.y-phase):phase)/end.y,row),r=1./max(u,1e-8);
   if(r>WIND_REACH)continue;
   vec3 radial=normal*cos(phi)+tangent*sin(phi),angular=-normal*sin(phi)+tangent*cos(phi);
   float nt=clamp(impact*u*sqrt(max(1.-u,0.)),0.,1.);
   bool incoming=scatter?phase<end.y:inward;
   vec3 photon=-((incoming?-1.:1.)*sqrt(max(1.-nt*nt,0.))*radial+nt*angular);
   wind+=min(r*stepPhi/max(nt,1e-6),6.)*quasarWind(radial*r,axis,photon);
  }
  // The shadow stays dark.
  color+=(captured?.002:.042)*u_wind*wind;
 }
#endif
 // The inverse turning radius bounds the entire path. A missed radio
 // volume would otherwise take every sample at zero step length.
 if(u_radio>.5&&!unresolved&&u_disk_emission>0.&&(BH_SCENE!=4||end.x*u_disk_out>=1.)){
  float edgePhase=trSample(u_tr_forward,1.-sqrt(max(1.-1./(u_disk_out*end.x),0.)),row);
  float begin=max(0.,inward?edgePhase-phase0:0.);
  float stop=min(extent,scatter?2.*end.y-edgePhase-phase0:inward?extent:phase0-edgePhase);
#if BH_LIGHT
  const int samples=12;
#else
  const int samples=24;
#endif
  float stepPhi=max(stop-begin,0.)/float(samples),intensity=0.;
  for(int j=0;j<samples;j++){
   float phi=begin+(float(j)+.5)*stepPhi,phase=phase0+direction*phi;
   float folded=scatter?min(phase,2.*end.y-phase):phase;
   float r=1./max(trSample(u_tr_inverse,folded/end.y,row),1e-8);
   if(r<u_isco||r>u_disk_out)continue;
   vec3 radial=normal*cos(phi)+tangent*sin(phi);
   float height=dot(radial,diskN)/max(.25,u_flow_extent);
   float density=exp(-height*height)*pow(u_isco/r,1.5);
   float metric=1.-1./r,nt=clamp(impact/r*sqrt(metric),0.,1.);
   vec3 orbit=cross(diskN,radial);
   float beta=sign(u_rotation)*sqrt(.5/max(r-1.,2.));
   float projected=-nt*dot(orbit,-normal*sin(phi)+tangent*cos(phi))/max(length(orbit),1e-6);
   float g=sqrt(metric*(1.-beta*beta)/g_observer)/(1.-beta*projected);
   float dl=r*stepPhi/max(nt,1e-6);
   vec2 segment=radioSegment(density,u_isco/r,g,dl);
   intensity+=trans*segment.x;
   trans*=segment.y;
  }
  color+=intensity*u_disk_emission*palTint(6.,clamp(intensity,0.,1.),1.,1.,3.,0.,0.,0.,0.);
 }
 float skyPhi=extent;
 dsky=normalize(normal*cos(skyPhi)+tangent*sin(skyPhi));
 osky=-impact*(-normal*sin(skyPhi)+tangent*cos(skyPhi));
}
#endif
// Static local observer for the TDE and non-atlas quasar integrator.
// u=1/r, (du/dphi)^2 + u^2 (1-u) = 1/b^2. The angular momentum
// vector points along the backward ray, opposite the emitted photon.
vec3 marchImpact(vec3 cam,vec3 ray){
 g_observer=max(1.-u_lensing/length(cam),1e-6);
 return cross(cam,ray)/sqrt(g_observer);
}
// Circular emitters only see the tangential component of the photon.
// Its magnitude is b sqrt(1-1/r)/r, including after a radial turn.
vec3 marchPhotonTangent(vec3 angular,vec3 hit){
 float r=max(length(hit),1.);
 return cross(hit,angular)*(sqrt(max(1.-u_lensing/r,0.))/(r*r));
}
#if BH_BIRTH
// ---- Black Hole Birth: 7 stellar collapse, 8 neutron stars ---------------
// Everything here is sampled along the bent ray, one integrator segment at a
// time, so the new hole shadows and lenses the gas behind it and gas in
// front of it covers the shadow. The uniform slots are laid out by
// bh_birth_frame (blackhole_scenes.h); the timeline is bh_birth.h.
#ifndef BH_TIDAL
uniform vec4 u_tidal;
#endif
// Value noise on a unit lattice, the lattice values baked once into a 128^3
// texture (bh_birth_noise_bake in gles3_blackhole.c, period 128). The smoothed
// fraction moves the sample point, so the texture unit's linear filter does the
// eight-corner blend: one fetch instead of eight hashes, several times a pixel
// per gas sample.
uniform highp sampler3D u_bb_noise;
float bbN(vec3 x){
 vec3 i=floor(x),f=x-i;f=f*f*(3.-2.*f);
 return textureLod(u_bb_noise,(i+f+64.5)/128.,0.).r;
}
// Each octave is turned, so the lattice of one never lines up with the next.
const mat3 BB_ROT=mat3(.36,.48,-.8,-.8,.6,0.,.48,.64,.6);
// Ridged noise: thin bright filaments where the octaves cross their middle.
float bbRidge(vec3 p){
 float s=0.,a=.5;
 for(int i=0;i<3;i++){float n=1.-abs(2.*bbN(p)-1.);s+=a*n*n;p=BB_ROT*p*2.13+vec3(5.3,1.7,8.1);a*=.5;}
 return s*1.1429;
}
// The part of a segment (start a, unit direction d, length len) inside a
// sphere of radius R about c, as distances from a; x >= y means none.
vec2 bbSphere(vec3 a,vec3 d,float len,vec3 c,float R){
 vec3 o=a-c;float b=dot(o,d),h=b*b-dot(o,o)+R*R;
 if(h<=0.)return vec2(1.,0.);
 h=sqrt(h);return vec2(max(-b-h,0.),min(-b+h,len));
}
vec3 bbTurn(vec3 v,vec3 k,float ang){
 float c=cos(ang),s=sin(ang);
 return v*c+cross(k,v)*s+k*dot(k,v)*(1.-c);
}
// Twin jets along +-z, integrated across their Gaussian spine where the
// segment passes closest to the axis. They are narrow, a few degrees, with
// knots moving outward and a bright working surface at the head.
// The whole crossing is added once, in the one segment that holds the point of
// closest approach (t in [0,len)): the line integral of a Gaussian of width w
// along the ray is w*sqrt(pi)/sin(angle to the axis), which is  below.
// The other segments of the same crossing add nothing, by design.
vec3 bbJet(vec3 a,vec3 d,float len){
 float js=u_tde2.y,head=u_tde2.z;
 if(js<=0.||head<=0.)return vec3(0.);
 float bj=d.z,den=max(1.-bj*bj,2e-3);
 float t=(bj*a.z-dot(d,a))/den;
 if(t<0.||t>=len)return vec3(0.);
 vec3 x=a+d*t;float ah=abs(x.z),dist=length(x.xy);
 if(ah<1.3||ah>head+1.5)return vec3(0.);
 float w=.15+.036*ah;
 float core=exp(-dist*dist/(w*w))+.16*exp(-dist*dist/(10.*w*w));
 // A ray nearly along the axis crosses many knots at once: average them (the
 // mean of the sine over the Gaussian stretch) instead of sampling one point,
 // which drew rings around the jet.
 float damp=exp(-.42*w*w*bj*bj/den);            // of the swing only; the .6 mean stays
 float side=x.z<0.?-1.:1.;
 float launch=u_gw2.x-ah/(side<0.?8.:9.);
 float knots=.6+damp*.45*(min(jk_train(launch,.9,jk_salt(side)).x,2.5)-.6);
 float tip=exp(-(ah-head)*(ah-head)/(.5+.004*head*head));
 float along=smoothstep(1.3,2.6,ah)*(1.-smoothstep(head-.4,head+1.2,ah))*(.3+2.4/(1.+.08*ah));
 float toward=1.+.45*sign(x.z)*(-bj);          // the approaching jet is the brighter one
 float path=min(w*1.7725/sqrt(den),5.);
 return vec3(.50,.72,1.)*js*core*(along*knots+2.2*tip*smoothstep(0.,2.,head-1.3))*toward*path*2.4;
}
// Gas falling back toward the new hole: thin streams whose pattern moves in.
vec3 bbFallback(vec3 x,float r,float amount){
 if(amount<=0.||r>10.||r<1.3)return vec3(0.);
 amount*=(1.-smoothstep(6.5,10.,r));
 vec3 dr=x/r;
 float f=bbRidge(dr*4.5+vec3(0.,0.,r*.35+u_gw2.x*.9));
 return vec3(1.,.58,.28)*f*f*f*f*exp(-r/3.4)*amount*(.5+1.2*exp(-dr.z*dr.z*4.));
}
#if BH_SCENE==15
const float BB_R0=6.;
float bbExtent(){return max(max(u_tde.x*1.42*step(.001,u_tde.y),u_tde.w*1.75),u_tidal.x>0.?10.:0.);}
// Emission per unit length in rgb, extinction per unit length in a.
vec4 bbGas(vec3 x){
 vec4 o=vec4(0.);
 float r=length(x),t=u_gw2.x,R=u_tde.x;
 // The star's ragged upper atmosphere: haze and prominences, never a clean edge.
 if(u_tde.y>0.&&R>0.&&r<R*1.42&&r>R*.9){
  vec3 dr=x/r;float hgt=max(r-R,0.)/R;
  float fil=bbRidge(dr*6.5+vec3(0.,0.,t*.11)+hgt*1.8);
  float arch=smoothstep(.5,.78,bbN(dr*2.4+vec3(t*.03,0.,5.)));
  float dens=exp(-hgt*20.)*(.25+1.6*fil*fil)+arch*exp(-hgt*6.)*fil*fil*fil*fil*1.6;
  vec3 c=mix(vec3(1.,.52,.2),vec3(.7,.84,1.),u_tde.z)*(1.+7.*u_tde.z*u_tde.z);
  o.rgb+=c*dens*.26*u_tde.y*(1.-.45*u_tde3.x);
 }
 float Re=u_tde.w;
 if(Re>0.&&u_tde2.w>0.){
  // Homologous expansion: the pattern is fixed in the gas and grows with it,
  // stretched along the jet axis, with fingers of uneven reach.
  float s=Re/BB_R0;
  vec3 q=x/s;q.z/=1.32;
  float lq=length(q),rq=lq/BB_R0;
  if(rq<1.3){
   vec3 dr=q/max(lq,1e-4);
   // Inside rq=.48 the uneven edge has no effect, whatever its reach.
   float fing=rq>.48?.62*bbN(dr*3.7+11.3)+.38*bbN(dr*8.9+2.1):.5;
   float edge=.72+.52*fing;
   float body=smoothstep(.14,.5,rq)*(1.-smoothstep(edge-.16,edge,rq));
   // The fireball inside the shell hides the center until it thins.
   float core=(1.-smoothstep(.12,.62,rq))*u_tidal.y;
   if(core>.002){
    float boil=bbRidge(q*.9+vec3(0.,0.,.25*u_tde3.y));
    o.rgb+=mix(vec3(1.,.5,.12),vec3(1.,.95,.8),boil)*core*(.5+2.5*boil*boil)*u_tde2.w;
    o.a+=core*1.4;
   }
   if(body>0.){
    float age=u_tde3.y;
    vec3 p=q*1.25+vec3(0.,0.,.02*age);
    p+=.55*(vec3(bbN(q*.6+3.),bbN(q*.6+17.),bbN(q*.6+31.))-.5);
    float web=bbRidge(p);web=web*web*web;
    float lump=bbN(q*.38+7.7);
    float knot=smoothstep(.62,.9,bbN(q*2.6+19.));
    float rho=body*(.004+3.*web+1.5*knot*web)*(.2+1.8*lump*lump);
    float rim=smoothstep(edge-.24,edge-.06,rq);
    float heat=clamp(.8-.8*rq-.02*age+.65*web+.45*knot,0.,1.);
    vec3 c=mix(mix(vec3(.7,.05,.04),vec3(1.,.4,.07),smoothstep(0.,.45,heat)),vec3(1.,.93,.72),smoothstep(.45,1.,heat));
    c=mix(c,vec3(.3,.72,1.),rim*.6*(.35+.65*lump));
    o.rgb+=c*rho*u_tde2.w*(.34+1.5/(s*s));
    o.a+=rho*(.8*u_tidal.y+.02);
   }
  }
 }
 o.rgb+=bbFallback(x,r,u_tidal.x);
 return o;
}
// The star's convective surface toward n, seen at cosine mu.
vec3 bbStarSurface(vec3 n,float mu){
 float t=u_gw2.x,c=u_tde3.x,sh=u_tde.z;
 float churn=t*.06+c*c*1.4;
 vec3 w=n+.13*(vec3(bbN(n*2.+churn),bbN(n*2.+5.+churn),bbN(n*2.+9.-churn))-.5);
 float big=bbRidge(BB_ROT*w*3.1+vec3(0.,0.,churn));
 float fine=bbRidge(w.zxy*10.5+vec3(churn*2.,0.,0.));
 float lanes=clamp(.62*big+.46*fine,0.,1.);
 float cell=1.-lanes;
 float sink=smoothstep(.42,.7,bbN(n*1.6+vec3(0.,churn*.5,3.)))*c;
 float giant=.55+.9*bbN(n*1.9+vec3(churn*.4,7.,0.));
 float T=mix(2300.,5900.,pow(cell,1.3))*(1.-.22*c)*(1.-.35*sink)*(.8+.2*mu);
 vec3 col=blackbodyRGB(T);
 col*=col*(.09+1.35*pow(cell,1.6))*giant*(1.-.3*c)*(.32+.68*mu);
 // The shock's heat shows first in the lanes between the cells.
 float leak=smoothstep(1.-1.3*sh,1.3-1.3*sh,lanes+.3*bbN(n*5.+t*.7));
 float boil=bbRidge(BB_ROT*w*5.3+vec3(t*.9,0.,-t*.6));
 col+=blackbodyRGB(mix(9000.,21000.,boil))*sh*(1.5*leak*(.3+.7*fine)+sh*sh*(.03+.8*boil*boil*boil*giant));
 return col;
}
// The surface is a little out of round and moves; a few sphere-trace steps find it.
bool bbSolid(vec3 a,vec3 d,float len,out vec3 col,out float at,out float alpha){
 float R=u_tde.x;
 if(R<=0.||u_tde.y<=0.)return false;
 vec2 tt=bbSphere(a,d,len,vec3(0.),R*1.05);
 if(tt.x>=tt.y)return false;
 float s=tt.x,gap=1.;vec3 n=vec3(0.,0.,1.);
 for(int i=0;i<5;i++){
  vec3 x=a+d*s;float rr=length(x);n=x/rr;
  float Rd=R*(1.+(.035+.09*u_tde.z)*(bbN(n*2.3+u_gw2.x*(.06+.5*u_tde.z))+.5*bbN(n*5.1-u_gw2.x*.09)-.75));
  gap=rr-Rd;s+=gap*.9;
  if(s>tt.y)return false;
 }
 if(gap>.03*R)return false;
 float mu=max(dot(n,-d),0.);
 col=bbStarSurface(n,mu);at=s;alpha=u_tde.y*smoothstep(0.,.1,mu);
 return true;
}
#else
const float BB_NS_COMPACT=.38;   // r_s / R of a neutron star
float bbExtent(){
 float tails=u_tidal.z>0.&&(u_holes[0].w>0.||u_tidal.y>.02)?(2.6+.55*pow(u_tidal.z,1.25))*max(u_tde.w/3.,1.)+1.:0.;
 return max(max(tails,u_tde.w*1.3),max(u_fx.x>0.?10.:0.,u_tidal.w>0.?3.6:0.));
}
vec3 bbCenters(){vec2 e=u_holes[1].xy-u_holes[0].xy;float l=length(e);return l>1e-4?vec3(e/l,0.):vec3(cos(u_tde3.x),sin(u_tde3.x),0.);}
vec3 bbSpinAxis(int i){return i==0?normalize(vec3(.26,.1,1.)):normalize(vec3(-.2,.3,1.));}
vec3 bbMagBody(int i){vec3 k=bbSpinAxis(i),e=normalize(cross(k,vec3(.9,.2,.1)));return normalize(k*.82+e*.57);}
// Closed dipole field lines lit as flux loops, and the two polar beams.
vec3 bbField(int i,vec3 x){
 vec4 S=u_holes[i];
 vec3 p=(x-S.xyz)/S.w;float r=length(p);
 if(r<1.02||r>3.)return vec3(0.);
 vec3 m=bbTurn(bbMagBody(i),bbSpinAxis(i),i==0?u_scn.x:u_scn.y);
 float cm=dot(p,m)/r,s2=max(1.-cm*cm,1e-3),L=r/s2;
 vec3 ea=normalize(cross(m,vec3(.3,.9,.2))),eb=cross(m,ea);
 float az=atan(dot(p,eb),dot(p,ea));
 float g1=(L-1.5)/.13,g2=(L-2.15)/.17,g3=(L-2.9)/.22;
 float loops=exp(-g1*g1)*pow(.5+.5*cos(5.*az+1.),9.)
            +.8*exp(-g2*g2)*pow(.5+.5*cos(4.*az+2.6),9.)
            +.6*exp(-g3*g3)*pow(.5+.5*cos(3.*az+.7),9.);
 float flick=.7+.3*sin(11.*cm+u_gw2.x*5.+float(i)*2.);
 float beam=exp(-s2/.02)*smoothstep(1.02,1.35,r)/(r*r);
 return (vec3(.42,.62,1.)*loops*flick*7./(r*r*r)+vec3(.78,.7,1.)*beam*2.2)/S.w;
}
vec4 bbGas(vec3 x){
 vec4 o=vec4(0.);
 float t=u_gw2.x,Re=u_tde.w,r=length(x);
 float s=max(Re/3.,1.);
 vec3 q=x/s;
 float tl=u_tidal.z;
 // Tidal tails: matter leaves each star's far side and trails behind it in
 // a thin spiral, hot where it has just been torn off.
 // The tails disperse into the kilonova cloud once the stars are gone.
 float tk=u_holes[0].w>0.?1.:smoothstep(.02,.35,u_tidal.y);
 // (2.36 heights of the longest strand hold everything above the cut below.)
 if(tl>0.&&tk>0.&&abs(q.z)<min(1.7,2.36*(.06+.05*tl))){
  float rc=length(q.xy),phi=atan(q.y,q.x);
  for(int j=0;j<2;j++){
   vec4 S=u_holes[j];
   float anchor=S.w>0.?length(S.xy)+S.w*u_tidal.x*.85:1.9;
   float lag=mod(u_tde3.x+(j==0?3.14159265:0.)-phi,6.2831853);
   for(int k=0;k<2;k++){
    float de=lag+6.2831853*float(k);
    if(de<tl){
     // A bundle of thin strands that fray as they wind outward.
     float w=.07+.085*de,hh=.06+.05*de,dz=q.z/hh;
     if(dz*dz>5.6)continue; // exp(-5.6) is under the cut below
     float wav=.5*w*sin(de*4.3+float(j)*2.1+q.z*3.);
     float dd=(rc-anchor-.55*pow(de,1.25)-wav)/w;
     float g=exp(-dd*dd-dz*dz);
     if(g>.004){
      float strand=bbRidge(vec3(de*.9+float(j)*7.,dd*1.6,dz*1.3+de*.6));
      float clump=.3+1.2*bbN(vec3(de*3.1,rc*1.7,q.z*3.+float(j)*7.));
      float hot=exp(-de*.8);
      vec3 c=mix(vec3(1.,.34,.1),vec3(.8,.86,1.),hot);
      o.rgb+=c*g*(.06+2.6*strand*strand)*clump*(1.-de/tl)*(1.+3.5*hot)*tk*2.4/s;
      o.a+=g*.3*u_tidal.y;
     }
    }
   }
  }
 }
 // The shocked sheet where the two surfaces meet, spraying out sideways.
 if(u_tidal.w>0.&&r<3.6){
  vec3 e1=bbCenters();float al=dot(x,e1);vec3 pp=x-e1*al;
  float g=exp(-al*al/.06-dot(pp,pp)/1.5);
  o.rgb+=vec3(.86,.9,1.)*g*u_tidal.w*(7.+12.*bbN(x*4.+t*3.));
 }
 // Kilonova: red, lanthanide-rich matter in the orbital plane; blue,
 // lanthanide-poor matter toward the poles. The blue fades first.
 if(Re>0.&&u_tde2.w>0.){
  float lq=length(q),rq=lq/3.;
  if(rq<1.3){
   vec3 dr=q/max(lq,1e-4);float mu=abs(dr.z);
   // The ragged edge lies at rq >= .58; inside it the factor is 1.
   float body=smoothstep(.1,.42,rq);
   if(rq>.58){float edge=.78+.44*bbN(dr*4.1+3.3);body*=1.-smoothstep(edge-.2,edge,rq);}
   if(body>0.){
    // One slow noise both bends the web and sets the lumps.
    float lump=bbN(q*.9+7.7);
    vec3 p=q*2.3+.6*(lump-.5)*vec3(.8,-.6,.7);
    float web=bbRidge(p);web*=web;
    float red=body*(1.-smoothstep(.28,.72,mu))*(.006+2.6*web*web)*(.25+1.6*lump);
    float blue=body*smoothstep(.36,.88,mu)*(.005+2.*web*web)*(.35+1.3*lump);
    float k=u_scn.w;
    vec3 cr=mix(vec3(1.,.42,.16),vec3(.8,.07,.04),k),cb=mix(vec3(.4,.62,1.),vec3(.42,.3,.85),k);
    o.rgb+=(cr*red*(.55+.7*k)+cb*blue*(1.7-1.45*k))*u_tde2.w*(.42+1.4/(s*s));
    o.a+=(1.6*red+.5*blue)*(.5*u_tidal.y+.02);
   }
  }
 }
 o.rgb+=bbFallback(x,r,u_fx.x);
 return o;
}
// One neutron star. Its own gravity bends its light: the disk seen is
// R / sqrt(1 - r_s/R) across and shows more than half of the surface
// (Beloborodov 2002: 1 - cos(alpha) = (1 - cos(psi)) (1 - r_s/R)).
bool bbStar(int i,vec3 a,vec3 d,float len,out vec3 col,out float at,out float alpha){
 vec4 S=u_holes[i];
 if(S.w<=0.)return false;
 vec3 e1=bbCenters();
 float st=u_tidal.x,Ra=S.w/sqrt(1.-BB_NS_COMPACT),k=1.-1./st;
 vec3 o=a-S.xyz,os=o-e1*dot(o,e1)*k,ds=d-e1*dot(d,e1)*k;
 float dl=length(ds);ds/=dl;
 float b=dot(os,ds),imp2=dot(os,os)-b*b,h=Ra*Ra-imp2;
 if(h<=0.)return false;
 float ts=(-b-sqrt(h))/dl;
 if(ts<0.||ts>len)return false;
 float ca=sqrt(h)/Ra;
 float cp=1.-(1.-ca)/(1.-BB_NS_COMPACT),sp=sqrt(max(1.-cp*cp,0.));
 vec3 im=os+ds*(-b);float il=length(im);im=il>1e-5?im/il:vec3(0.);
 vec3 n=normalize(-ds*cp+im*sp);
 vec3 axis=bbSpinAxis(i),nb=bbTurn(n,axis,-(i==0?u_scn.x:u_scn.y));
 float grain=.5*bbN(nb*27.)+.3*bbN(nb*63.)+.2*bbN(nb*9.);
 float crack=bbRidge(nb*6.);
 float cap=smoothstep(.80,.975,abs(dot(nb,bbMagBody(i))));
 float patch_=smoothstep(.6,.82,bbN(nb*3.3+4.));
 col=vec3(.46,.66,1.)*(.5+.75*grain-.3*crack*crack)*2.6;
 col+=vec3(.92,.96,1.)*(6.*cap+1.7*patch_)+vec3(.7,.5,1.)*crack*crack*crack*.7;
 float face=max(dot(n,(i==0?1.:-1.)*e1),0.);
 col+=vec3(1.,.9,.78)*(st-1.)*7.*face*face+vec3(1.,.96,.9)*u_tidal.w*12.*face*face*face;
 col*=.3+.7*ca;
 at=ts;alpha=smoothstep(0.,.12,ca);
 return true;
}
// The merged star: a spinning bar kept up by its rotation, hot and churning.
bool bbRemnant(vec3 a,vec3 d,float len,out vec3 col,out float at,out float alpha){
 vec3 ax=vec3(u_tde.x,u_tde.y,u_scn.z);
 if(ax.x<=0.)return false;
 float c=cos(-u_tde3.x),s=sin(-u_tde3.x);
 vec3 o=vec3(c*a.x-s*a.y,s*a.x+c*a.y,a.z)/ax,dd=vec3(c*d.x-s*d.y,s*d.x+c*d.y,d.z)/ax;
 float dl=length(dd);dd/=dl;
 float b=dot(o,dd),h=b*b-dot(o,o)+1.;
 if(h<=0.)return false;
 float ts=(-b-sqrt(h))/dl;
 if(ts<0.||ts>len)return false;
 vec3 n=o+dd*(-b-sqrt(h));
 float mu=max(dot(normalize(n/ax),-normalize(dd*ax)),0.);
 float t=u_gw2.x,rr=length(n.xy);
 vec3 w=vec3(n.xy*mat2(cos(2.5*rr-t*2.),-sin(2.5*rr-t*2.),sin(2.5*rr-t*2.),cos(2.5*rr-t*2.)),n.z);
 float boil=bbRidge(w*3.4+vec3(0.,0.,t*.8)),grain=bbN(w*14.+t);
 col=mix(vec3(.5,.62,1.),vec3(1.,.97,.92),boil)*(2.5+7.*boil*boil+1.5*grain)*u_tde.z*(.35+.65*mu);
 at=ts;alpha=smoothstep(0.,.12,mu);
 return true;
}
bool bbSolid(vec3 a,vec3 d,float len,out vec3 col,out float at,out float alpha){
 bool hit=false;vec3 c;float t,al;at=len;
 if(bbStar(0,a,d,len,c,t,al)){hit=true;col=c;at=t;alpha=al;}
 if(bbStar(1,a,d,at,c,t,al)){hit=true;col=c;at=t;alpha=al;}
 if(bbRemnant(a,d,at,c,t,al)){hit=true;col=c;at=t;alpha=al;}
 return hit;
}
#endif
// One integrator segment. Returns true when the ray ends on a surface.
float g_bbPath=-1.; // path inside the gas not yet sampled
float g_bbReach=-1.; // radius of the sphere that holds everything but the jets
float g_bbRout=0.;   // bbExtent(), worked out once per pixel
#if BH_SCENE==16
// Outside this sphere the only gas is the tails, a layer |z| < g_bbSlab.
float g_bbInner=0.,g_bbSlab=0.;
#endif
bool bbSegment(vec3 a,vec3 b,inout vec3 color,inout float trans){
 vec3 d=b-a;float len=length(d);
 if(len<1e-5)return false;
 d/=len;
 if(g_bbReach<0.){
  g_bbRout=bbExtent();
#if BH_SCENE==16
  float core=max(3.6,max(length(u_holes[0].xy)+3.2*u_holes[0].w,length(u_holes[1].xy)+3.2*u_holes[1].w));
  float sc=max(u_tde.w/3.,1.);
  g_bbReach=max(g_bbRout,core);
  g_bbInner=max(core,max(u_tde2.w>0.?3.9*sc:0.,u_fx.x>0.?10.:0.));
  // A tail strand of length de has height .06+.05*de and is cut below
  // exp(-2.36^2) = .004, so nothing of the tails lies above this.
  g_bbSlab=min(1.7,2.36*(.06+.05*u_tidal.z))*sc;
#else
  g_bbReach=max(g_bbRout,1.45*u_tde.x);
#endif
 }
 // Most steps of most rays pass outside all of it.
 {vec3 c=a+d*clamp(-dot(a,d),0.,len);
  if(dot(c,c)>g_bbReach*g_bbReach){color+=trans*bbJet(a,d,len);return false;}
#if BH_SCENE==16
  if(dot(c,c)>g_bbInner*g_bbInner&&a.z*b.z>0.&&min(abs(a.z),abs(b.z))>g_bbSlab){color+=trans*bbJet(a,d,len);return false;}
#endif
 }
 vec3 scol=vec3(0.);float stop=len,alpha=0.;
 // Most of the story has no surface left to hit; skip the search outright
 // (the Metal compiler otherwise still pays for much of it on every step).
 bool hit=false;
#if BH_SCENE==15
 if(u_tde.y>0.)hit=bbSolid(a,d,len,scol,stop,alpha);
#else
 if(u_holes[0].w>0.||u_holes[1].w>0.||u_tde.x>0.)hit=bbSolid(a,d,len,scol,stop,alpha);
#endif
 if(!hit)stop=len;
 float jit=fract(52.9829189*fract(dot(gl_FragCoord.xy+37.*u_jitter,vec2(.06711056,.00583715))));
 float rout=g_bbRout;
 if(rout>0.){
  vec2 tt=bbSphere(a,d,stop,vec3(0.),rout);
#if BH_SCENE==16
  // Before the kilonova the gas is the thin layer of the tails.
  if(u_tde2.w<=0.&&u_tidal.w<=0.&&abs(d.z)>1e-4){
   float z0=(-2.-a.z)/d.z,z1=(2.-a.z)/d.z;
   tt=vec2(max(tt.x,min(z0,z1)),min(tt.y,max(z0,z1)));
  }
#endif
  if(tt.x<tt.y){
   // The ray's steps are short near the hole; gas is sampled once per
   // stretch of path, not once per step, and each sample stands for the
   // whole stretch walked since the last one.
   // The gas grows with its cloud, so a large cloud takes long strides (about
   // half a filament; the dither hides them), and old, dim ejecta longer ones.
   float span=tt.y-tt.x,stride=max(.2,rout*.048)*(1.+1.2*smoothstep(10.,35.,u_tde3.y));
#if BH_SCENE==16
   if(u_tde2.w<=0.||u_tidal.y>.05){
    // The thin tails need short steps, but only inside their layer; the
    // kilonova cloud around it takes longer ones.
    float sc=max(u_tde.w/3.,1.);
    bool layer=u_tde2.w<=0.||a.z*b.z<=0.||min(abs(a.z),abs(b.z))<g_bbSlab;
    // As the tails fade (the same measure as in bbGas) they take longer steps too.
    float tk=u_holes[0].w>0.?1.:smoothstep(.02,.35,u_tidal.y);
    stride=min(stride,(layer?mix(.28,.13,tk):.28)*sc);
   }else stride*=1.7; // only the broad kilonova cloud is left
#endif
   // Neighboring pixels reach a full stride on the same step, so a group of
   // pixels shaded together samples together; the dither is in where each
   // one puts its samples inside the stretch (back along the ray).
   if(g_bbPath<0.)g_bbPath=0.;
   g_bbPath+=span;
   // A ray about to fall in never completes its last stretch: sample each
   // step near the horizon, or the shadow shows rings of missing gas.
   if(g_bbPath>=stride||dot(b,b)<1.7){
    float n=clamp(floor(g_bbPath/stride),1.,11.),st=g_bbPath/n;
    g_bbPath=0.;
    for(int i=0;i<11;i++){
     if(float(i)>=n||trans<.004)break;
     vec3 xs=a+d*(tt.y-(n-float(i)-jit)*st);
#if BH_SCENE==16
     if(abs(xs.z)>g_bbSlab&&dot(xs,xs)>g_bbInner*g_bbInner)continue; // empty there
#endif
     vec4 g=bbGas(xs);
     color+=trans*g.rgb*st;
     trans*=exp(-g.a*st);
    }
   }
  }
 }
#if BH_SCENE==16
 for(int i=0;i<2;i++){
  if(u_holes[i].w<=0.)continue;
  vec2 tt=bbSphere(a,d,stop,u_holes[i].xyz,3.*u_holes[i].w);
  if(tt.x>=tt.y)continue;
  float span=tt.y-tt.x,n=clamp(ceil(span/.1),1.,14.),st=span/n;
  for(int j=0;j<14;j++){
   if(float(j)>=n)break;
   color+=trans*bbField(i,a+d*(tt.x+(float(j)+jit)*st))*st;
  }
 }
#endif
 color+=trans*bbJet(a,d,stop);
 if(hit){color+=trans*alpha*scol;trans*=1.-alpha;}
 return hit&&trans<.004;
}
#define BB_GATE u_tde3.w
#else
#define BB_GATE 1.
#endif
#if BH_SCENE==16
// No horizon and no lens until the stars have merged: u_fx.w grows from 0.
#define BB_LENS (1.5*u_fx.w)
#define BB_UCAP (u_fx.w>.02?1./u_fx.w:1e9)
#else
#define BB_LENS 1.5
#define BB_UCAP 1.
#endif
#if BH_SCENE==3 && defined(BH_VOXEL_DDA)
uniform highp sampler3D u_vox_density;
uniform vec4 u_vox_origin; // grid origin in R_s, inverse cell edge
uniform vec3 u_vox_min, u_vox_max; // occupied-cell bounds in R_s
uniform int u_vox_present;
void voxelSegment(vec3 a, vec3 b, inout vec3 color, inout float trans) {
 if(u_vox_present==0||any(lessThan(max(a,b),u_vox_min))||
    any(greaterThan(min(a,b),u_vox_max)))return;
 vec3 d=b-a;
 float first=0.,last=1.;
 for(int axis=0;axis<3;axis++){
  if(abs(d[axis])<1e-7){
   if(a[axis]<u_vox_min[axis]||a[axis]>u_vox_max[axis])return;
  }else{
   float p=(u_vox_min[axis]-a[axis])/d[axis],q=(u_vox_max[axis]-a[axis])/d[axis];
   first=max(first,min(p,q));last=min(last,max(p,q));
  }
 }
 if(first>=last)return;
 vec3 start=(a-u_vox_origin.xyz)*u_vox_origin.w;
 vec3 delta=d*u_vox_origin.w;
 ivec3 side=ivec3(sign(delta)),size=textureSize(u_vox_density,0);
 ivec3 cell=clamp(ivec3(floor(start+min(first+1e-6,last)*delta)),ivec3(0),size-1);
 vec3 next=vec3(1e10),stride=vec3(1e10);
 for(int axis=0;axis<3;axis++)if(abs(delta[axis])>1e-8){
  float edge=float(cell[axis]+max(side[axis],0));
  next[axis]=(edge-start[axis])/delta[axis];
  stride[axis]=abs(1./delta[axis]);
 }
 float distance=length(delta);
 vec3 photon=-d/max(length(d),1e-7);
 // A 24^3 volume allows at most 70 distinct face crossings on a straight line.
 for(int j=0;j<72;j++){
  float edge=min(next.x,min(next.y,next.z)),stop=min(last,edge);
  vec4 voxel=texelFetch(u_vox_density,cell,0);
  if(voxel.r>0.){
   vec3 velocity=voxel.gba*2.-1.;
   float radius=max(length(a+d*(.5*(first+stop))),1.001);
   float shift=sqrt(max(1.-dot(velocity,velocity),.04)*(1.-1./radius))/
               max(1.-dot(velocity,photon),.2);
   float alpha=1.-exp(-2.8*voxel.r*max(0.,stop-first)*distance);
   color+=trans*alpha*tdeGas((.24+.64*voxel.r)*shift)*min(shift*shift*shift,6.);
   trans*=1.-alpha;
  }
  if(stop>=last||trans<.001)break;
  for(int axis=0;axis<3;axis++)if(next[axis]<=edge){
   cell[axis]+=side[axis];next[axis]+=stride[axis];
  }
  if(any(lessThan(cell,ivec3(0)))||any(greaterThanEqual(cell,size)))break;
  first=stop;
 }
}
#endif
void main(){
#ifdef BH_WORMHOLE
 wormholeMain();return; // src/bh_wormhole_glsl.h, inserted above by load()
#endif
#if BH_SCENE==3 && !defined(BH_VOXEL_DDA)
 tdeStarSetup();
#endif
#if BH_SCENE==3 && !BH_LITE && !defined(BH_VOXEL_DDA)
 if(u_lite<1.5)tdeChunkSetup();
#endif
 vec2 p=(2.*(gl_FragCoord.xy+u_jitter)-u_resolution)/u_resolution.y/u_radius+u_drift;
 g_dout=u_disk_out;
 g_fw=1.5/(u_resolution.y*u_radius);   // radians per pixel (vertical field ~ 2/u_radius)
#ifdef BH_TOUCH_VIEW
 g_fw/=touchZoom();
#endif
 vec3 flightBeta=u_flight_beta;
 // Per-launch flight-path parameters replace what used to be hardcoded
 // curve coefficients. The four modes are gone; replaced by two REAL
 // trajectory families from orbital mechanics (zoom-whirl for bound,
 // hyperbolic flyby for unbound). One equation per family gives
 // unlimited distinct paths from a single per-launch `q` (zoom-whirl)
 // or eccentricity (both) draw.
 //
 // u_camera_family (scalar): 0 = zoom-whirl, 1 = hyperbolic flyby.
 // u_orbit_q (scalar): zoom-whirl ratio of angular to radial frequency.
 //   q rational -> closed periodic rosette. q irrational -> aperiodic,
 //   never repeats. Default 1 (unused for the flyby family).
 // u_orbit_e (scalar): eccentricity. Zoom-whirl draws [0.15, 0.7];
 //   flyby draws > 1 in [1.05, 3.0].
 // Use a SINGLE pass for the unbound flyby (don't multiply phase by
 // u_path_o_count; that would loop the flyby into back-to-back
 // identical passes). For bound zoom-whirl, u_path_o_count controls
 // how many radial cycles the camera traces before wraparound.
 float phase;
 float orbit,elev,dist,roll=0.,closeFX=0.,arrivalFX=0.;
 if(u_camera_family<.5){
  // ZOOM-WHIRL: phase is radians of true anomaly, advancing at
  // orbit_rate*o_count so o_count controls how many radial cycles
  // fit in the screensaver. Three orbits at q=3 = nine-leaf rosette.
  phase=u_time*u_orbit_rate*u_path_o_count+u_seed*.000001+u_path_phase_jitter;
  // ---- ZOOM-WHIRL (bound) ----
  //
  // Real relativistic phenomenon with no Newtonian analogue. The
  // camera zooms out to apoapsis and back, then whirls through
  // several revolutions at periapsis. q = ratio of angular to radial
  // frequency per radial cycle. ONE equation gives unlimited distinct
  // paths; q rational -> closed rosette, q irrational -> aperiodic,
  // never repeats.
  //
  // Parameterise by phase angle u (radians, monotonic with time).
  //   Radial:        r(u)   = p / (1 + e cos(u - omega))
  //   Orbital angle: psi(u) = q * (u - omega) + omega
  // so the camera makes q revolutions per radial cycle, with the
  // fastest sweep at periapsis.
  //
  // p derived from the periapse radius r_p: r_p = p/(1 + e), so
  // p = r_p (1 + e). u_periapsis is the closest approach in M.
  float u_=phase;
  float p_=u_periapsis*(1.+u_orbit_e);
  float cu=cos(u_-u_orbit_omega);
  float r_=p_/(1.+u_orbit_e*cu);
  r_=max(r_,5.5);   // stay outside event horizon
  float psi=u_orbit_q*(u_-u_orbit_omega)+u_orbit_omega;
  orbit=u_path_sign*psi;
  dist=r_;
  // Elevation oscillation: same parameterisation as before so
  // per-launch e_swing / e_freq still produce visible variety.
  elev=u_inclination+u_path_e_swing*sin(u_*u_path_e_freq);
  // closeFX / arrivalFX used by the integrator for peripheral
  // distortion; for bound orbits they ride the periapse passages.
  // closeFX peaks when r is near periapsis.
  float closeness=1.-clamp((r_-u_periapsis)/(u_periapsis*4.),0.,1.);
  closeFX=closeness*closeness;
  arrivalFX=4.*closeFX*(1.-closeFX);
 }else{
  // HYPERBOLIC FLYBY: ONE pass from one asymptote to the other.
  // u_path_o_count scales how often the sweep repeats (each cycle
  // is one asymptote-to-asymptote pass). phase = sine of time so
  // the camera oscillates between asymptotes smoothly without
  // edge discontinuities; combined with the radial discontinuity
  // avoidance by clamping `fu` to the asymptote range, this gives
  // a "bouncing through" flyby that doesn't tear at the wrap.
  float t=u_time*u_orbit_rate*u_path_o_count;
  // MONOTONIC ONE-WAY SWEEP (2026-10-29). This used to be phase=sin(t), so the
  // camera flew in and then retraced the same path backwards, forever, on a
  // fixed period -- the "very static view" a user reported. A flyby is a
  // single pass: parameterise by a sawtooth in time.
  float _fInf=acos(clamp(-1./max(u_orbit_e,1.0001),-1.,1.));   // asymptote anomaly
  float _sweep=2.*_fInf*.92;                                   // stay inside the asymptotes
  float _tt=fract(t/max(_sweep,1e-4));
  phase=-_fInf*.92+_sweep*_tt;
  // ---- HYPERBOLIC FLYBY (unbound) ----
  //
  // Voyager-gravity-assist geometry. Incoming asymptote, periapse, outgoing
  // asymptote; the camera arrives, slings past and departs.
  //
  // BUG FIXED 2026-10-29 (found by reviewing with MiniMax-M3): the conic used
  // cos(fu-u_orbit_omega) while fu only spanned +/-half_sweep. With e>1 and a
  // large omega the denominator 1+e*cos(fu-omega) goes NEGATIVE, r_ goes
  // negative, and r_=max(r_,5.5) then pins the camera at a constant distance --
  // a frozen view. The conic is a function of the true anomaly ALONE; omega
  // rotates the whole trajectory in the plane and is applied to the resulting
  // angle, never inside r().
  float fu=clamp(phase,-_fInf*.92,_fInf*.92);
  float p_=u_periapsis*(1.+u_orbit_e);
  float r_=p_/(1.+u_orbit_e*cos(fu));                          // always > 0 for |fu| < f_inf
  r_=clamp(r_,u_periapsis*1.02,1e4);                           // guard only, never a park
  orbit=u_path_sign*(fu+u_orbit_omega+u_approach*.1);
  dist=r_;
  elev=u_inclination+u_path_e_swing*sin(phase*u_path_e_freq);
  closeFX=1.-clamp(r_/(u_periapsis*8.),0.,1.);
  arrivalFX=4.*closeFX*(1.-closeFX);
 }
 bool useFly=u_flyby>.5;
 vec3 camV=vec3(0.),upH=vec3(0.,0.,1.);
 if(useFly){
  // Deterministic flyby camera: a curve in an orbital plane through the hole.
  // Plane inclination ii, node angle Om (from the per-cycle variation), radial
  // profile and angle by type. All functions of u_fly_t, so paths are smooth.
  float ty=u_flyby,f=u_fly_t,ff=fract(f),Om=u_fly_var*6.2831853;
  float sg=(fract(u_fly_var*7.31)<.5)?1.:-1.;
  float rr=.5*(u_dmin+u_dmax),nu=0.;
  float ii=(u_incl>=0.)?u_incl:.32+.3*(fract(u_fly_var*3.7)-.5);
  if(ty<2.5){
   nu=sg*6.2831853*f;                       // circular orbit, one revolution per cycle
  }else if(ty<4.5||(ty>5.5&&ty<7.5)){
   // Hyperbolic pass: equatorial (3), polar (4), slingshot (6).
   float e=(ty>5.5)?1.18:1.6;
   float nmax=acos(-1./e)*((ty>5.5)?.96:.93);
   nu=sg*nmax*sin((2.*ff-1.)*1.5707963);    // slow at the ends, fast at periapsis
   float r0=u_dmin*(1.+e)/(1.+e*cos(nu));
   rr=1./(1./r0+1./u_dmax)*(1.+u_dmin/u_dmax);   // soft cap: exactly dmin at periapsis
   if(u_incl<0.)ii=(ty<3.5)?.04:((ty<4.5)?1.5:.35);
  }else if(ty<5.5){
   // Plunge: dive to dmin and climb back out while sweeping through 1.4 pi.
   float c=cos(3.14159265*ff);
   rr=u_dmin+(u_dmax-u_dmin)*c*c;
   nu=Om+sg*4.4*ff;
   if(u_incl<0.)ii=.4;
  }else if(ty==8.){
   // Sweep: continuous inclination sweep. The camera holds its azimuth and
   // distance and moves only in inclination, so the system keeps its own
   // spin-axis orientation in the frame. With disk-inclination auto the disk
   // follows the camera exactly as the other paths do; with an explicit
   // disk-inclination the camera sweeps around the fixed disk (the same
   // system seen from many viewing angles).
   // The base is the per-cycle draw of the other flyby paths, raised so the
   // swing reaches near-face-on instead of near-vertical. Cosine easing:
   // position is C1 at both ends (zero velocity at the reversal, no jump) and
   // C-infinite at the cycle boundary; sweep-phase shifts the starting
   // angle and sweep-range its half-amplitude. Only the direction comes from
   // the seed (sg), so a given seed and t give the same angles every launch.
   ii=max(ii,.7);
   nu=Om;                                     // fixed azimuth
   rr=.5*(u_dmin+u_dmax);                     // fixed distance
   ii+=sg*u_sweep_range*.017453292*cos(6.2831853*f+u_sweep_phase*.017453292);
  }else{
   // Drift: slow closed Lissajous-like wandering (periodic in ff).
   rr=mix(u_dmin,u_dmax,.5+.5*sin(6.2831853*ff+Om));
   nu=sg*6.2831853*ff;
   ii+=.3*sin(12.5663706*ff+Om*1.7);
  }
  rr=max(rr,u_dmin);
  vec3 e1=vec3(cos(Om),sin(Om),0.),e2=vec3(-sin(Om)*cos(ii),cos(Om)*cos(ii),sin(ii));
  camV=rr*(cos(nu)*e1+sin(nu)*e2);
#if BH_SCENE==6 && defined(BH_AMBIENT_VOLUMES)
  // A quasar preset's elevation describes its sightline to the nucleus.
  float az=all(equal(camV.xy,vec2(0.)))?Om:atan(camV.y,camV.x);
  camV=rr*vec3(cos(az)*cos(ii),sin(az)*cos(ii),sin(ii));
  upH=abs(sin(ii))>.98?vec3(-sin(az),cos(az),0.):vec3(0.,0.,1.);
#else
  vec3 nn=normalize(cross(e1,e2));if(nn.z<0.)nn=-nn;
  upH=nn;                                    // plane normal is "up": stable horizon
#endif
  dist=rr;
  float cl=1.-clamp((rr-u_dmin)/(u_dmin*3.),0.,1.);
  closeFX=cl*cl;arrivalFX=4.*cl*(1.-cl);
 }
 if(u_camo.w>.5){
  camV=u_camo.xyz;dist=length(camV);useFly=true;upH=vec3(0.,0.,1.);
  float cl=1.-clamp((dist-3.2)/30.,0.,1.);
  closeFX=cl*cl;arrivalFX=4.*cl*(1.-cl);
 }
 dist=max(dist,useFly?3.2:5.4);
#if BH_SCENE==4
 // The galaxy zoom owns the camera: high above the disk while the whole galaxy
 // is in view, sinking toward the plane as it dives to the nucleus.
 if(u_zoom.x>0.){
  dist=max(u_zoom.x,3.4);
  float closingElevation=u_closing.x>0.?u_closing.x:u_galaxy_nucleus==-1.?1.274:u_galaxy_kind==2.?.49:.36;
  float el=mix(u_galaxy_kind==7.?.045:u_galaxy_kind==3.?.38:mix(.63,.84,u_gal2.x),closingElevation,u_zoom.z),az=u_gal.w*.5;
  if(u_gal.y>0.)el=u_closing.x>0.?mix(u_gal2.x,u_closing.x,u_closing.y):u_gal2.x;
  camV=vec3(cos(el)*cos(az),cos(el)*sin(az),sin(el));useFly=true;upH=vec3(0.,0.,1.);
 }
#endif
 vec3 cam=useFly?camV*(dist/max(length(camV),1e-4)):dist*vec3(cos(orbit)*cos(elev),sin(orbit)*cos(elev),sin(elev)),forward=normalize(-cam),baseRight=normalize(cross(forward,upH)),baseUp=cross(baseRight,forward),right=cos(roll)*baseRight+sin(roll)*baseUp,up=-sin(roll)*baseRight+cos(roll)*baseUp;
#if BH_SCENE==2
 g_skyBandZ=forward.z;
#endif
 // --- PROBE MOTION (maintainer, 2026-10-29) ---------------------------------
 // "there needs to be more movement, as if the black hole is being observed by
 // a moving space probe (aka Voyager 2 classic flyby of Saturn/Jupiter)".
 // The director and the legacy paths can both park the eye, and a parked eye
 // with a face-on disk reads as a still no matter how fast the disk spins --
 // the aim pan alone cannot fix that, because a perfectly aligned disk is
 // rotationally symmetric. So the EYE itself always translates: a slow,
 // bounded epicycle with three incommensurate periods (83 / 127 / 211 s) so it
 // never visibly repeats, ~3.5% of the distance laterally and ~2% radially
 // plus a vertical component that opens and closes the disk's apparent ellipse
 // ("disc alignment"). The aim clamp below re-centres the hole and the size
 // clamp keeps its apparent radius, so this adds parallax, not drift off frame.
 if(u_flight_view.w<.5){
  vec3 _pmFwd=normalize(cam);
  vec3 _pmA=cross(_pmFwd,vec3(0.,0.,1.));
  if(length(_pmA)<1e-4)_pmA=vec3(1.,0.,0.); else _pmA=normalize(_pmA);
  vec3 _pmB=normalize(cross(_pmFwd,_pmA));
  float _lat = sin(u_time*.0757)*.022 + sin(u_time*.0496+1.7)*.014;
  float _vert= sin(u_time*.0431+.9)*.020 + sin(u_time*.0729+2.3)*.008;
  float _rad = sin(u_time*.0298+2.9)*.020;
#if BH_SCENE==4
  if(u_galaxy_kind==7.)_vert*=.19;
#endif
  cam = cam*(1.+_rad) + _pmA*(_lat*dist) + _pmB*(_vert*dist);
 }
 // Disk normal at this frame. Used for the plane-crossing detection in
 // the integrator (line 318) and the jet axis check (line 320). Computing
 // it once per frame avoids recomputing the Rodrigues rotation in inner
 // loops. Falls back to +Z if the draw produced a near-degenerate axis
 // (probability zero from a uniform-on-sphere draw, but it's cheap).
 vec3 diskN=diskNormalAtTime(u_time);
 vec3 jetAxis=u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN;
 // Only a degenerate draw falls back to +Z. The flyby paths already resolve
 // to +Z on the host side (disk_axis = 0,0,1), which is the old behaviour;
 // an explicit --disk-tilt or spin-axis override is kept for every path,
 // because the user asked for it.
 if(length(diskN)<.5)diskN=vec3(0.,0.,1.);
 // One ray, with subtle arrival-only peripheral distortion and framing drift.
 float r2=dot(p,p),shot=fract(u_time*u_orbit_rate/(2.*PI));
 vec2 lensP=p*(1.+.035*arrivalFX*r2/(1.+r2));
 lensP+=closeFX*vec2(u_path_sign*.12*sin(2.*PI*shot),.06);
 // Handoff viewing geometry (docs/BLACKHOLE-OPTIONS.md): the two observer
 // angles supply the preferred ray basis. The path supplies the eye position;
 // the safety aim below can rotate or pan the ray to retain the subject.
 //   u_view_geom.x = observer inclination to the disk plane
 //   u_view_geom.y = sky position angle
 // Only the view ray is built in the observer basis and converted to world;
 // every scene vector remains in world space.
 // --- subject size invariant (maintainer rule, 2026-10-28) -------------------
 // "The camera director can zoom in and zoom out for variance, but it must
 // always be in view." Aim alone (below) keeps the SHADOW inside the box but
 // says nothing about its SIZE: at a far enough eye the hole is a dot, and at
 // a close enough one it fills the frame and the disk works off screen. So the
 // eye distance is clamped before the basis is built, using the same apparent
 // radius model the tracking tests assert:
 //     r = 1.3 * M * u_radius / d      (fraction of frame height)
 // and the maintainer's band, now 5% .. 25% (a 40% radius let the shadow fill 80% of
 // the frame, which reads as an empty dark view -- maintainer screenshot 2026-10-28). Variance inside the band is untouched,
 // which leaves a 13x zoom range for the director to play with.
 vec3 focus=vec3(0.);
 float focusMass=0.;
#if BH_MULTI
 float totalMass=0.;
 for(int k=0;k<3;k++){
  float mass=max(u_holes[k].w,0.);
  focus+=mass*u_holes[k].xyz;
  totalMass+=mass;
 }
 if(totalMass>0.)focus/=totalMass;
 focusMass=max(u_holes[0].w,0.);
#else
 focusMass=max(u_holes[0].w,0.);
#endif
#if BH_SCENE==2
 // Pull the automatic director clear of the newly filled foreground gas.
 if(u_camo.w>.5){
  float ease=smoothstep(-4.,4.,u_gw2.x-u_gw2.y);
  cam*=mix(1.,max(1.,15.*u_fx.w/length(cam)),ease);
  // Hold the distance through the coalescence, then ease in on the remnant
  // while the surrounding gas drains, in log distance.
  float closer=smoothstep(2.,14.,u_gw2.x-u_gw2.y);
  cam*=pow(min(1.,15.*u_fx.w/length(cam)),closer);
 }
#endif
 if(focusMass>0. && u_flight_view.w<.5){
  float _d=length(cam-focus);
  if(_d>1e-4){
   float _lens=max(u_radius,1e-4);
   float _k=1.3*focusMass*_lens;
   float _lo=0.05,_hi=0.25;
   float _dMin=_k/_hi;      /* closest eye that keeps the shadow <= 25% */
   float _dMax=_k/_lo;      /* farthest eye that keeps the shadow  >= 5%  */
   float _safeMin=max(_dMin,3.2*focusMass);
   float _dC=clamp(_d,_safeMin,max(_safeMin,_dMax));
   if(abs(_dC-_d)>1e-4)cam=focus+normalize(cam-focus)*_dC;
  }
 }
 if(u_framing>.5 && !useFly){
  float az=u_time*.012+u_seed*.001;
  float R=u_close_distance>0.?u_close_distance:8.5*max(u_radius,.5);
  float el=u_incl>=0.?u_incl:.174532925;
  cam=R*vec3(cos(az)*cos(el),sin(az)*cos(el),sin(el));
  if(u_framing<1.5)diskN=vec3(0.,0.,1.);
 }
 ViewXform vx=viewXform(cam);
#if BH_SCENE==4
 // Keep the projection centred on the physical eye. Roll both the host
 // and central engine together, with north up and east to the left.
 if(u_zoom.x>0.){
  vx.los=normalize(cam);
  vec3 east=normalize(cross(vx.los,vec3(0.,0.,1.)));
  vec3 north=cross(east,vx.los);
  float bank=u_gal.y>0.?u_gal2.y:u_galaxy_kind==7.?-.075:mix(-.29,.28,u_gal2.w);
  // Arrive with the disk level, as in the nucleus's own scene, by the short way round.
  bank=(mod(bank+PI,2.*PI)-PI)*(1.-u_closing.y);
  vx.right=east*cos(bank)-north*sin(bank);
  vx.up=north*cos(bank)+east*sin(bank);
  vx.cam=cam;
 }
#endif
#ifdef BH_KERR
 vec3 eye=normalize(cam), kerrAxis=normalize(u_spin_axis.xyz);
 vec3 kerrNorth=kerrAxis-eye*dot(kerrAxis,eye);
 if(u_kerr_inclination>=0.)kerrNorth=vx.up-eye*dot(vx.up,eye);
 kerrNorth=length(kerrNorth)>1e-5?normalize(kerrNorth):normalize(cross(vx.right,eye));
 float kerrTheta=u_kerr_inclination>=0.?u_kerr_inclination:
                 acos(clamp(dot(kerrAxis,eye),-1.,1.));
 kerrTheta=clamp(kerrTheta,.004363323,PI-.004363323);
 kerrAxis=normalize(cos(kerrTheta)*eye+sin(kerrTheta)*kerrNorth);
 if(u_observer_probe>2.5){
  fragColor=vec4(length(cam),u_radius,degrees(kerrTheta),1.);
  return;
 }
#endif
 // Keep the path's actual eye. Replacing it with vx.cam discarded all
 // tangential motion when the viewing angles were pinned, leaving circular
 // paths at a constant radius completely static.
 // The basis still follows the explicit viewing angles; the eye stays at cam.
 // Project the lensing subject through the exact basis used for this ray.
 // The single-hole focus is the origin. For scenes, follow the mass-weighted
 // centroid while bounding every projected shadow that fits in the safe box.
 vec3 toFocus=focus-cam;
 float focusDepth=dot(toFocus,-vx.los);
 // Keep the requested viewing angles whenever a finite screen pan can track
 // the hole. Only re-aim the basis when the path carries the eye behind that
 // preferred view or more than half a lens unit away from it.
 vec2 preferredP=vec2(dot(toFocus,vx.right),dot(toFocus,vx.up))
                 /max(focusDepth,1e-4);
 if(focusDepth<=1e-4 || max(abs(preferredP.x),abs(preferredP.y))>0.5){
  vec3 subjectLos=normalize(cam-focus);
  vec3 subjectRight=cross(subjectLos,vx.up);
  if(length(subjectRight)<1e-5)subjectRight=vx.right;
  vx.right=normalize(subjectRight);
  vx.up=normalize(cross(vx.right,subjectLos));
  vx.los=subjectLos;
  focusDepth=dot(toFocus,-vx.los);
 }
 focusDepth=max(focusDepth,1e-4);
 vec2 focusP=vec2(dot(toFocus,vx.right),dot(toFocus,vx.up))/focusDepth;
 // The shader's p coordinate spans 2/u_radius across the smaller dimension.
 // A 12% screen margin is 0.24/u_radius in lens coordinates. Reserve one
 // percentage point for the small nonlinear arrival distortion above.
 // The aim box used to be 12% of the frame, which let a dramatic pass park the
 // hole a quarter of the way in from the edge (measured on the Voyager flight
 // plans, 2026-10-29: Neptune 0.66, New Horizons 0.55). The maintainer's rule is
 // that the camera always turns toward the hole the way a probe turns toward
 // its target, so the box is tightened to ~4%: composition may breathe, the
 // subject may not leave the middle.
 float safe=0.075/max(u_radius,1e-4);
 // MOTION FLOOR (maintainer rule, 2026-10-28: "we should never produce
 // visualizations with static looking views, they should always be moving").
 // A scene whose path and director both park the composition, with the disk
 // edge-on or its emission gated low, renders a still that reads as a broken
 // saver. When the drift the C side supplies is negligible, add a slow
 // two-frequency orbital drift so the subject keeps breathing at every preset
 // and every seed. It is small enough to leave a genuinely moving shot alone.
 vec2 motionFloor=0.020*vec2(cos(u_time*0.11),sin(u_time*0.083));
 vec2 driftV=u_drift+(length(u_drift)<0.012?motionFloor:vec2(0.));
 float driftR2=dot(driftV,driftV);
 vec2 rawCenter=driftV*(1.+.035*arrivalFX*driftR2/(1.+driftR2))
                +closeFX*vec2(u_path_sign*.12*sin(2.*PI*shot),.06);
 vec2 aim=focusP-clamp(focusP-rawCenter,vec2(-safe),vec2(safe));
#if BH_MULTI
 vec2 aimLo=vec2(-1e6),aimHi=vec2(1e6),primaryP=focusP;
 for(int k=0;k<3;k++){
  if(u_holes[k].w<=0.)continue;
  vec3 toHole=u_holes[k].xyz-cam;
  float holeDepth=max(dot(toHole,-vx.los),1e-4);
  vec2 holeP=vec2(dot(toHole,vx.right),dot(toHole,vx.up))/holeDepth;
  if(k==0)primaryP=holeP;
  aimLo=max(aimLo,holeP-vec2(safe));
  aimHi=min(aimHi,holeP+vec2(safe));
 }
 // The mass-weighted centroid remains the preferred aim. If all shadows
 // fit, the interval intersection keeps each one inside the same box.
 // When their separation makes that impossible, retain the primary.
 if(all(lessThanEqual(aimLo,aimHi)))aim=clamp(aim,aimLo,aimHi);
 else aim=clamp(aim,primaryP-vec2(safe),primaryP+vec2(safe));
#endif
 lensP+=aim-rawCenter;
 if(u_observer_probe>.5){
  // Where the hole is drawn and how large, for the scale reference of the
  // overlay: center and shadow radius in half frame heights, distance in r_s.
  // Scenes with several holes report the first, the heaviest.
  if(u_observer_probe>1.2&&u_observer_probe<1.5){
   vec3 hole=vec3(0.);float unit=1.;
#if BH_MULTI
   hole=u_holes[0].xyz;unit=max(u_holes[0].w,1e-4);
#endif
   bool flight=u_flight_view.w>.5;
   vec2 shift=lensP-p*(1.+.035*arrivalFX*r2/(1.+r2));
   if(flight){
    float az=u_flight_view.x,el=u_flight_view.y,bank=u_flight_view.z;
    vx.los=vec3(cos(el)*cos(az),cos(el)*sin(az),sin(el));
    vec3 rr=normalize(cross(vx.los,vec3(0,0,1))),uu=cross(rr,vx.los);
    vx.right=cos(bank)*rr+sin(bank)*uu;vx.up=-sin(bank)*rr+cos(bank)*uu;
   }
#ifdef BH_TOUCH_VIEW
   touchView(focus,cam,vx,flightBeta);
   if(u_observer_probe>1.4){fragColor=vec4(cam,1.);return;}
#endif
   float away=length(hole-cam)/unit;
   vec3 aimDir=normalize(hole-cam),sideDir=normalize(cross(aimDir,vx.up));
   float sine=min(2.598076*sqrt(max(1.-1./max(away,1.),0.))/away,1.);
   float cosine=(away<1.5?-1.:1.)*sqrt(1.-sine*sine),unused_;
   vec3 rim=aimDir*cosine+sideDir*sine;
   if(flight){aimDir=flightAberration(aimDir,-flightBeta,unused_);rim=flightAberration(rim,-flightBeta,unused_);}
   float d0=dot(aimDir,-vx.los),d1=dot(rim,-vx.los);
   vec2 c0=vec2(dot(aimDir,vx.right),dot(aimDir,vx.up))/max(d0,1e-3);
   vec2 c1=vec2(dot(rim,vx.right),dot(rim,vx.up))/max(d1,1e-3);
   // Undo the pan and the arrival distortion of lensP.
   vec2 at=c0;
   if(!flight){
    vec2 goal=c0-shift;at=goal;
    for(int i=0;i<4;i++){float q2=dot(at,at);at=goal/(1.+.035*arrivalFX*q2/(1.+q2));}
    at-=u_drift;
   }
   fragColor=vec4(at*u_radius,d0>.05&&d1>.05?length(c1-c0)*u_radius:0.,away);
#ifdef BH_TOUCH_VIEW
   fragColor.xyz*=touchZoom();
#endif
   return;
  }
  if(BH_INFALL_CAMERA==0||u_observer_probe<1.5){
   fragColor=vec4(length(cam),u_radius,degrees(acos(clamp(dot(normalize(cam),diskN),-1.,1.))),1.);
   return;
  }
 }
 if(u_flight_view.w>.5){
  float az=u_flight_view.x,el=u_flight_view.y,bank=u_flight_view.z;
  vx.los=vec3(cos(el)*cos(az),cos(el)*sin(az),sin(el));
  vec3 rr=normalize(cross(vx.los,vec3(0,0,1))),uu=cross(rr,vx.los);
  vx.right=cos(bank)*rr+sin(bank)*uu;vx.up=-sin(bank)*rr+cos(bank)*uu;
  lensP=p-u_drift;right=vx.right;up=vx.up;
 }
#ifdef BH_TOUCH_VIEW
 touchView(focus,cam,vx,flightBeta);
 lensP=mix(lensP,p,u_touch[1].w)/touchZoom();right=vx.right;up=vx.up;
#endif
#if BH_INFALL_CAMERA
 // Expose the resolved camera to the infall vertex pass without readback.
 if(u_observer_probe>1.5){
  bool flight=u_flight_view.w>.5;
  vec2 offset=flight?-u_drift:aim-rawCenter+closeFX*vec2(u_path_sign*.12*sin(2.*PI*shot),.06);
  int slot=int(gl_FragCoord.x);
  if(slot==0)fragColor=vec4(cam,u_radius);
  else if(slot==1)fragColor=vec4(vx.right,u_disk_out);
  else if(slot==2)fragColor=vec4(vx.up,u_radio>.5||u_disk_emission<=0.?0.:u_disk_out);
  else if(slot==3)fragColor=vec4(vx.los,u_isco);
  else if(slot==4)fragColor=vec4(offset,flight?0.:.035*arrivalFX,u_pal_a);
  else if(slot==5)fragColor=vec4(diskN,u_drift.x);
  else fragColor=vec4(flight?flightBeta:vec3(0.),u_drift.y);
#ifdef BH_TOUCH_VIEW
  if(slot==0)fragColor.w*=touchZoom();
  else if(slot==4)fragColor.xyz*=vec3(1./touchZoom(),1./touchZoom(),touchZoom()*touchZoom());
#endif
  return;
 }
#endif
 g_eyeR=vx.right;g_eyeU=vx.up; /* the galaxy layer places its center with these */
 vec3 ray=normalize(toWorld(vx,vec3(lensP.x,lensP.y,1.)));
 float observerD=1.;
 if(u_flight_view.w>.5)ray=flightAberration(ray,flightBeta,observerD);
 vec3 skyShift=pow(observerD,4.)*vec3(pow(observerD,-.25),1.,pow(observerD,.25));
 // One hash per property, incommensurate moduli so the four do not move together.
 {
  float h1=fract(sin(mod(u_seed,3571.)*12.9898)*43758.5453);
  float h2=fract(sin(mod(u_seed,6091.)*78.233)*24634.6345);
  float h3=fract(sin(mod(u_seed,7919.)*37.719)*13921.0473);
  float h4=fract(sin(mod(u_seed,4561.)*93.917)*31337.1300);
  g_diskTurb=.55+1.15*h1;      // turbulent contrast 0.55 .. 1.70
  g_diskFreq=.62+.85*h2;       // filament radial scale (fine .. coarse)


 }
 vec3 color=vec3(0);float trans=1.;bool captured;float impact;vec3 dsky,osky,dust=vec3(1.);
 float tdisk=1e9;   // distance along the ray to the FIRST disk crossing (1e9 = none)
 g_cam=cam;
 // The Kerr atlas already resolves its own critical curve.
 bool kerrRay=false;
#if BH_MULTI
 float settled=0.;
 vec3 incident=ray;
#if BH_SCENE==2
 // The outgoing cavity and incoming disk must see the same displaced
 // curve. Grow the remnant spin as the centers converge, then bend
 // once for both traces. Keep the cavity's noise until it fades out.
 if(u_flow<.5&&u_lensing>.5&&u_gw2.x>u_gw2.y&&u_fx.w>0.){
  float spin=u_spin*smoothstep(0.,.8,u_gw2.x-u_gw2.y);
  incident=spinRay(cam/u_fx.w,ray,vec3(0.,0.,1.),spin);
 }
 if(remnantDisk()&&u_lensing>.5)
  settled=smoothstep(.8,2.,u_gw2.x-u_gw2.y);
 g_cavityTrace=u_lensing>.5;
#endif
 if(settled<1.){
  traceMulti(cam,incident,closeFX,color,trans,captured,dsky,osky);
  impact=1e9;
  for(int k=0;k<3;k++){
   if(u_holes[k].w<=0.)continue;
   impact=min(impact,length(cross(u_holes[k].xyz-cam,ray))/u_holes[k].w);
  }
 }
#if BH_SCENE==2
 g_cavityTrace=false;
 if(settled>0.){
  // Ease from the old cavity to the refilling sheet after the two
  // centers coincide. No second trace outside the short handoff.
  vec3 eye=cam/u_fx.w;
  vec3 gas,remnantSky,remnantOrigin,remnantDust;
  float thru,remnantImpact;bool remnantCaptured;
  g_dout=u_disk_out;
  traceSingle(eye,incident,vec3(0.,0.,1.),right,closeFX,gas,thru,remnantCaptured,
              remnantImpact,remnantSky,remnantOrigin,remnantDust);
  if(settled<1.){
   color=mix(color,gas,settled);
   blendMergerSky(settled,captured,remnantCaptured,remnantSky,thru,dsky,trans);
   captured=captured&&remnantCaptured;
   impact=mix(impact,remnantImpact,settled);
   osky=mix(osky,remnantOrigin,settled);
   dust=mix(dust,remnantDust,settled);
  }else{
   color=gas;trans=thru;captured=remnantCaptured;
   impact=remnantImpact;dsky=remnantSky;osky=remnantOrigin;dust=remnantDust;
  }
 }
#endif
 // An optional, greatly exaggerated astrometric signal. Perturb only
 // the escaping background direction, never gas, capture or radiance.
 if(!captured&&u_lensing>.5&&u_gw.x>0.&&abs(ray.z)>1e-4){
  float t0=-cam.z/ray.z;
  if(t0>0.)dsky=normalize(dsky+.00035*gwField((cam+ray*t0).xy)*up);
 }
#else
#if BH_SCENE==0 || BH_SCENE==4 || (BH_SCENE==6 && defined(BH_AMBIENT_VOLUMES))
#if BH_SCENE==4
 // At r >= 16 the grazing impact r/sqrt(1-1/r) is less than r+1.
 // Outside this bound the ray cannot strike the disk. Use the weak-field
 // sky deflection there and retain the atlas for every possible crossing.
 float distantImpact=length(cross(cam,ray));
 if(distantImpact>max(16.,max(u_disk_out,u_feed.w)+1.)&&(u_jet<=0.||nearJet(length(cam))<=0.)
#ifdef BH_AMBIENT_VOLUMES
    &&distantImpact>7.*u_disk_out
#endif
 ){
  impact=distantImpact;captured=false;color=vec3(0.);trans=1.;osky=cam;
  dsky=ray;
  if(u_zoom.x<380.||u_zoom.w<=0.){
   vec3 offset=cam-ray*dot(cam,ray);
   float bend=1.+clamp(-dot(cam,ray)/length(cam),-1.,1.);
   dsky=normalize(ray-offset*(bend+2.94524/impact)/(impact*impact));
  }
 }else
#endif
#ifdef BH_KERR
 if(u_kerr_blend.y>.75){
  // After every turn of the view, the angle is the one to the disk itself.
  kerrAxis=normalize(diskN);
  vec3 e=normalize(cam);
  kerrNorth=kerrAxis-e*dot(kerrAxis,e);
  kerrNorth=length(kerrNorth)>1e-5?normalize(kerrNorth):normalize(cross(vx.right,e));
 }
 kerrRay=traceKerr(cam,ray,kerrAxis,kerrNorth,closeFX,color,trans,captured,
                   impact,dsky,osky,tdisk);
 if(kerrRay)jetAxis=kerrAxis;
 else
#endif
 traceSingle(cam,ray,diskN,right,closeFX,color,trans,captured,impact,dsky,osky,dust);
#else
 vec3 angular=marchImpact(cam,ray);
 impact=length(angular);captured=true; // until escape is observed
 // The companion and its stream live in the disk plane and are evaluated at
 // the integrator's world-space positions (old, pos), so they are built from
 // the world disk normal, like the rest of the scene.
 if(u_comp>0.)compInit(cam,diskN);
 float u=1./length(cam),phi=0.;vec3 normal=normalize(cam),perp=cross(cross(normal,ray),normal);float plen=length(perp);vec3 tangent=plen>1e-6?perp/plen:right;float tang=dot(ray,tangent),du=abs(tang)>1e-6?-dot(ray,normal)/tang*u*sqrt(g_observer):200.*u;vec3 old=cam,pos=cam;int nhit=0;
 // Disk-plane crossing test against diskN (the plane through the origin
 // with normal diskN). When old and pos are on opposite sides, their dot
 // products with diskN differ in sign and the segment crosses the disk.
 // The intersection point x lands in the disk plane up to fp precision;
 // we project it onto diskN=0 just to be sure, then take its radial dist
 // to gate the 2.8..13 band. The radial dist is taken in world XY because
 // the disk normal can be non-+Z; in disk_color the point is rotated into
 // the disk-local frame and the actual polar coords (r,a) live there.
 for(int i=0;i<BH_MARCH_CAP;i++){
  if(i>=int(u_max_steps))break;
   float step=.04*(1.-.62*exp(-12.*(u-.667)*(u-.667)));
   du+=.5*(-u+u_lensing*BB_LENS*u*u)*step;
   u+=du*step;
   du+=.5*(-u+u_lensing*BB_LENS*u*u)*step;
   phi+=step;
   if(u>=BB_UCAP){captured=true;break;}
   if(u<=.0005){captured=false;break;}
   old=pos;
   pos=(cos(phi)*normal+sin(phi)*tangent)/u;
#if BH_BIRTH
   if(u_flow>.5&&u_tde3.w>0.){ // no disk yet: nothing to sample
#else
   if(u_flow>.5){
#endif
#if BH_SCENE==3
    g_dout=u_tde3.z;g_soft=3.;
    float flowBrightness=u_tde3.w;
#elif BH_BIRTH
    g_dout=u_tde3.z;g_soft=3.;
    float flowBrightness=u_tde3.w;
#else
    float flowBrightness=1.;
#endif
#if BH_BIRTH
    // A step is far shorter than the disk is thick: two samples resolve it.
    const int FLOW_N=2;
#else
    const int FLOW_N=4;
#endif
    float dl=length(pos-old)/float(FLOW_N);
    for(int j=0;j<FLOW_N;j++){
     vec3 mid=toDiskLocal(mix(old,pos,(float(j)+.5)/float(FLOW_N)),diskN);
#if BH_BIRTH
     // flow_sample is zero beyond the disk radius and fades as exp(-(z/h)^2)
     // above its plane (h as in flow_sample); skip what cannot be seen.
     {float fr=length(mid);
      if(fr>g_dout+g_soft||(u_flow<2.5&&abs(mid.z)>3.5*max(.12,u_flow_extent*(u_flow>1.5?.9:.48)*fr)))continue;}
#endif
     vec3 emitted=flowBrightness*flow_sample(mid,1.,dl,closeFX);
     color+=trans*emitted;
     trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
    }
   }
   if(u_comp>0.&&compSeg(old,pos,color,trans))break;
#if BH_BIRTH
  if(u_corona>0.&&BB_GATE>0.){
#else
  if(u_corona>0.){
#endif
   // Corona in the same bounded step as the flow: world midpoint, the hole
   // at the origin (single scene), r_s = 1. It is accumulated into `color`
   // before the disk crossing of this segment is tested, so the disk's
   // transmission still attenuates it; the capture shadow blocks it because
   // the ray never passes through the hole. It is NOT gated by
   // u_disk_emission (a separate component) but shares the tonemap/exposure
   // path, being part of `color`.
   vec3 mid=.5*(old+pos);
   vec3 emitted=BB_GATE*corona_sample(mid,(length(pos-old)));
   color+=trans*emitted;
   trans*=1.-clamp(dot(emitted,vec3(.2126,.7152,.0722))*.08,0.,.12);
  }
#if BH_SCENE==3 && defined(BH_VOXEL_DDA)
   voxelSegment(old,pos,color,trans);
   if(trans<.001)break;
#elif BH_SCENE==3
   {vec4 st=tdeStar(old,pos);if(st.w>0.){color+=trans*st.rgb;trans=0.;captured=true;break;}color+=trans*st.rgb;}
#if !BH_LITE
#if BH_TDE_SOLID
   if(u_lite<1.5){vec3 gl=vec3(0.);vec4 ch=tdeSolid(old,pos,gl);color+=trans*gl;if(ch.w>0.){color+=trans*ch.rgb;trans=0.;captured=true;break;}}
#else
   if(u_lite<1.5){vec4 ch=tdeChunks(old,pos);if(ch.w>0.){color+=trans*ch.rgb;trans=0.;captured=true;break;}}
#endif
#endif
#endif
#if BH_BIRTH
   if(bbSegment(old,pos,color,trans)){trans=0.;break;}
#endif
   float od=dot(old,diskN);
   float pd=dot(pos,diskN);
   if(od*pd<0.&&od!=pd){
    float t_=-od/(pd-od);
    vec3 x=mix(old,pos,t_);
    x=x-diskN*dot(x,diskN);
    float rd=length(x);
    g_photon=marchPhotonTangent(angular,x);
#if BH_SCENE==3
    // disk plane = orbital plane of the star (scenes always use a flyby path, diskN = +Z)
    if(rd>u_isco-.2&&rd<70.){
     g_hit=float(nhit);nhit++;
     g_dout=u_tde3.z;g_soft=3.;
     vec3 e=(u_flow<.5&&rd<u_tde3.z+1.&&u_tde3.w>0.)?disk_color(x,diskN,closeFX)*u_tde3.w:vec3(0.);
     if(dot(e,e)>0.&&(u_pal_a<.5||u_pal_a>6.5&&u_pal_a<8.5)){g_tdeHeat=clamp(.84-rd/(1.9*u_tde2.y),.16,.72);e=mix(e,tdeGas(g_tdeHeat)*dot(e,vec3(.2126,.7152,.0722)),.95);}
#ifdef BH_VOXEL_DDA
     float sd=0.;
#else
     float sd=tdeStream(x.xy);
#endif
     if(sd>0.)
     e+=u_disk_emission*sd*tdeStreamColor(rd)*(1.+1.4*u_tde3.y);
     // disk-emission also gates the TDE stream and its opacity, so dark-lens
     // is dark in this scene too (review 2026-10-27: both bypassed it).
     color+=trans*e;
     trans*=1.-.28*u_disk_emission*((u_flow<.5&&rd<u_tde3.z+1.)?1.:clamp(sd*6.,0.,1.));
    }
#elif BH_BIRTH
    // The fallback disk grows from nothing: outer radius and brightness
    // come from the timeline.
    if(u_tde3.w>0.&&u_flow<.5&&rd>u_isco-.2&&rd<u_tde3.z+1.6){
     g_hit=float(nhit);nhit++;
     g_dout=u_tde3.z;g_soft=3.;
     tdisk=min(tdisk,length(x-cam));
     color+=trans*u_tde3.w*disk_color(x,diskN,closeFX);
     trans*=1.-.28*u_disk_emission*u_tde3.w;
    }
#else
#if BH_SCENE==6
    if(u_feed.x>.5){
     if(rd>1.02&&rd<u_feed.w){
      if(rd>u_isco&&rd<u_disk_out)tdisk=min(tdisk,length(x-cam));
      vec4 gas=feedGas(x,diskN,rd);
      color+=trans*gas.rgb;trans*=1.-gas.a;
     }
    }else
#endif
    if(u_flow<.5&&rd>u_isco-.2&&rd<u_disk_out+1.){
     g_hit=float(nhit);nhit++;
     // x is already a world-space point (pos is built from world normal and
     // tangent), and disk_color shades in world space via toDiskLocal, so it
     // is passed through unchanged.
     color+=trans*disk_color(x,diskN,closeFX);
     // The disk hides what is behind it only where it is drawn. A flat
     // opacity past the faded rim cut dark, hard-edged notches into the
     // far side's lensed arc.
     float cover=1.;
#if BH_SCENE==0 || BH_SCENE==4 || BH_SCENE==6
     cover=g_cov;
#endif
     if(cover>.02)tdisk=min(tdisk,length(x-cam));
     trans*=1.-.28*u_disk_emission*cover;
    }
#endif
    g_photon=vec3(0.);
   }
  }
 // A ray close to the critical curve circles the hole and can use up the
 // step budget. Counting it as captured widened the shadow by up to 6%.
 // Follow the bare orbit until it falls in or leaves; no light is gathered.
 bool unfinished=captured&&u<BB_UCAP&&trans>=.001; // a solid hit leaves trans at 0
 for(int i=0;unfinished&&i<400;i++){
  float step=.04*(1.-.62*exp(-12.*(u-.667)*(u-.667)));
  du+=.5*(-u+u_lensing*BB_LENS*u*u)*step;
  u+=du*step;
  du+=.5*(-u+u_lensing*BB_LENS*u*u)*step;
  phi+=step;
  if(u>=BB_UCAP)break;
  old=pos;
  pos=(cos(phi)*normal+sin(phi)*tangent)/max(u,.0005);
  if(u<=.0005){captured=false;break;}
 }
 dsky=length(pos-old)>1e-5?normalize(pos-old):ray;
 // Escaped rays leave the integrator at slightly different radii (whole
 // steps); use the point of the outgoing asymptote closest to the hole as the
 // ray origin so scene backgrounds sampled along it (galaxy) are continuous.
 osky=pos-dsky*dot(pos,dsky);
 if(dot(cam-pos,cam-pos)<1e-6)osky=cam;
#endif
#endif
#if !BH_MULTI
#endif
 // Angular size of one pixel in the (lensed) sky, for star sizes. Taken here,
 // outside all branches, where derivatives are defined.
 color=radioColor(color);
 float fw=length(fwidth(dsky));
 float criticalWidth=fwidth(impact);
 vec3 rayDx=dFdx(ray),rayDy=dFdy(ray);
 /* Hybrid (ember/frost) strength, gated by the run-time palette switches.
  * New palettes (>=BH_FIRST_NEW_PALETTE) use the same horizon-backdrop fade as
  * ember/frost, matching the thermal gate in disk_color(). */
 float hybridA=u_pal_frost>.5?float(u_pal_a==BH_PALETTE_FROST):0.;
 float hybridB=u_pal_frost>.5?float(u_pal_b==BH_PALETTE_FROST):0.;
 hybridA+=u_pal_ember>.5?float(u_pal_a==BH_PALETTE_EMBER):0.;
 hybridB+=u_pal_ember>.5?float(u_pal_b==BH_PALETTE_EMBER):0.;
 hybridA+=u_pal_a>=BH_FIRST_NEW_PALETTE?1.:0.;
 hybridB+=u_pal_b>=BH_FIRST_NEW_PALETTE?1.:0.;
 float hybrid=clamp(mix(hybridA,hybridB,u_pal_mix),0.,1.);
 {
  float nA,hzA;vec3 bsA,stA,ntA;
  palSky(u_pal_a,nA,bsA,stA,ntA,hzA);
  float nM=nA,hzM=hzA;vec3 bsM=bsA,stM=stA,ntM=ntA;
  if(u_pal_mix>.001){
   float nB,hzB;vec3 bsB,stB,ntB;
   palSky(u_pal_b,nB,bsB,stB,ntB,hzB);
   nM=mix(nA,nB,u_pal_mix);hzM=mix(hzA,hzB,u_pal_mix);
   bsM=mix(bsA,bsB,u_pal_mix);stM=mix(stA,stB,u_pal_mix);ntM=mix(ntA,ntB,u_pal_mix);
  }
  // The sky (stars, nebula, galaxy) is world-fixed. pos is built from the
  // world normal and tangent, so dsky and osky are already world vectors:
  // sample the sky with them directly. The position angle then turns the
  // image against the sky instead of spinning the sky with it.
#if BH_SCENE==4
  // At portrait distances the lensed background is almost entirely black.
  // Use one sparse world-fixed star texture there. Resolve the full sky
  // before the shadow becomes prominent, with a continuous overlap.
  float fullSky=1.-smoothstep(110.,380.,u_zoom.x)*step(.001,u_zoom.w);
  bool needSky=fullSky>0.&&(u_zoom.z<1.||(!captured&&trans>0.));
  vec3 dskyW=needSky?boostSky(ray,dsky):ray;
  float nearStars=.5*length(cam)/(length(cam)+max(u_gal2.z,1.))*smoothstep(200.,1200.,length(cam));
  vec3 hostTransmission=captured?vec3(nearStars):mix(dust*trans,vec3(1.),nearStars);
#else
  const float fullSky=1.;
  vec3 dskyW=boostSky(ray,dsky);
#endif
  if(!captured){
#if BH_SCENE==4
   if(fullSky<1.&&u_stars>.5&&u_star_density>0.){
    vec2 coord=vec2(dot(ray,vec3(.61,-.47,.32)),dot(ray,vec3(.56,.59,-.16)));
    float point=textureLod(u_galaxy_stars_tex,coord,0.).r;
    color+=dust*trans*stM*((1.-fullSky)*u_star_density*smoothstep(.39,.96,point));
   }
#endif
   if(fullSky>0.&&(BH_SCENE!=4||trans>0.)){
    float starArc=0.; // lensed sky coordinates supply stretching, not a palette mask
    vec4 sky=skySample(dskyW);
    color+=dust*trans*skyShift*fullSky*
#ifdef BH_KERR
      g_sky_coverage*
#endif
      (sky.a*stM*stars(dskyW,fw,starArc,normalize(vec2(-p.y,p.x)+vec2(1e-5)))+nM*ntM*sky.rgb*(BH_SCENE==4?u_zoom.z:1.)+bsM);
   }
#if BH_SCENE==4
   // Host light is evaluated once, after critical-curve filtering.
#elif BH_HOST_GALAXY || BH_SCENE==6
   color+=dust*trans*galaxy(cam,dskyW);
#endif
  }else if(hzM>.001&&BH_SCENE!=0&&!bool(BH_MULTI)){
   // whitehole: hazy blue-gray vortex interior instead of a black disc
   float ang=atan(p.y,p.x);   // periodic sampling: no seam at +-pi
   float sw=noise(vec2(cos(ang)*1.8+impact*2.-u_time*.05,sin(ang)*1.8+impact*3.+u_time*.07));
   vec3 hz=mix(srgbLin(vec3(.12,.29,.36)),srgbLin(vec3(.24,.45,.52)),sw);
   // The horizon backdrop fades independently of traced foreground emission.
   hzM*=1.-hybrid;
   color+=trans*hzM*hz*(.35+.65*sw)*.55*(1.-.6*smoothstep(1.2,2.6,impact));
  }


#if BH_SCENE==0 || BH_SCENE==4 || (BH_SCENE==6 && defined(BH_AMBIENT_VOLUMES))
  // Four radiance samples only at the critical pixel footprint. Dedicated
  // captures already jitter and average the full scene in linear light.
  // The Kerr shadow is not at the Schwarzschild critical impact, so its
  // pixels keep the atlas result.
  if(!kerrRay&&
     u_dither>=-.5&&abs(impact-BH_CRITICAL_IMPACT)<1.5*criticalWidth){
#if BH_SCENE==4
   hostTransmission=vec3(0.);
#endif
   vec3 filtered=vec3(0.);
   for(int sampleIndex=0;sampleIndex<4;sampleIndex++){
    vec2 offset=vec2((sampleIndex&1)==0?-.25:.25,(sampleIndex&2)==0?-.25:.25);
    vec3 sampleRay=normalize(ray+offset.x*rayDx+offset.y*rayDy);
    vec3 emission,skyDir,skyOrigin,sampleDust;float transmission,b;bool hitHorizon;
    traceSingle(cam,sampleRay,diskN,right,closeFX,emission,transmission,hitHorizon,b,skyDir,skyOrigin,sampleDust);
    emission=radioColor(emission);
    if(!hitHorizon&&fullSky>0.&&(BH_SCENE!=4||transmission>0.)){
     skyDir=boostSky(sampleRay,skyDir);vec4 sky=skySample(skyDir);
     emission+=sampleDust*transmission*skyShift*fullSky*(sky.a*stM*stars(skyDir,fw,0.,vec2(1.,0.))+
       nM*ntM*sky.rgb*(BH_SCENE==4?u_zoom.z:1.)+bsM);
#if BH_SCENE==4
     // Only transmission varies significantly across a distant host pixel.
#elif BH_HOST_GALAXY || BH_SCENE==6
     emission+=sampleDust*transmission*galaxy(cam,skyDir);
#endif
    }
#if BH_SCENE==4
    hostTransmission+=.25*(hitHorizon?vec3(nearStars):mix(sampleDust*transmission,vec3(1.),nearStars));
#endif
    filtered+=emission;
   }
   color=filtered*.25;
  }

#endif
#if BH_SCENE==4
  if(u_zoom.z<1.&&u_zoom.w>0.){
   vec3 hostRay=fullSky>0.?normalize(mix(dskyW,ray,smoothstep(60.,380.,length(cam)))):ray;
   color+=hostTransmission*galaxy(cam*(u_gal_eye>0.?u_gal_eye:1.),hostRay);
  }
#endif
 }
#if !BH_MULTI
#if BH_SCENE==3
 g_tdeHeat=.8;
 // Glow of the flare around the hole. It is not a layer behind the disk:
 // attenuating it there drew a flat ring with a hard edge around the shadow.
 if(u_tde3.y>0.&&!captured)color+=u_tde3.y*tdeStreamColor(3.)*.07*exp(-max(impact-2.6,0.)*.55);
#endif
#if BH_SCENE==3
 float jetK=(u_lite<1.5?.15:0.)*min(u_tde3.y,1.)*smoothstep(25.,45.,u_tde2.x);              // a TDE launches its jet only after the disruption
#elif BH_BIRTH
 float jetK=0.;   // the birth scenes draw their own jets, inside the march
#else
 float jetK=1.;
#endif
 // A jet in front of the hole covers the shadow; behind it, it is hidden
 // (compared by distance along the ray: hole vs the jet's closest approach).
 // Depth order vs the DISK: the near lobe (tJet nearer than the first disk
 // crossing) is drawn at full radiance so the disk behind it does not wrongly
 // attenuate it; the far lobe is attenuated by the disk as before. Over the
 // shadow a lobe is visible when it is IN FRONT OF THE HOLE (never the disk
 // test alone: a lobe behind the hole must not cover the shadow just because
 // the ray misses the disk) or when enhanced occlusion is on, so an oblique
 // view keeps both lobes instead of losing one.
 if((BH_SCENE!=0||kerrRay)&&BH_SCENE!=4
#ifdef BH_AMBIENT_VOLUMES
    &&BH_SCENE!=6
#endif
    &&u_jet>0.&&jetK>0.){
  float tHole=dot(-cam,ray),bj=dot(ray,jetAxis),dj=dot(ray,cam),ej=dot(jetAxis,cam);
  float tJet=(bj*ej-dj)/max(1.-bj*bj,1e-4);
  bool nearLobe=(tJet>0.&&tJet<tdisk);
  bool shadowVis=(tJet>0.&&tJet<tHole)||(u_enh>.5&&tJet<tHole-3.);
  vec3 jc=jet_lobes(cam,ray,jetAxis);
  if(nearLobe&&(!captured||shadowVis))color+=1.0*u_jet*jetK*u_jet_duty*1.2*jc;
  else if(!captured)color+=trans*u_jet*jetK*u_jet_duty*1.2*jc;
  else if(u_enh>.5&&tJet<tHole-3.)color+=1.0*u_jet*jetK*u_jet_duty*1.2*jc;
 }
 if(BH_SCENE!=0&&BH_SCENE!=4&&!BH_BIRTH&&u_torus>0.){vec4 tr=torusAlong(cam,ray,diskN);float a=1.-exp(-tr.w*u_torus);color=color*(1.-a)+tr.rgb*u_torus*(1.-exp(-tr.w));}
#endif
 // Reinhard tonemap -> 1/2.2 gamma -> contrast toe + black point.
 // u_palette_contrast ~1.0 (gentle S-curve restoring Reinhard-flattened
 // contrast). 0.95-1.25 randomised per-launch.
 // Sparse local cells in three depth slabs. A particle is fixed in world
 // space; observer translation provides parallax. No per-particle CPU work.
 if(u_flight_view.w>.5 && u_flight_dust>1e-6){
  for(int layer=0;layer<3;layer++){
   float depth=1.5+float(layer)*1.6,cellSize=.23+float(layer)*.14;
   vec3 samplePos=cam+ray*depth,cell=floor(samplePos/cellSize);
   vec3 h=vec3(skyHash(cell),skyHash(cell+17.),skyHash(cell+39.));
   vec3 particle=(cell+.15+.7*h)*cellSize;
   vec3 delta=particle-cam;
   float along=dot(delta,ray);
   vec3 perp=delta-ray*along;
   vec3 motion=u_flight_velocity-ray*dot(u_flight_velocity,ray);
   float ml=length(motion),streak=flightStreak(u_flight_dust);
   if(ml>1e-6)perp-=motion/ml*clamp(dot(perp,motion/ml),-streak,streak);
   float width=.0025*depth;
   float point=exp(-dot(perp,perp)/(width*width));
   float fade=smoothstep(0.,.2,min(h.x,min(h.y,h.z)))*exp(-depth*.5);
   color+=vec3(.20,.22,.25)*point*fade*min(u_flight_dust,1.)*step(.93,h.x);
  }
 }
#if BH_SCENE==4 && !defined(BH_ZOOM_NO_JET)
 if(u_gal.y>0.&&u_jet>0.&&u_jet_duty>0.){
  float share=1.-nearJet(length(cam));
  if(share>0.)color+=share*radioOutflow(cam,ray,jetAxis);
 }
#endif
#if BH_BIRTH
 // The one flash of the cycle: a wide glow about the center that the
 // timeline raises and lowers over seconds (grb-burst limits or removes it).
 if(u_tde2.x>0.){
  float fr=BH_SCENE==15?7.:5.;
  color+=u_tde2.x*vec3(.78,.88,1.)*(1.5*exp(-impact*impact/(fr*fr))+.05*exp(-impact/(2.5*fr)));
 }
#endif
 color*=u_exposure;
 if(u_flight_view.w>.5){
  vec2 edge=(gl_FragCoord.xy/u_resolution-.5)*2.;
  color*=1.-u_flight_film.x*smoothstep(.3,1.5,dot(edge,edge));
  color*=1.+u_flight_film.y*(2.*skyHash(vec3(gl_FragCoord.xy,floor(u_time*24.)))-1.);
 }

 // Capture-quality mode averages supersamples in linear radiance and applies
 // the identical display transform (below) in C: output the radiance here.
 if(u_dither<-.5){fragColor=vec4(max(color,0.),1.);return;}
 if(u_tonemap>.5){
  color=color/(1.+color);
 }else{
  // Hue-preserving: compress luminance, scale all channels alike, keep the
  // hue when a channel would clip, and only the very hottest light fades to
  // a pale core. Per-channel Reinhard turned saturated hot regions chalky.
  float L=dot(max(color,0.),vec3(.2126,.7152,.0722));
  vec3 c=max(color,0.)/(1.+L);
  float mc=max(c.r,max(c.g,c.b));
  if(mc>1.)c/=mc;
  color=mix(c,vec3(1.),smoothstep(2.5,14.,L)*.55);
 }
 color=pow(max(color,0.),vec3(1./2.2));
 // Soft S-curve: (c-.5)*k+.5, then small black point + small white point lift.
 float k=clamp(u_palette_contrast,.85,1.35);
 color=(color-.5)*k+.5;
 color=max(color-vec3(.018),vec3(0));
 // +-0.5/255 dither against banding in the dark gradients (OLED panels).
 color+=u_dither*(fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453)-.5)/255.;
 fragColor=vec4(clamp(color*u_fade,0.,1.),1);
}

#else
uniform highp sampler2D u_bodies, u_camera;
uniform vec2 u_size, u_sprite_jitter;
#ifdef BH_TOUCH_VIEW
uniform vec4 u_touch[4];
#endif
uniform float u_linear, u_companion, u_clock, u_phase, u_fade;
uniform float u_stream;          // gas parts between the companion (part 0) and a second star
uniform float u_gust;            // 1: a hot massive companion, a broad faint wind, no thread
uniform vec2 u_companion_star;   // colour temperature (K), radius scale
uniform int u_count;
#ifdef BH_AMBIENT_VOLUMES
uniform int u_nucleus_offset,u_cluster_points;
uniform float u_cloud_light;
#endif
flat out float v_cloud_seed;
out vec2 v_shape;
flat out vec3 v_light;
flat out float v_kind,v_curve;
// Pixel offset from the sprite center, the shadow disk in the same frame (xy
// center, z radius; z=0 means no clip) and the companion's relative radiance.
out vec2 v_rel;
flat out vec3 v_shadow;
flat out float v_gain;

const float BHI_PI=3.141592653589793;
const float BHI_CRIT=BH_CRITICAL_IMPACT;

float bodyPhase(float r, vec2 end, float row){
 return trSample(u_tr_forward,1.-sqrt(max(1.-1./(r*end.x),0.)),row);
}

// Direct paths stay on one radial leg. Turning paths join two legs at
// periapsis. Each branch is monotone in impact parameter.
float pathAngle(float b,float R,float r,bool turn){
 float row=trRow(b);vec2 end=trEnds(row);
 float a=bodyPhase(R,end,row),z=bodyPhase(r,end,row);
 return turn ? 2.*end.y-a-z : abs(a-z);
}

bool bodyImpact(float R,float r,float angle,out float b,out bool turn){
 float outer=min(R,r);
 // Below the photon sphere only a captured ray from the external observer
 // reaches the emitter; its impact is bounded by the critical trajectory.
 float high=outer<=1.5 ? BHI_CRIT*(1.-2e-7) : outer*inversesqrt(1.-1./outer);
 float join=pathAngle(high,R,r,false);
 turn=outer>1.5&&angle>join;
 float lo=turn?BHI_CRIT*(1.+2e-7):.00001,hi=high;
 if(angle>pathAngle(turn?lo:hi,R,r,turn)+.0005)return false;
 for(int i=0;i<21;i++){
  float m=.5*(lo+hi);
  if((pathAngle(m,R,r,turn)<angle)!=turn)lo=m;else hi=m;
 }
 b=.5*(lo+hi);
 return true;
}

bool occulted(vec3 normal,vec3 tangent,vec3 disk,vec2 annulus,float R,
              float b,float angle,bool inward){
 if(annulus.y<=annulus.x)return false;
 float row=trRow(b);vec2 end=trEnds(row);
 bool scatter=b>BHI_CRIT;
 float start=bodyPhase(R,end,row);
 float phase0=scatter&&!inward?2.*end.y-start:start;
 float direction=!scatter&&!inward?-1.:1.;
 float n=dot(disk,normal),t=dot(disk,tangent);
 if(abs(n)+abs(t)<1e-7)return false;
 float phi=mod(atan(-n,t),BHI_PI);
 if(phi<1e-6)phi+=BHI_PI;
 for(int i=0;i<3;i++,phi+=BHI_PI){
  if(phi>=angle)break;
  float phase=phase0+direction*phi;
  float folded=scatter?min(phase,2.*end.y-phase):phase;
  float r=1./max(1e-10,trSample(u_tr_inverse,folded/end.y,row));
  if(r>=annulus.x&&r<=annulus.y)return true;
 }
 return false;
}

vec2 bodyScreen(vec3 ray,vec3 right,vec3 up,vec3 los,vec4 warp,float lens){
 float depth=dot(ray,-los);
 if(depth<=.001)return vec2(1e5);
 vec2 target=vec2(dot(ray,right),dot(ray,up))/depth-warp.xy;
 vec2 p=target;
 for(int i=0;i<3;i++){
  float r2=dot(p,p);p=target/(1.+warp.z*r2/(1.+r2));
 }
 vec2 drift=vec2(texelFetch(u_camera,ivec2(5,0),0).w,
                 texelFetch(u_camera,ivec2(6,0),0).w);
 return (p-drift)*(.5*u_size.y*lens);
}

vec3 companionPosition(int index,vec3 disk,float outer,out vec3 velocity){
 vec3 ex=normalize(cross(disk,abs(disk.z)<.9?vec3(0,0,1):vec3(0,1,0)));
 vec3 ey=cross(disk,ex);
 bool other=index>int(u_stream+.5);
 // The parts drift from the star to the disk, so the gas is seen to flow. The
 // curve itself is fixed (it only turns with the orbit), and the parts sit
 // 1/u_stream apart on it, so together they always cover all of it. A part that
 // wraps from the disk back to the star does so where main() has faded it out.
 // The host never sends u_stream below 9, the old count.
 float f=other||index==0?0.:fract((float(index)-1.+u_clock*.55)/u_stream);
 float r=mix(outer*1.7,outer*(u_stream>9.5?.80:1.01),f)*(other?1.43:1.);
 float phase=u_phase+(other?2.1:0.)+(.035/(other?1.7:1.))*u_clock-1.15*f*f;
 velocity=(-sin(phase)*ex+cos(phase)*ey)*sqrt(.5/max(r-1.,2.));
 return r*(cos(phase)*ex+sin(phase)*ey)+disk*sin(f*BHI_PI)*outer*.06;
}

void main(){
 gl_Position=vec4(2.,2.,0.,1.);
 v_rel=vec2(0.);v_shadow=vec3(0.);v_gain=1.;
 int index=gl_InstanceID/2;
 bool secondary=(gl_InstanceID%2)==1;
 v_cloud_seed=0.;
#ifdef BH_AMBIENT_VOLUMES
 if(u_cluster_points!=0){
  gl_PointSize=1.;
  index=u_nucleus_offset+gl_InstanceID;
  secondary=false;
 }
#endif
 vec4 eye=texelFetch(u_camera,ivec2(0,0),0);
 if(eye.w<=0.)return;
 vec4 xr=texelFetch(u_camera,ivec2(1,0),0);
 vec4 yr=texelFetch(u_camera,ivec2(2,0),0);
 vec4 zr=texelFetch(u_camera,ivec2(3,0),0);
 vec4 warp=texelFetch(u_camera,ivec2(4,0),0);
 vec4 disk=texelFetch(u_camera,ivec2(5,0),0);
 vec3 beta=texelFetch(u_camera,ivec2(6,0),0).xyz;
 float R=length(eye.xyz);
 vec4 pos,vel,emit;
 float temperature;
#ifdef BH_TIDAL
 float tidalStretch=0.;
#endif
 if(index<u_count
#ifdef BH_AMBIENT_VOLUMES
    ||u_cluster_points!=0
#endif
 ){
  pos=texelFetch(u_bodies,ivec2(0,index),0);
  vel=texelFetch(u_bodies,ivec2(1,index),0);
  emit=texelFetch(u_bodies,ivec2(2,index),0);
  vec4 material=texelFetch(u_bodies,ivec2(3,index),0);
  temperature=material.x;
#ifdef BH_TIDAL
  tidalStretch=material.z;
#endif
#ifdef BH_AMBIENT_VOLUMES
  if(vel.w==5.)v_cloud_seed=material.y;
#endif
 }else{
  int part=index-u_count;
  vec3 v;
  pos.xyz=companionPosition(part,disk.xyz,xr.w,v);
  bool companion=part==0||part>int(u_stream+.5);
  // Where this part is along the stream; more than the old nine parts make
  // one thin tapering thread, ending in a hot spot at the disk.
  float along=companion?0.:fract((float(part)-1.+u_clock*.55)/u_stream);
  float thread=step(9.5,u_stream);   // more than nine: a thread, or a wind (u_gust: wide, faint, no hot spot)
  float land=thread*smoothstep(.84,.95,along);
  pos.w=companion?(part==0?52.*u_companion_star.y:27.):mix(mix(40.,19.,along),mix(mix(24.,9.,along)+4.*land,mix(45.,110.,along),u_gust),thread);
  vel=vec4(v,companion?0.:1.);
  vec3 starRGB=blackbodyRGB(u_companion_star.x);
  vec3 hue=starRGB/max(max(starRGB.r,starRGB.g),starRGB.b);
  vec3 gas=mix(vec3(.2,.63,1.),mix(hue*vec3(1.,.82,.62),vec3(1.,.92,.8),along*along),thread);
  float ends=mix(1.,smoothstep(0.,.05,along)*(1.-smoothstep(.95,1.,along)),thread);
  emit=vec4(companion?hue:gas,u_companion*(companion?4.:.42*ends*mix(1.,mix(.30+.20*along+.55*land,.07*(1.-.5*along),u_gust),thread)));
  temperature=companion?u_companion_star.x:11000.;
 }
#ifdef BH_AMBIENT_VOLUMES
 if(vel.w>=5.) {
  vec3 ex=normalize(cross(disk.xyz,abs(disk.z)<.9?vec3(0,0,1):vec3(0,1,0)));
  vec3 ey=cross(disk.xyz,ex);
  pos.xyz=mat3(ex,ey,disk.xyz)*pos.xyz;
  vel.xyz=mat3(ex,ey,disk.xyz)*vel.xyz;
  // A star on its way into a quasar: placed like a cloud, drawn like a star.
  if(vel.w>6.5)vel.w=0.;
 }
 if(u_cluster_points!=0){
  vec3 delta=pos.xyz-eye.xyz;
  float distance=length(delta),r=length(pos.xyz);
  if(distance<1e-4)return;
  vec3 ray=delta/distance;
  float z=dot(eye.xyz,disk.xyz),dz=dot(ray,disk.xyz);
  float t=abs(dz)>1e-5?-z/dz:-1.;
  if(t>0.&&t<distance&&length(eye.xyz+t*ray)<yr.w&&
                        length(eye.xyz+t*ray)>zr.w)return;
  float behind=dot(-eye.xyz,ray);
  if(behind>0.&&behind<distance&&length(eye.xyz+behind*ray)<2.598)return;
  vec3 dustT,unusedGlow;
  ambientVolumes(eye.xyz,ray,disk.xyz,distance,dustT,unusedGlow);
  float flightShift=1.;
  if(dot(beta,beta)>0.)ray=flightAberration(ray,-beta,flightShift);
  vec2 pixel=bodyScreen(ray,xr.xyz,yr.xyz,zr.xyz,warp,eye.w)-u_sprite_jitter;
  gl_Position=vec4(2.*pixel/u_size,0.,1.);
  gl_PointSize=max(1.,pos.w*u_size.y/540.);
  g_observer=1.-1./R;
  float doppler=sqrt(1.-dot(vel.xyz,vel.xyz))/max(.001,1.+dot(vel.xyz,delta/distance));
  float g4=transportG4(doppler,1.-1./r)/pow(flightShift,4.);
  float g=sqrt(sqrt(g4));
  vec3 tint=emit.rgb*(blackbodyRGB(temperature*g)+.15)/(blackbodyRGB(temperature)+.15);
  v_light=tint*emit.w*g4*dustT;
  if(u_linear<.5)v_light=pow(max(v_light,vec3(0.)),vec3(1./2.2))*u_fade;
  v_kind=6.;v_curve=0.;v_shape=vec2(0.);
  return;
 }
 if(vel.w==5.&&secondary)return;
#endif
 if(emit.w<=0.)return;
 float r=length(pos.xyz);
 vec3 normal=eye.xyz/R,radial=pos.xyz/r;
 float cosine=clamp(dot(normal,radial),-1.,1.);
 vec3 sideways=radial-normal*cosine;
 float alignment=length(sideways);
 vec3 tangent=alignment>1e-6?sideways/alignment:xr.xyz;
 float angle=atan(alignment,cosine),b;
 if(secondary){tangent=-tangent;angle=2.*BHI_PI-angle;}
 bool turn;
 if(!bodyImpact(R,r,angle,b,turn))return;
 bool inward=turn||r<R;
 if(occulted(normal,tangent,disk.xyz,vec2(zr.w,yr.w),R,b,angle,inward))return;
 float observerMetric=1.-1./R;
 float nt=clamp(b/R*sqrt(observerMetric),0.,1.);
 vec3 ray=normal*((inward?-1.:1.)*sqrt(max(0.,1.-nt*nt)))+tangent*nt;
#ifdef BH_AMBIENT_VOLUMES
 vec3 dustRay=ray;
#endif
 float flightShift=1.;
 if(dot(beta,beta)>0.)ray=flightAberration(ray,-beta,flightShift);
 vec2 center=bodyScreen(ray,xr.xyz,yr.xyz,zr.xyz,warp,eye.w);
 if(any(greaterThan(abs(center),.5*u_size+u_size.y*.35)))return;

 float f=max(1.-1./r,1e-6);
 float localT=clamp(b/r*sqrt(f),0.,1.);
 vec3 localAngular=-normal*sin(angle)+tangent*cos(angle);
 vec3 photon=radial*((turn||!inward?-1.:1.)*sqrt(max(0.,1.-localT*localT)))-localAngular*localT;
 float doppler=sqrt(max(1e-6,1.-dot(vel.xyz,vel.xyz)))/
               max(1.-dot(vel.xyz,photon),.001);
 g_observer=observerMetric;
 float g4=transportG4(doppler,f)/pow(flightShift,4.);
 float g=sqrt(sqrt(g4));
 float heat=(1.-smoothstep(2.6,14.,r))*step(.5,vel.w);
#ifdef BH_AMBIENT_VOLUMES
 if(vel.w==5.)heat=0.;
#endif
 float emittedT=mix(temperature,16000.,heat);
 vec3 shifted=blackbodyRGB(max(1300.,emittedT*g));
 vec3 unshifted=blackbodyRGB(emittedT);
 vec3 chromatic=clamp((shifted+.15)/(unshifted+.15),.25,2.);
 vec3 tint=mix(emit.rgb,vec3(.78,.9,1.),.65*heat)*mix(vec3(1.),chromatic,.75);
 if(warp.w>2.5&&warp.w<3.5)tint=vec3(dot(tint,vec3(.2126,.7152,.0722)));
 if(warp.w>5.5&&warp.w<6.5)tint=mix(tint,vec3(1.,.35,.07),.7);
 v_light=tint*emit.w*g4*(1.+2.*heat)*(secondary?.34:1.);
 // The companion shader rebuilds the star from the hue alone, so beaming,
 // redshift and the dimming of the second image travel separately.
 v_gain=clamp(g4*(secondary?.34:1.),0.,1.25);
#ifdef BH_AMBIENT_VOLUMES
 if(vel.w==5.){
  // Display-space approximation to moving H-alpha and [O III] lines.
  // A broad display response keeps the three families visible as they shift.
  vec3 centers=vec3(620.,537.,459.);
  vec3 h=exp(-pow(abs(centers-656.3/max(g,.1))/72.,vec3(2.)));
  vec3 o=exp(-pow(abs(centers-500.7/max(g,.1))/61.,vec3(2.)));
  vec3 lines=temperature<.5?h:temperature<1.5?o:.56*h+.72*o;
  tint=mix(emit.rgb,lines,.48);
  v_light=tint*emit.w*g4*u_cloud_light;
 }
 float dustDistance=max(0.,dot(pos.xyz-eye.xyz,dustRay));
 vec3 dustT,unusedGlow;
 ambientVolumes(eye.xyz,dustRay,disk.xyz,dustDistance,dustT,unusedGlow);
 v_light*=dustT;
#endif
 v_kind=vel.w;

 vec2 tangentScreen=vec2(dot(vel.xyz,xr.xyz),dot(vel.xyz,yr.xyz));
 float elongation=vel.w<.5?1.:1.+(vel.w>3.5?11.:vel.w>2.5?3.:2.)*
                 (1.-smoothstep(3.,32.,r));
 if(cosine<-.96){
  vec2 direction=vec2(dot(tangent,xr.xyz),dot(tangent,yr.xyz));
  tangentScreen=vec2(-direction.y,direction.x);
  elongation=max(elongation,min(18.,.35/max(alignment,.018)));
 }
#ifdef BH_TIDAL
 float transverse=1.;
 if(tidalStretch>=1.){
  vec2 projected=vec2(dot(radial,xr.xyz),dot(radial,yr.xyz));
  float visibility=clamp(dot(projected,projected),0.,1.);
  transverse=inversesqrt(tidalStretch);
  elongation=sqrt(mix(transverse*transverse,tidalStretch*tidalStretch,visibility));
  tangentScreen=projected;
 }
#endif
 vec2 along=length(tangentScreen)>1e-5?normalize(tangentScreen):vec2(1,0);
#ifdef BH_TOUCH_VIEW
 // The gas and the companion grow with the viewer's zoom, as the hole does.
 float zoom=u_touch[0].z*min(1.,u_size.x/u_size.y);
#else
 const float zoom=1.;
#endif
 float size=max(.75,pos.w*zoom*u_size.y/1080.);
 // Local angular magnification transverse to the great circle.
 float unlensed=max(.01,length(pos.xyz-eye.xyz));
 float mag=nt*unlensed/(r*max(alignment,.015));
 // The companion is large on screen: a point-source magnification would
 // inflate it over the whole shadow.
 size*=clamp(mag,.62,vel.w<.5?1.35:2.5);
#ifdef BH_AMBIENT_VOLUMES
 if(vel.w==5.){
  size=clamp(pos.w*.5*u_size.y*eye.w/unlensed,2.,.085*zoom*u_size.y);
  elongation=1.25;
 }
#endif
 if(vel.w<.5)size*=1.9;   // companion: room for the corona
 if(secondary)size=max(.7,size*.72);
 vec2 across=vec2(-along.y,along.x);
 v_curve=0.;
 vec3 central=-normal;
 float centralShift=1.;
 if(dot(beta,beta)>0.)central=flightAberration(central,-beta,centralShift);
 vec2 holeScreen=bodyScreen(central,xr.xyz,yr.xyz,zr.xyz,warp,eye.w);
 // Light from behind the hole cannot arrive from inside the critical curve,
 // so no part of the sprite may paint the shadow.
 if(cosine<0.&&R>1.5){
  float sine=clamp(BHI_CRIT*sqrt(observerMetric)/R,0.,.999);
  vec3 side=normalize(cross(normal,abs(normal.z)<.9?vec3(0,0,1):vec3(0,1,0)));
  vec3 limb=-normal*sqrt(1.-sine*sine)+side*sine;
  float limbShift=1.;
  if(dot(beta,beta)>0.)limb=flightAberration(limb,-beta,limbShift);
  float radius=length(bodyScreen(limb,xr.xyz,yr.xyz,zr.xyz,warp,eye.w)-holeScreen);
  if(radius<2.*u_size.y)v_shadow=vec3(holeScreen-center,radius);
 }
 if(cosine<-.96){
  vec2 offset=center-holeScreen;
  float ringRadius=length(offset);
  if(ringRadius>1.&&ringRadius<u_size.y){
   // An extended source closes into an arc of the ring, not a lobe wider than it.
   if(vel.w<.5)elongation=min(elongation,max(1.,1.2*ringRadius/size));
   float sag=min(1.5,size*elongation*elongation/(2.*ringRadius));
   v_curve=sag*dot(offset/ringRadius,across);
  }
 }
 vec2 corner=vec2((gl_VertexID&1)==0?-1.:1.,(gl_VertexID&2)==0?-1.:1.);
 vec2 pixel=center-u_sprite_jitter+
#ifdef BH_TIDAL
            size*(corner.x*along*elongation+corner.y*across*transverse*(1.+abs(v_curve)));
#else
            size*(corner.x*along*elongation+corner.y*across*(1.+abs(v_curve)));
#endif
 gl_Position=vec4(2.*pixel/u_size,0.,1.);
 v_shape=corner;
 v_rel=pixel-(center-u_sprite_jitter);
 if(u_linear<.5)v_gain*=u_fade;
 if(u_linear<.5)v_light=pow(max(v_light,vec3(0.)),vec3(1./2.2))*u_fade;
}
#endif // BH_INFALL_SPRITE
