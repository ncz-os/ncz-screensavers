/* SPDX-License-Identifier: Apache-2.0 */
/* GLES3 port of Adriwin06/black-hole's Schwarzschild Binet integrator. */
#define _POSIX_C_SOURCE 200809L
#ifdef _WIN32
#define NCZ_HOOK_WEAK   /* this file defines the hooks: keep them strong (ncz_harness_cfg.h) */
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef NCZ_SDL
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_video.h>
#include "ncz_compat.h"
#include "ncz_platform.h"
#include "ncz_preset_io.h"
#else
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <syslog.h>
#include "bh_seed_log.h"
#endif
#include "bh_stylized.h"
#include "bh_bg_build.h"
#if defined(NCZ_SDL) && defined(_WIN32)
#include "bh_gl_win32.h"
#include "bh_audio_win.h"
#endif
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define mkdir(p, m) _mkdir(p)
#define getpid _getpid
#else
#include <unistd.h>
#include <sys/stat.h>
#endif
#ifndef NCZ_NO_PNG
#include <png.h>
#endif
#include <GLES3/gl32.h>
#include "bh_capture.h"
#include "bh_specialize.h"
#include "bh_touch.h"
#ifdef BH_APP_VIEW
#include "bh_app_host.h"
#endif
#ifdef BH_TOUCH_VIEW
_Static_assert(BH_TOUCH_FLOATS==16,"State.kerr.turn holds one touch view");
#endif
#include "bh_companion.h"
/* Route the engine's uniform uploads through the capture layer. The wrapper
 * bodies live in src/bh_capture_gl.c (compiled WITHOUT these defines, so the
 * glUniform*() calls there are the real entry points) and forward every call
 * unchanged; capture is OFF by default and changes nothing when off. */
#define glGetUniformLocation bh_cap_glGetUniformLocation
#define glUseProgram bh_cap_glUseProgram
#define glUniform1f bh_cap_glUniform1f
#define glUniform2f bh_cap_glUniform2f
#define glUniform3f bh_cap_glUniform3f
#define glUniform4f bh_cap_glUniform4f
#define glUniform1i bh_cap_glUniform1i
#define glUniform2i bh_cap_glUniform2i
#define glUniform3i bh_cap_glUniform3i
#define glUniform4i bh_cap_glUniform4i
#define glUniform1fv bh_cap_glUniform1fv
#define glUniform2fv bh_cap_glUniform2fv
#define glUniform3fv bh_cap_glUniform3fv
#define glUniform4fv bh_cap_glUniform4fv
#define glUniform1iv bh_cap_glUniform1iv
#define glUniform2iv bh_cap_glUniform2iv
#define glUniform3iv bh_cap_glUniform3iv
#define glUniform4iv bh_cap_glUniform4iv
#include "ncz_gl.h"
#include "ncz_gpu_tier.h"
#include "ncz_options.h"
#include "blackhole_opts.h"
#include "blackhole_capture.h"
#include "blackhole_overlay.h"
#include "bh_hud.h"
#include "bh_a11y.h"
#include "blackhole_native_overlay.h"
#include "blackhole_facts.h"
#include "blackhole_datapanel.h"
#ifdef NCZ_INFOPAGE
#include "blackhole_infopage.h"
#endif
#include "blackhole_factengine.h"
#include "bh_flyphase.h"
#include "blackhole_readback.h"
#include "blackhole_randomize.h"
#include "bh_mass_source.h"
#include "blackhole_estimates_gen.h"
#include "blackhole_axis.h"
#include "blackhole_director.h"
#include "bh_framing.h"
#include "bh_autotour_subject.h"
#include "bh_autotour_host.h"
#include "bh_thermal.h"
#include "bh_governor.h"
/* From the harness, where it has them: the work time of the last frame without
 * waits, and whether the render scale is at its floor. */
extern double ncz_harness_frame_work_ms(void) __attribute__((weak));
extern int ncz_harness_scale_at_floor(void) __attribute__((weak));
#include "blackhole_overlay.h"
#include "blackhole_note.h"
#include "bh_voxel_scene.h"
#include "bh_voxel_pace.h"
#if defined(BH_METAL_LIBRARY) && defined(BH_TOUCH_VIEW)
#include "../ports/metal/bhm_options.h"
#endif
#include "bh_traveler.h"
#include "bh_wormhole_glsl.h"
#include "bh_engine.h"
#include "bh_gpu_class.h"
#include <sys/stat.h>
#include "blackhole_mass.h"
#include "blackhole_scale.h"
#include "bh_compact.h"
#include "blackhole_flight.h"
#include "bh_noise_bake.h"
#include "bh_fragment_maps.h"
#include "bh_body_volumes.h"
#include "bh_trajectory.h"
#include "bh_kerr.h"
#include "bh_kerr_auto.h"
#include <stdatomic.h>
#include "bh_beam.h"
#include "bh_seed_log.h"
#include "bh_infall.h"
#include "bh_feeding.h"
#include "blackhole_palette.h"
#include "bh_stylized.h"
#include "bh_object_look.h"
#include "bh_ifhere.h"
#include "bh_shuffle.h"
#include "blackhole_delay.h"
#include "blackhole_meter.h"
#include "blackhole_shear.h"
#include "blackhole_streaks.h"
#include "bh_taa.h"
#include "bh_sky_bake.h"
#include "blackhole_disk.h"
#include "blackhole_galaxy.h"
#if defined(BH_EMBED_ZOOM) && !defined(NCZ_SDL)
#include "bh_zoom_shader.h"
#endif
#include "bh_flight_film.h"
#include "bh_cinematic_post.h"
#include "ncz_harness_cfg.h"
/* Quality class and frame budget (defined with bh_taa_enabled). */
#include "bh_tde_quality.h"
#include "bh_layers.h"
static int bh_lite(void);
static int bh_degraded(void);
static void bh_budget_frame(double dt_ms);
/* The performance test's pinned rows (ports/ios): nothing adapts to the
 * frame time, so two builds do the same work. */
#if defined(BH_PERF) && defined(BH_TOUCH_VIEW)
int bh_mobile_pinned(void);
static int bh_pinned(void){return bh_mobile_pinned()||getenv("NCZ_BH_PINNED")!=NULL;}
#else
static int bh_pinned(void){return getenv("NCZ_BH_PINNED")!=NULL;}
#endif
#define BH_PINNED_STEPS 260
static struct{int ray_w,ray_h,cell_w,cell_h,steps,taa,post,bands;float clamp;}g_bh_facts;
static int g_bh_rewind;
void ncz_bh_rewind(void){g_bh_rewind=1;}
/* What the last frame was really drawn with. */
void ncz_bh_facts(int out[9],float*clamp){
 int v[9]={g_bh_facts.ray_w,g_bh_facts.ray_h,g_bh_facts.cell_w,g_bh_facts.cell_h,g_bh_facts.steps,bh_lite(),g_bh_facts.taa,g_bh_facts.post,g_bh_facts.bands};
 memcpy(out,v,sizeof v);*clamp=g_bh_facts.clamp;
}
static void bh_scene_watch(double dt_ms);
static const char*bh_pick_random_scene(uint32_t seed,char*out,size_t n);
static int bh_pool_blocked(const char*renderer,const char*name);
/* The vertex shader of the ray marcher; part of the name of its cached program. */
#define BH_QUAD_VS "#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}\n"
static float g_bh_star_T=22000.f,g_bh_star_sz=1.f;
static const char *g_bh_star_name="blue giant";
static int g_bh_star_none=0;           /* the catalog record says this system has no companion star */
static float g_bh_obj_jet=1.f;          /* 0 when the catalog object has no jet */
static int bh_record_jet(void),bh_record_dormant(void),bh_jet_class_now(void);
static int g_bh_scene_random;            /* scene=random: rotate, and drop scenes this GPU cannot hold */
static double g_bh_scene_rotate_s;       /* seconds per scene when random; 0 = never */
static char g_bh_scene_name[32];
static float g_bh_step_clamp;
static int g_bh_budget_trips;
/* ---- victim of the tidal disruption ---------------------------------------
 * Chosen once per seed (NCZ_BLACKHOLE_VICTIM=auto|random|<name> overrides). auto
 * draws an ordinary star, the event the captions describe: the first
 * BH_VICTIM_STARS rows. A white dwarf is left out because holes this heavy
 * swallow one whole. random draws from every row, planets included. Both draw
 * from the seed, so a seed reproduces its victim. Sizes
 * are display scales: the order and rough ratios of the real radii, compressed
 * logarithmically so a white dwarf and a red giant both stay readable. The
 * planets are drawn far larger than life against the stars, so their breakup
 * can be watched. */
typedef struct{const char*name;const char*klass;float kind,kelvin,size;int fragments;}BhVictim;
#define BH_VICTIM_STARS 4
static const BhVictim bh_victims[]={
 {"sun","G star, 1 R_sun, 5800 K",0,5800,1.00f,0},
 {"red-dwarf","M star, 0.3 R_sun, 3200 K",0,3200,0.62f,0},
 {"blue-giant","O/B star, 5-8 R_sun, 26000 K",0,26000,1.55f,0},
 {"red-giant","red giant, 10-40 R_sun, 3500 K",0,3500,2.10f,0},
 {"white-dwarf","white dwarf, 0.01 R_sun, 12000 K",0,12000,0.34f,0},
 {"gas-giant","gas giant, 11 R_earth",2,0,1.90f,3},
 {"ice-giant","ice giant, 3.9 R_earth",3,0,1.60f,4},
 {"rocky","rocky planet, 0.4-1.6 R_earth",1,0,1.15f,14},
 {"ocean","ocean world, 1 R_earth",1,0,1.20f,14},
 {"lava","lava world, 1.2 R_earth",1,0,1.20f,14},
 {"comet","comet or icy moon, 0.05-0.5 R_earth",4,0,0.60f,5},
 {"system","G star with planets",0,5800,1.00f,14},
};
static const BhVictim*bh_victim_for(unsigned seed,int*id){
 const int n=(int)(sizeof bh_victims/sizeof bh_victims[0]);
 const char*e=getenv("NCZ_BLACKHOLE_VICTIM");
 int pick=-1;
 if(e&&*e&&strcasecmp(e,"auto")&&strcasecmp(e,"random"))
  for(int i=0;i<n;i++)if(!strcasecmp(e,bh_victims[i].name))pick=i;
 if(pick<0){unsigned h=seed+0x9e3779b9u;h^=h>>16;h*=0x85ebca6bu;h^=h>>13;h*=0xc2b2ae35u;h^=h>>16;pick=(int)(h%(unsigned)(e&&!strcasecmp(e,"random")?n:BH_VICTIM_STARS));}
 *id=pick+1;
 return &bh_victims[pick];
}
/* The lite class: pixel budget of its fixed render size, and its ray-step cap. */
/* Set when the look randomizer chose the jet strength: nobody asked for that jet by hand. */
static int g_bh_jet_rolled;
/* What the randomizer chose for this launch, kept for the seed log. */
static char g_bh_roll_note[420]="mode=off";
#define BH_LITE_PIXELS 480000
#define BH_LITE_STEPS 120
/* No live frame runs fewer ray steps than this. Below it rays stop before they reach the sky or the hole
 * and whole regions of the frame stay black (measured: 38% of the tidal frame at 64 steps, 5% at 80,
 * 1% at 96, 0.4% at 120). The frame budget may lower quality only down to this floor. */
#define BH_STEP_FLOOR 120
#include "ncz_render.h"
#include "gles3_harness_hooks.h"
#include "gles3_harness.h"
#include "ncz_hack_shim.h"
#include "ncz_feed_render.h"
#include "ncz_time_offset.h"
#include "bh_pacer_state.h"
#include "ncz_audio_layer.h"
#ifdef BH_SCORE_MAC
#include "bh_score_mac.h"
#endif
#include "ncz_audio_map.h"
#include "ncz_audio_uniforms.h"

/* Keep the default and unknown values on the legacy full-Doppler path. */
static float bh_doppler_mode(const char *mode){
 if(!strcmp(mode,"off"))return 0.f;
 if(!strcmp(mode,"cinematic"))return 2.f;
 return 1.f;
}
/* gcc 14+ makes implicit declarations an error under -std=c11 even though
 * both headers above declare this; explicit forward decl avoids the
 * regression if the header order ever changes. */
#ifdef NCZ_GLES3_BUILD
extern void ncz_harness_die(int code);
#endif
/* The opt-in cinematic post chain (see bh_cinematic_post.h). One composite
 * program, one 13-tap downsample and one tent upsample program, a half-float
 * scene target, the 6 bloom levels and the exposure-histogram readback ring.
 * Nothing here is allocated until a post option is set. */
typedef struct {
 int ready,refused,w,h,bloom_on,luma_valid,pbo_i;
 GLuint program,down,up,luma_program;
 GLuint hdr_tex,hdr_fbo;
 GLuint level_tex[BH_POST_LEVELS],level_fbo[BH_POST_LEVELS];
 int level_w[BH_POST_LEVELS],level_h[BH_POST_LEVELS];
 GLuint luma_tex,luma_fbo,pbo[2];
 float exposure; double exposure_at; unsigned long frames;
} BhPost;

static int g_bh_compare; /* two views: the collapse beside the burst */
typedef struct {
 GLuint program,vbo;
 char *spec_src;
 GLuint spec_program;
 int spec_state;
 int spec_settled;        /* the cover splash is done for this process */
 int spec_rec_checked;    /* the per-scene bake record was looked up */
 int spec_known;          /* a record says this scene baked and passed before */
 double spec_known_gen;   /* generic frame time from that record, ms */
 double spec_cover_t0;    /* when the cover splash first showed */
 double spec_t0;
 int spec_frames;
 int spec_baked, spec_kept;
 GLuint spec_generic;      /* fallback kept through the trial: generic first, previous variant on recompiles */
 double spec_ring[BHSP_TRIAL_N]; /* recent steady-state frame costs, ms per million pixels (never TRIAL frames) */
 int spec_ring_n;          /* samples in the ring (<= 30) */
 double spec_last;         /* last tick time for the frame interval */
 double spec_base_ms;      /* frozen baseline median at the (re)swap, ms per million pixels */
 double spec_trial[BHSP_TRIAL_N]; /* variant frame costs, the same unit */
 double spec_mpix;         /* size of the last frame, millions of pixels */
 int spec_trials;          /* first trials that found no gain */
 int spec_trial_n;         /* variant frames measured */
 int spec_trial_warm;      /* first frames of a trial, not measured (lazy GPU compile) */
 int warmed;               /* the pipelines for a scaled target and the window are built */
 int clock_restart;        /* start the scene clock with the next frame */
#ifdef BH_TOUCH_VIEW
 double held_time;
 int clock_drawn;
#endif
 int spec_first;           /* 1 until the first verdict passes */
 BhspTable spec_snap;       /* baked-value snapshot of the live variant */
 BhspTable spec_kick_tab;   /* the table the variant in flight was baked from */
 BhspLearner spec_learn;    /* drift learner over spec_snap (adopted dyn owned) */
 int spec_learn_live;       /* 1 once spec_learn is initialised for this run */
 int spec_learn_stop;       /* 1: stop learning (recompile rejected, limits spent) */
 int spec_ready_frames;     /* READY frames since last monitor pass */
 BhspTable spec_pre;       /* pre-bake observation: capture table at the first observed frame */
 BhspLearner spec_pre_learn;
 int spec_pre_live;
 char**spec_pre_dyn;       /* merged dynamic set the first bake used (owned, lives with the run) */
 int spec_pre_n;
 /* mass_illustrative: nobody published this mass and the user did not set it.
  * It draws the picture; nothing shown comes from it. */
 double mass; float lens_gain; int mass_illustrative;
 BhGalaxyHost host; int host_logged;
 BhGalaxyGeometry galaxy_geometry;
 GLuint galaxy_tx,galaxy_near_tx,galaxy_stars_tx; GLint galaxy_tex,galaxy_near_tex,galaxy_stars_tex,galaxy_kind,galaxy_nucleus; GLint gal_eye,gal_off; long galaxy_cycle;
 GLuint sky_tx; GLint sky_tex,sky_ready,lens_boost,ejecta,ejecta_rate,ejecta_burst,wind; int sky_attempted;
 BhTaa taa;
 double meter_time; float meter_gain; int meter_started; GLuint meter_fbo,meter_rb;
 GLuint delay_tx; GLint delay_loc,delay_on,shear,shear_phase,radio;
 GLuint thermal_tx; GLint thermal_loc,hardening,thermal_exposure,ember_exposure,frost_exposure; float observer_inc;
 /* Runtime palette gates: the shader treats ember/frost and the new-palette
  * rows (u_palette_data) as uniforms, so one program serves every palette. */
 GLint pal_ember,pal_frost,ember_transport,frost_transport,palette_data;
 int palette_bound_a,palette_bound_b;
 float thermal[BH_THERMAL_SIZE][3];
 float thermal_ref,thermal_gain;
 GLuint observer_vao,observer_fbo,observer_tx;GLint observer_probe;double observer_at;float hole_at[4];GLuint hole_pbo[3];unsigned hole_frame;float observer_R,observer_lens;
 GLuint trajectory_tx[3]; GLint trajectory_loc[3];
 struct {
  /* Thread contract: the worker writes only data and bake_seconds and
   * publishes them through the release store on done; the main thread
   * reads them after the acquire load (or the join). Every other field
   * is main-thread-only. running is atomic so the frame and shutdown
   * paths observe a consistent flag across the create/join boundary. */
  int enabled, active, failures, capture;
  atomic_int done, cancel, running;
#ifdef NCZ_SDL
  SDL_Thread *worker;
#else
  pthread_t worker;
#endif
  GLuint texture;
  GLint sampler, geometry, inclination, edge, grid, direction;
  double next_bake, capture_time;
  int capture_probed;
  double radius, theta, pending_radius, pending_theta, spin, bake_seconds, step_scale;
  float width, height;
  float *data;
  /* --kerr=auto in a live run (bh_kerr_auto.h). */
  int autom;
  double locked; /* radians: a configured fixed inclination; negative: the view's own */
  GLint blend;
  BhKerrAuto gate;
  GLuint pbo[2];
  unsigned samples;
  double sample_at;
  float seen[3];
  float turn[16]; /* the last touch view (BH_TOUCH_FLOATS) */
 } kerr;
 GLint close_distance,stars,temperature_profile,disk_detail,framing;
 GLint time,resolution,seed,radius,temperature,density,rotation,inclination,orbit_rate,jet,star_density,camera_mode,palette,approach,periapsis,nebula,nebula_axis;
 GLint pal_a,pal_b,pal_mix,spin,isco,exposure,beaming,doppler,doppler_shift,jet_axis,jet_opening,jet_asymmetry,bloom,fringe,lensing,nebula_amt,hot_sector,fade,disk_out,jet_len,jet_end,torus,torus_r,comp,flow,flow_extent,disk_emission,turbulence,corona,corona_extent,corona_temp,flyby,fly_t,fly_var,dmin,dmax,incl,sweep_range,sweep_phase;
 GLint palette_phase,palette_rate,palette_contrast,nebula_scheme,tonemap,structure,disk_swirl,xrb;
 /* Cinematic disk (FB1640): five option uniforms and the lazily baked
  * Planck x CIE table the blackbody option samples. */
 GLint disk_blackbody,disk_core,pr_glow,noise_dual,thickness_floor,bb_lut,sky_tint;
 GLuint bb_lut_tx;
 int bb_lut_ready;
 // Handoff viewing geometry: observer inclination and sky position angle are
 // applied in the shader so the disk and its lensed images turn together;
 // spin_axis is the disk-orientation quaternion (xyz axis, w angle).
 GLint view_geom,spin_axis;
 // Per-launch path-shape parameters (replaces the hardcoded curve
 // coefficients that were previously literals in disk_color's camera block).
 GLint path_d_base,path_d_swing,path_d_harm_amp,path_d_harm_freq;
 GLint path_o_rate,path_o_harm_amp,path_o_harm_freq,path_o_count,path_sign;
 GLint path_e_swing,path_e_freq,path_phase_jitter;
 // Disk-axis tilt: per-launch spin axis + slow precession. Two vec4
 // uniforms let the shader rotate into disk-local space once per frame
 // and reconstruct the disk normal including slow precession.
 GLint disk_axis,disk_precess;
 // Camera trajectory family selector: 0 = zoom-whirl (bound), 1 =
 // hyperbolic flyby (unbound). Drawn per-launch from the seeded RNG.
 GLint camera_family;
 // Real trajectory family parameters. orbit_q is the zoom-whirl
 // ratio (angular/rev radial); orbit_e is eccentricity (zoom-whirl
 // draws [0.15,0.7], flyby draws [1.05,3.0]); orbit_omega is the
 // argument of periapse in radians.
 GLint orbit_q,orbit_e,orbit_omega;
 // GPU-quality uniform: bounds the Schwarzschild integration loop. Adaptive per tier
 // so the floor tier can hold 30fps on Intel iGPU.
 GLint max_steps,lite_u,victim_u,victim2_u;
 /* scene uniforms (blackhole_scenes.h) */
 GLint sc_holes,sc_tide,sc_disk,sc_exposure,sc_mini,sc_scn,sc_gw,sc_gw2,sc_fx,sc_tde,sc_tde2,sc_tde3,sc_tidal,sc_gal,sc_gal2,sc_zoom,sc_fold,sc_star;
 GLint quasar_glare;
 GLint feed,victims,closing;
 float closing_el; /* height the zoom ends at, radians; 0 = the shader's own */
 int feeding;            /* stars of the feeding quasar among the cloud rows */
 BhSceneFrame sf;
 float frame_jet_duty;
 int frame_jet;
 BhDirector dir;int dir_ready;float frame[2];
 /* The opening camera (bh_framing.h): the close framing the director's first
  * shot starts at, so frame 1 shows a shadow at least a quarter of the frame
  * height instead of a speck from a far-out zoom. 0 = not resolved yet. */
 double open_rs;
 /* Mass drawn from the launch seed alone; frames the opening shot (Bh.open_dmin). */
 double open_mass;
 /* The legacy pass's own eye distance and lens for this frame, published
  * per frame for the harness's opening-camera readout (bh_shadow_reading).
  * The legacy/shader-side camera has no CPU-resolved eye, so scene_rs stays
  * negative (unresolved) there and the readout reports no single eye. */
 float scene_rs, scene_lens;
 GLint touch;                 /* the viewer's turn (bh_touch.h) */
 GLuint film_program,film_fbo,film_tex;int film_w,film_h,film_ready;
 BhFlight flight; int flight_ready;
 GLint flight_view,flight_beta,flight_velocity,flight_dust,flight_film;
 BhProbe probe;int probe_ready;long probe_enc_seen;
 GLint jitter,dither,camo,drift,jet_duty,photon_ring,bright_stars,images,enh;
 GLint noise_tex_loc,noise_size_loc,noise_on_loc;GLuint noise_tx;int noise_ready;
 GLint frag_maps_loc;GLuint frag_maps_tx;
 GLint body_vol_loc;GLuint body_vol_tx;
 GLint bb_noise_loc;GLuint bb_noise_tx; /* lattice noise of the birth scenes */
 GLint jet_beaming,jet_precess,jet_width,jet_color,jet_sweep_rate,jet_sweep_amp;
 uint32_t launch_seed;
 /* ENTROPY (2026-10-29): index of the --duration cycle the geometry was
  * last drawn for, plus the seed that draw used, so a new cycle re-draws the
  * viewing geometry while a palette change does not. -1 = not drawn yet. */
 long cycle_k;
 long palette_cycle;
 int palette_now, palette_prev;
 float last_fade;
 double started;
 /* frame pacing + adaptive quality (see bh_pace) */
 double prev_t,last_change,refr;
 float level,levelmax;
 unsigned long nfr;
 /* Budget-specific failure history (see bh_pacer_state.h). The miss/near
  * rings and the cached fail_level are cleared on a budget transition so
  * the new mode does not inherit the previous mode's misses. The ray-step
  * level itself lives outside this seam (it's the controller's "keep" set). */
 BhPacerState pace;
 float dtring[300];int dtn;float wdt[120];unsigned long hit[16];int nhit;
 // 0:seed 1:radius 2:temp 3:density 4:rotation 5:inclination 6:orbit_rate
 // 7:jet 8:star_density 9:camera_mode 10:palette 11:approach 12:periapsis
 // 13..16:nebula vec4 (hue,scale,coverage,yaw) 17..18:nebula_axis vec2 (tilt,offset)
 // 19:palette_phase 20:palette_rate 21:palette_contrast 22:nebula_scheme
 // 23:path_d_base 24:path_d_swing 25:path_d_harm_amp 26:path_d_harm_freq
 // 27:path_o_rate 28:path_o_harm_amp 29:path_o_harm_freq 30:path_o_count 31:path_sign
 // 32:path_e_swing 33:path_e_freq 34:path_phase_jitter
 // 35:disk_axis.xyz + wobble (xyz=spin axis unit vec, w=half-angle tilt)
 // 36..42:disk_precess.xyz + rate (xyz=precession axis, w=rate rad/s)
 // 43:camera_family (0 zoom-whirl, 1 hyperbolic flyby)
 // 44:orbit_q (zoom-whirl ratio; ~1 for flyby family)
 // 45:orbit_e (eccentricity; 0.15..0.7 zoom-whirl, 1.05..3.0 flyby)
 // 46:orbit_omega (periapse direction, radians)
 float v[47];
 // Resolved viewing geometry (option overrides of the per-launch draws):
 // 0 = automatic (follow the camera / the drawn spin axis). Kept apart from
 // v[] because the auto values depend on which camera path draws the frame.
 float di, dpang, dtilt, si, spang;
 // True when disk_axis was overridden: the per-frame fallbacks that assumed
 // a +Z disk (flyby paths, degenerate axes) must then leave it alone.
 int axis_override;
 // The camera the shader was last given, for the automatic geometry above:
 // resolved flyby type / phase / variation and orbit inclination, or a
 // negative geom_fly for the analytic path.
 float geom_fly,geom_flyt,geom_flyv,geom_incl;
 // The director camera position for this frame (u_camo.xyz) and its w flag
 // (1 = director, 0 = not). bh_view_geom needs the eye, not the uniform
 // location, so it is kept here.
 float geom_cam[4];
 // The eye distance the shader was given this frame, in R_s (0 = unresolved):
 // what the telemetry overlay's clock corner reports as the camera distance.
 float cam_rs;
 BhiPopulation infall;
 BhiClusterStar *cluster;
 BhiBody line_clouds[BHI_LINE_MAX];
 int profile,nucleus,cluster_count,cloud_count;
 float nucleus_dust[4],dust_seed[2],cloud_light;
 double nucleus_clock;
 GLuint infall_program,infall_camera,infall_bodies,infall_fbo;
 double infall_clock;
 float infall_companion;
 int infall_companion_parts;
 int infall_stream;            /* gas parts of the companion's stream */
 double tidal_strength;
 int debris_limit, debris_sprites, infall_frame_ready;
 GLuint beam_program,beam_tex[2],beam_fbo[2];
 int beam_w,beam_h,beam_observed;
 GLenum beam_format;
 double beam_fwhm,beam_uas,beam_probe_at;
 BhPost post;
 BhVoxelScene voxel;
 BhVoxelScene voxel_near; /* the second view of "Birth and Burst" */
 int voxel_active, voxel_lensed;
 int cells_eye; /* the cells are flying the ray camera: BhVoxelLook.eye_mode */
 /* Neither the cells nor the ray marcher can draw yet: a star field is held
  * until the builder has written wait_path. */
 int preparing;
 char *wait_src;char wait_path[1100];double wait_checked;
 GLint voxel_density, voxel_origin, voxel_min, voxel_max, voxel_present;
 /* autotour (bh_autotour.h): the views, this frame's camera, and whether it has one */
 BhTour tour;
 BhTourCamera tour_cam;
 int tour_on,tour_objects;
 double tour_clock;
} State;
#ifdef BH_APP_VIEW
static State *g_app_s;            /* the state being drawn, for the window's controls */
static char g_app_ray_path[1100]; /* where this scene's ray program belongs */
#endif
#ifdef NCZ_SDL
static double now(void){return ncz_now();}
#else
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#endif
static float rnd(uint32_t*s,float a,float b){*s^=*s<<13;*s^=*s>>17;*s^=*s<<5;return a+(b-a)*(float)(*s&0xffffffu)/16777215.f;}
/* Per-launch orbital-direction draws (unit-testable: pure in the stream).
 * spin_sign is 0 for auto, +1 for prograde, -1 for retrograde.
 *
 * auto (the default, before the option) keeps the original seeded draws
 * exactly: u_rotation = sign * rate and u_path_sign = the raw coin,
 * independent of the disk sign. The auto branch is byte-for-byte that code.
 *
 * prograde/retrograde pin both signs to the option value, so the disk
 * motion (u_rotation drives the Keplerian shear, the Doppler asymmetry and
 * the companion's orbit), the camera path (u_path_sign) and the roll all
 * agree, as the task requires. The pinned branch makes the identical
 * rnd() calls the auto branch does, so a fixed seed always consumes the
 * same stream whatever the option, and the seeded distribution of the
 * option's effect is unchanged. */
static float bh_draw_rotation(uint32_t*z,float spin_sign){
 float sign=(rnd(z,0,1)<.5f)?-1.f:1.f;
 float rate=rnd(z,.65,1.35);
 return (spin_sign?spin_sign:sign)*rate;}
static float bh_draw_path_sign(uint32_t*z,float spin_sign){
 float drawn=(rnd(z,0,1)<.5f)?-1.f:1.f;
 return spin_sign?spin_sign:drawn;}

/* ---- options -----------------------------------------------------------
 * One table (blackhole_opts.h), three channels: environment
 * NCZ_BLACKHOLE_<OPTION>, --option=value and $XDG_CONFIG_HOME/ncz-screensavers/
 * blackhole.conf ([blackhole]); precedence CLI > env > file > defaults. */
typedef struct {
 int pal_seq[BH_PALETTE_COUNT+1],npal,seasonal;
 int flightcam,flight_shot,flight_plan;
 int flyby;                    /* 0 auto, 1..8 types, 9 random */
 double interval,ptrans,speed,dmin,dmax,duration;
 /* Bit 0: dmin comes from the mass distance law, bit 1: dmax does (neither was set by an option or preset). */
 int dist_mass;
 /* The distances the director's opening shot is framed with. Equal to dmin and
  * dmax unless the mass law supplied them: then they follow the mass drawn from
  * the launch seed alone (no catalog object), so a very massive named object
  * does not open with the shadow overfilling the frame. */
 double open_dmin,open_dmax;
 unsigned effects;
 int folded_disk;
 float incl,spin,exposure,beaming,doppler,doppler_shift,jet_axis,jet_opening,jet_asymmetry,bloom,fringe,nebula,hot,lensing,disk_out,jet_len,torus,comp,flow,flow_extent,disk_emission,turbulence,corona,corona_extent,corona_temp;
 int adaptive,enh;
 uint32_t seed;
 BhSceneCfg sc;
 float tonemap,structure,disk_swirl,jet_duty,photon_ring,bright_stars,images;int drift;
 float disk_blackbody,disk_core,pr_glow,noise_dual,thickness_floor;
 float sweep_range,sweep_phase;                        /* flyby=sweep */
 float disk_incl,disk_pa,disk_tilt,spin_incl,spin_pa;   /* -1 = auto (per-launch) */
 float spin_sign;        /* 0 = auto (per-launch draw), +1 prograde, -1 retrograde */
 const bh_object *object;
 const char *caption_mode;
 int telemetry;          /* four-corner telemetry overlay (final pass) */
 int telemetry_contrast;int scale_reference; /* per-corner automatic text colour (default on) */
 int promo;              /* bottom-centre project URL line (default on) */
 int facts;              /* rotating fact line under the promo (default on) */
 float jet_beaming,jet_precess,jet_width;int jet_color;
 float quasar_glare;
 /* Cinematic post (FB1639). All default off; post is the single gate that
  * decides whether the HDR/bloom/composite chain runs at all. */
 int hdr_mode,bloom_mode,ae_mode,tm_mode,post;
 float grade;
} BhOpts;
/* The harness parses the merged (generic + Black Hole) option set before any
 * Wayland or EGL work and owns it; this hack only reads the resolved values. */
const ncz_opt_def *ncz_hack_options(size_t *n,const char **prefix,const char **group){
 *n=BH_NOPTS;*prefix="NCZ_BLACKHOLE_";*group="blackhole";return BH_OPTS;
}
/* Black Hole draws at the surface resolution: the harness starts it at native
 * resolution even on a weak GPU class and leaves the platform render-height
 * cap (render-defaults.tsv) as the only ceiling. */
int ncz_hack_native_scale(void){return 1;}
/* Shared audio/beat layer opt-in (docs/AUDIO-REACTIVITY.md): this hack has no
 * beat engine of its own, so the layer runs the one bus the process gets.
 * meson.build adds ncz_audio_capture_c_args to this executable's c_args. */
int ncz_hack_audio_optin(void){return 1;}
static const ncz_opts *g_op;static int g_o_ready;static BhOpts g_b;
static int g_wormhole_fallback; /* the wormhole cannot be drawn yet: start over as a single black hole */
#define g_o (*g_op)

static BhHeatControl g_heat;
static BhGovernor g_heat_effects;
static int g_heat_enabled = -1;
static BhEngine g_engine;
static int g_engine_ready;

/* The engine state outlives the process in the environment (a scene change
 * re-executes) and in the session file the lock feed names. */
/* Scenes with no ray-marched view. */
static int bh_cells_only(int scene){return bh_scene_engines(scene)==BH_ENGINE_CELLS;}
/* Travels to the replacement process in place of the previous scene's name
 * when the cells failed in mid-run: that process leaves cell-only scenes out. */
#define BH_CELLS_LOST "cells-lost"
static int bh_cells_lost(void){
 const char*last=getenv("NCZ_BLACKHOLE_SCENE_LAST");
 return last&&!strcmp(last,BH_CELLS_LOST);
}
static const char *bh_engine_file(void){
 const char *path=getenv("NCZ_BH_VOXEL_SESSION");
 return path&&*path?path:NULL;
}
static void bh_engine_export(double tn){
 /* One engine only: keep the record the other scenes left. */
 if(bh_cells_only(g_b.sc.scene)||g_b.sc.scene==BH_SC_WORMHOLE)return;
 char line[64],at[32];
 static int fast=-1;
 if(!g_engine.voxel&&g_engine.ray&&bh_engine_fast(&g_engine)!=fast){
  fast=!!bh_engine_fast(&g_engine);
  fprintf(stderr,"[engine] blackhole fast=%d gpu_capable=%d frame_ms=%.1f limit_ms=%.0f setting=%s\n",
   fast,g_engine.capable,g_engine.smooth_ms,BHE_FAST_MS,bh_engine_mode_name(g_engine.mode));
 }
 bh_engine_save(&g_engine,tn,line,sizeof line);
 snprintf(at,sizeof at,"%lld",(long long)time(NULL));
 setenv("NCZ_BH_ENGINE",line,1);setenv("NCZ_BH_ENGINE_AT",at,1);
 const char *path=bh_engine_file();
 if(!path)return;
 FILE *file=fopen(path,"w");
 if(file){fprintf(file,"%s\n",line);fclose(file);}
 else fprintf(stderr,"blackhole: cannot record the engine state for this session\n");
}
static void bh_engine_report(double tn,const char *scene){
 fprintf(stderr,"[engine] blackhole engine=%s reason=%s setting=%s scene=%s frame_ms=%.1f thermal=%s strikes=%d dwell_s=%.0f\n",
  g_engine.voxel?"voxel":"raymarch",bh_engine_why(g_engine.why),
  bh_engine_mode_name(g_engine.mode),scene,
  g_engine.smooth_ms,bh_heat_name(g_heat.level),g_engine.strikes,bh_engine_dwell(&g_engine));
 bh_engine_export(tn);
}

static void bh_thermal_poll(void){
 const ncz_opts *opts=ncz_harness_opts();
 if(!opts)return;
 if(g_heat_enabled<0){
  g_heat_enabled=ncz_opts_get_bool(opts,"thermal-control") &&
   !ncz_opts_get(opts,"capture")[0] && strcmp(ncz_opts_get(opts,"screen-role"),"data");
  if(!g_heat_enabled)return;
  bh_heat_set_gl_vendor((const char*)glGetString(GL_VENDOR));
  bhg_init(&g_heat_effects,0,now());
 }
 if(!g_heat_enabled)return;
 double t=now();
 if(!g_heat.initialized || t-g_heat.last_sample>=1.){
  static double last_hold_report;
  BhHeatReading r=bh_heat_read();
  BhHeat old=g_heat.level, observed=g_heat.observed;
  int first=!g_heat.initialized, was_voxel=g_heat.voxel;
  /* Known models affect auto startup in bh_engine_setup. The harness may
   * poll before the render setting has even been resolved. */
  bh_heat_update(&g_heat,r,t,ncz_opts_get_bool(opts,"thermal-voxel"),0);
  int holding=r.level==BHT_UNKNOWN && g_heat.level>=BHT_WARM;
  if(first || g_heat.level!=old || g_heat.observed!=observed || g_heat.voxel!=was_voxel ||
     (holding && t-last_hold_report>=60.)){
   fprintf(stderr,"[thermal] blackhole state=%s observed=%s sensor=%s mc=%d scale=%.2f fps_cap=%d voxel=%d%s\n",
     bh_heat_name(g_heat.level),bh_heat_name(g_heat.observed),r.sensor[0]?r.sensor:"unavailable",
     r.millicelsius,bh_heat_scale(g_heat.level),bh_heat_fps(g_heat.level),g_heat.voxel,
     holding?" (holding thermal limits until sensor readings return)":"");
   if(holding)last_hold_report=t;
  }
  if(g_engine_ready && g_heat.voxel && bh_engine_frame(&g_engine,t,0.,0,1))
   bh_engine_report(t,g_bh_scene_name);
 }
 g_heat_effects.level=g_heat.level>=BHT_HOT?BHG_EFFECTS:g_heat.level==BHT_WARM?BHG_JET:0;
 bhg_frame(&g_heat_effects,t,0.,bh_heat_scale(g_heat.level));
}

/* The cell renderer's budget, picture size and frame rate (bh_voxel_pace.h). */
static struct {
 BvPace p;
 int ready;
 double last;
 GLuint query[4];
 unsigned begun,read;   /* queries started and collected */
 int open;
 double gpu_ms;         /* the newest result, <0 when none came in */
 double sure_ms;        /* the newest the driver stands by */
} g_cells={.gpu_ms=-1.};
static int g_cells_failed;
static int bh_data_role(void);
/* The cells pick their own picture size, and the data screen is text on a flat
 * panel, so for both the harness keeps the output's size. */
static int bh_cells_size_themselves(void){return g_cells.ready&&g_engine.voxel&&!g_cells_failed;}
int ncz_hack_sizes_itself(void){return bh_data_role()||bh_cells_size_themselves();}
static int g_harness_pace;  /* the rate the harness holds this scene at, 0 = none */
static int bh_bench_cap(void);
static unsigned long g_cells_drawn; /* cells in the last frame */
static void bh_cells_start(State*s);

/* A host that can be asked to save power holds 30 frames a second. */
#ifdef BH_HOST_SAVE_POWER
int bh_heat_save_power(void);
#else
static int bh_heat_save_power(void){return 0;}
#endif
void ncz_hack_thermal_limits(double *scale,int *fps){
 bh_thermal_poll();
 if(bh_cells_size_themselves()){
  /* The cells shrink their own picture and leave the text sharp. The wait
   * ends just before the refresh it is meant for: the swap then holds the
   * frame until that refresh, where an exact wait would drift across it. */
  *scale=1.;
  int wanted=bv_pace_wanted(&g_cells.p);
  if(wanted>30&&bh_heat_save_power())wanted=30;
  *fps=bh_bench_cap()>=100?0:(wanted*16+14)/15;
  return;
 }
 *scale=bh_heat_scale(g_heat.level);
 *fps=bh_heat_fps(g_heat.level);
 if((!*fps||*fps>30)&&bh_heat_save_power())*fps=30;
}

/* Measurement aids, for comparing the engines like for like (off unless set):
 * NCZ_BH_FPS_CAP=n holds the frame rate at n by sleeping before a frame, and
 * reports every five seconds how long the frames took, sleep excluded.
 * NCZ_BH_OFFSCREEN=1 draws into a texture of the window's size, so a run with
 * no surface (NCZ_HARNESS_HEADLESS) does the work of a displayed one. */
static void bh_sleep_s(double s);
static int bh_bench_cap(void){
 static int cap=-1;
 if(cap<0){const char *e=getenv("NCZ_BH_FPS_CAP");cap=e?atoi(e):0;if(cap<0||cap>240)cap=0;}
 return cap;
}
static void bh_bench_frame(int w,int h){
 static int cap=-1,offscreen,width,height;
 static double longest;static long late;
 static GLuint fbo,color;
 static double last,report,busy;static long frames;
 if(!w||!h){
  if(fbo)glDeleteFramebuffers(1,&fbo);
  if(color)glDeleteTextures(1,&color);
  fbo=color=0;last=report=busy=0.;frames=0;
  return;
 }
 if(cap<0){
  cap=bh_bench_cap();
  offscreen=getenv("NCZ_BH_OFFSCREEN")!=NULL;
 }
 if(cap){
  double t=now();
  if(last>0.){
   busy+=t-last;frames++;
   if(t-last>longest)longest=t-last;
   if(g_cells.ready&&t-last>1.3/bv_pace_fps(&g_cells.p))late++;
   int due=cap; /* under 100 the cells' own rate holds too, as on a display */
   if(cap<100&&g_engine.voxel&&g_cells.ready&&bv_pace_fps(&g_cells.p)<cap)due=bv_pace_fps(&g_cells.p);
   double wait=last+1./due-t;
   bh_sleep_s(wait);
  }
  last=now();
  if(report<=0.)report=last;
  if(last-report>=5.&&frames>0){
   fprintf(stderr,"[bench] blackhole fps=%.1f busy_ms=%.2f engine=%s size=%dx%d thermal=%s\n",
    frames/(last-report),1000.*busy/frames,g_engine.voxel?"voxel":"raymarch",w,h,bh_heat_name(g_heat.level));
   if(g_engine.voxel&&g_cells.ready)
    fprintf(stderr,"[bench] cells target=%d share=%.2f scale=%.2f gpu_ms=%.2f late=%ld/%ld longest_ms=%.1f drawn=%lu\n",
     bv_pace_fps(&g_cells.p),bv_pace_cells(&g_cells.p),bv_pace_scale(&g_cells.p,w,h),g_cells.p.gpu_ms,late,frames,1000.*longest,g_cells_drawn);
   report=last;busy=0.;frames=0;late=0;longest=0.;
  }
 }
 if(offscreen){
  if(!fbo||w!=width||h!=height){
   if(!color)glGenTextures(1,&color);
   glBindTexture(GL_TEXTURE_2D,color);
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
   if(!fbo)glGenFramebuffers(1,&fbo);
   glBindFramebuffer(GL_FRAMEBUFFER,fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
   width=w;height=h;
  }
  glBindFramebuffer(GL_FRAMEBUFFER,fbo);
 }
}

static int bh_gpu_capable(void);
static int bh_ray_hidden(void);
/* Which of the two colliding-wind binaries is shown. */
static int bh_binary_variant(void){return g_b.object&&!strcmp(g_b.object->preset,"colliding-winds-wr-140");}
/* Reads the setting and what the last process of this session left. */
static void bh_engine_setup(void){
 if(g_engine_ready)return;
 g_engine_ready=1;
 const char *path=ncz_opts_get(&g_o,"render");
 BhEngineMode mode=bh_engine_mode(path);
 /* voxel-lensed is a ray-marched experiment in its own scene. A capture
  * shows the ray marcher unless the cells are asked for. */
 if(!strcmp(path,"voxel-lensed")&&g_b.sc.scene==BH_SC_TDE)mode=BHE_RAYMARCH;
 if(bh_cells_only(g_b.sc.scene)){
  if(!strcmp(path,"raymarch"))fprintf(stderr,"[engine] blackhole scene %s has no ray-marched view: drawing cells\n",g_bh_scene_name);
  mode=BHE_VOXEL;
 }
 if(g_b.sc.scene==BH_SC_WORMHOLE)mode=BHE_RAYMARCH; /* traced only */
 int capture=ncz_opts_get(&g_o,"capture")[0]!=0;
 if(capture){
  bh_engine_start(&g_engine,mode==BHE_VOXEL?mode:BHE_RAYMARCH,NULL,0.,BHT_UNKNOWN,0,now());
  g_engine.scene=(int)g_b.sc.scene;
  return;
 }
 /* Decided before any shader is built: the ray marcher takes minutes to
  * compile on some GPUs. */
 mode=bh_engine_mode_for(mode,!strcmp(ncz_opts_get(&g_o,"kerr"),"on"));
 /* Whatever the setting, the scene or ray-traced spin asked for. */
 if(bh_ray_hidden()){
  if(mode==BHE_RAYMARCH||mode==BHE_ALTERNATE)fprintf(stderr,"[engine] blackhole no ray marcher on this graphics chip: drawing cells\n");
  mode=BHE_VOXEL;
 }
 int thermal=ncz_opts_get_bool(&g_o,"thermal-control")&&strcmp(ncz_opts_get(&g_o,"screen-role"),"data");
 int heat_voxel=thermal&&ncz_opts_get_bool(&g_o,"thermal-voxel");
 BhEngine carried,*had=NULL;
 double age=0.;
 char line[64]="";
 const char *text=getenv("NCZ_BH_ENGINE"),*at=getenv("NCZ_BH_ENGINE_AT"),*file=bh_engine_file();
 if(text&&at)age=difftime(time(NULL),(time_t)atoll(at));
 else if(file){
  struct stat st;
  FILE *f=fopen(file,"r");
  text=NULL;
  if(f){
   if(!fgets(line,sizeof line,f))line[0]=0;
   fclose(f);
   text=line;
   if(!stat(file,&st))age=difftime(time(NULL),st.st_mtime);
  }
 }else text=getenv("NCZ_BH_VOXEL_LATCHED")?"":NULL;
 if(text&&bh_engine_load(&carried,text))had=&carried;
 if(had&&had->why==BHE_WHY_HEAT&&!heat_voxel)had=NULL;
 if(age<0.)age=0.;
 if(thermal)bh_heat_set_gl_vendor((const char*)glGetString(GL_VENDOR));
 BhHeat level=thermal?bh_heat_read().level:BHT_UNKNOWN;
 bh_engine_start(&g_engine,mode,had,age,level,heat_voxel&&bh_heat_known_model(),now());
 g_engine.scene=(int)g_b.sc.scene;
 g_engine.capable=bh_gpu_capable();
 if(g_engine.voxel||had)bh_engine_report(now(),g_bh_scene_name);
}
/* The cells could not be built or drawn on this GPU. Only the voxel setting
 * then shows the old cube view; auto and heat stay on the ray marcher, under
 * the thermal limits. */
static int g_cells_failed;
static void bh_cells_failed(void){
 g_cells_failed=1;
 if(g_engine.mode!=BHE_VOXEL||bhb_voxel(g_b.sc.scene))
  fprintf(stderr,"[engine] blackhole cells unavailable: ray marching scene=%s\n",g_bh_scene_name);
}
static int bh_wants_voxel(void){
 bh_engine_setup();
 /* No cells exist for the wormhole and no cubes for the burst scenes. */
 if(g_b.sc.scene==BH_SC_WORMHOLE||(g_cells_failed&&bhb_voxel(g_b.sc.scene)))return 0;
 return g_engine.voxel&&(!g_cells_failed||g_engine.mode==BHE_VOXEL);
}

#ifdef BH_TOUCH_VIEW
/* For the app's status line (ports/ios): which engine draws, and
 * whether the ray marcher was given up for its frame rate. */
int bh_mobile_cells_active(void){return g_engine_ready&&g_engine.voxel&&(!g_cells_failed||g_engine.mode==BHE_VOXEL);}
int bh_mobile_rays_too_slow(void){return bh_mobile_cells_active()&&g_engine.why==BHE_WHY_SLOW;}
#endif

static float bh_heat_keep(int effect){
 return g_heat.initialized?(float)g_heat_effects.keep[effect]:1.f;
}

/* Write one seed-log line to stderr, the system log and the user's seed log file. Captures and headless
 * runs write the file and the system log only when NCZ_BLACKHOLE_SEED_LOG names a file. */
static void bh_seed_note(const char *line){
#ifndef NCZ_SDL
 static int opened;
 char path[1024];
 const char *over=getenv("NCZ_BLACKHOLE_SEED_LOG");
#endif
 fprintf(stderr,"[diag] blackhole %s\n",line);
#ifndef NCZ_SDL
 if((ncz_opts_get(&g_o,"capture")[0]||getenv("NCZ_HARNESS_HEADLESS"))&&!(over&&*over))return;
 if(!opened){openlog("ncz-screensaver-blackhole",LOG_PID,LOG_USER);opened=1;}
 syslog(LOG_INFO,"%s",line);
 if(bh_seed_log_path(path,sizeof path)==0)bh_seed_log_append(path,line,BH_SEED_LOG_MAX);
#endif
}

/* ---- randomize ---------------------------------------------------------
 * Runs before the option set is resolved (the harness calls this weak hook),
 * so the rolled preset and look values flow through the normal precedence
 * chain: an explicit --option / NCZ_BLACKHOLE_* / command line still wins.
 * The engine has no scene/preset transition, so the scene type is re-rolled
 * only at process start (each screensaver start); the look is re-rolled there
 * too. The palette cycle and the per-flyby cycle stay the user's. */
/* Option name, environment variable and roll bit of every value the roll may
 * write. A name the user pinned (the launcher's NCZ_HACK_PINNED list, an
 * explicit --option= on our command line, or - when no launcher is involved -
 * an NCZ_BLACKHOLE_* already in the environment) is left untouched. */
typedef struct{const char *name,*env;unsigned bit;}BhRollField;
static const BhRollField BH_ROLL_FIELDS[]={
 {"exposure","NCZ_BLACKHOLE_EXPOSURE",BH_RF_EXPOSURE},
 {"disk-brightness","NCZ_BLACKHOLE_DISK_BRIGHTNESS",BH_RF_DISK_BRIGHTNESS},
 {"bloom","NCZ_BLACKHOLE_BLOOM",BH_RF_BLOOM},
 {"fringe","NCZ_BLACKHOLE_FRINGE",BH_RF_FRINGE},
 {"beaming","NCZ_BLACKHOLE_BEAMING",BH_RF_BEAMING},
 {"star-density","NCZ_BLACKHOLE_STAR_DENSITY",BH_RF_STAR_DENSITY},
 {"nebula","NCZ_BLACKHOLE_NEBULA",BH_RF_NEBULA},
 {"jet","NCZ_BLACKHOLE_JET",BH_RF_JET},
 {"hot-sector","NCZ_BLACKHOLE_HOT_SECTOR",BH_RF_HOT_SECTOR},
 {"temperature","NCZ_BLACKHOLE_TEMPERATURE",BH_RF_TEMPERATURE},
 {"rotation-speed","NCZ_BLACKHOLE_ROTATION_SPEED",BH_RF_ROTATION_SPEED},
 {"precession","NCZ_BLACKHOLE_PRECESSION",BH_RF_PRECESSION},
 {"disk-outer","NCZ_BLACKHOLE_DISK_OUTER",BH_RF_DISK_OUTER},
 {"jet-length","NCZ_BLACKHOLE_JET_LENGTH",BH_RF_JET_LENGTH},
 {"spin","NCZ_BLACKHOLE_SPIN",BH_RF_SPIN},
 {"ripples","NCZ_BLACKHOLE_RIPPLES",BH_RF_RIPPLES},
 {"speed","NCZ_BLACKHOLE_SPEED",BH_RF_SPEED},
 {"palette-transition","NCZ_BLACKHOLE_PALETTE_TRANSITION",BH_RF_PALETTE_TRANSITION},
 {"jet-beaming","NCZ_BLACKHOLE_JET_BEAMING",BH_RF_JET_BEAMING},
 {"jet-width","NCZ_BLACKHOLE_JET_WIDTH",BH_RF_JET_WIDTH},
 {"palette","NCZ_BLACKHOLE_PALETTE",BH_RF_PALETTE},
 {"preset","NCZ_BLACKHOLE_PRESET",BH_RF_PRESET},
};
#define BH_NROLL (sizeof BH_ROLL_FIELDS/sizeof BH_ROLL_FIELDS[0])
static void csv_add(char *b,size_t sz,const char *n){size_t l=strlen(b);if(l+1>=sz)return;if(l)b[l++]=',';snprintf(b+l,sz-l,"%s",n);}
static void set_num(const char *name, double v){char b[32];snprintf(b,sizeof b,"%.6g",v);setenv(name,b,1);}
/* The data role never rolls the look: it draws a panel, not a scene. Read from the command
 * line and the environment only, because the roll runs before the option set exists. */
static int bh_argv_data_role(int argc,char**argv){
 const char*e=getenv("NCZ_BLACKHOLE_SCREEN_ROLE");
 int data=e&&!strcmp(e,"data");
 for(int i=1;i<argc;i++)if(argv[i]&&!strncmp(argv[i],"--screen-role=",14))data=!strcmp(argv[i]+14,"data");
 return data;
}
void ncz_hack_preinit(int argc, char **argv){
 if(bh_argv_data_role(argc,argv))return;
 const char *env_mode=getenv("NCZ_BLACKHOLE_RANDOMIZE"),*arg_mode=NULL,*arg_seed=NULL;
 const char *env_seed=getenv("NCZ_BLACKHOLE_SEED");
 if(!env_seed||!*env_seed)env_seed=getenv("NCZ_BLACKHOLE_FIXED_SEED");
 for(int i=1;i<argc;i++){if(!argv[i])continue;
  if(!strncmp(argv[i],"--randomize=",12))arg_mode=argv[i]+12;
  else if(!strncmp(argv[i],"--seed=",7))arg_seed=argv[i]+7;
  /* --dump-shaders writes the assembled shader sources to the directory in
   * NCZ_BH_DUMP_SHADERS (off by default; see bh_dump_shader). */
  else if(!strcmp(argv[i],"--dump-shaders")){
   if(!getenv("NCZ_BH_DUMP_SHADERS"))setenv("NCZ_BH_DUMP_SHADERS","shaders-dump",1);
  }
  else if(!strcmp(argv[i],"--dump-schema")||!strcmp(argv[i],"--dump-schema-json")||
          !strcmp(argv[i],"--dump-schema-common")||!strcmp(argv[i],"--help")||
          !strcmp(argv[i],"--list-options")||!strcmp(argv[i],"--list-presets")||
          !strcmp(argv[i],"--version"))return;   /* schema/help stay deterministic */
 }
 const char *mode=arg_mode?arg_mode:(env_mode?env_mode:"");
 if(!*mode||!strcmp(mode,"off"))return;
 int m=!strcmp(mode,"everything")?BH_RAND_EVERYTHING:!strcmp(mode,"look")?BH_RAND_LOOK:-1;
 if(m<0)return;  /* invalid choice: the option parser reports it */
 uint32_t rollout_seed=0;
 const char *seedstr=arg_seed?arg_seed:env_seed;
 if(seedstr&&*seedstr)rollout_seed=(uint32_t)strtoul(seedstr,NULL,0);
#ifdef NCZ_SDL
 if(!rollout_seed)rollout_seed=ncz_seed();
#else
 if(!rollout_seed){int f=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
  if(f>=0){ssize_t n=read(f,&rollout_seed,4);close(f);if(n!=4)rollout_seed=0;}}
 if(!rollout_seed){struct timespec t;clock_gettime(CLOCK_REALTIME,&t);uint64_t m=((uint64_t)t.tv_sec<<30)^(uint64_t)t.tv_nsec^((uint64_t)getpid()<<20)^(uint64_t)(uintptr_t)&t;
  m+=0x9e3779b97f4a7c15ull;m=(m^(m>>30))*0xbf58476d1ce4e5b9ull;m=(m^(m>>27))*0x94d049bb133111ebull;m^=m>>31;rollout_seed=(uint32_t)(m>>32);}
 if(!rollout_seed)rollout_seed=1;
#endif
 const char *cls=ncz_gpu_class(NULL,getenv("NCZ_GPU_CLASS"));
 const char *pool=getenv("NCZ_GPU_POOL");   /* launcher pool-gpu-class: heavy opt-in */
 int heavy=pool&&(!strcmp(pool,"strong")||!strcmp(pool,"all"));
 /* Pinned set, in precedence order: the launcher's list of stored options,
  * then an explicit --option= on our own command line, then (only when no
  * launcher is in charge) an NCZ_BLACKHOLE_* already in the environment. */
 char pinned[512]="";
 const char *launcher_pins=getenv("NCZ_HACK_PINNED");
 int strict=launcher_pins!=NULL;
 if(strict&&*launcher_pins)snprintf(pinned,sizeof pinned,"%s",launcher_pins);
 for(size_t i=0;i<BH_NROLL;i++){
  const BhRollField *f=&BH_ROLL_FIELDS[i];
  if(bh_randomize_pinned(pinned,f->name))continue;
  char flag[80];snprintf(flag,sizeof flag,"--%s=",f->name);
  int cli=0;for(int a=1;a<argc&&!cli;a++)if(argv[a]&&!strncmp(argv[a],flag,strlen(flag)))cli=1;
  if(cli){csv_add(pinned,sizeof pinned,f->name);continue;}
  if(!strict){const char *v=getenv(f->env);
   if((!v||!*v)&&!strcmp(f->name,"palette"))v=getenv("NCZ_BLACKHOLE_COLORS");
   if(v&&*v)csv_add(pinned,sizeof pinned,f->name);}
 }
 /* The catalogue is only read by an everything-mode roll that picks the preset;
  * look mode and a pinned preset never use it, so they open no preset files. */
 BhRandomPreset *cat=NULL;size_t nc=0;
 if(m==BH_RAND_EVERYTHING&&!bh_randomize_pinned(pinned,"preset")){
  nc=bh_randomize_catalogue_all("blackhole",&cat);
  if(nc==BH_RANDOMIZE_CATALOGUE_FAIL){
   fprintf(stderr,"[diag] blackhole randomize mode=%s: out of memory reading the preset catalogue; roll skipped\n",mode);return;
  }
 }
 /* Composition envelope (2026-11-14): scene presets roll only when the user
  * opts in with NCZ_BLACKHOLE_RANDOMIZE_SCENES=1; the default keeps the
  * singularity centred on every start. */
 const char *env_scenes=getenv("NCZ_BLACKHOLE_RANDOMIZE_SCENES");
 int allow_scenes=env_scenes&&*env_scenes&&strcmp(env_scenes,"0")&&strcmp(env_scenes,"false");
 BhRandomRoll roll;
 int roll_rc=bh_randomize_roll_ex(rollout_seed,m,cls,heavy,cat,nc,pinned,allow_scenes,&roll);
 free(cat);
 if(roll_rc!=0){
  fprintf(stderr,"[diag] blackhole randomize mode=%s class=%s: no allowed preset; roll skipped\n",mode,cls);return;
 }
 {char sb[24];snprintf(sb,sizeof sb,"%u",roll.seed);setenv("NCZ_BLACKHOLE_SEED",sb,1);}
 if((roll.rolled&BH_RF_PRESET)&&roll.preset[0])setenv("NCZ_BLACKHOLE_PRESET",roll.preset,1);
 if((roll.rolled&BH_RF_PALETTE)&&roll.palette[0])setenv("NCZ_BLACKHOLE_PALETTE",roll.palette,1);
 #define APPLY(bit,env,field) do{if(roll.rolled&(bit))set_num(env,roll.field);}while(0)
 APPLY(BH_RF_EXPOSURE,"NCZ_BLACKHOLE_EXPOSURE",exposure);
 APPLY(BH_RF_DISK_BRIGHTNESS,"NCZ_BLACKHOLE_DISK_BRIGHTNESS",disk_brightness);
 APPLY(BH_RF_BLOOM,"NCZ_BLACKHOLE_BLOOM",bloom);
 APPLY(BH_RF_FRINGE,"NCZ_BLACKHOLE_FRINGE",fringe);
 APPLY(BH_RF_BEAMING,"NCZ_BLACKHOLE_BEAMING",beaming);
 APPLY(BH_RF_STAR_DENSITY,"NCZ_BLACKHOLE_STAR_DENSITY",star_density);
 APPLY(BH_RF_NEBULA,"NCZ_BLACKHOLE_NEBULA",nebula);
 APPLY(BH_RF_JET,"NCZ_BLACKHOLE_JET",jet);
 if(roll.rolled&BH_RF_JET)g_bh_jet_rolled=1;
 APPLY(BH_RF_HOT_SECTOR,"NCZ_BLACKHOLE_HOT_SECTOR",hot_sector);
 APPLY(BH_RF_TEMPERATURE,"NCZ_BLACKHOLE_TEMPERATURE",temperature);
 APPLY(BH_RF_ROTATION_SPEED,"NCZ_BLACKHOLE_ROTATION_SPEED",rotation_speed);
 APPLY(BH_RF_PRECESSION,"NCZ_BLACKHOLE_PRECESSION",precession);
 APPLY(BH_RF_DISK_OUTER,"NCZ_BLACKHOLE_DISK_OUTER",disk_outer);
 APPLY(BH_RF_JET_LENGTH,"NCZ_BLACKHOLE_JET_LENGTH",jet_length);
 APPLY(BH_RF_SPIN,"NCZ_BLACKHOLE_SPIN",spin);
 APPLY(BH_RF_RIPPLES,"NCZ_BLACKHOLE_RIPPLES",ripples);
 APPLY(BH_RF_SPEED,"NCZ_BLACKHOLE_SPEED",speed);
 APPLY(BH_RF_PALETTE_TRANSITION,"NCZ_BLACKHOLE_PALETTE_TRANSITION",palette_transition);
 APPLY(BH_RF_JET_BEAMING,"NCZ_BLACKHOLE_JET_BEAMING",jet_beaming);
 APPLY(BH_RF_JET_WIDTH,"NCZ_BLACKHOLE_JET_WIDTH",jet_width);
 #undef APPLY
 char rolled[512]="";
 for(size_t i=0;i<BH_NROLL;i++)if(roll.rolled&BH_ROLL_FIELDS[i].bit)csv_add(rolled,sizeof rolled,BH_ROLL_FIELDS[i].name);
 const char *preset_shown=(roll.rolled&BH_RF_PRESET)?roll.preset:(getenv("NCZ_BLACKHOLE_PRESET")?getenv("NCZ_BLACKHOLE_PRESET"):"-");
 const char *palette_shown=(roll.rolled&BH_RF_PALETTE)?roll.palette:(getenv("NCZ_BLACKHOLE_PALETTE")?getenv("NCZ_BLACKHOLE_PALETTE"):"-");
 fprintf(stderr,"[diag] blackhole randomize seed=%u mode=%s class=%s pool=%s preset=%s palette=%s "
  "pinned=%s rolled=%s exposure=%.3f disk_brightness=%.3f bloom=%.3f fringe=%.3f beaming=%.3f star_density=%.3f nebula=%.3f "
  "jet=%.3f hot_sector=%.3f temperature=%.3f rotation_speed=%.3f precession=%.3f disk_outer=%.2f "
  "jet_length=%.2f spin=%.3f ripples=%.3f speed=%.3f palette_transition=%.2f\n",
  roll.seed,roll.mode_name,cls,heavy?"heavy":"class",preset_shown,palette_shown,
  pinned[0]?pinned:"-",rolled[0]?rolled:"-",
  roll.exposure,roll.disk_brightness,roll.bloom,roll.fringe,roll.beaming,roll.star_density,roll.nebula,
  roll.jet,roll.hot_sector,roll.temperature,roll.rotation_speed,roll.precession,roll.disk_outer,
  roll.jet_length,roll.spin,roll.ripples,roll.speed,roll.palette_transition);
 fflush(stderr);
 snprintf(g_bh_roll_note,sizeof g_bh_roll_note,"mode=%s gpu_class=%s preset=%s palette=%s exposure=%.3f bloom=%.3f "
  "disk_brightness=%.3f beaming=%.3f jet_rolled=%.3f jet_length=%.2f star_density=%.3f temperature=%.3f nebula=%.3f",
  roll.mode_name,cls,preset_shown,palette_shown,roll.exposure,roll.bloom,roll.disk_brightness,roll.beaming,
  roll.jet,roll.jet_length,roll.star_density,roll.temperature,roll.nebula);
}

enum { BH_PALETTE_THERMAL = 2, BH_PALETTE_EMBER = 10, BH_PALETTE_FROST = 11 };
static const char *const bh_palette_names[] = {
 "stylized", "kipthorne", "thermal", "singularity", "slingshot", "whitehole",
 "eht", "psychedelic", "synthwave", "cygnus", "ember", "frost"
};
static int bh_today_season(void);
static int pal_id(const char *name){
 if(!strcmp(name,BH_PALETTE_HOLIDAYS)){
  const int day=bh_today_season();
  return day!=BH_SEASON_NONE?day:1; /* kipthorne, the default */
 }
 int id=bh_new_palette_id(name);
 if(id!=BH_SEASON_NONE)return id;
 if(!strcmp(name,"faithful"))return BH_PALETTE_THERMAL;
 for(unsigned i=0;i<sizeof bh_palette_names/sizeof *bh_palette_names;i++)
  if(!strcmp(name,bh_palette_names[i]))return (int)i;
 return 0;
}
/* 0 = legacy per-launch path, 1..8 flyby types, 9 random (auto resolves to the director or a scene camera) */
/* fly_id() indexes the BH_FLYBYS list: 1..8 are concrete paths (orbit..sweep),
 * 9 is random, 10 the director, 11 legacy. Keep these in step with that list. */
enum{BH_FLY_RANDOM=9,BH_FLY_DIRECTOR=10,BH_FLY_LEGACY=11,BH_FLY_PROBE=12};
/* Palette "random": every palette in a new order, so each start and each scene
 * change (which restarts the saver) opens on new colors and the colors then keep
 * changing at the palette cycle's pace. Set Random seed to repeat an order. */
static void bh_random_theme(BhOpts*b){
 static const char*const names[]={"stylized","kipthorne","thermal","singularity","slingshot","whitehole","eht","psychedelic","synthwave","cygnus","ember","frost","lilac"};
 enum{N=(int)(sizeof names/sizeof *names)};
 uint32_t x=b->seed?b->seed:(uint32_t)(now()*1000.)^(uint32_t)time(NULL)*2654435761u^(uint32_t)getpid()<<16;
 int order[N];for(int i=0;i<N;i++)order[i]=i;
 for(int i=N-1;i>0;i--){
  x^=x<<13;x^=x>>17;x^=x<<5;if(!x)x=1;
  int j=(int)(x%(uint32_t)(i+1)),t=order[i];order[i]=order[j];order[j]=t;
 }
 b->npal=0;
 for(int i=0;i<N&&b->npal<(int)(sizeof b->pal_seq/sizeof *b->pal_seq);i++)b->pal_seq[b->npal++]=pal_id(names[order[i]]);
}
static int fly_id(const char*n){static const char*t[]={"auto","orbit","slow-orbit","equatorial","polar","plunge","slingshot","drift","sweep","random","director","legacy","probe"};for(int i=0;i<13;i++)if(!strcmp(n,t[i]))return i;return 0;}
static int flow_id(const char*n){static const char*t[]={"disk","torus","riaf","spherical"};for(int i=0;i<4;i++)if(!strcmp(n,t[i]))return i;return 0;}
/* The opening palette and the ones it rotates through, as the options say. */
static void bh_palette_list(BhOpts*b){
 b->npal=0;b->pal_seq[b->npal++]=pal_id(ncz_opts_get(&g_o,"palette"));
 if(!strcmp(ncz_opts_get(&g_o,"palette"),"random")){bh_random_theme(b);return;}
 char l[256];snprintf(l,sizeof l,"%s",ncz_opts_get(&g_o,"cycle-palettes"));
 /* Accept a complete cycle (NCZ) or a list following the opening palette: an
  * entry that only repeats pal_seq[0], set or default, is not added twice. */
 char *t=strtok(l,",");
 if(t&&pal_id(t)==b->pal_seq[0])t=strtok(NULL,",");
 for(;t&&b->npal<(int)(sizeof b->pal_seq/sizeof *b->pal_seq);t=strtok(NULL,","))
  b->pal_seq[b->npal++]=pal_id(t);
}
/* Jet colour id: 0 auto, 1 palette, 2 blue, 3 white, 4 orange, 5 cyan. */
static int jet_color_id(const char*n){static const char*t[]={"auto","palette","blue","white","orange","cyan"};for(int i=0;i<6;i++)if(!strcmp(n,t[i]))return i;return 0;}
/* traceSingle uses the synchrotron volume for a thick, inefficient flow.
 * Its other path intersects an opaque sheet, regardless of u_flow. */
static int bh_radio_flow(void){
 /* The true-size dive ends on the disk and photon ring both engines share; the
  * radio volume would end it in a dim red ball instead. */
 if(g_b.sc.scene==BH_SC_GALAXY&&g_b.sc.gal_true&&ncz_opts_source(&g_o,"synchrotron")<=NCZ_SRC_PRESET)return 0;
 if(ncz_opts_is_set(&g_o,"synchrotron"))return ncz_opts_get_bool(&g_o,"synchrotron");
 return (g_b.sc.scene==BH_SC_SINGLE||g_b.sc.scene==BH_SC_GALAXY)&&g_b.flow==2.f;
}

/* The black hole at the end of the galaxy zoom is the one its own scene draws:
 * the values come from that scene's preset file and then take the same way
 * through the engine, so the two cannot drift apart. A quasar host uses its
 * own preset, a faint radio core (M87*, Sgr A*) the one of the single hole, and
 * every other nucleus with a thin disk the general quasar. Values the user or a
 * preset set for this launch stay. */
static const char *const BH_NUCLEUS_OPTS[]={
 "palette","spin","spin-direction","disk-outer","disk-brightness","beaming","temperature",
 "jet-beaming","jet-width","jet-length","jet-color","jet-opening","jet-asymmetry",
 "synchrotron","hot-sector","quasar-glare","flow-extent","clouds"
};
static struct{int ready;ncz_opts o;}g_nucleus;
static const bh_object*g_nucleus_own; /* set when the nucleus is this object's own preset */
#define BH_QUIET_NUCLEUS .4f /* light of a nucleus without jets against a quasar's */
/* With zoom-mode=scale-tour the dive is drawn at true size for Sagittarius A* (an automatic or Sgr A*
 * host) and for a preset with a row in data/blackhole-dive.tsv. In the Milky
 * Way the shape must be automatic or barred. Other hosts and shapes keep the
 * compressed dive and its labels. */
static const BhtsTarget*bh_dive_wanted(void){
 static BhtsTarget target;
 const char*object=ncz_opts_get(&g_o,"galaxy-object"),*type=ncz_opts_get(&g_o,"galaxy-type");
 const char*preset=ncz_opts_get(&g_o,"preset");
 const BhtsRow*row=NULL;
 if(strcmp(ncz_opts_get(&g_o,"zoom-mode"),"scale-tour"))return NULL;
 if(!strcmp(object,"m87"))row=bhts_row("m87-star");
 else if(!strcmp(object,"auto")){
  row=bhts_row(preset);
  const bh_object*o=bh_object_find(preset);
  if(!row&&o)row=bhts_row(o->catalog_id);
  if(!row&&o&&strcmp(o->catalog_id,"sgr-a-star"))return NULL;
 }else if(strcmp(object,"sgra"))return NULL;
 if((!row||row->stellar)&&strcmp(type,"auto")&&strcmp(type,"barred"))return NULL;
 bhts_build(&target,row);
 return &target;
}
static void bh_nucleus_adopt(void){
 if(strcmp(ncz_opts_get(&g_o,"folded-disk"),"on"))return;
 const char*choice=ncz_opts_get(&g_o,"galaxy-object");
 const BhtsTarget*dive=bh_dive_wanted();
 /* Holes of the Milky Way end with Sgr A*'s look; a galaxy's nucleus keeps its own. */
 if(dive&&(!dive->row||dive->row->stellar))choice="sgra";
 const bh_object*o=bh_galaxy_nucleus(choice);
 if(!o&&!strcmp(choice,"auto"))o=bh_object_find(ncz_opts_get(&g_o,"preset"));
 const char*id=o&&((o->scene&&!strcmp(o->scene,"quasar"))||(o->accretion&&!strcmp(o->accretion,"riaf")))?o->preset:"quasar";
 if(g_nucleus.ready){ncz_opts_free(&g_nucleus.o);g_nucleus.ready=0;}
 if(ncz_cfg_load_preset(id,&g_nucleus.o)){
  fprintf(stderr,"blackhole: nucleus preset %s not found, using the option defaults\n",id);return;
 }
 g_nucleus.ready=1;
 g_nucleus_own=o&&!strcmp(id,o->preset)?o:NULL;
 int n=0;
 for(size_t i=0;i<sizeof BH_NUCLEUS_OPTS/sizeof *BH_NUCLEUS_OPTS;i++)
  if(!bh_dive_wanted()||(strcmp(BH_NUCLEUS_OPTS[i],"synchrotron")&&strcmp(BH_NUCLEUS_OPTS[i],"flow-extent")))
   n+=ncz_opts_adopt((ncz_opts*)g_op,&g_nucleus.o,BH_NUCLEUS_OPTS[i]);
 fprintf(stderr,"[diag] blackhole nucleus settings=%s adopted=%d\n",id,n);
}
/* Value of a setting that also shapes the galaxy, so the zoom blends it in on
 * the way. `own` is the value of the wide view. A value the user set is kept. */
static float bh_nucleus_near(const char*name,float own){
 return g_nucleus.ready&&!ncz_opts_is_set(&g_o,name)?(float)ncz_opts_get_float(&g_nucleus.o,name):own;
}
/* The Randomize control (bh_shuffle.h): fill what the user left open. Returns
 * the picked scene, or NULL when the scene is not this control's to choose. */
static const char*bh_shuffle_apply(ncz_opts*o){
 uint32_t shuffle=(uint32_t)strtoul(ncz_opts_get(o,"shuffle"),NULL,0);
 if(!shuffle)return NULL;
 const NczBhShuffle pick=ncz_bh_shuffle_pick(shuffle);
 char number[16];
 const int preset=*ncz_opts_get(o,"preset")!=0;
 if(!preset&&!ncz_opts_is_set(o,"cycle-palettes"))ncz_opts_put(o,"palette",pick.palette);
 snprintf(number,sizeof number,"%d",pick.inclination);ncz_opts_put(o,"inclination",number);
 snprintf(number,sizeof number,"%u",shuffle);ncz_opts_put(o,"seed",number);
 fprintf(stderr,"[diag] blackhole shuffle=%u scene=%s palette=%s inclination=%d\n",shuffle,pick.scene,
         ncz_opts_get(o,"palette"),pick.inclination);
 /* A rotation moves on from the picked scene. */
 if(preset||getenv("NCZ_BLACKHOLE_SCENE_LAST"))return NULL;
 return pick.scene;
}
/* The picked scene, or the next one this GPU and setting can show. */
static const char*bh_shuffle_scene(const char*picked){
 const char*renderer=(const char*)glGetString(GL_RENDERER);if(!renderer)renderer="";
 unsigned at=0;
 while(at<NCZ_BH_SHUFFLE_SCENES&&strcmp(ncz_bh_shuffle_scene_name(at),picked))++at;
 for(unsigned i=0;i<NCZ_BH_SHUFFLE_SCENES;i++){
  const char*name=ncz_bh_shuffle_scene_name(at+i);
  if(!bh_pool_blocked(renderer,name))return name;
 }
 return "single";
}
/* The holiday of the launch day (NCZ_BLACKHOLE_DATE overrides it), read once
 * so every user of it agrees. */
static int bh_today_season(void){
 static int ready,day;
 if(ready)return day;
 ready=1;
 if(bh_season_override(getenv("NCZ_BLACKHOLE_DATE"),&day))return day;
 time_t now=time(NULL);
 struct tm local;
 day=localtime_r(&now,&local)?
  bh_season_active(local.tm_year+1900,local.tm_mon+1,local.tm_mday):BH_SEASON_NONE;
 return day;
}
/* Turns "holidays" (and the retired seasonal setting) into what the day says:
 * the holiday's palette, or no choice, so the default applies. Returns the
 * palette that stays whatever an object's own look says, or BH_SEASON_NONE. */
static const char *bh_palette_name(int id);
static int bh_palette_settle(ncz_opts*o){
 const int set=ncz_opts_is_set(o,"palette"),from=ncz_opts_source(o,"palette");
 const char*legacy=ncz_opts_get(o,"seasonal");
 const char*choice=bh_palette_choice(legacy,ncz_opts_get(o,"palette"),set,
   set&&from>=NCZ_SRC_ENV&&from>ncz_opts_source(o,"seasonal"));
 /* By pointer: bh_palette_choice hands back one of its two arguments or the
  * holidays constant. */
 const int named=choice==legacy;
 if(!named&&strcmp(choice,BH_PALETTE_HOLIDAYS))return BH_SEASON_NONE;
 const int id=named?pal_id(choice):bh_today_season();
 ncz_opts_clear(o,"palette");
 /* Holiday colors on an ordinary day are the default palette, and resolving
  * these options again gives the same. */
 if(id==BH_SEASON_NONE)return id;
 const char*name=bh_palette_name(id);
 ncz_opts_put(o,"palette",name);
 ncz_opts_clear(o,"cycle-palettes");
 /* Kept as a named hold, so that resolving these options again agrees. */
 ncz_opts_clear(o,"seasonal");
 ncz_opts_put(o,"seasonal",name);
 return id;
}
static void bh_resolve(void){
 if(g_o_ready)return;
 g_op=ncz_harness_opts();
 if(!g_op)return;
 g_o_ready=1;
 BhOpts*b=&g_b;
 const char*shuffled=bh_shuffle_apply((ncz_opts*)g_op);
 /* The scene comes first: the galaxy zoom takes settings of its nucleus. */
 b->seed=(uint32_t)strtoul(ncz_opts_get(&g_o,"seed"),NULL,0);
 {
  const char*scene_opt=ncz_opts_get(&g_o,"scene");
  char picked[32];
  /* The wormhole has only a ray-marched view. Saved or asked for where no ray
   * marcher is offered, the default (the scene rotation) runs: one scene is
   * never drawn in another's name. */
  if(!strcmp(scene_opt,"wormhole")&&bh_ray_hidden()){
   fprintf(stderr,"[engine] blackhole scene wormhole: not offered on this graphics chip, running the scene rotation\n");
   scene_opt="random";shuffled=NULL;
  }
  g_bh_scene_random=!strcmp(scene_opt,"random");
  g_bh_scene_rotate_s=ncz_opts_get_float(&g_o,"scene-rotate");
  if(g_bh_scene_random)scene_opt=shuffled?bh_shuffle_scene(shuffled):bh_pick_random_scene(b->seed,picked,sizeof picked);
  bh_note_clear();
  if(g_wormhole_fallback){
   scene_opt="single";
   bh_note_set("wormhole","cannot show: its ray tracer is not built on this computer yet","a single black hole");
  }
  snprintf(g_bh_scene_name,sizeof g_bh_scene_name,"%s",scene_opt);
  if(bh_scene_id(scene_opt)==BH_SC_GALAXY)bh_nucleus_adopt();
 }
 b->seasonal=bh_palette_settle((ncz_opts*)g_op);
 bh_palette_list(b);
 b->flyby=fly_id(ncz_opts_get(&g_o,"flyby"));
 b->flightcam=strcmp(ncz_opts_get(&g_o,"flightcam"),"off")!=0 && strcmp(ncz_opts_get(&g_o,"flightplan"),"off")!=0;
 b->flight_shot=-1;b->flight_plan=-1;
 for(int i=0;i<7;i++)if(!strcmp(ncz_opts_get(&g_o,"flight-shot"),bhf_shots[i]))b->flight_shot=i;
 const char *fp=ncz_opts_get(&g_o,"flightplan");
 for(unsigned i=0;i<BH_FLIGHT_PLAN_COUNT;i++)if(!strcmp(fp,bhf_plans[i].id))b->flight_plan=(int)i;
 if(strcmp(fp,"auto")&&strcmp(fp,"off")&&b->flight_plan<0){fprintf(stderr,"unknown flightplan: %s\n",fp);exit(2);}

 b->interval=ncz_opts_get_float(&g_o,"cycle-interval");b->ptrans=ncz_opts_get_float(&g_o,"palette-transition");
 b->speed=ncz_opts_get_float(&g_o,"speed");b->dmin=ncz_opts_get_float(&g_o,"distance-min");b->dmax=ncz_opts_get_float(&g_o,"distance-max");b->dist_mass=0;b->open_dmin=b->open_dmax=0.;
 b->duration=ncz_opts_get_float(&g_o,"duration");b->incl=(float)ncz_opts_get_float(&g_o,"inclination");
 b->sweep_range=(float)ncz_opts_get_float(&g_o,"sweep-range");
 b->sweep_phase=(float)ncz_opts_get_float(&g_o,"sweep-phase");
 /* Handoff viewing geometry; the -1 sentinel keeps the old per-launch draws. */
 b->disk_incl=(float)ncz_opts_get_float(&g_o,"disk-inclination");
 b->disk_pa=(float)ncz_opts_get_float(&g_o,"disk-position-angle");
 b->disk_tilt=(float)ncz_opts_get_float(&g_o,"disk-tilt");
 b->spin_incl=(float)ncz_opts_get_float(&g_o,"spin-axis-inclination");
 b->spin_pa=(float)ncz_opts_get_float(&g_o,"spin-axis-position-angle");
 b->spin=(float)ncz_opts_get_float(&g_o,"spin");b->exposure=(float)ncz_opts_get_float(&g_o,"exposure");
 /* Spin direction: auto keeps the per-launch equiprobable draw exactly;
  * prograde/retrograde pin the sign the seed would otherwise roll. */
 const char*sd=ncz_opts_get(&g_o,"spin-direction");
 b->spin_sign=sd?(!strcmp(sd,"prograde")?1.f:!strcmp(sd,"retrograde")?-1.f:0.f):0.f;
 b->beaming=(float)ncz_opts_get_float(&g_o,"beaming");b->bloom=(float)ncz_opts_get_float(&g_o,"bloom");
 b->doppler=bh_doppler_mode(ncz_opts_get(&g_o,"doppler"));
 b->doppler_shift=(float)ncz_opts_get_float(&g_o,"doppler-shift");
 b->jet_axis=!strcmp(ncz_opts_get(&g_o,"jet-axis"),"spin")?0.f:1.f;
 b->jet_opening=(float)ncz_opts_get_float(&g_o,"jet-opening");
 b->jet_asymmetry=(float)ncz_opts_get_float(&g_o,"jet-asymmetry");
 b->fringe=(float)ncz_opts_get_float(&g_o,"fringe");
 {const char *value=ncz_opts_get(&g_o,"nebula");char *end;
  if(!strcmp(value,"auto"))b->nebula=-1.f;
  else if(!strcmp(value,"off"))b->nebula=0.f;
  else {double n=strtod(value,&end);if(end==value||*end||!isfinite(n)||n<0||n>2){fprintf(stderr,"nebula must be auto, off, or 0..2\n");exit(2);}b->nebula=(float)n;}}
 b->hot=(float)ncz_opts_get_float(&g_o,"hot-sector");
 b->disk_out=(float)ncz_opts_get_float(&g_o,"disk-outer");b->jet_len=(float)ncz_opts_get_float(&g_o,"jet-length");
 b->effects=bh_effect_layers(ncz_opts_get(&g_o,"layers"));
 b->folded_disk=(b->effects&BH_LAYER_FOLDED_DISK)&&!strcmp(ncz_opts_get(&g_o,"folded-disk"),"on");
 b->flow=(float)flow_id(ncz_opts_get(&g_o,"flow"));b->flow_extent=(float)ncz_opts_get_float(&g_o,"flow-extent");
 b->disk_emission=(float)ncz_opts_get_float(&g_o,"disk-emission");b->turbulence=(float)ncz_opts_get_float(&g_o,"turbulence");b->disk_swirl=(float)ncz_opts_get_float(&g_o,"disk-swirl");
 b->disk_blackbody=!strcmp(ncz_opts_get(&g_o,"disk-blackbody"),"on")?1.f:0.f;
 b->disk_core=(float)ncz_opts_get_float(&g_o,"disk-core");
 b->pr_glow=(float)ncz_opts_get_float(&g_o,"photon-ring-glow");
 b->noise_dual=!strcmp(ncz_opts_get(&g_o,"disk-noise-mode"),"dual")?1.f:0.f;
 b->thickness_floor=(float)ncz_opts_get_float(&g_o,"disk-thickness-floor");
 b->corona=(float)ncz_opts_get_float(&g_o,"corona");b->corona_extent=(float)ncz_opts_get_float(&g_o,"corona-extent");b->corona_temp=(float)ncz_opts_get_float(&g_o,"corona-temperature");
 /* Retain the old quasar preset plate when its environment is disabled. */
 if(!strcmp(ncz_opts_get(&g_o,"environment"),"off") &&
    !ncz_opts_is_set(&g_o,"torus")){
  const char *preset=ncz_opts_get(&g_o,"preset");
  if(!strcmp(preset,"quasar-edge-on"))b->torus=.85f;
  if(!strcmp(preset,"ton-618"))b->torus=.35f;
  if(!strcmp(preset,"blazar"))b->torus=.3f;
 }
 b->comp=(float)ncz_opts_get_float(&g_o,"companion");b->lensing=ncz_opts_get_bool(&g_o,"lensing")?1.f:0.f;
 b->object=bh_object_find(ncz_opts_get(&g_o,"preset"));
 b->caption_mode=ncz_opts_get(&g_o,"caption");
 b->telemetry=ncz_opts_get_bool(&g_o,"telemetry")?1:0;
 b->scale_reference=ncz_opts_get_bool(&g_o,"scale-reference")?1:0;
 b->telemetry_contrast=ncz_opts_get_bool(&g_o,"telemetry-contrast")?1:0;
 b->promo=ncz_opts_get_bool(&g_o,"promo")?1:0;
 b->facts=ncz_opts_get_bool(&g_o,"facts")?1:0;
 /* Two screens: the data panel carries the facts, this screen keeps the caption only. */
 {const char*fe=getenv("NCZ_BLACKHOLE_FACT_LAYOUT");   /* the SDL harness sets it after the options were read */
  if(!strcmp(ncz_opts_get(&g_o,"fact-layout"),"dual")||(fe&&!strcmp(fe,"dual")))b->facts=0;}
 /* Weak GPUs (Intel UHD class): lighter defaults for the optional extras unless the user set them. */
 if(!strcmp(ncz_gpu_class_current(),"weak")){
  if(!ncz_opts_is_set(&g_o,"bloom"))b->bloom=0.f;
  if(!ncz_opts_is_set(&g_o,"nebula"))b->nebula*=0.5f;
 }
 b->adaptive=ncz_opts_get_bool(&g_o,"adaptive")&&!strcmp(ncz_opts_get(&g_o,"quality"),"auto");
 /* Scenes (blackhole_scenes.h). Each scene picks its own camera path and
  * distances unless the user chose them. Auto selects coarser steps on
  * weak GPUs. Only the light volume path still uses thin lenses. */
 {
  BhSceneCfg*c=&b->sc;
  c->scene=bh_scene_id(g_bh_scene_name);
  const char*q=ncz_opts_get(&g_o,"scene-quality");
  c->light=!strcmp(q,"light")||(!strcmp(q,"auto")&&!strcmp(ncz_gpu_class_current(),"weak"));
  double cy=ncz_opts_get_float(&g_o,"scene-cycle");
  c->cycle=BH_SC_CYCLE[c->scene]>0?(cy>0?(cy<30?30:cy):BH_SC_CYCLE[c->scene]):0;
  c->dive=c->scene==BH_SC_GALAXY?bh_dive_wanted():NULL;
  c->gal_true=c->dive!=NULL;
  if(c->gal_true&&!(cy>0))c->cycle=BHTS_CYCLE;
 /* The Type Ia timeline has a fixed lead-in and an expansion that needs room. */
 if(c->scene==BH_SC_TYPE_IA&&c->cycle>0)c->cycle=c->cycle<72?72:c->cycle>300?300:c->cycle;
  c->q=(float)ncz_opts_get_float(&g_o,"mass-ratio");
  c->sep=(float)ncz_opts_get_float(&g_o,"separation");
  c->ripples=(float)ncz_opts_get_float(&g_o,"ripples");
  {const char*burst=ncz_opts_get(&g_o,"grb-burst");
   c->grb_burst=!strcmp(burst,"off")?BH_BIRTH_FLASH_OFF:!strcmp(burst,"on")?BH_BIRTH_FLASH_ON:BH_BIRTH_FLASH_LOW;}
  if(bh_reduce_flashing())c->grb_burst=BH_BIRTH_FLASH_OFF;
  c->seed=b->seed;
  /* auto -> director (the galaxy zoom keeps its own camera); legacy -> the
   * earlier per-launch path (scenes need a flyby path: their default one). */
  b->enh=!strcmp(ncz_opts_get(&g_o,"style"),"enhanced");
  /* The enhanced preset owns its default material; an explicit palette,
   * including every named stylised preset, always wins. */
  if(b->enh&&!ncz_opts_is_set(&g_o,"palette"))b->pal_seq[0]=2;
  if(b->flyby==0&&(c->scene||b->enh))b->flyby=c->scene==BH_SC_GALAXY||c->scene==BH_SC_QUASAR||bh_scene_birth(c->scene)?BH_SC_FLY[c->scene]:BH_FLY_DIRECTOR;
  else if(b->flyby==BH_FLY_LEGACY)b->flyby=c->scene?BH_SC_FLY[c->scene]:0;
  if(b->incl>=0&&b->incl<3.f)b->incl=3.f;
  /* Style: classic keeps the original look; enhanced turns the reviewed
   * improvements on unless the user set them explicitly. */
#define ENH(opt,val) (b->enh&&!ncz_opts_is_set(&g_o,opt)?(val):
  b->tonemap=ENH("tonemap",0.f)(strcmp(ncz_opts_get(&g_o,"tonemap"),"classic")?0.f:1.f));
  b->structure=ENH("disk-structure",1.f)(float)ncz_opts_get_float(&g_o,"disk-structure"));
  b->jet_duty=ENH("jet-duty",.75f)(float)ncz_opts_get_float(&g_o,"jet-duty"));
  b->photon_ring=ENH("photon-ring",1.f)(float)ncz_opts_get_float(&g_o,"photon-ring"));
  if(b->pal_seq[0]==2&&!ncz_opts_is_set(&g_o,"photon-ring"))b->photon_ring=1.f;
  b->bright_stars=ENH("bright-stars",1.f)(float)ncz_opts_get_float(&g_o,"bright-stars"));
  b->drift=ENH("drift",1)ncz_opts_get_bool(&g_o,"drift"));
  /* Jets: classic keeps the option defaults (beaming 0.5, precess 1, width 1,
   * colour auto); enhanced keeps precession on by default. */
  b->jet_beaming=ENH("jet-beaming",0.6f)(float)ncz_opts_get_float(&g_o,"jet-beaming"));
  b->jet_precess=ENH("jet-precession",1.f)(float)ncz_opts_get_float(&g_o,"jet-precession"));
  b->jet_width=ENH("jet-width",1.f)(float)ncz_opts_get_float(&g_o,"jet-width"));
  b->jet_color=jet_color_id(ncz_opts_get(&g_o,"jet-color"));
  b->quasar_glare=ncz_opts_get_float(&g_o,"quasar-glare");
  if(b->quasar_glare<0.f)b->quasar_glare=0.f;if(b->quasar_glare>2.f)b->quasar_glare=2.f;
 /* Cinematic post (FB1639): each effect is its own option and every one of
  * them defaults off. post stays 0 unless one is set, so the default launch
  * compiles no post program and renders the existing path unchanged. */
 b->hdr_mode=!strcmp(ncz_opts_get(&g_o,"hdr"),"on");
 b->bloom_mode=!strcmp(ncz_opts_get(&g_o,"bloom-mode"),"karis");
 b->ae_mode=!strcmp(ncz_opts_get(&g_o,"auto-exposure-mode"),"histogram");
 b->grade=(float)ncz_opts_get_float(&g_o,"grade");
 {const char *tm=ncz_opts_get(&g_o,"tonemap");
  b->tm_mode=!strcmp(tm,"aces")?2:!strcmp(tm,"agx")?3:!strcmp(tm,"luminance")?1:0;
  if(b->enh&&!ncz_opts_is_set(&g_o,"tonemap"))b->tm_mode=1;}
 b->post=b->hdr_mode||b->bloom_mode||b->ae_mode||b->grade>0.f||b->tm_mode==3;
#undef ENH   /* never exactly edge-on (aliased 1-pixel disk) */
  /* Retain the light scene cap on extra image gain. The shader still
   * traces the underlying crossings without this brightness boost. */
  b->images=fminf((float)ncz_opts_get_float(&g_o,"images"),3.f);
  if(c->light&&c->scene!=BH_SC_SINGLE)b->images=0.f;
 }
}
static uint32_t seed(void){
 if(g_b.seed)return g_b.seed;
#ifdef NCZ_SDL
 return ncz_seed();
#else
 uint32_t s=0;int f=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
 if(f>=0){ssize_t n=read(f,&s,4);close(f);if(n==4)return s;}
 struct timespec t;clock_gettime(CLOCK_REALTIME,&t);
 return t.tv_nsec^t.tv_sec^getpid();
#endif
}
static uint32_t hash32(uint32_t a,uint32_t b){uint32_t h=a*2654435761u^(b+0x9E3779B9u);h^=h>>16;h*=0x85ebca6bu;h^=h>>13;h*=0xc2b2ae35u;h^=h>>16;return h;}
static float sstep(float a,float b,float x){float t=(x-a)/(b-a);t=t<0?0:t>1?1:t;return t*t*(3-2*t);}
/* Per-type natural period (s) and default distance range. Index = type 1..8. */
static const double FLY_T[9]={0,60,180,45,50,40,45,240,60};
static const double FLY_DMIN[9]={0,11,14,6.5,7.5,3.8,4.6,9,13};
static const double FLY_DMAX[9]={0,16,20,30,30,26,34,20,20};
/* Audio reactivity (docs/AUDIO-REACTIVITY.md). The disk and glow brightness
 * follow 0.5*onset+0.5*bass and the jet envelope follows onsets. Both factors
 * are exactly 1.0 when the layer is off, when audio-intensity is 0 or when no
 * source is live, so an audio-off frame is bit-identical: a*b with a==1.0f is
 * b in IEEE arithmetic, and every term below is either multiplied or left
 * untouched. Two cached lookups per frame on the audio-off path (the layer's
 * signals pointer and intensity), no GL calls. */
static void bh_audio_factors(float *exposure, float *jet){
 const NczAudioSignals *as=ncz_audio_layer_signals();
 float aint=ncz_audio_layer_intensity();
 int aon=ncz_audio_layer_on();
 *exposure=ncz_audio_map_value(NCZ_AMAP_BH_EXPOSURE,as,aint,aon);
 *jet=ncz_audio_map_value(NCZ_AMAP_BH_JET,as,aint,aon);
}
/* Upload every uniform that changes per frame because of the options. */
/* ---- automatic viewing geometry ---------------------------------------
 * disk-inclination and disk-position-angle default to -1, "automatic", which
 * has to reproduce the pre-handoff look exactly. That look is "the camera
 * positions the disk": the camera's height above the disk plane foreshortens
 * the disk, and the camera azimuth is the axis the disk image is turned about.
 * So an unset value is read off the camera the shader will draw this frame,
 * with blackhole.frag's own conventions:
 *
 *   analytic path (flyby=auto/legacy): cam = d (cos o cos e, sin o cos e,
 *     sin e) with e = u_inclination and o the orbit angle. The observer sits
 *     at azimuth o + pi/2, because the path starts on the +Y axis and the up
 *     vector is +Z; e is its elevation above the disk plane, and a negative
 *     sine puts it below the plane, as the shader's z = sin(elev) does.
 *   flyby paths: camV = rr (cos(nu) e1 + sin(nu) e2) in a plane of
 *     inclination ii and node Om, so the camera's elevation and azimuth come
 *     straight from the 3D position. These paths reset the disk axis to +Z,
 *     so the elevation above the disk is the elevation above z = 0.
 *   director camera: a 3D position in u_camo.xyz; same read as the flyby.
 *
 * The position angle is the screen rotation of the image. In these
 * conventions it equals the camera azimuth, which is what makes the automatic
 * value the identity on the pre-handoff render. Angles are degrees, the
 * position angle wrapped to [0, 360).
 */
static float wrap360(float d){d=fmodf(d,360.f);return d<0.f?d+360.f:d;}
static void bh_view_geom(State*s,double t,float*incl,float*pa){
 float el,az;                                /* radians */
 if(s->geom_fly>.5f&&s->geom_cam[3]>.5f){     /* director: a 3D position */
  float r=sqrtf(s->geom_cam[0]*s->geom_cam[0]+s->geom_cam[1]*s->geom_cam[1]+s->geom_cam[2]*s->geom_cam[2]);
  float ce=s->geom_cam[2]/fmaxf(r,1e-4f);
  el=asinf(fminf(fmaxf(ce,-1.f),1.f));
  az=atan2f(s->geom_cam[1],s->geom_cam[0]);
 }else if(s->geom_fly>.5f){                  /* flyby: camV in its orbit plane */
  /* Resolved flyby uniforms (bh_frame_uniforms): type, cycle phase, 0..1
   * per-cycle variation, and the plane inclination u_incl (flyv = u_fly_var). */
  float ty=s->geom_fly,f=s->geom_flyt,ff=f-floorf(f),Om=s->geom_flyv*6.2831853f;
  float sg=((s->geom_flyv*7.31f-floorf(s->geom_flyv*7.31f))<.5f)?1.f:-1.f;
  float ii=(s->geom_incl>=0.f)?s->geom_incl:.32f+.3f*((s->geom_flyv*3.7f-floorf(s->geom_flyv*3.7f))-.5f);
  float nu=sg*Om;                           /* degenerate safe default */
  if(ty<2.5f)nu=sg*6.2831853f*f;
  else if(ty<4.5f||(ty>5.5f&&ty<7.5f)){
   float e=(ty>5.5f)?1.18f:1.6f;
   nu=sg*acosf(-1.f/e)*((ty>5.5f)?.96f:.93f)*sinf((2.f*ff-1.f)*1.5707963f);
  }else if(ty<5.5f){nu=Om+sg*4.4f*ff;ii=(s->geom_incl>=0.f)?s->geom_incl:.4f;}
  else if(ty==8.f){ /* sweep: the fixed azimuth/distance come from nu=Om and the per-path distance; only the inclination moves (cosine-eased). */
   nu=Om;ii=fmaxf(ii,.7f)+g_b.sweep_range*0.01745329f*sg*cosf(6.2831853f*f+g_b.sweep_phase*0.01745329f);}
  else{nu=sg*6.2831853f*ff;ii+=.3f*sinf(12.5663706f*ff+Om*1.7f);}
  float cx=cosf(nu)*cosf(Om)-sinf(nu)*sinf(Om)*cosf(ii);
  float cy=cosf(nu)*sinf(Om)+sinf(nu)*cosf(Om)*cosf(ii);
  float cz=sinf(nu)*sinf(ii);
  el=acosf(fminf(fmaxf(fabsf(cz),0.f),1.f))*(cz<0.f?-1.f:1.f);
  az=atan2f(cy,cx);
 }else{                                      /* analytic path: e and o */
  /* s->geom_incl is u_inclination as uploaded (radians), which is -1 for the
   * single hole when --inclination is auto. That sentinel is not an angle: it
   * is the legacy per-launch cue the shader itself evaluates, so take the
   * elevation from the same expression the shader uses,
   *   elev = u_inclination + u_path_e_swing * sin(phase * u_path_e_freq)
   * rather than feeding -1 rad into the inclination. Otherwise an automatic
   * launch would report 90 + (-1 rad) = about 33 degrees and the view would
   * not reproduce the camera. */
  float elev=s->geom_incl;
  if(elev<0.f){
   /* Path phase, mirroring main(): same u_ for both families. */
   float ph=(float)t*s->v[6]*s->v[30]+s->launch_seed*1e-6f+s->v[34];
   elev=s->geom_incl+s->v[32]*sinf(ph*s->v[33]);
  }
  el=elev;
  az=s->v[6]+1.5707963f;
 }
 /* Enhanced director: viewXform's eye is los * distance, so its automatic
  * inclination is 90 - elevation and its position angle is the eye azimuth.
  * Preserve the other presets' existing handoff mapping. */
 if(*incl<0.f)*incl=g_b.enh&&g_b.sc.scene==BH_SC_SINGLE&&g_b.flyby==BH_FLY_DIRECTOR?90.f-el*57.29578f:wrap360(90.f+el*57.29578f);
 if(*pa<0.f)*pa=wrap360(az*57.29578f+(g_b.enh&&g_b.sc.scene==BH_SC_SINGLE&&g_b.flyby==BH_FLY_DIRECTOR?0.f:180.f));
}

/* ===========================================================================
 * ENTROPY: re-draw the viewing geometry at every --duration boundary.
 *
 * init_blackhole() draws the per-launch set once, when the process starts. A
 * screensaver process lives for hours, so --duration restarted the flyby with a
 * new phase but kept the SAME inclination, disk spin axis, eccentricity and
 * approach: every five minutes the same shot came back. (Maintainer, 2026-10-29:
 * "improve randomness, such as the inclination of the black holes/discs,
 * approach and trajectory paths, camera view and pans".)
 *
 * bh_redraw_geometry() draws exactly those indices from a fresh seed. The
 * shader already fades to black over 1.2 s at a duration boundary, so a new
 * geometry arrives inside a fade instead of as a cut. Palette, nebula and
 * palette-phase are deliberately NOT re-drawn: those belong to the user's own
 * palette-cycling feature and must not be yanked out from under it.
 *
 * The draw order and ranges mirror init_blackhole() exactly; keep them in step.
 * ========================================================================= */

/* Option overrides, applied after any draw. Called from init and from a
 * re-draw, so it must stay idempotent per draw (it multiplies into the values
 * the draw just produced, never into values it already scaled). */
/* Disk temperature follows the hole's mass class (thin-disk T ~ M^-1/4 at a fixed Eddington ratio, compressed so the
 * three classes stay on screen): stellar disks run hot, supermassive ones cooler and redder. 1 = no mass known or the
 * user set a temperature. Set once the mass is resolved. */
static float g_bh_mass_temp=1.f,g_bh_mass_jet=1.f;
/* The disk temperature scale of a mass; the thermal palette reads it hotter. */
static float bh_mass_temperature(double mass,int thermal){
 float lm=(float)log10(fmax(mass,5.));
 float k=lm<=.7f?0.f:lm>=9.5f?1.f:(lm-.7f)/8.8f;
 k=k*k*(3.f-2.f*k);
 if(bh_disk_active(g_b.sc.scene,g_b.flow))
  return bh_disk_color_scale(mass,1.,thermal||g_b.disk_blackbody>0.f);
 return thermal?1.7f-1.15f*k:1.3f-.55f*k;
}
static const char *g_bh_spin_basis="";  /* "set" (user), "est" (catalog), "drawn" (seeded independently), "model" (fallback) */
/* True when the user fixed this option (the launcher lists those in NCZ_HACK_PINNED; a direct run has no list, so any
 * value that was set counts). A randomize roll or the engine default is not pinned, so the mass class may adjust it. */
static int bh_user_pinned(const char *name){
 const char *list=getenv("NCZ_HACK_PINNED");
 if(!list)return ncz_opts_is_set(&g_o,name)!=0;
 size_t n=strlen(name);
 for(const char *q=list;(q=strstr(q,name));q+=n)
  if((q==list||q[-1]==',')&&(q[n]==','||q[n]==0))return 1;
 return 0;
}
/* A thin disk uses the signed Kerr frequency locally. Keep the existing
 * artistic rotation scale for the other flows and scenes. */
static float bh_rotation_scale(void){
 float rate=(float)ncz_opts_get_float(&g_o,"rotation-speed");
 return bh_disk_active(g_b.sc.scene,g_b.flow)?rate:rate*(1.f+1.5f*g_b.spin);
}
/* The object's own look (bh_object_look.h) over whatever was left automatic. */
static const BhObjectLook *g_look;
static int bh_look_free(const char *name){
 int source=ncz_opts_source(&g_o,name);
 return source==NCZ_SRC_DEFAULT||(source!=NCZ_SRC_PRESET&&getenv("NCZ_HACK_PINNED")&&!bh_user_pinned(name));
}
/* The values a cycle's look replaced, to be put back before the next. */
static struct{int on,pal;float disk_out,jet_len,incl,thick,nebula,sep,ripples,exposure,bloom;}undo;
static void bh_apply_object_look(void){
 BhOpts*b=&g_b;
 if(undo.on){b->pal_seq[0]=undo.pal;b->disk_out=undo.disk_out;b->jet_len=undo.jet_len;b->incl=undo.incl;
  b->thickness_floor=undo.thick;b->exposure=undo.exposure;b->bloom=undo.bloom;b->nebula=undo.nebula;b->sc.sep=undo.sep;b->sc.ripples=undo.ripples;undo.on=0;}
 g_look=NULL;
 /* The zoom takes the look only where its nucleus is that object's own scene. */
 int zoom=b->sc.scene==BH_SC_GALAXY;
 if(!b->object||bhc_scene(b->sc.scene)||(zoom&&(!g_nucleus.ready||b->object!=g_nucleus_own)))return;
 const BhObjectLook*k=bh_object_look(b->object->catalog_id);
 if(!k)return;
 undo.on=1;undo.pal=b->pal_seq[0];undo.disk_out=b->disk_out;undo.jet_len=b->jet_len;undo.incl=b->incl;
 undo.thick=b->thickness_floor;undo.exposure=b->exposure;undo.bloom=b->bloom;undo.nebula=b->nebula;undo.sep=b->sc.sep;undo.ripples=b->sc.ripples;
 g_look=k;
 if(bh_look_free("palette")&&bh_look_free("cycle-palettes")&&b->seasonal==BH_SEASON_NONE&&!b->enh)
  b->pal_seq[0]=pal_id(k->palette);
 if(bh_look_free("disk-outer"))b->disk_out=k->disk_outer;
 if(bh_look_free("jet-length")&&b->object->jet)b->jet_len=k->jet_len;
 if(bh_look_free("inclination")&&b->object->view_elevation_deg<0&&k->incl>=0)b->incl=k->incl;
 if(bh_look_free("disk-thickness-floor"))b->thickness_floor=k->thickness;
 /* A real quasar outshines a dormant hole by more than any screen holds. */
 const bhif_glare glare=bhif_glare_of(b->object->catalog_id);
 if(bh_look_free("exposure"))b->exposure*=glare.exposure;
 if(bh_look_free("bloom"))b->bloom=fminf(3.f,b->bloom*glare.bloom);
 if(!zoom&&bh_look_free("nebula")&&k->nebula>=0)
  b->nebula=k->nebula*(strcmp(ncz_gpu_class_current(),"weak")?1.f:.5f);
 if(k->separation>0&&bh_look_free("separation"))b->sc.sep=k->separation;
 if(k->ripples>=0&&bh_look_free("ripples"))b->sc.ripples=k->ripples;
 fprintf(stderr,"[diag] blackhole look object=%s palette=%d incl=%.1f disk=%.1f thick=%.2f jet_len=%.1f nebula=%.2f\n",
         k->id,b->pal_seq[0],b->incl,b->disk_out,b->thickness_floor,b->jet_len,b->nebula);
}
/* The look's share of the per-launch draws: sky and disk temperature. */
/* A host's colors (an app's own draw, or the one its viewer keeps): an unlocked
 * one leaves a catalog object its own look, a locked one goes over it. */
const char*g_bh_host_palette;
int g_bh_host_palette_locked;
static void bh_apply_look(int colors_only){
 static int on,was;
 if(on){g_b.pal_seq[0]=was;on=0;}
 if(!colors_only)bh_apply_object_look();
 if(g_bh_host_palette&&*g_bh_host_palette&&
    (strcmp(g_bh_host_palette,BH_PALETTE_HOLIDAYS)||bh_today_season()!=BH_SEASON_NONE)&&(g_bh_host_palette_locked||(!g_b.object&&g_b.seasonal==BH_SEASON_NONE))){
  was=g_b.pal_seq[0];on=1;g_b.pal_seq[0]=pal_id(g_bh_host_palette);
 }
}
static void bh_look_draws(State*s){
 if(!g_look)return;
 if(g_b.sc.scene!=BH_SC_GALAXY&&bh_look_free("star-density"))s->v[8]*=g_look->stars;
 if(bh_look_free("temperature"))s->v[2]*=g_look->temperature;
 if(g_b.sc.scene!=BH_SC_GALAXY&&bh_look_free("nebula")&&g_look->nebula>=0)s->v[13]=g_look->hue;
}
/* The look's sky color, the same in both engines; 0 when it has none. */
static int bh_look_sky(float tint[3]){
 tint[0]=tint[1]=tint[2]=0.f;
 if(!g_look||g_look->nebula<=0.f||!bh_look_free("nebula"))return 0;
 float amount=.45f*fminf(1.f,g_look->nebula);
 for(int i=0;i<3;i++)tint[i]=1.f+amount*cosf(6.2831853f*(g_look->hue+i/3.f));
 return 1;
}
/* The same cell view of the look: thickness, jet reach, star brightness and tint. */
static void bh_look_voxel(BhVoxelLook*v,float*inclination){
 if(!g_look)return;
 v->disk_thick=1.f+1.5f*g_b.thickness_floor;
 v->companion_phase=g_look->phase;
 if(g_b.object->jet&&bh_look_free("jet-length"))
  v->jet_scale=fminf(1.6f,fmaxf(.55f,g_b.jet_len/(g_b.jet_len<60.f?32.f:140.f)));
 if(bh_look_free("star-density"))v->star_gain=g_look->stars;
 bh_look_sky(v->star_tint);
 if(g_b.disk_incl<0.f&&g_b.incl>=0.f&&bh_look_free("disk-inclination"))
  *inclination=(90.f-g_b.incl)*(float)(M_PI/180.);
}
static void bh_apply_overrides(State*s){
 s->v[3]*=(float)ncz_opts_get_float(&g_o,"disk-brightness");
 s->v[7]*=(float)ncz_opts_get_float(&g_o,"jet")*g_bh_obj_jet*g_bh_mass_jet;
 s->v[8]*=(float)ncz_opts_get_float(&g_o,"star-density")*((!strcmp(ncz_gpu_class_current(),"weak")&&!ncz_opts_is_set(&g_o,"star-density"))?0.5f:1.f);
 s->v[2]*=(float)ncz_opts_get_float(&g_o,"temperature")*(ncz_opts_is_set(&g_o,"temperature")?1.f:g_bh_mass_temp);
 s->v[4]*=bh_rotation_scale();
 s->v[42]*=(float)ncz_opts_get_float(&g_o,"precession");
 if(g_b.incl>=0)s->v[5]=g_b.incl*0.01745329f;
 if(g_b.flyby==0&&g_b.dmin>0)s->v[12]=fmaxf((float)g_b.dmin,5.4f);
 bh_look_draws(s);
 s->v[1]*=BH_SC_ZOOM[g_b.sc.scene];
 if(bh_scene_birth(g_b.sc.scene))s->v[1]=(float)BHB_VIEW_LENS*BH_SC_ZOOM[g_b.sc.scene]; /* one framing for every seed */
 {double lens=ncz_opts_get_float(&g_o,"lens");
  if(lens>0)s->v[1]=(float)lens;
  else if(g_b.enh&&g_b.sc.scene==BH_SC_SINGLE&&g_b.flyby==BH_FLY_DIRECTOR)s->v[1]=BH_ENH_LENS;}
}

/* The sky and palette part of the launch draw, v[7..20], shared by the ray
 * marcher and the cells so that a seed gives both the same colors. */
static void bh_draw_style(State*s,uint32_t *z){
 // u_jet: the maintainer observed 0.000 in one launch. Cause: 58% of launches
 // drew jet=0 (jet disabled). That made the jet feature effectively dead
 // even though the shader supports it. Always draw a positive jet; the
 // intensity range still spans "faint plume" (0.15) to "bright jet" (0.95)
 // so the visual varies per launch. The old off/on draw has been removed.
 s->v[7]=rnd(z,.15,.95);
 s->v[8]=rnd(z,.55,1.25);
 s->v[9]=(float)((*z>>8)%4);
 // 0..5: five named palettes + psychedelic (5). ~1/6 chance of psychedelic
 // each launch, with the maintainer-requested "restrained" ultraviolet kept as
 // palette 3 so that branch of the random draw still produces a classical
 // look.
 s->v[10]=(float)((*z>>16)%6);
 s->v[11]=(rnd(z,0,1)<.5?-1:1)*rnd(z,.82,1.22);
 s->v[12]=rnd(z,5.4,6.35);
 // nebula vec4: hue, spatial scale, cloud coverage (raised low end so the
 // sampled range is useful across its whole span), yaw.
 s->v[13]=rnd(z,0,1);
 s->v[14]=rnd(z,2.8,6.5);
 s->v[15]=rnd(z,.28,.95);  // nebula_coverage (was 0..1; low end was wasted)
 s->v[16]=rnd(z,0,6.2831853);
 s->v[17]=rnd(z,-1.4,1.4);
 s->v[18]=rnd(z,0,128);
 // Palette time evolution: cycle period ~72s (rate = 1/72 /s). Random rate
 // multiplier 0.6..1.4 so two launches never lockstep.
 s->v[19]=rnd(z,0,1);
 s->v[20]=rnd(z,0.0084,0.0196);  // ~53..123s cycle period
}

static void bh_redraw_geometry(State*s,uint32_t z){
 float jitter=(float)ncz_opts_get_float(&g_o,"plan-jitter");
 /* --- the draw, in init_blackhole()'s order and ranges ------------------- */
 s->v[1]=rnd(&z,.82,1.15);
 s->v[2]=rnd(&z,.45,1);
 s->v[3]=rnd(&z,.72,1.3);
 s->v[4]=bh_draw_rotation(&z,g_b.spin_sign);
 if(!ncz_opts_is_set(&g_o,"spin-direction")&&bh_object_prograde(g_b.object))
  s->v[4]=fabsf(s->v[4]);
 s->v[5]=rnd(&z,.18,.48);
 s->v[6]=rnd(&z,.055,.125);
 s->v[7]=rnd(&z,.15,.95);
 s->v[8]=rnd(&z,.55,1.25);
 s->v[9]=(float)((z>>8)%4);
 /* palette (v[10]) is NOT redrawn: the palette belongs to the cycling feature */
 s->v[11]=(rnd(&z,0,1)<.5?-1:1)*rnd(&z,.82,1.22);
 s->v[12]=rnd(&z,5.4,6.35);
 s->v[23]=rnd(&z,9.2,18.5);
 s->v[24]=rnd(&z,2.8,4.8);
 s->v[25]=rnd(&z,0.5,1.4);
 s->v[26]=rnd(&z,1.6,2.4);
 s->v[27]=rnd(&z,0.85,1.55);
 s->v[28]=rnd(&z,0.18,0.55);
 s->v[29]=rnd(&z,1.6,2.4);
 s->v[30]=rnd(&z,1.0,3.0);
 s->v[31]=bh_draw_path_sign(&z,g_b.spin_sign);
 s->v[32]=rnd(&z,0.32,0.92);
 s->v[33]=rnd(&z,0.65,1.35);
 s->v[34]=rnd(&z,0,6.2831853);
 { /* disk spin axis (uniform on the sphere), wobble, precession axis + rate */
  float u1=rnd(&z,0,1),u2=rnd(&z,0,1);
  float cz=1.f-2.f*u1;
  float sn=sqrtf(fmaxf(0.f,1.f-cz*cz));
  float th=6.2831853f*u2,ct=cosf(th),st=sinf(th);
  s->v[35]=ct*sn; s->v[36]=st*sn; s->v[37]=cz;
  { float sign=rnd(&z,0,1), magnitude=rnd(&z,0,1);
   s->v[38]=bh_auto_disk_tilt(sign,magnitude); }
  u1=rnd(&z,0,1); u2=rnd(&z,0,1);
  cz=1.f-2.f*u1;
  sn=sqrtf(fmaxf(0.f,1.f-cz*cz));
  th=6.2831853f*u2; ct=cosf(th); st=sinf(th);
  s->v[39]=ct*sn; s->v[40]=st*sn; s->v[41]=cz;
  s->v[42]=rnd(&z,0.02,0.08);
  /* camera family (bound zoom-whirl / unbound flyby), and its parameters */
  s->v[43]=(rnd(&z,0,1)<.5)?0.f:1.f;
  if((int)s->v[43]==0){ s->v[44]=rnd(&z,1.15,2.8); s->v[45]=rnd(&z,0.15,0.7); }
  else                { s->v[44]=1.f;             s->v[45]=rnd(&z,1.05,3.0); }
  s->v[46]=rnd(&z,0,6.2831853);
 }
 bh_apply_overrides(s);
 /* A pinned plan fixes the CHARACTER of an encounter, not one frozen shot. The
  * camera tilt is not jittered as an independent gimbal offset (that reads as a
  * drone with a broken gimbal): it follows the orbital plane this cycle drew.
  * The disk wobble v[38] is the plane's own tilt in [-1,1] and v[46] its
  * periapse direction, so the view tilts BECAUSE the plane tilted, and the
  * approach azimuth changes with it. plan-jitter=0 reproduces exactly. */
 if(jitter>0.f&&g_b.incl>=0){
  float deg=(float)g_b.incl+12.f*jitter*s->v[38];
  if(deg<1.f)deg=1.f; if(deg>88.f)deg=88.f;
  s->v[5]=deg*0.01745329f;
 }
 /* The quasar's jets lie along the disk axis; a randomly drawn axis often points at the camera and hides them.
  * Keep the axis on the orbit pole (as a fixed flyby does) so the camera sits above the disk plane and both lobes show. */
 bh_flyby_axis(s->v,(g_b.sc.scene==BH_SC_QUASAR&&g_b.flyby==0)?1:g_b.flyby,s->axis_override);
 fprintf(stderr,"[diag] blackhole launch seed=%u cycle=%ld re-roll=1 inclination=%.2f "
                "palette=%d flyby=%d periapsis=%.3f disk_axis=(%.3f,%.3f,%.3f,wobble=%.3f) "
                "orbit_e=%.3f orbit_omega=%.3f path_e_swing=%.3f\n",
         s->launch_seed,s->cycle_k,s->v[5],(int)s->v[10],(int)s->v[9],s->v[12],
         s->v[35],s->v[36],s->v[37],s->v[38],s->v[45],s->v[46],s->v[32]);
 {char line[400];
  snprintf(line,sizeof line,"cycle seed=%u cycle=%ld re-roll=1 scene=%s flyby=%d palette_index=%d inclination=%.2f "
           "periapsis=%.3f jet=%.3f stars=%.3f temp=%.3f density=%.3f (reproduce with NCZ_BLACKHOLE_SEED=%u)",
           s->launch_seed,s->cycle_k,ncz_opts_get(&g_o,"scene"),(int)s->v[9],(int)s->v[10],s->v[5],s->v[12],
           s->v[7],s->v[8],s->v[2],s->v[3],s->launch_seed);
  bh_seed_note(line);}
}

/* ENTROPY (2026-10-29, iteration 2): advance the shot.
 *
 * This lives in the update path, NOT in bh_frame_uniforms(): the latter runs
 * once per supersample PASS, so mutating the draw there would let pass 0 of a
 * frame use one geometry and pass 3 another. Calling it once per frame keeps a
 * frame internally consistent and keeps state mutation out of the draw.
 *
 * At a --duration boundary the flyby already fades to black and back; the new
 * geometry is drawn inside that fade, so the next five minutes are a different
 * shot instead of the same one rewound. The first tick only records the cycle
 * index: init_blackhole() already drew this cycle's geometry.
 */
static int bh_flight_active(void);
static void bh_tick(State*s,double t){
 if(bh_flight_active())return; /* continuous flight owns encounter boundaries */
 if(g_b.duration<=0)return;                 /* no cadence: the draw is final */
 long k=(long)floor(t/g_b.duration);
 if(k==s->cycle_k)return;                   /* already drawn for this cycle */
 int first=(s->cycle_k<0);
 s->cycle_k=k;
 if(first)return;
 bh_redraw_geometry(s,hash32(s->launch_seed,(uint32_t)k*2654435761u+1u));
 s->dir_ready=0;      /* the director restarts its chapters on new geometry */
}

/* ---- telemetry overlay (src/blackhole_overlay.{c,h}) -------------------
 * The four-corner readout is drawn by THIS process, in its own GL context, as
 * the last pass of the frame (draw_blackhole calls bh_draw_telemetry after
 * bh_draw_pass returns, so it lands on the finished, tone-mapped picture).
 * This replaces the old GTK4 intro card (tools/bh-card/ncz-bh-card), which
 * was a second client fighting the saver for the screen.
 *
 * The toggle comes from the resolved option set. That set is parsed once per
 * process, before the Wayland/EGL work, and this hack has no live
 * options-reload path and receives no settings-change signal (the audio layer
 * is its only live input), so `telemetry` applies at the next launch, like
 * every other Black Hole option.
 *
 * Only values the engine actually resolved are filled in; the rest stay zero
 * and the composer omits them (never a "-"). The normalised art knobs (the
 * per-launch radius, temperature and density) are not physical units and are
 * never shown. */
static bho_fields g_bho;          /* the fields the composer sees */
static int g_bho_valid;           /* g_bho has been filled this launch */
static int g_bho_slot=-1;         /* quantised scene-time slot of g_bho */
static bho_layout g_bho_lay;      /* the laid-out corners */
static int bh_hud_style(void);   /* bh_hud_draw.h */
static int bh_hud_clear_label(bho_block*b,int h);
static int bh_hud_crosses(float x,float y,float w,float h);
static bho_ink g_bho_ink[BHO_QINKS]; /* per-corner ink state */
static bho_layout g_bhp_lay;      /* the promo line */
static int g_bhp_w,g_bhp_h,g_bhp_sw,g_bhp_sh,g_bhp_facts; /* frame and scene size and fact state the promo was laid out for */
static bho_ink g_bhp_ink;         /* promo ink state */
static int g_bhp_init;            /* promo ink has a sample on record */
static double g_bhp_t;            /* scene time of the last promo sample */
static int g_bho_ink_init;        /* ink state has been reset once */
static double g_bho_sample_t;     /* scene time of the last bg sample */
static int g_bho_sample_init;    /* a sample time is on record */
static char g_bho_renderer[96];   /* shortened GL_RENDERER, resolved once */
static double g_bho_fps_t;        /* start of the current fps window */
static unsigned g_bho_fps_n;      /* frames in the current window */
static float g_bho_fps;           /* fps measured over the last window */
static int g_bho_fps_ok;
/* Frame the overlay is laid out and drawn on (w x h, passed to every overlay
 * call) versus the frame the scene was rendered at (g_ovl_sw x g_ovl_sh, set by
 * bh_overlay_pass; 0 = the same frame). They differ when the harness upscaled
 * the scene and took the overlay for a drawable-size pass. The HUD text and its
 * "render WxH" field report the scene frame; the layout and the contrast
 * readback use the overlay frame. */
static int g_ovl_sw,g_ovl_sh;
static int g_bho_lw,g_bho_lh;     /* overlay frame g_bho_lay was laid out for */
static bh_native_overlay g_nat;   /* harness-owned overlay pass (blackhole_native_overlay.h) */
static struct{State*s;double bt,elapsed;}g_nat_frame; /* what the deferred pass needs */
static State*g_cover_s; /* last drawn state, for the bake cover splash */
static State*g_kerr_s;  /* last drawn state, for the Kerr accuracy tag in the caption */

/* pal_id() order (see pal_id above). */
static const char *bh_palette_name(int id){
 const BhPalette *p=bh_new_palette(id);
 if(p)return p->name;
 return (id>=0&&(unsigned)id<sizeof bh_palette_names/sizeof *bh_palette_names)?bh_palette_names[id]:"";
}
/* fly_id() order; "" for the per-launch path, which has no name. */
static int bh_flight_active(void);
static const char *bh_flyby_name(int flyby){
 static const char*t[]={"auto","orbit","slow-orbit","equatorial","polar","plunge","slingshot","drift","sweep"};
 return (flyby>0&&flyby<9)?t[flyby]:"";
}
static const char *bh_renderer_short(void){
 if(!g_bho_renderer[0]){
  const GLubyte*r=glGetString(GL_RENDERER);
  bho_short_renderer(g_bho_renderer,sizeof g_bho_renderer,r?(const char*)r:"",BHO_MAX_CHARS);
 }
 return g_bho_renderer;
}

static int bh_feeding_on(void);
static float bh_zoom_near(const State*s);
static double bh_feeding_clock(const State*s,double bt);
/* The distance to the lens of the eye this frame is drawn from, in R_s, or a
 * negative value when the frame has no single resolved eye (the analytic and
 * flyby paths sweep the camera along a path, so no one number is the truth;
 * those frames omit it rather than print a stale or invented distance). The
 * director and probe cameras are a point, so their |position| is the answer. */
static float bh_cam_rs(const State*s){
 if(s->geom_cam[3]<=.5f)return -1.f;
 float d=sqrtf(s->geom_cam[0]*s->geom_cam[0]+s->geom_cam[1]*s->geom_cam[1]+s->geom_cam[2]*s->geom_cam[2]);
 return d>0.f?d:-1.f;
}

static float bh_periapsis(State*s){
 double value=ncz_opts_get_float(&g_o,"periapsis");
 return value>0?(float)fmax(3.4,value):s->v[12];
}

static void bhc_fields(const State*,bho_fields*,double);
/* Fill bho_fields with what this frame resolved. cam_rs < 0 omits the camera
 * distance. */
static void bhcl_settle(uint32_t seed); /* these: */
static void bhb_fall_back(State*s);
static void bhb_fields(bho_fields*f,const State*s); /* bh_exotic_bursts_overlay.h */
/* What a merger may claim at each stage: the remnant's spin and inner edge do
 * not exist before the holes join, a vacuum merger has no disk edge at all, and
 * the mass during the blend is neither measured value. */
static void bh_merger_fields(bho_fields*f,const BhSceneFrame*sf){
 float ts=sf->gw2[0],tm=sf->gw2[1];
 if(tm<=0.f)return;
 int joined=ts>=tm+.8f;
 snprintf(f->phase,sizeof f->phase,"%s",ts<tm?"inspiral":joined?"ringdown and remnant":"coalescence");
 f->phase_id=ts<tm?"inspiral":joined?"ringdown":"coalescence";
 if(!joined&&ts>=tm)snprintf(f->mass_basis,sizeof f->mass_basis,"interpolated");
 if(!joined)f->has_spin=0;
}
/* Name the stage of a birth, and say what is compressed or not confirmed. */
static void bh_birth_fields(bho_fields*f,int scene,float t){
 if(scene==BH_SC_BIRTH){
  int p=bhb_phase(BHB_C_START,BHB_C_PHASES,t);
  static const char *const ids[]={"star","collapsing","shock","breakout","ejecta","horizon","disk"};
  f->phase_id=ids[p];
  snprintf(f->phase,sizeof f->phase,"%s%s",BHB_C_NAME[p],p==BHB_C_STAR?", size compressed":p==BHB_C_COLLAPSE?", slowed (real: under 1 s)":"");
  if(p<=BHB_C_SHOCK)f->isco_rs=0.f; /* no horizon yet: no spin and no disk edge */
 }else{
  int p=bhb_phase(BHB_N_START,BHB_N_PHASES,t);
  static const char *const ids[]={"inspiral","tails","hypermassive","collapse","jets","kilonova","disk"};
  f->phase_id=ids[p];
  snprintf(f->phase,sizeof f->phase,"%s%s",BHB_N_NAME[p],p>=BHB_N_COLLAPSE?", BH likely":"");
  if(p<BHB_N_COLLAPSE)f->isco_rs=0.f;
 }
}
/* 1 RS of the scene's readouts in km; 0 when no published or model mass
 * stands behind it. The app explains the unit with it. */
static double bh_unit_rs_km(const State*s){
 int scene=g_b.sc.scene;
 if(scene==BH_SC_PULSAR||scene==BH_SC_MAGNETAR)return bh_mass_rs(1.4);
 if(scene==BH_SC_COLLAPSE)return bh_mass_rs(bhcl_type(&g_b.sc)==BHCL_IC?5.:1.4);
 /* A mass nobody published gives the readouts no size, so RS has none. */
 if(s->mass_illustrative)return 0.;
 if(scene==BH_SC_MERGER){
  const bh_object*o=g_b.object;
  float ts=s->sf.gw2[0],tm=s->sf.gw2[1];
  /* The hole the HUD measures by: the larger of the pair, then the remnant;
   * while they join, neither. */
  if(tm>0.f&&ts>=tm)return ts>=tm+.8f&&s->mass>0?bh_mass_rs(s->mass):0.;
  return o?bh_mass_rs(bh_mass_largest(1,o->primary_msun,o->secondary_msun)):0.;
 }
 if(scene==BH_SC_SINGLE||scene==BH_SC_QUASAR||scene==BH_SC_TDE||scene==BH_SC_GALAXY)
  return s->mass>0?bh_mass_rs(s->mass):0.;
 return 0.; /* a drawn pair or story: nobody measured these masses */
}
/* What the readouts say, for the voxel and ray parity test: every field but
 * the ones that describe the renderer itself. NCZ_BH_READOUT_DUMP names the
 * file, rewritten on each composition. */
static void bh_readout_dump(const bho_fields*f){
 const char*path=getenv("NCZ_BH_READOUT_DUMP");
 FILE*o=path&&*path?fopen(path,"w"):NULL;
 if(!o)return;
#define BH_N(x) fprintf(o,#x "=%.6g\n",(double)f->x)
#define BH_S(x) fprintf(o,#x "=%s\n",f->x)
 BH_N(mass);BH_N(rs_km);BH_N(tg);BH_N(no_horizon);BH_N(holes);BH_N(holes_equal);BH_N(shadow_deg);BH_N(lens_boost);
 BH_S(obj_class);BH_S(obj_name);BH_S(mass_basis);BH_S(mass_note);BH_S(mass_estimate);BH_S(spin_basis);BH_N(obj_distance_pc);BH_N(obj_redshift);
 BH_N(sim_s);BH_N(time_rate);BH_N(seed_set);BH_S(encounter);BH_S(phase);BH_S(flyby);BH_N(infall_cap);BH_N(beam_uas);
 BH_S(palette);BH_N(has_periapsis);BH_N(periapsis_rs);BH_N(traj_e);BH_N(has_inclination);BH_N(inclination_deg);
 BH_N(has_observer);BH_N(isco_rs);BH_N(lapse);BH_N(redshift);BH_N(has_spin);BH_N(spin);BH_N(reroll_s);
 BH_N(has_camera);BH_N(camera_rs);
#undef BH_N
#undef BH_S
 for(int i=0;f->notes&&i<2;i++)for(int k=0;k<4;k++)fprintf(o,"note%d_%d=%s\n",i,k,f->notes[i][k]?f->notes[i][k]:"");
 fclose(o);
}
static void bh_telemetry_fields(State*s,double bt,double anim_t,int rw,int rh,float cam_rs){
 bho_fields*f=&g_bho;
 memset(f,0,sizeof *f);
 snprintf(f->obj_class,sizeof f->obj_class,"%s",bh_object_class(g_b.sc.scene));
 if(g_b.object){
  const bh_object*o=g_b.object;
  snprintf(f->obj_name,sizeof f->obj_name,"%s",o->name);
  f->obj_distance_pc=o->distance_pc;f->obj_redshift=o->redshift;
  snprintf(f->mass_basis,sizeof f->mass_basis,"%s",s->mass_illustrative||!o->confidence?"illustrative":o->confidence);
 }
 if(g_heat.initialized)
  snprintf(f->heat,sizeof f->heat,"thermal %s",bh_heat_name(g_heat.level));
 if(s->voxel_lensed&&!s->voxel_active){
  snprintf(f->render_style,sizeof f->render_style,"lensed voxel model");
  snprintf(f->phase,sizeof f->phase,"fallback %.2g model",s->voxel.fallback);
 }
 if(s->voxel_active){
  snprintf(f->render_style,sizeof f->render_style,"voxel");
  if(g_b.sc.scene==BH_SC_TDE&&!s->cells_eye)
   snprintf(f->phase,sizeof f->phase,"fallback %.2g model",s->voxel.fallback);
  if(bhx_scene(g_b.sc.scene))f->phase_id=bhx_status(g_b.sc.scene,bh_binary_variant(),anim_t,
    f->phase,sizeof f->phase,&f->phase_value,&f->phase_period);
 }
 f->seed=s->launch_seed;
 f->seed_set=1;
 f->mass=s->mass;f->lens_boost=s->lens_gain;
 f->sim_s=-1.;
 f->flow_on=g_b.disk_emission>0.f;
 if(bh_disk_active(g_b.sc.scene,g_b.flow)&&ncz_opts_get_float(&g_o,"accretion-rate")<=0.)f->flow_on=0;
 if((g_b.sc.scene==BH_SC_TDE||g_b.sc.scene==BH_SC_BIRTH||g_b.sc.scene==BH_SC_BIRTH_NS)&&s->sf.tde3[3]<=0.f)f->flow_on=0;
 f->has_disk=f->flow_on&&g_b.flow<.5f;
 if(f->has_disk&&s->mass>0&&(g_b.sc.scene==BH_SC_SINGLE||g_b.sc.scene==BH_SC_QUASAR||g_b.sc.scene==BH_SC_TDE)){
  /* Convert the disk clock back to t_g. The factor 2^1.5 converts
   * Schwarzschild radii to gravitational radii in the orbital rate. */
  double per_anim=.3*2.8284271*fabs((double)s->v[4])*bh_mass_tg(s->mass);
  if(bh_disk_active(g_b.sc.scene,g_b.flow))per_anim*=bh_disk_clock(s->mass,1.);
  if(bh_feeding_on()){
   /* The feeding clock drives the disk; its orbits keep one ratio to nature. */
   double unit=2.*bhq_pace(s->mass)/bh_mass_speed(s->mass);
   per_anim=bhq_compression(s->mass,unit);
  }
  f->time_rate=per_anim*(g_b.speed>0?g_b.speed:1.);
  f->sim_s=per_anim*(anim_t>0?anim_t:0.);
 }
 if(s->mass>0){
  /* With several holes the mass is their total; R_s and t_g are those of the
   * heaviest one, the hole the scale reference marks. */
  double hole=s->mass;
  if(g_b.sc.scene==BH_SC_BINARY||g_b.sc.scene==BH_SC_MERGER||g_b.sc.scene==BH_SC_THREE){
   const float*v=s->sf.holes;
   int holes=(v[3]>.02f)+(v[7]>.02f)+(v[11]>.02f);
   /* A merger's s->mass is the remnant: before it, the pair weighs more. */
   const bh_object*o=g_b.object;
   double top=o?bh_mass_largest(g_b.sc.scene==BH_SC_MERGER,o->primary_msun,o->secondary_msun):0.;
   /* Before they join: the two published masses. After: the published remnant. */
   int total_before = top > 0. && bh_scene_total_mass(g_b.sc.scene,&s->sf,s->mass) > s->mass*1.001;
   if(total_before)f->mass=o->primary_msun+o->secondary_msun;
   else f->mass_is_remnant=g_b.sc.scene==BH_SC_MERGER&&o&&o->mass_msun>0;
   if(v[3]>0.f&&holes>1){
    hole=top; /* 0: the animation's split is not a measurement */
    f->holes=holes;f->holes_equal=fabsf(v[3]-v[7])<.01f*v[3];
   }
  }
  f->rs_km=hole>0.?bh_mass_rs(hole):0.;f->tg=hole>0.?bh_mass_tg(hole):0.;
  if(cam_rs>1&&g_b.sc.scene==BH_SC_SINGLE)f->shadow_deg=bh_mass_shadow(cam_rs);
 }
 snprintf(f->flyby,sizeof f->flyby,"%s",bh_flyby_name(g_b.flyby));
 if((!s->voxel_active||s->cells_eye==2)&&bh_flight_active()&&s->flight_ready&&
    (unsigned)s->flight.plan<BH_FLIGHT_PLAN_COUNT&&
    (unsigned)s->flight.shot<sizeof(bhf_shots)/sizeof(bhf_shots[0])){
  const BhFlight *v=&s->flight;
  snprintf(f->encounter,sizeof f->encounter,"%s",bhf_plans[v->plan].name);
  /* The conic steers the camera only in the flyby shot, and only as a guide. */
  f->traj_e=v->shot==BH_FLIGHT_SHOT_FLYBY&&v->conic.e>1.?(float)v->conic.e:0.f;
  double left=v->duration*.5-(v->tick*BHF_DT-v->start);
  f->phase_id=left>0?"approach":"departure";f->phase_value=fabs(left);
  snprintf(f->phase,sizeof f->phase,"%s %s %.0fs",bhf_shots[v->shot],left>0?"approach":"departure",fabs(left));
 }
 snprintf(f->palette,sizeof f->palette,"%s",bh_radio_flow()&&!(g_b.sc.scene==BH_SC_GALAXY&&g_b.sc.gal_true&&bh_zoom_near(s)<.5f)?"radio":bh_palette_name(s->palette_cycle>=0?s->palette_now:g_b.pal_seq[0]));
 if(s->infall_program)f->infall_cap=s->infall.cap;
 f->beam_uas=s->beam_uas>0?s->beam_fwhm:0.;
 /* The observer probe measures inclination after camera and disk transforms. */
 if(s->v[12]>0.f){f->has_periapsis=1;f->periapsis_rs=bh_flight_active()&&s->flight_ready?s->flight.conic.rp:bh_periapsis(s);}
 if(cam_rs>1){f->has_inclination=1;f->inclination_deg=s->observer_inc;}
 f->has_spin=!bhx_scene(g_b.sc.scene)&&g_b.sc.scene!=BH_SC_BINARY&&g_b.sc.scene!=BH_SC_THREE;
 f->spin=g_b.spin==0?0:copysignf(g_b.spin,s->v[4]);
 snprintf(f->spin_basis,sizeof f->spin_basis,"%s",g_bh_spin_basis);
 f->isco_rs=bh_isco_rs(g_b.spin,s->v[4]);
 f->disk_edge_rs=bh_disk_edge(g_b.spin,s->v[4]);
 if(!s->voxel_active&&s->kerr.active){
  /* The sign says which way the disk turns against the spin, as without the
   * Kerr image: a retrograde disk (negative) has the wide inner edge. */
  f->disk_edge_rs=f->isco_rs;
  f->inclination_deg=(float)(s->kerr.theta*180/M_PI);
  f->shadow_deg=0.;
 }
 if(cam_rs>1.f&&g_b.sc.scene==BH_SC_SINGLE){
  f->has_observer=1;f->lapse=sqrtf(1.f-1.f/cam_rs);f->redshift=1.f/f->lapse-1.f;
  float sine=fminf(2.598076211f*f->lapse/cam_rs,.999999f);
  f->shadow_px=.5f*rh*s->observer_lens*sine/sqrtf(1.f-sine*sine);
  f->horizon_px=.5f*rh*s->observer_lens/sqrtf(cam_rs*cam_rs-1.f);
  if(!s->voxel_active&&s->kerr.active){
   f->shadow_px=.5f*rh*s->observer_lens*s->kerr.width;
   f->shadow_height_px=.5f*rh*s->observer_lens*s->kerr.height;
   double r=2*cam_rs, a=s->kerr.spin, mu=cos(s->kerr.theta);
   double delta=r*r-2*r+a*a, sigma=r*r+a*a*mu*mu;
   double area=(r*r+a*a)*(r*r+a*a)-a*a*delta*(1-mu*mu);
   f->lapse=(float)sqrt(sigma*delta/area);
   f->redshift=1.f/f->lapse-1.f;
   f->horizon_px=0.f;
  }
 }
 /* Render: fps (omitted until a full second has been measured), GPU class,
  * shortened renderer, render size. */
 if(g_bho_fps_ok){f->has_fps=1;f->fps=g_bho_fps;}
 snprintf(f->gpu_class,sizeof f->gpu_class,"%s",ncz_gpu_class_current()?ncz_gpu_class_current():"");
 snprintf(f->renderer,sizeof f->renderer,"%s",bh_renderer_short());
 f->render_w=rw;f->render_h=rh;
 /* Clock: scene time, the time to the next re-roll (-1 = no cadence), the
  * camera distance when the geometry pass resolved it. */
 f->scene_time_s=(float)anim_t;
 f->reroll_s=g_b.duration>0.?(float)(g_b.duration-fmod(bt,g_b.duration)):-1.f;
 if(cam_rs>0.f){f->has_camera=1;f->camera_rs=cam_rs;}
 if(s->voxel_active){
  /* The cell camera does not run the ray marcher's flight, Kerr, beam,
   * infall or palette cycle. These can all be populated after a switch. */
  if(!s->cells_eye){f->flyby[0]=0;f->has_periapsis=0;}
  f->lens_boost=1.f;
  f->beam_uas=0.;f->infall_cap=0;f->reroll_s=-1.;
  snprintf(f->palette,sizeof f->palette,"%s",bh_palette_name(g_b.pal_seq[0]));
  f->pace_level=-1.f; /* the cells are not paced: no pace line */
 }
 if(g_b.sc.scene==BH_SC_BIRTH||g_b.sc.scene==BH_SC_BIRTH_NS)bh_birth_fields(f,g_b.sc.scene,s->sf.gw2[0]);
 /* The pair on screen is not the named system: its masses are not the measured ones. */
 if(g_b.sc.scene==BH_SC_BINARY){
  snprintf(f->mass_basis,sizeof f->mass_basis,"illustrative");
  f->phase_id="pair";
  snprintf(f->phase,sizeof f->phase,"illustrative pair");
 }
 if(bhc_scene(g_b.sc.scene))bhc_fields(s,f,bt);
 bhb_fields(f,s);
 if(g_b.sc.scene==BH_SC_MERGER)bh_merger_fields(f,&s->sf);
 /* Nothing comes out of a mass that nobody published: no mass, no size in km,
  * no seconds, no simulated time. The angle of the shadow from a distance in
  * horizon radii does not depend on the mass and stays. */
 if(s->mass_illustrative){
  f->mass=0.;f->rs_km=0.;f->tg=0.;f->sim_s=-1.;f->time_rate=0.;f->holes_equal=0;
  f->mass_basis[0]=0;
  if(s->mass>0.&&g_b.object&&!bh_object_no_hole(g_b.object)&&!bhc_scene(g_b.sc.scene)&&
     g_b.sc.scene!=BH_SC_BIRTH&&g_b.sc.scene!=BH_SC_BIRTH_NS){
   snprintf(f->mass_estimate,sizeof f->mass_estimate,"%s",bh_mass_estimate_line(g_b.object->preset));
   bh_mass_note(f->mass_note,sizeof f->mass_note,g_b.object->mass_lo_msun,g_b.object->mass_hi_msun);
  }
 }
 /* Stars, gas and a wormhole have no horizon; a birth has one only once its
  * core has fallen in, and a collapse or burst is not said to have one. */
 {const int sc=g_b.sc.scene;const float t=s->sf.gw2[0];
  f->no_horizon=bh_object_no_hole(g_b.object)||bhc_scene(sc)||sc==BH_SC_WINDS||sc==BH_SC_REMNANT||
   sc==BH_SC_TYPE_IA||sc==BH_SC_WORMHOLE||sc==BH_SC_COLLAPSE||sc==BH_SC_GRB||sc==BH_SC_GRB_FAR||
   (sc==BH_SC_BIRTH&&bhb_phase(BHB_C_START,BHB_C_PHASES,t)<=BHB_C_SHOCK)||
   (sc==BH_SC_BIRTH_NS&&bhb_phase(BHB_N_START,BHB_N_PHASES,t)<BHB_N_COLLAPSE);}
 if(f->no_horizon||(bh_scene_birth(g_b.sc.scene)&&s->sf.fx[3]<=0.f))f->has_spin=0;
 if(!f->has_spin){f->spin=0.f;f->spin_basis[0]=0;f->isco_rs=0.f;}
 if(!f->has_disk||!f->has_spin)f->disk_edge_rs=0.f;
 /* Four lines fit a corner: the scene's clock or state comes before the seed. */
 if(bh_cells_only(g_b.sc.scene)&&f->phase[0])f->seed_set=0;
 g_bho_valid=1;
 bh_readout_dump(f);
}

/* The 1 s fps window (the "fps measured over the last second"). Called once
 * per frame, before the scene pass. */
static void bh_telemetry_tick(void){
 double t=now();
 if(g_bho_fps_t<=0.){g_bho_fps_t=t;g_bho_fps_n=0;return;}
 g_bho_fps_n++;
 if(t-g_bho_fps_t>=1.){
  g_bho_fps=(float)((double)g_bho_fps_n/(t-g_bho_fps_t));
  g_bho_fps_ok=1;
  g_bho_fps_t=t;g_bho_fps_n=0;
 }
}

/* The final pass. Nothing at all happens when the toggle is off: no compose,
 * no GL, so the scene pixels are exactly what the engine drew. */
/* Telemetry and the beam query the post-clamp shader observer. One pixel
 * avoids duplicating the camera equations. Live queries are rate limited
 * because readback can stall a tiled GPU. */
static struct{int on,W,H,ss,steps,n,i;double at,fps;char pat[400];GLuint fbo,tex;int fl,fp32,fp16;float*acc,*row;}g_cap;
static void bh_observer_probe(State*s,float mode){
 int camera=mode>1.4f&&mode<1.5f;
 int place=mode>1.2f&&mode<=1.4f;
 if(camera){
#ifdef BH_TOUCH_VIEW
  bh_touch_camera(NULL);
#endif
 }else if(place)s->hole_at[2]=0;
 else{s->observer_R=0;s->observer_lens=0;s->observer_inc=0;}
 if(s->voxel_active){ /* the cell renderer knows its camera: no readback */
  const BhVoxelPoints *v=&s->voxel.points;
  if(!v->ready||v->failed)return;
  if(place)memcpy(s->hole_at,v->hole_at,sizeof s->hole_at);
  else if(g_b.sc.scene!=BH_SC_GALAXY){s->observer_R=v->view_rs;s->observer_lens=v->view_lens;s->observer_inc=v->view_inclination;}
  return;
 }
 GLint target,vp[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);glGetIntegerv(GL_VIEWPORT,vp);
 if(!s->observer_fbo){
  GLint texture,unpack;glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
  glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&unpack);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
  glGenVertexArrays(1,&s->observer_vao);
  glGenFramebuffers(1,&s->observer_fbo);glGenTextures(1,&s->observer_tx);
  glBindTexture(GL_TEXTURE_2D,s->observer_tx);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1,1,0,GL_RGBA,GL_FLOAT,NULL);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->observer_fbo);
  glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->observer_tx,0);
  if(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,1,1,0,GL_RGBA,GL_HALF_FLOAT,NULL);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)unpack);
  glBindTexture(GL_TEXTURE_2D,(GLuint)texture);
 }else glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->observer_fbo);
 if(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
  GLint prev_prog=0,prev_vbo=0,prev_vao=0;
  glGetIntegerv(GL_CURRENT_PROGRAM,&prev_prog);
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&prev_vbo);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&prev_vao);
  glBindVertexArray(s->observer_vao);
  glViewport(0,0,1,1);glUseProgram(s->program);glUniform1f(s->observer_probe,mode);
  glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
  GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST),blend=glIsEnabled(GL_BLEND);
  GLboolean mask[4];glGetBooleanv(GL_COLOR_WRITEMASK,mask);
  if(scissor)glDisable(GL_SCISSOR_TEST);if(blend)glDisable(GL_BLEND);
  glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
  glDrawArrays(GL_TRIANGLES,0,6);
  glColorMask(mask[0],mask[1],mask[2],mask[3]);
  if(scissor)glEnable(GL_SCISSOR_TEST);if(blend)glEnable(GL_BLEND);
  float p[4];
  if(place&&!g_cap.on){
   /* Live, the marker follows the camera every frame, so its probe must not
    * wait for the GPU: read what the frame two before this one left. */
   if(!s->hole_pbo[0]){
    glGenBuffers(3,s->hole_pbo);
    for(int i=0;i<3;i++){glBindBuffer(GL_PIXEL_PACK_BUFFER,s->hole_pbo[i]);glBufferData(GL_PIXEL_PACK_BUFFER,16,NULL,GL_STREAM_READ);}
   }
   GLint read;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
   glBindFramebuffer(GL_READ_FRAMEBUFFER,s->observer_fbo);
   glBindBuffer(GL_PIXEL_PACK_BUFFER,s->hole_pbo[s->hole_frame%3]);
   glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,0);
   if(s->hole_frame>=2){
    glBindBuffer(GL_PIXEL_PACK_BUFFER,s->hole_pbo[(s->hole_frame+1)%3]);
    const float*v=(const float*)glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,16,GL_MAP_READ_BIT);
    if(v){memcpy(s->hole_at,v,16);glUnmapBuffer(GL_PIXEL_PACK_BUFFER);}
   }
   s->hole_frame++;
   glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
   glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);
  }else if(bh_read_draw_pixels(0,0,1,1,GL_FLOAT,p)){
   if(camera){
#ifdef BH_TOUCH_VIEW
    bh_touch_camera(p);
#endif
   }else if(place)memcpy(s->hole_at,p,sizeof p);
   else{s->observer_R=p[0];s->observer_lens=p[1];s->observer_inc=p[2];}
  }
  glUniform1f(s->observer_probe,0);
  glUseProgram((GLuint)prev_prog);glBindBuffer(GL_ARRAY_BUFFER,(GLuint)prev_vbo);
  glBindVertexArray((GLuint)prev_vao);
 }
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)target);glViewport(vp[0],vp[1],vp[2],vp[3]);
}
static void bh_observer_query(State*s){bh_observer_probe(s,1.f);}

/* Diagnostic for the fallback test: force the bake timeout (seconds; 0
 * aborts before the first row) and retry without the 8 s backoff, so a
 * short capture observes both failures and the Schwarzschild fallback.
 * Unset in normal runs. */
/* Pacing target of the adaptive ray-step controller (60 fps). */
#define BH_PACE_TARGET_MS 16.67
static char g_kerr_state[64];
static const char *bh_kerr_force_timeout(void){
 const char *force=getenv("NCZ_BH_KERR_FORCE_TIMEOUT");
 return force&&*force?force:NULL;
}

static int bh_cpu_threads(void){
#ifdef NCZ_SDL
 return SDL_GetNumLogicalCPUCores();
#else
 long n=sysconf(_SC_NPROCESSORS_ONLN);return n>0?(int)n:1;
#endif
}
/* The trajectory table takes 0.4 s on one core of a fast machine, and every
 * launch and every scene change waited for it with a black screen. Its rows are
 * independent: share them among the cores. A thread that cannot start leaves
 * its rows to this one. The table is the same for any number of threads. */
#define BH_TRAJECTORY_THREADS 8
typedef struct{const BhtTable*table;int first,stride,ok;}BhTrajectoryJob;
#ifdef NCZ_SDL
static int SDLCALL bh_trajectory_worker(void*arg)
#else
static void*bh_trajectory_worker(void*arg)
#endif
{
 BhTrajectoryJob*j=arg;j->ok=bht_rows(j->table,j->first,j->stride);return 0;
}
static int bh_trajectory_build(BhtTable*t){
 if(!bht_alloc(t))return 0;
 int n=bh_cpu_threads();if(n>BH_TRAJECTORY_THREADS)n=BH_TRAJECTORY_THREADS;if(n<1)n=1;
 BhTrajectoryJob job[BH_TRAJECTORY_THREADS];
#ifdef NCZ_SDL
 SDL_Thread*th[BH_TRAJECTORY_THREADS]={0};
#else
 pthread_t th[BH_TRAJECTORY_THREADS];
#endif
 int up[BH_TRAJECTORY_THREADS]={0},ok=1;
 for(int i=0;i<n;i++)job[i]=(BhTrajectoryJob){t,i,n,0};
 for(int i=1;i<n;i++){
#ifdef NCZ_SDL
  th[i]=SDL_CreateThread(bh_trajectory_worker,"Trajectories",&job[i]);up[i]=th[i]!=NULL;
#else
  up[i]=pthread_create(&th[i],NULL,bh_trajectory_worker,&job[i])==0;
#endif
 }
 for(int i=0;i<n;i++)if(!up[i])bh_trajectory_worker(&job[i]);
 for(int i=0;i<n;i++){
#ifdef NCZ_SDL
  if(up[i])SDL_WaitThread(th[i],NULL);
#else
  if(up[i])pthread_join(th[i],NULL);
#endif
  ok&=job[i].ok;
 }
 if(!ok)bht_free(t);
 return ok;
}

#ifdef NCZ_SDL
static int SDLCALL bh_kerr_worker(void *arg){
#else
static void *bh_kerr_worker(void *arg){
#endif
 State *s=arg;
 double start=bhk_time();
 double theta=s->kerr.pending_theta;
 double mu=fabs(theta-M_PI/2)<1e-6?0.:cos(theta);
 /* Offline captures bake to completion: a wall-clock budget made the
  * captured image depend on host load. Interactive runs keep the
  * calibrated budget (see bhk_bake). */
 double timeout=s->kerr.capture?-1.:BHK_TIMEOUT;
 const char *force=bh_kerr_force_timeout();
 if(force)timeout=strtod(force,NULL);
 /* bhk_bake returns NULL on budget exhaustion, cancellation or allocation
  * failure and frees its own buffer, so there is nothing to leak here. We
  * publish the result (NULL included) through done; bh_kerr_upload on the
  * main thread treats a NULL atlas as the documented Schwarzschild
  * fallback. A cancellation NULL at shutdown is joined by free_blackhole,
  * which frees the (NULL) data pointer -- equally leak-free. */
 s->kerr.data=bhk_bake(s->kerr.spin,mu,s->kerr.pending_radius,timeout,
                       s->kerr.step_scale,&s->kerr.cancel);
 s->kerr.bake_seconds=bhk_time()-start;
 atomic_store_explicit(&s->kerr.done,1,memory_order_release);
 return 0;
}

enum { BH_KERR_MAX_FAILURES = 2 };

static void bh_kerr_bake_failed(State*s,double t){
 if(++s->kerr.failures>=BH_KERR_MAX_FAILURES){
  s->kerr.radius=0.;
  s->kerr.active=0;
  fprintf(stderr,"[diag] blackhole Kerr disabled for this launch\n");
 }
 s->kerr.next_bake=t+(bh_kerr_force_timeout()?0.:8.);
}

static void bh_kerr_upload(State*s,double t){
#ifdef NCZ_SDL
 SDL_WaitThread(s->kerr.worker,NULL);
#else
 pthread_join(s->kerr.worker,NULL);
#endif
 atomic_store_explicit(&s->kerr.running,0,memory_order_relaxed);
 float *data=s->kerr.data;
 if(!data){
  fprintf(stderr,"[diag] blackhole Kerr bake unavailable (%.1f ms)\n",1000*s->kerr.bake_seconds);
  if(s->kerr.bake_seconds>=BHK_TIMEOUT)s->kerr.step_scale=1.5*BHK_STEP_SCALE;
  bh_kerr_bake_failed(s,t);
  return;
 }
 if(!s->kerr.texture)glGenTextures(1,&s->kerr.texture);
 glActiveTexture(GL_TEXTURE12);
 glBindTexture(GL_TEXTURE_2D_ARRAY,s->kerr.texture);
 glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA32F,BHK_SIZE,BHK_SIZE,BHK_LAYERS,
              0,GL_RGBA,GL_FLOAT,data);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 if(glGetError()==GL_NO_ERROR){
  s->kerr.failures=0;
  s->kerr.radius=s->kerr.pending_radius;
  s->kerr.theta=s->kerr.pending_theta;
  double shape[2];
  bhk_shadow_shape(data,s->kerr.spin,s->kerr.radius,s->kerr.theta,shape);
  s->kerr.width=(float)shape[0];s->kerr.height=(float)shape[1];
  fprintf(stderr,"[diag] blackhole Kerr bake %.1f ms r=%.3f M i=%.2f deg\n",
          1000*s->kerr.bake_seconds,s->kerr.radius,s->kerr.theta*180/M_PI);
 }else{
  s->kerr.radius=0.;
  fprintf(stderr,"[diag] blackhole Kerr texture unavailable\n");
  bh_kerr_bake_failed(s,t);
 }
 free(data);
 s->kerr.data=NULL;
}

static int bh_kerr_match(State*s,double radius,double theta){
 return s->kerr.radius>0. && fabs(radius/s->kerr.radius-1.)<=.02 &&
        fabs(theta-s->kerr.theta)<=M_PI/180.;
}

static void bh_kerr_frame(State*s,int capture,double bt){
 glUniform1i(s->kerr.sampler,12);
 double t=capture?bt:now();
 if(s->kerr.running&&atomic_load_explicit(&s->kerr.done,memory_order_acquire))
  bh_kerr_upload(s,t);
 /* Read the observer only when an atlas request is possible: the 1x1
  * draw plus readback stalls tiled GPUs, so interactive probes ride the
  * bake cadence instead of a 0.5 s timer. Captures probe once per frame
  * time to keep the bake schedule deterministic. The shader re-checks the
  * geometry match per pixel, so a stale CPU match flag cannot draw the
  * wrong atlas; telemetry refreshes it on its own probe. */
 int probe=capture?(!s->kerr.capture_probed||s->kerr.capture_time!=bt):
                   (!s->kerr.running&&t>=s->kerr.next_bake);
 if(probe&&s->kerr.failures<BH_KERR_MAX_FAILURES){
  if(capture){s->kerr.capture_time=bt;s->kerr.capture_probed=1;}
  bh_observer_probe(s,3.f);
  double radius=2*s->observer_R, theta=s->observer_inc*M_PI/180.;
  if(!s->kerr.running && radius>=6.4 && !bh_kerr_match(s,radius,theta) &&
     t>=s->kerr.next_bake){
   s->kerr.pending_radius=radius;
   s->kerr.pending_theta=theta;
   s->kerr.next_bake=t+2.;
   atomic_store_explicit(&s->kerr.done,0,memory_order_relaxed);
#ifdef NCZ_SDL
   s->kerr.worker=SDL_CreateThread(bh_kerr_worker,"Kerr bake",s);
   int created=s->kerr.worker!=NULL;
#else
   int created=pthread_create(&s->kerr.worker,NULL,bh_kerr_worker,s)==0;
#endif
   atomic_store_explicit(&s->kerr.running,created,memory_order_relaxed);
   /* Offline captures join the bake synchronously (it runs unbounded),
    * so the atlas is ready on the requesting frame and the capture never
    * depends on thread scheduling. */
   /* A failed creation is not retried in a tight loop: bh_kerr_bake_failed
    * counts it, backs the next attempt off by 8 s, and after
    * BH_KERR_MAX_FAILURES the probe gate above stops asking entirely. */
   if(!created)bh_kerr_bake_failed(s,t);
   else if(capture)bh_kerr_upload(s,t);
  }else if(!capture)s->kerr.next_bake=t+2.;
  s->kerr.active=bh_kerr_match(s,radius,theta);
 }
 glActiveTexture(GL_TEXTURE12);
 glBindTexture(GL_TEXTURE_2D_ARRAY,s->kerr.texture);
 glUniform2f(s->kerr.geometry,(float)s->kerr.radius,(float)s->kerr.theta);
}

/* The camera as the shader resolved it: radius in r_s, lens, and the angle in
 * degrees from the disk's normal, which is the spin axis. One pixel, five
 * times a second, read at the next sample so the frame does not wait: this
 * sample writes buffer samples&1 and maps the other, which the sample before
 * wrote 0.2 s ago. The probe returns before the shader reads any texture, and
 * no texture unit or binding changes here. */
static void bh_kerr_sample(State*s){
 if(!s->observer_fbo){bh_observer_probe(s,1.f);return;}
 GLint target,read,vp[4],prog,vbo,vao,pack;
 glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
 glGetIntegerv(GL_VIEWPORT,vp);glGetIntegerv(GL_CURRENT_PROGRAM,&prog);
 glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&vbo);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
 glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
 if(!s->kerr.pbo[0]){
  glGenBuffers(2,s->kerr.pbo);
  for(int i=0;i<2;i++){glBindBuffer(GL_PIXEL_PACK_BUFFER,s->kerr.pbo[i]);glBufferData(GL_PIXEL_PACK_BUFFER,16,NULL,GL_STREAM_READ);}
 }
 glBindVertexArray(s->observer_vao);
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->observer_fbo);
 glViewport(0,0,1,1);glUseProgram(s->program);glUniform1f(s->observer_probe,1.f);
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST),blend=glIsEnabled(GL_BLEND);
 GLboolean mask[4];glGetBooleanv(GL_COLOR_WRITEMASK,mask);
 if(scissor)glDisable(GL_SCISSOR_TEST);if(blend)glDisable(GL_BLEND);
 glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
 glDrawArrays(GL_TRIANGLES,0,6);
 glColorMask(mask[0],mask[1],mask[2],mask[3]);
 if(scissor)glEnable(GL_SCISSOR_TEST);if(blend)glEnable(GL_BLEND);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,s->observer_fbo);
 glBindBuffer(GL_PIXEL_PACK_BUFFER,s->kerr.pbo[s->kerr.samples&1]);
 glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,0);
 if(s->kerr.samples){
  glBindBuffer(GL_PIXEL_PACK_BUFFER,s->kerr.pbo[(s->kerr.samples+1)&1]);
  const float*v=(const float*)glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,16,GL_MAP_READ_BIT);
  if(v){memcpy(s->kerr.seen,v,sizeof s->kerr.seen);glUnmapBuffer(GL_PIXEL_PACK_BUFFER);}
 }
 s->kerr.samples++;
 glUniform1f(s->observer_probe,0);
 glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)pack);
 glUseProgram((GLuint)prog);glBindBuffer(GL_ARRAY_BUFFER,(GLuint)vbo);glBindVertexArray((GLuint)vao);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)target);glViewport(vp[0],vp[1],vp[2],vp[3]);
}

const char *ncz_bh_kerr_state(void){return g_kerr_state;}

/* --kerr=auto while running live: a table only for a still view in which the
 * spin can be seen, on a cool device that holds its frame rate. Anything else
 * dissolves back to the bending without spin. */
static void bh_kerr_auto_frame(State*s,int render_h){
 double t=now();
 if(s->kerr.running&&atomic_load_explicit(&s->kerr.done,memory_order_acquire))
  bh_kerr_upload(s,t);
 if(t-s->kerr.sample_at>=.2||t<s->kerr.sample_at){s->kerr.sample_at=t;bh_kerr_sample(s);}
 BhKerrIn in={0};
 in.now=t;in.spin=s->kerr.spin;
 in.radius=2.*s->kerr.seen[0];
 in.theta=s->kerr.locked>=0.?s->kerr.locked:s->kerr.seen[2]*M_PI/180.;
 double zoom=1.;
 /* Only a touch build lets the viewer turn the view; it is seen at once. Any
  * motion of the scene's own camera shows in the samples. */
#ifdef BH_TOUCH_VIEW
 float turn[BH_TOUCH_FLOATS];bh_touch_view(turn);
 in.turned=memcmp(turn,s->kerr.turn,sizeof turn)!=0;
 memcpy(s->kerr.turn,turn,sizeof turn);
 zoom=turn[2];
#endif
 in.shadow_px=.5*render_h*s->kerr.seen[1]*zoom*bhka_shadow_width(in.radius);
 double budget=(double)ncz_time_offset_budget_ns()/1e6;
 in.target_ms=budget>BH_PACE_TARGET_MS?budget:BH_PACE_TARGET_MS;
 in.hot=g_heat.level>=BHT_WARM;
 /* The shader reads a table up to eight times these limits, so the frame it
  * takes to notice a change is never cut off; the gate lets go well before. */
 in.have_table=in.radius>0.&&bh_kerr_match(s,in.radius,in.theta);
 int bake=bhka_step(&s->kerr.gate,&in);
 if(bake&&!s->kerr.running&&s->kerr.failures<BH_KERR_MAX_FAILURES&&in.radius>=6.4&&t>=s->kerr.next_bake){
  s->kerr.pending_radius=in.radius;
  s->kerr.pending_theta=in.theta;
  s->kerr.next_bake=t+2.;
  atomic_store_explicit(&s->kerr.done,0,memory_order_relaxed);
#ifdef NCZ_SDL
  s->kerr.worker=SDL_CreateThread(bh_kerr_worker,"Kerr bake",s);
  int created=s->kerr.worker!=NULL;
#else
  int created=pthread_create(&s->kerr.worker,NULL,bh_kerr_worker,s)==0;
#endif
  atomic_store_explicit(&s->kerr.running,created,memory_order_relaxed);
  if(!created)bh_kerr_bake_failed(s,t);
 }
 double mix=s->kerr.radius>0.?s->kerr.gate.mix:0.;
 s->kerr.active=mix>=.5;
 const char*state=s->kerr.failures>=BH_KERR_MAX_FAILURES?"off: the spin table could not be built":
                  bhka_name(s->kerr.gate.why);
 /* Compared as text: a failed bake changes the state and not the gate's reason. */
 if(strcmp(g_kerr_state,state)){
  snprintf(g_kerr_state,sizeof g_kerr_state,"%s",state);
  fprintf(stderr,"[diag] blackhole kerr auto: %s (frame %.1f of %.1f ms, shadow shift %.1f px)\n",
          state,s->kerr.gate.frame_ms,in.target_ms,bhka_shift_px(in.spin,in.theta,in.shadow_px));
 }
 glUniform2f(s->kerr.blend,(float)mix,s->kerr.locked>=0.?.5f:1.f);
 glUniform1i(s->kerr.sampler,12);
 glActiveTexture(GL_TEXTURE12);
 glBindTexture(GL_TEXTURE_2D_ARRAY,s->kerr.texture);
 glUniform2f(s->kerr.geometry,(float)s->kerr.radius,(float)s->kerr.theta);
}

static float g_sample_peak=-1.f;
/* What is behind one block of text. A plain glReadPixels waits for the GPU to
 * finish all it has queued, which showed as a long frame at every sample, so a
 * live frame reads into a pixel buffer and takes the answer on a later call. */
typedef struct{GLuint pbo;GLsync fence;int w,h;size_t size;}BhSample;
static BhSample g_hud_sample_at[BHH_MAX_BLOCKS],g_corner_sample_at[BHO_QINKS],g_mark_sample_at[2];
/* The luminance asked for by the last call, or -1 if there is none yet; asks
 * for the rectangle's next one. */
static float bh_sample_async(BhSample *q,int x,int y,int rw,int rh){
 float lum=-1.f;
 if(q->fence){
  GLenum done=glClientWaitSync(q->fence,0,0);
  if(done==GL_TIMEOUT_EXPIRED)return -1.f;
  glDeleteSync(q->fence);q->fence=0;
  if(done!=GL_WAIT_FAILED){
   GLint bound;glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&bound);
   glBindBuffer(GL_PIXEL_PACK_BUFFER,q->pbo);
   const unsigned char *px=glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,(GLsizeiptr)q->w*q->h*4,GL_MAP_READ_BIT);
   if(px){
    lum=bho_grid_luminance(px,q->w,q->h);g_sample_peak=bho_grid_peak(px,q->w,q->h);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
   }
   glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)bound);
  }
 }
 size_t size=(size_t)rw*rh*4;
 if(!q->pbo)glGenBuffers(1,&q->pbo);
 if(size!=q->size){
  GLint bound;glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&bound);
  glBindBuffer(GL_PIXEL_PACK_BUFFER,q->pbo);
  glBufferData(GL_PIXEL_PACK_BUFFER,(GLsizeiptr)size,NULL,GL_STREAM_READ);
  glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)bound);
  q->size=size;
 }
 if(bh_read_draw_to(x,y,rw,rh,GL_UNSIGNED_BYTE,q->pbo,NULL)){
  q->w=rw;q->h=rh;q->fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
 }
 return lum;
}
static void bh_sample_release(BhSample *q,int n){
 for(int i=0;i<n;i++){
  if(q[i].fence)glDeleteSync(q[i].fence);
  if(q[i].pbo)glDeleteBuffers(1,&q[i].pbo);
  memset(&q[i],0,sizeof q[i]);
 }
}
/* Read the clipped glyph rectangle. Sample the centres of equal grid cells.
 * q holds this block's read between calls; a capture waits for its own. */
static float bh_telemetry_sample_corner(const bho_block *blk,int w,int h,const float *scene,BhSample *q) {
 g_sample_peak=-1.f;
 if(!blk||blk->w<=0||blk->h<=0||w<=0||h<=0)return -1.f;
 GLint vp[4];
 glGetIntegerv(GL_VIEWPORT,vp);
 int x=fmax(vp[0],fmax(0,floor(blk->x)));
 int y=fmax(vp[1],fmax(0,h-ceil(blk->y+blk->h)));
 int rw=fmin(vp[0]+vp[2],fmin(w,ceil(blk->x+blk->w)))-x;
 int rh=fmin(vp[1]+vp[3],fmin(h,h-floor(blk->y)))-y;
 if(rw<=0||rh<=0||(size_t)rw>SIZE_MAX/4/(size_t)rh)return -1.f;
 /* Captures draw ink on transparent black, not on the averaged scene. */
 if(scene){
  unsigned char grid[8*8*4];
  int nx=rw<8?rw:8,ny=rh<8?rh:8;
  for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
   int sx=x+(2*i+1)*rw/(2*nx),sy=y+(2*j+1)*rh/(2*ny);
   const float *p=scene+3*((size_t)sy*w+sx);
   for(int c=0;c<3;c++)grid[4*(j*nx+i)+c]=(unsigned char)(255.f*fminf(1.f,fmaxf(0.f,p[c]))+.5f);
  }
  g_sample_peak=bho_grid_peak(grid,nx,ny);
  return bho_grid_luminance(grid,nx,ny);
 }
 if(q&&!g_cap.on)return bh_sample_async(q,x,y,rw,rh);
 unsigned char *px=malloc((size_t)rw*rh*4);
 if(!px)return -1.f;
 float lum=-1.f;
 if(bh_read_draw_pixels(x,y,rw,rh,GL_UNSIGNED_BYTE,px))
{lum=bho_grid_luminance(px,rw,rh);g_sample_peak=bho_grid_peak(px,rw,rh);}
 free(px);
 return lum;
}
static GLuint comp(GLenum t,const char*x);
static GLuint g_plate_prog;
static GLint g_plate_rect,g_plate_col;
static GLint g_plate_ring;
static float g_plate_shape[3];   /* half box, outer and inner radius in pixels; 0 = a plain plate */
static void bh_draw_plate(float x,float y,float pw,float ph,int w,int h,const float rgb[3],float alpha){
 if(alpha<=0.f||w<1||h<1)return;
 if(!g_plate_prog){
  static const char*vs="#version 300 es\nuniform vec4 r;out vec2 q;void main(){vec2 c=vec2(float(gl_VertexID&1),float((gl_VertexID>>1)&1));q=2.*c-1.;gl_Position=vec4(mix(r.xy,r.zw,c),0.,1.);}\n";
  static const char*fs="#version 300 es\nprecision highp float;uniform vec4 col;uniform vec3 ring;in vec2 q;out vec4 o;void main(){o=col;if(ring.x>0.){float d=length(q)*ring.x;o.a*=clamp(ring.y-d+.5,0.,1.)*clamp(d-ring.z+.5,0.,1.);}}\n";
  GLuint a=comp(GL_VERTEX_SHADER,vs),b=comp(GL_FRAGMENT_SHADER,fs);
  if(!a||!b){g_plate_prog=0;if(a)glDeleteShader(a);if(b)glDeleteShader(b);return;}
  g_plate_prog=glCreateProgram();glAttachShader(g_plate_prog,a);glAttachShader(g_plate_prog,b);glLinkProgram(g_plate_prog);
  glDeleteShader(a);glDeleteShader(b);
  g_plate_rect=glGetUniformLocation(g_plate_prog,"r");g_plate_col=glGetUniformLocation(g_plate_prog,"col");g_plate_ring=glGetUniformLocation(g_plate_prog,"ring");
 }
 GLint prev=0;glGetIntegerv(GL_CURRENT_PROGRAM,&prev);
 GLboolean blend=glIsEnabled(GL_BLEND);
 GLint sr,dr,sa,da;
 glGetIntegerv(GL_BLEND_SRC_RGB,&sr);glGetIntegerv(GL_BLEND_DST_RGB,&dr);
 glGetIntegerv(GL_BLEND_SRC_ALPHA,&sa);glGetIntegerv(GL_BLEND_DST_ALPHA,&da);
 glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glUseProgram(g_plate_prog);
 glUniform4f(g_plate_rect,x/w*2.f-1.f,1.f-(y+ph)/h*2.f,(x+pw)/w*2.f-1.f,1.f-y/h*2.f);
 glUniform4f(g_plate_col,rgb[0],rgb[1],rgb[2],alpha);
 glUniform3fv(g_plate_ring,1,g_plate_shape);
 glDrawArrays(GL_TRIANGLE_STRIP,0,4);
 glUseProgram((GLuint)prev);
 glBlendFuncSeparate((GLenum)sr,(GLenum)dr,(GLenum)sa,(GLenum)da);
 if(!blend)glDisable(GL_BLEND);
}
static void bh_draw_plates(const bho_layout*l,const bho_ink*ink,const bho_ink*pk,int w,int h){
 if(!l||l->n<1||!ink)return;
 static const float dk[3]={0.f,0.f,0.f},lt[3]={1.f,.9f,.7f};
 float x0=l->b[0].x,x1=l->b[0].x+l->b[0].w,y0=l->b[0].y,y1=l->b[0].y+l->b[0].h;
 for(int i=1;i<l->n;i++){
  const bho_block*b=&l->b[i];
  if(b->x<x0)x0=b->x;
  if(b->x+b->w>x1)x1=b->x+b->w;
  if(b->y<y0)y0=b->y;
  if(b->y+b->h>y1)y1=b->y+b->h;
 }
 float pad=(float)l->b[0].px*0.6f;
 bh_draw_plate(x0-pad,y0-pad,x1-x0+2.f*pad,y1-y0+2.f*pad,w,h,ink->dark?lt:dk,bho_plate_alpha(pk&&pk->valid?&(bho_ink){pk->avg,ink->dark,1}:ink));
}
static int bh_words_draw(const bho_layout*l,int w,int h,const int dark[BHO_QINKS],int run);
static int bh_title_shows(const char*name);
static int bh_words_marquee(const bho_layout*l,int w,int h,const int dark[BHO_QINKS]);
static void bh_draw_outlined(const bho_layout*l,int w,int h,const int dark[BHO_QINKS]){
 if(!l||l->n<1)return;
 /* The classic readout style keeps its bitmap corners. */
 if(l->font==BHO_FONT_HUD&&l!=&g_bho_lay&&bh_words_draw(l,w,h,dark,0))return;
 int inv[BHO_QINKS];
 for(int q=0;q<BHO_QINKS;q++)inv[q]=!(dark&&dark[q]);
 int fh=bho_font_height(l->font),r=1;
 for(int i=0;i<l->n;i++){int sc=fh>0?l->b[i].px/fh:1;if(sc>r)r=sc;}
 static const int o[8][2]={{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
 bho_layout t=*l;
 for(int k=0;k<8;k++){
  for(int i=0;i<l->n;i++){t.b[i].x=l->b[i].x+(float)(o[k][0]*r);t.b[i].y=l->b[i].y+(float)(o[k][1]*r);}
  bho_draw_ink(&t,w,h,inv);
 }
 bho_draw_ink(l,w,h,dark);
}
#define BH_FACT_SECONDS 12.0
#define BH_MARQUEE_CPS 7.0   /* marquee speed, characters per real second */
#define BH_MARQUEE_FACTS 2   /* general facts shown between two marquee passes */
static int g_fact_marquee;static float g_marq_x0,g_marq_x1;
/* Wall-clock seconds since the shown object's marquee first drew: the scroll
 * never follows the scene clock, which runs at the animation speed, and it
 * starts again from the right edge whenever the object changes. */
static double bh_marquee_clock(void){
 static double t0=-1.;static const bh_object*shown;
 /* A still has no wall-clock history: read the ticker at the capture's own
  * elapsed time, so it is repeatable and matches the screen at that moment. */
 if(g_cap.on)return (g_cap.at+g_cap.i/g_cap.fps)/(g_b.speed>0?g_b.speed:1);
 double t=now();
 if(t0<0||shown!=g_b.object){t0=t;shown=g_b.object;}
 return t-t0;
}
static const char*bh_marquee_text(void){
 return !g_b.facts?NULL:bhc_scene(g_b.sc.scene)&&g_b.object?bhc_about(g_b.sc.scene):bh_object_about(g_b.object);
}
/* Whether the marquee text already holds this line, with or without the
 * object's name in front. The first letter differs in case between the two. */
static int bh_in_marquee(const char*line){
 const char*about=bh_marquee_text();
 if(!about||!g_b.object)return 0;
 size_t n=strlen(g_b.object->name);
 if(!strncmp(line,g_b.object->name,n)&&line[n]==':'){line+=n+1;while(*line==' ')line++;}
 return line[0]&&strstr(about,line+1)!=NULL;
}
/* The fact engine (blackhole_factengine.h): a pool for the object on screen and a seeded
 * scheduler that never repeats a fact until the eligible ones are used up, prefers facts
 * that belong to the shot on screen and keeps to the length budget of this layout. */
static bhf_pool g_fpool;static bhf_sched g_fsched;
static const bh_object*g_fpool_obj;static int g_fpool_ready,g_fact_phase;
static int g_fact_slot=-1,g_fact_w,g_fact_h,g_fact_sw,g_fact_sh,g_fact_tele,g_fact_ph_seen=-1;
static float g_fact_avail;
static bho_layout g_fact_lay;
static void bh_fact_prepare(void){
 if(g_fpool_ready&&g_fpool_obj==g_b.object)return;
 bhf_pool_build(&g_fpool,g_b.object);
 bhf_sched_init(&g_fsched,g_b.seed?g_b.seed:(uint32_t)time(NULL));
 g_fpool_obj=g_b.object;g_fpool_ready=1;g_fact_slot=-1;
}
static float bh_fact_avail(int w,int h){
 return g_b.telemetry&&bh_hud_style()!=BHH_OFF?bho_bottom_band(&g_bho_lay,w,h):0.f;
}
static void bh_fact_update(int w,int h,double bt){
 bh_fact_prepare();
 int slot=bt>0?(int)(bt/BH_FACT_SECONDS):0;
 float avail=bh_fact_avail(w,h);
 int tele=g_b.telemetry?1:0;
 /* A catalog object on screen: its marquee (name fixed at the left, the
  * record scrolling) runs one full pass, then BH_MARQUEE_FACTS general facts
  * follow, then the marquee again. */
 int mq_facts=0;
 if(bh_marquee_text()&&!(tele&&avail<=0.f)){
  bho_layout probe;long cyc=0;
  if(bho_marquee_layout(&probe,g_b.object->name,bh_marquee_text(),w,h,avail,0,NULL,NULL,&cyc)==0&&cyc>0){
   double pass=(double)cyc/BH_MARQUEE_CPS,period=pass+(bhb_scene(g_b.sc.scene)?0:BH_MARQUEE_FACTS)*BH_FACT_SECONDS;
   double c=bh_marquee_clock(),ph=fmod(c,period);
   if(ph<pass){
    g_fact_lay.n=0;
    g_fact_marquee=bho_marquee_layout(&g_fact_lay,g_b.object->name,bh_marquee_text(),w,h,avail,
                                      BH_MARQUEE_CPS*ph,&g_marq_x0,&g_marq_x1,NULL)==0;
    g_fact_slot=-1;   /* rebuilt every frame while it scrolls */
    return;
   }
   mq_facts=1;
   slot=(int)(c/period)*BH_MARQUEE_FACTS+(int)((ph-pass)/BH_FACT_SECONDS);
  }
 }
 if(slot==g_fact_slot&&w==g_fact_w&&h==g_fact_h&&g_ovl_sw==g_fact_sw&&g_ovl_sh==g_fact_sh&&tele==g_fact_tele&&avail==g_fact_avail&&g_fact_phase==g_fact_ph_seen)return;
 g_fact_ph_seen=g_fact_phase;g_fact_slot=slot;g_fact_w=w;g_fact_h=h;g_fact_sw=g_ovl_sw;g_fact_sh=g_ovl_sh;g_fact_tele=tele;g_fact_avail=avail;
 g_fact_lay.n=0;
 if(tele&&avail<=0.f)return;
 g_fact_marquee=0;
 if(bhc_scene(g_b.sc.scene)){bho_fact_layout(&g_fact_lay,bhc_fact(g_b.sc.scene,slot),w,h,avail);return;}
 /* Short facts: even slots carry the line for the shot on screen (or the object caption), odd
  * slots a did-you-know fact, the object's own first. Each is drawn from the scheduler, which
  * never repeats one before the eligible ones are used up; one that does not fit this
  * surface counts as shown and the next is tried. */
 bhf_budget bud=bhf_budget_for(BHF_SINGLE,bhf_aspect_of(w,h));
 bhf_kind kinds[2]={(slot&1)?BHF_K_DYK:BHF_K_CAPTION,(slot&1)?BHF_K_CAPTION:BHF_K_DYK};
 /* A true-size dive is about one hole: no facts about other objects. */
 if(g_b.sc.scene==BH_SC_GALAXY&&g_b.sc.gal_true)kinds[0]=kinds[1]=BHF_K_CAPTION;
 for(int ki=0;ki<2;ki++){
  for(int tries=0;tries<8;tries++){
   int idx=bhf_pick_slot(&g_fsched,&g_fpool,kinds[ki],slot,(bhf_phase)g_fact_phase,bud.caption_chars);
   if(idx<0)break;
   if(mq_facts&&bh_in_marquee(g_fpool.items[idx].text))continue;
   if(bho_fact_layout(&g_fact_lay,g_fpool.items[idx].text,w,h,avail)==0)return;
   bhf_reject(&g_fsched,kinds[ki],idx);
  }
 }
}
static bho_ink g_bhf_ink;
static bho_ink g_bhp_pk,g_bhf_pk,g_bho_pk[BHO_QINKS];
static bho_block bh_union_block(const bho_layout*l){
 bho_block u;memset(&u,0,sizeof u);
 if(!l||l->n<1)return u;
 float x0=l->b[0].x,x1=l->b[0].x+l->b[0].w,y0=l->b[0].y,y1=l->b[0].y+l->b[0].h;
 for(int i=1;i<l->n;i++){
  const bho_block*b=&l->b[i];
  if(b->x<x0)x0=b->x;
  if(b->x+b->w>x1)x1=b->x+b->w;
  if(b->y<y0)y0=b->y;
  if(b->y+b->h>y1)y1=b->y+b->h;
 }
 u.x=x0;u.y=y0;u.w=x1-x0;u.h=y1-y0;
 return u;
}
/* A host saving a picture: the website line is the only text, as its mark. */
int g_bh_host_mark_only;
/* A host that wants the website line on the picture while nothing else is on
 * it, or in a picture being saved: 1, or 2 to lift it clear of a phone's lock
 * screen buttons. The promo setting is not needed for it. */
int g_bh_host_mark_show;
static void bh_draw_promo(int w,int h,double bt,const float *scene){
 if(w<1||h<1)return;
 int facts=g_b.facts?1:0;
 static int marked,read;
 int want=g_bh_host_mark_only?g_bh_host_mark_only:g_bh_host_mark_show;
 int readouts=g_b.telemetry&&!g_bh_host_mark_only;
 if(marked!=want||read!=readouts){marked=want;read=readouts;g_bhp_w=0;}
 if(w!=g_bhp_w||h!=g_bhp_h||g_ovl_sw!=g_bhp_sw||g_ovl_sh!=g_bhp_sh||facts!=g_bhp_facts){
  g_bhp_w=w;g_bhp_h=h;g_bhp_sw=g_ovl_sw;g_bhp_sh=g_ovl_sh;g_bhp_facts=facts;
  /* A picture saved on a phone held upright may become a lock screen, whose
   * buttons and Focus pill take the bottom eighth: the mark sits above them.
   * The host says so (mode 2), by idiom and size class: a folding phone's
   * outer screen is not phone-shaped. Upright, the readouts' dial takes the
   * lower left: with readouts on the mark keeps right. */
  if(bho_mark_place(&g_bhp_lay,w,h,facts?bho_fact_lift(w,h):0.f,marked,readouts))g_bhp_lay.n=0;
 }
 if(g_bhp_lay.n<1)return;
 if(facts)bh_fact_update(w,h,bt);
 int pd[BHO_QINKS]={0},fd[BHO_QINKS]={0};
 /* What the fact line covers: the run of the marquee is wider than its band. */
 bho_block band=bh_union_block(&g_fact_lay);
 if(g_fact_marquee&&g_fact_lay.n>0){
  band.x=g_fact_lay.n==2?g_fact_lay.b[0].x:g_marq_x0;
  band.w=g_marq_x1-band.x;
 }
 if(g_b.telemetry_contrast){
  float dt=BHO_CONTRAST_DT;
  if(bho_contrast_tick(&g_bhp_init,&g_bhp_t,bt,&dt)){
   float lum=bh_telemetry_sample_corner(&g_bhp_lay.b[0],w,h,scene,&g_mark_sample_at[0]);
   if(lum>=0.f){bho_contrast_feed(&g_bhp_ink,lum,dt);if(g_sample_peak>=0.f)bho_contrast_feed(&g_bhp_pk,g_sample_peak,dt);}
   if(facts&&g_fact_lay.n>0){
    lum=bh_telemetry_sample_corner(&band,w,h,scene,&g_mark_sample_at[1]);
    if(lum>=0.f){bho_contrast_feed(&g_bhf_ink,lum,dt);if(g_sample_peak>=0.f)bho_contrast_feed(&g_bhf_pk,g_sample_peak,dt);}
   }
  }
  pd[BHO_Q_PROMO]=g_bhp_ink.valid?g_bhp_ink.dark:0;
  fd[BHO_Q_PROMO]=g_bhf_ink.valid?g_bhf_ink.dark:0;
 }
 if(g_b.telemetry_contrast){
  bh_draw_plates(&g_bhp_lay,&g_bhp_ink,&g_bhp_pk,w,h);
  if(facts&&g_fact_lay.n>0){
   bho_layout plate;memset(&plate,0,sizeof plate);
   plate.n=1;plate.b[0]=band;plate.b[0].px=g_fact_lay.b[0].px;
   bh_draw_plates(&plate,&g_bhf_ink,&g_bhf_pk,w,h);
  }
 }
 bh_draw_outlined(&g_bhp_lay,w,h,pd);
 if(facts&&g_fact_lay.n>0){
  if(g_fact_marquee){
   /* Fixed name (when there is one), then the scrolling text clipped to its band. */
   bho_layout name=g_fact_lay,run=g_fact_lay;
   name.n=1;run.b[0]=g_fact_lay.b[g_fact_lay.n-1];run.n=1;
   if(g_fact_lay.n==2&&!bh_title_shows(g_b.object?g_b.object->name:NULL))bh_draw_outlined(&name,w,h,fd);
   if(run.font!=BHO_FONT_HUD||!bh_words_marquee(&run,w,h,fd)){
    bho_clip(g_marq_x0,g_marq_x1);
    bh_draw_outlined(&run,w,h,fd);
    bho_clip_none();
   }
  }else bh_draw_outlined(&g_fact_lay,w,h,fd);
 }
}
#include "bh_compact_hud.h"
/* Names on the parts of the colliding-wind scene, each with a short leader.
 * A name that would cover a readout or another name is left out. */
static void bh_draw_wind_names(State*s,int w,int h){
 const BhVoxelPoints*v=&s->voxel.points;
 static const char*const name[4]={"Star: stronger wind","Star: weaker wind","Shock front: winds collide","Dust (false color)"};
 static const float side[4][2]={{1.f,-1.f},{1.f,1.f},{-1.f,1.f},{1.f,-1.f}}; /* right/left, up/down */
 static const float white[3]={.92f,.95f,1.f},black[3]={0.f,0.f,0.f};
 int font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic")?BHO_FONT_CLASSIC:BHO_FONT_HUD;
 int lo=w<h?w:h,fh=bho_font_height(font),fw=bho_font_width(font),sc=bho_glyph_scale(lo,fh,font==BHO_FONT_HUD);
 float px=(float)sc,margin=bho_margin_edge(lo,BHO_LEFT),right_margin=bho_margin_edge(lo,BHO_RIGHT),box[4][4];int n=0;
 for(int i=0;i<v->mark_n&&i<4;i++){
  if(fabsf(v->mark[i][0])>.96f||fabsf(v->mark[i][1])>.92f)continue;
  float x=.5f*w*(1.f+v->mark[i][0]),y=.5f*h*(1.f-v->mark[i][1]);
  bho_layout l;memset(&l,0,sizeof l);l.font=font;l.n=1;
  bho_block*b=&l.b[0];
  b->q=BHO_Q_TL;b->px=fh*sc;b->max_chars=BHO_MAX_CHARS;b->line_count=1;
  snprintf(b->lines[0],sizeof b->lines[0],"%s",name[i]);
  int len=(int)strlen(name[i]);
  b->w=(float)((len-1)*(fw+(font==BHO_FONT_CLASSIC?1:2))*sc+fw*sc);b->h=(float)(fh*sc);
  float reach=.045f*lo,ex=x+side[i][0]*reach,ey=y+side[i][1]*reach;
  float left=side[i][0]>0.f?ex+3.f*px:ex-3.f*px-b->w;
  if(left<margin)left=margin;
  if(left+b->w>w-right_margin)left=w-right_margin-b->w;
  ex=side[i][0]>0.f?left-3.f*px:left+b->w+3.f*px; /* meet the name where it ended up */
  b->x=roundf(left);b->y=roundf(ey-.5f*b->h);
  float want=b->y;
  if(b->y<margin||b->y+b->h>.86f*h||!bh_hud_clear_label(b,h)||fabsf(b->y-want)>1.f)continue;
  int hit=0;
  for(int k=0;k<n;k++)if(b->x<box[k][2]&&b->x+b->w>box[k][0]&&b->y<box[k][3]&&b->y+b->h>box[k][1])hit=1;
  if(hit)continue;
  box[n][0]=b->x-4.f*px;box[n][1]=b->y-2.f*px;box[n][2]=b->x+b->w+4.f*px;box[n][3]=b->y+b->h+2.f*px;n++;
  /* leader: a slanted run of dots from the part to its name, dark casing first */
  for(int pass=0;pass<2;pass++)for(int k=2;k<=12;k++){
   float t=k/12.f,dx=x+(ex-x)*t,dy=y+(ey-y)*t,d=(pass?1.f:2.f)*px;
   bh_draw_plate(dx-.5f*d,dy-.5f*d,d,d,w,h,pass?white:black,pass?.9f:.55f);
  }
  bh_draw_outlined(&l,w,h,NULL);
 }
}
/* The scale reference of the scenes whose subject is a flow and not a hole:
 * the orbit of Neptune against one turn of the jets or of the dust. */
static void bh_draw_turn_marker(State*s,int w,int h){
 if(!g_b.scale_reference||w<64||h<64)return;
 const BhVoxelPoints*v=&s->voxel.points;
 int variant=bh_binary_variant();
 if(!v->ready||!(v->view_unit>0.f))return;
 int shells=g_b.sc.scene==BH_SC_WINDS&&variant;
 double fit=bhx_turn_km(g_b.sc.scene,variant)/(2.*BH_NEPTUNE_KM);
 int font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic")?BHO_FONT_CLASSIC:BHO_FONT_HUD;
 int lo=w<h?w:h,fh=bho_font_height(font),fw=bho_font_width(font),sc=bho_glyph_scale(lo,fh,font==BHO_FONT_HUD);
 float px=(float)sc,margin=bho_margin_edge(lo,BHO_LEFT);
 float turn=.5f*h*v->view_unit*bhx_turn_units(g_b.sc.scene),ring=(float)(.5*turn/fit);
 static const float amber[3]={1.f,.78f,.36f},ice[3]={.72f,.95f,1.f},black[3]={0.f,0.f,0.f};
 bho_layout l;memset(&l,0,sizeof l);
 l.font=font;l.n=1;
 bho_block*b=&l.b[0];
 b->q=BHO_Q_TL;b->px=fh*sc;b->max_chars=BHO_MAX_CHARS;
 snprintf(b->lines[b->line_count++],sizeof b->lines[0],"SOLAR SYSTEM TO SCALE");
 snprintf(b->lines[b->line_count++],sizeof b->lines[0],ring>=2.5f*px?"ring = Neptune's orbit":"dot = Neptune's orbit");
 snprintf(b->lines[b->line_count++],sizeof b->lines[0],shells?(fit>=9.95?"%.0f fit in one shell gap":"%.1f fit in one shell gap"):
   (fit>=9.95?"%.0f fit along one turn":"%.1f fit along one turn"),fit);
 snprintf(b->lines[b->line_count++],sizeof b->lines[0],shells?"bar = one shell gap":"bar = one turn");
 int longest=0;
 for(int i=0;i<b->line_count;i++){int n=(int)strlen(b->lines[i]);if(n>longest)longest=n;}
 b->w=(float)((longest-1)*(fw+(font==BHO_FONT_CLASSIC?1:2))*sc+fw*sc);
 b->h=(float)((b->line_count-1)*(fh+BHO_LINE_GAP)*sc+fh*sc);
 b->x=margin;b->y=roundf(.27f*h);
 /* Ring and bar stand under the label and need clear room with it. The near
  * view, where they would run into the picture, goes without. */
 float half=ring+2.f*px,drop=fmaxf(half,6.f*px)+10.f*px,x=margin+fmaxf(half,3.f*px);
 if(half>.12f*h||turn>.42f*w)return;
 float words=b->h;
 b->h=words+drop+fmaxf(half,4.f*px);
 if(!bh_hud_clear_label(b,h))return;
 b->h=words;
 float y=b->y+words+drop;
 bh_draw_plate(margin-px,y-1.5f*px,turn+2.f*px,3.f*px,w,h,black,.5f);
 bh_draw_plate(margin,y-.5f*px,turn,px,w,h,amber,.9f);
 for(int i=0;i<2;i++)bh_draw_plate(margin+(i?turn-px:0.f),y-4.f*px,px,8.f*px,w,h,amber,.9f);
 g_plate_shape[0]=half;g_plate_shape[1]=fmaxf(ring,1.25f*px);g_plate_shape[2]=fmaxf(ring-fmaxf(px,.06f*ring),0.f);
 bh_draw_plate(x-half,y-half,2.f*half,2.f*half,w,h,ice,1.f);
 g_plate_shape[0]=0.f;
 bh_draw_outlined(&l,w,h,NULL);
}
#include "bh_exotic_bursts_overlay.h"
/* The scale reference (option scale-reference): the entry of the ladder in
 * blackhole_scale.h that suits the mass, at true size inside the shadow, with a
 * leader to its label. The scale is the shadow of a hole without spin, 3 sqrt(3)
 * r_s across, from the hole's mass and the camera's distance; the label counts
 * across the horizon and says how much wider the dark shadow is. Nothing is
 * drawn when the shadow is too small on screen to hold it, as during the
 * approach of the galaxy zoom. */
/* A circle line of the given outer and inner radius; a disk when the inner one
 * is not positive. */
static void bh_draw_ring(float x,float y,float outer,float inner,int w,int h,const float rgb[3],float alpha){
 float half=fmaxf(outer,.6f)+1.f;
 g_plate_shape[0]=half;g_plate_shape[1]=fmaxf(outer,.6f);g_plate_shape[2]=inner>0.f?inner:-1.f;
 bh_draw_plate(x-half,y-half,2.f*half,2.f*half,w,h,rgb,alpha);
 g_plate_shape[0]=0.f;
}
#include "bh_truescale_draw.h"
static void bh_draw_scale_marker(State*s,int w,int h){
 if(bhb_draw_mark(s,w,h))return;
 if(g_b.sc.scene==BH_SC_GALAXY&&g_b.sc.gal_true){if(g_b.scale_reference)bh_draw_truescale(s,w,h);return;}
 if(g_b.sc.scene==BH_SC_WINDS&&s->voxel_active&&g_b.scale_reference&&w>=320&&h>=320)bh_draw_wind_names(s,w,h);
 if(g_b.sc.scene==BH_SC_JETS||g_b.sc.scene==BH_SC_WINDS){bh_draw_turn_marker(s,w,h);return;}
 if(!g_b.scale_reference||s->mass<=0.||w<64||h<64)return;
 if(bhc_scene(g_b.sc.scene)){bhc_draw_scale(s,w,h);return;}
 /* "To scale" needs a published or user-set mass. */
 if(s->mass_illustrative)return;
 /* The star lenses from the start, but it has no horizon to measure until its core collapses. */
 if(g_b.sc.scene==BH_SC_BIRTH&&s->sf.gw2[0]<BHB_C_START[BHB_C_SHOCK])return;
 double mass=s->mass;
 int holes=1,equal=0;
 if(g_b.sc.scene==BH_SC_BINARY||g_b.sc.scene==BH_SC_MERGER||g_b.sc.scene==BH_SC_THREE){
  const float*v=s->sf.holes;double sum=v[3]+v[7]+v[11];
  if(!(sum>0.)||s->sf.fade<.5f)return;
  holes=(v[3]>.02f)+(v[7]>.02f)+(v[11]>.02f);
  equal=fabsf(v[3]-v[7])<.01f*v[3];
  mass=g_b.object?bh_mass_largest(g_b.sc.scene==BH_SC_MERGER,g_b.object->primary_msun,g_b.object->secondary_msun):0.;
  if(holes<2)mass=s->mass;
  if(!(mass>0.))return;
 }
 const BhScaleRef*ref=bh_scale_ref(mass);
 if(!ref)return;
 bh_observer_probe(s,1.3f);
 int font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic")?BHO_FONT_CLASSIC:BHO_FONT_HUD;
 int lo=w<h?w:h,fh=bho_font_height(font),fw=bho_font_width(font),sc=bho_glyph_scale(lo,fh,font==BHO_FONT_HUD);
 float px=(float)sc,shadow=.5f*h*s->hole_at[2];
 if(!(s->hole_at[3]>1.6f)||!(shadow>12.f*px))return;
 float ring=(float)(shadow/(BH_SCALE_SHADOW_PER_HORIZON*bh_scale_count(ref,mass)));
 /* Up and to the left of the center, clear of the disk in front of the hole. */
 float off=fminf(shadow,.45f*lo);
 float x=.5f*w+.5f*h*s->hole_at[0]-.42f*off,y=.5f*h-.5f*h*s->hole_at[1]-.30f*off;
 static const float amber[3]={1.f,.78f,.36f},ice[3]={.72f,.95f,1.f},black[3]={0.f,0.f,0.f};
 bho_layout l;memset(&l,0,sizeof l);
 l.font=font;l.n=1;
 bho_block*b=&l.b[0];
 /* A drawn Kerr shadow is a little smaller than the one without spin. */
 double per=BH_SCALE_SHADOW_PER_HORIZON;
 if(!s->voxel_active&&holes==1&&g_b.sc.scene==BH_SC_SINGLE&&s->kerr.active)
  per=bh_scale_kerr_shadow(s->kerr.width,s->kerr.height,.5*s->kerr.radius);
 char label[BH_SCALE_LABEL_LINES][BH_SCALE_LABEL_CHARS+1];
 b->q=BHO_Q_TL;b->px=fh*sc;b->max_chars=BHO_MAX_CHARS;
 b->line_count=bh_scale_label(ref,mass,holes,equal,per,label);
 for(int i=0;i<b->line_count;i++)snprintf(b->lines[i],sizeof b->lines[i],"%s",label[i]);
 /* Beside a "to scale" figure, say that the jets are not. */
 if(s->frame_jet&&b->line_count<(int)(sizeof b->lines/sizeof b->lines[0]))
  snprintf(b->lines[b->line_count++],sizeof b->lines[0],"jets not to scale");
 int longest=0;
 for(int i=0;i<b->line_count;i++){int n=(int)strlen(b->lines[i]);if(n>longest)longest=n;}
 b->w=(float)((longest-1)*(fw+(font==BHO_FONT_CLASSIC?1:2))*sc+fw*sc);
 b->h=(float)((b->line_count-1)*(fh+BHO_LINE_GAP)*sc+fh*sc);
 float margin=bho_margin_edge(lo,BHO_LEFT),right_margin=bho_margin_edge(lo,BHO_RIGHT),box=ring*1.35f+4.f*px;
 if(x<box||y<box||x>w-box||y>h-box)return;
 /* The label keeps to the left edge, or to the right one when the hole is on
  * the left. */
 int right=margin+b->w+5.f*px>x-box;
 b->x=right?w-right_margin-b->w:margin;b->y=roundf(.27f*h);
 if(!bh_hud_clear_label(b,h))return;
 float turn=b->y+.5f*fh*sc,end=right?b->x-3.f*px:b->x+b->w+3.f*px;
 if(fabsf(turn-y)<box)turn=y;
 /* A leader that would run through a readout is left out; the label stays. */
 /* The level run ends at the circle's side, or above or below its middle. */
 float run=turn==y?(right?x+box:x-box):x;
 int leader=!bh_hud_crosses(fminf(end,run),turn-2.f*px,fabsf(end-run),4.f*px);
 if(leader&&turn!=y)leader=!bh_hud_crosses(x-2.f*px,fminf(turn,y),4.f*px,fabsf(y-turn));
 for(int k=0;leader&&k<2;k++){ /* dark casing, then the line */
  float t=k?px:3.f*px;const float*c=k?amber:black;float a=k?.9f:.55f;
  if(turn==y){
   if(right)bh_draw_plate(x+box,y-.5f*t,end-x-box,t,w,h,c,a);
   else bh_draw_plate(end,y-.5f*t,x-box-end,t,w,h,c,a);
  }else{
   float x0=fminf(end,x)-(right?.5f*t:0.f),x1=fmaxf(end,x)+(right?0.f:.5f*t);
   bh_draw_plate(x0,turn-.5f*t,x1-x0,t,w,h,c,a);
   if(y>turn)bh_draw_plate(x-.5f*t,turn,t,y-box-turn,w,h,c,a);
   else bh_draw_plate(x-.5f*t,y+box,t,turn-y-box,w,h,c,a);
  }
 }
 if(ring<5.f*px){ /* too small to measure: the leader ends in an arrow at the speck */
  for(int i=0;i<3;i++){
   float back=box+(float)i*px,wide=(float)(2*i+1)*px;
   if(turn!=y)bh_draw_plate(x-.5f*wide,y>turn?y-back-px:y+back,wide,px,w,h,amber,.9f);
   else bh_draw_plate(right?x+back:x-back-px,y-.5f*wide,px,wide,w,h,amber,.9f);
  }
 }
 bh_draw_ring(x,y,ring+px,ring-2.f*px,w,h,black,.55f);
 bh_draw_ring(x,y,ring,ring-px,w,h,ice,1.f);
 if(ring>=5.f*px){ /* the dimension line: the diameter, with a tick at each end */
  float tick=fminf(4.f*px,.4f*ring);
  for(int k=0;k<2;k++){
   float t=k?px:3.f*px,pad=k?0.f:px;const float*c=k?ice:black;float al=k?.85f:.45f;
   bh_draw_plate(x-ring,y-.5f*t,2.f*ring,t,w,h,c,al);
   for(int side=-1;side<=1;side+=2)
    bh_draw_plate((side<0?x-ring:x+ring-px)-pad,y-tick-pad,px+2.f*pad,2.f*(tick+pad),w,h,c,al);
  }
 }
 bh_draw_outlined(&l,w,h,NULL);
}
#include "bh_hud_draw.h"
#include "bh_datascreen_draw.h"
#include "bh_words_draw.h"
static void bh_draw_telemetry(State*s,int w,int h,double bt,double treal,float cam_rs,const float *scene){
 int style=bh_hud_style();
 if(!g_b.telemetry||style==BHH_OFF||w<1||h<1){g_bho_lay.n=0;return;}
 int sw=g_ovl_sw>0?g_ovl_sw:w,sh=g_ovl_sh>0?g_ovl_sh:h;
 int slot=bho_refresh_slot(bt),fresh=0;
 if(slot!=g_bho_slot||!g_bho_valid||g_bho.render_w!=sw||g_bho.render_h!=sh||g_bho_lw!=w||g_bho_lh!=h){
  g_bho_slot=slot;
  bh_observer_probe(s,s->kerr.enabled&&!s->kerr.autom?3.f:1.f);
  /* Refresh the Kerr match from this same readback (no extra probe): the
   * bake-cadence probe in bh_kerr_frame can be up to one retry interval
   * old, and telemetry must not claim Kerr fields for a legacy frame. */
  if(!s->voxel_active&&s->kerr.enabled&&!s->kerr.autom)
   s->kerr.active=bh_kerr_match(s,2*s->observer_R,s->observer_inc*M_PI/180.);
  cam_rs=s->observer_R;
  bh_telemetry_fields(s,bt,bt,sw,sh,cam_rs);
  g_bho.font = !strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic") ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
  if(style==BHH_CLASSIC){
   /* Upright, the app's website line keeps right or stands higher: the
    * bottom corners go above it. */
   bho_foot_reserve(g_bh_host_mark_show&&h>w?bho_mark_reserve(w,h,g_b.facts?bho_fact_lift(w,h):0.f,g_bh_host_mark_show):0.f);
   g_bho.promo_visible=g_b.promo||g_bh_host_mark_show;
   bho_layout_build(&g_bho_lay,&g_bho,w,h);
  }
  g_bho_lw=w;g_bho_lh=h;fresh=1;
  if(!g_bho_ink_init){bho_contrast_reset_all(g_bho_ink);g_bho_ink_init=1;}
 }
 if(style!=BHH_CLASSIC){
  bh_hud_clock(s,&g_bho,treal);
  if(fresh)bh_hud_compose(s,&g_bho,w,h,treal,&g_bho_lay);
  bh_hud_sample(w,h,bt,scene);
  bh_hud_paint(w,h);
  return;
 }
 if(g_b.telemetry_contrast&&g_bho_lay.n>0){
  /* Sample the background about every BHO_CONTRAST_DT seconds of scene
   * time, independently of the text-refresh slot above. The gate owns the
   * last-sample state and resyncs on a backward scene-time jump. */
  float dt=BHO_CONTRAST_DT;
  if(bho_contrast_tick(&g_bho_sample_init,&g_bho_sample_t,bt,&dt)){
   for(int i=0;i<g_bho_lay.n;i++){
    const bho_block*b=&g_bho_lay.b[i];
    if(b->q<0||b->q>=BHO_QINKS)continue;
    float lum=bh_telemetry_sample_corner(b,w,h,scene,&g_corner_sample_at[b->q]);
    if(lum>=0.f){bho_contrast_feed(&g_bho_ink[b->q],lum,dt);if(g_sample_peak>=0.f)bho_contrast_feed(&g_bho_pk[b->q],g_sample_peak,dt);}
    /* lum < 0: readback unavailable or failed; keep the current ink. */
   }
  }
  int dark[BHO_QINKS];
  for(int q=0;q<BHO_QINKS;q++)dark[q]=g_bho_ink[q].valid?g_bho_ink[q].dark:0;
  for(int i=0;i<g_bho_lay.n;i++){
   const bho_block*b=&g_bho_lay.b[i];
   if(b->q<0||b->q>=BHO_QINKS)continue;
   bho_layout one;memset(&one,0,sizeof one);one.font=g_bho_lay.font;one.n=1;one.b[0]=*b;
   bh_draw_plates(&one,&g_bho_ink[b->q],&g_bho_pk[b->q],w,h);
  }
  bh_draw_outlined(&g_bho_lay,w,h,dark);
 }else{
  if(!g_b.telemetry_contrast&&g_bho_ink_init){
   /* The option is off: today's behaviour exactly, amber everywhere. The
   * saved ink state is cleared so re-enabling starts from a clean slate. */
   bho_contrast_reset_all(g_bho_ink);g_bho_sample_init=0;
  }
  bh_draw_outlined(&g_bho_lay,w,h,NULL);
 }
}
/* Top of the object-name block drawn this frame, 0 when it is not shown. */
static float g_bh_caption_top;
/* The autotour's view name, above whatever the bottom of the frame holds. */
static void bh_draw_tour_caption(State*s,int w,int h,float above){
 if(!s||!s->tour_on||s->tour.user_off||!s->tour_cam.view||w<1||h<1)return;
 if(!strcmp(ncz_opts_get(&g_o,"caption"),"off"))return;
 if(s->tour_cam.named_s>7.||s->tour_cam.caption_alpha<.3)return; /* named, then out of the way */
 bho_layout empty={.font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic") ? BHO_FONT_CLASSIC : BHO_FONT_HUD};
 bho_layout layout;
 bh_object named;memset(&named,0,sizeof named);
 named.name=s->tour_cam.view->caption; /* the block's one line; no description */
 bho_caption_layout_above(&layout,g_b.telemetry?&g_bho_lay:&empty,above,&named,w,h,NULL);
 bh_draw_outlined(&layout,w,h,NULL);
}
static void bh_draw_caption(int w,int h,double elapsed){
 g_bh_caption_top=0.f;
 /* bh_caption_visible checks the object itself, but be explicit: an unknown
  * preset (object NULL) never lays out a caption. */
 if(!g_b.object||!bh_caption_visible(g_b.object,g_b.caption_mode,elapsed)||w<1||h<1)return;
 if(bh_marquee_text())return;   /* the marquee already names and describes it */
 bho_layout empty={.font=!strcmp(ncz_opts_get(&g_o,"telemetry-font"),"classic") ? BHO_FONT_CLASSIC : BHO_FONT_HUD};
 bho_layout layout;
 /* Only the Kerr ray-traced path gets an accuracy qualifier. Schwarzschild and
  * other non-Kerr modes are different metrics, not approximations of Kerr. */
 const char *accuracy_tag=NULL;
 if(g_kerr_s&&!g_kerr_s->voxel_active&&g_kerr_s->kerr.active)accuracy_tag="ray-traced Kerr";
 bh_object shown=*g_b.object; /* not NULL: the first line of this function returns when it is */
 if(bh_title_shows(shown.name))shown.name=""; /* the title above already says it */
 bho_caption_layout_above(&layout,g_b.telemetry?&g_bho_lay:&empty,bho_caption_anchor(w,h,g_bh_host_mark_show?g_bh_host_mark_show:g_b.promo?1:0,g_b.facts?1:0),&shown,w,h,accuracy_tag);
 if(layout.n>0)g_bh_caption_top=layout.b[0].y;
 bh_draw_outlined(&layout,w,h,NULL);
}
/* The whole overlay for one frame: corners, promo line with facts, caption.
 * (w,h) is the frame it is laid out on and drawn into, with the target
 * framebuffer bound and its viewport set; (sw,sh) is the frame the scene was
 * rendered at. Equal in the scene pass; the drawable and the scene frame when
 * the harness drew the scene smaller and calls ncz_hack_overlay_native_draw. */
/* A host's panels lie over the picture: no text is drawn under them. */
int g_bh_host_text_off;
static int bh_data_overlay(State*s,int w,int h,double bt);
static void bh_snapshot(State*s,int w,int h,double bt);
static void bh_overlay_text(State*s,int w,int h,int sw,int sh,double bt,double elapsed,float cam_rs){
 g_ovl_sw=sw;g_ovl_sh=sh;
 g_fact_phase=BHF_PH_NONE;
 if(!s->voxel_active&&bh_flight_active()&&s->flight_ready&&(unsigned)s->flight.shot<7)g_fact_phase=(int)s->flight.shot+1;
 bh_snapshot(s,w,h,bt);   /* before any readout is drawn */
 if(bh_data_overlay(s,w,h,bt)){g_ovl_sw=g_ovl_sh=0;g_bho_valid=0;g_bho_lay.n=0;return;}
 bh_draw_telemetry(s,w,h,bt,elapsed,cam_rs,NULL);
 bh_draw_scale_marker(s,w,h);
 if(g_b.promo||g_bh_host_mark_show)bh_draw_promo(w,h,bt,NULL);
 bh_draw_caption(w,h,elapsed);
 bh_draw_tour_caption(s,w,h,g_bh_caption_top>0.f?g_bh_caption_top:bho_caption_anchor(w,h,g_bh_host_mark_show?g_bh_host_mark_show:g_b.promo?1:0,g_b.facts?1:0));
 g_ovl_sw=g_ovl_sh=0;
}
/* The readouts, then the notice about a stand-in scene, if any. */
static void bh_overlay_pass(State*s,int w,int h,int sw,int sh,double bt,double elapsed,float cam_rs){
 if(g_bh_host_mark_only){g_ovl_sw=sw;g_ovl_sh=sh;bh_draw_promo(w,h,bt,NULL);g_ovl_sw=g_ovl_sh=0;return;}
 if(g_bh_host_text_off)return;
 bh_overlay_text(s,w,h,sw,sh,bt,elapsed,cam_rs);
 bh_note_draw(w,h,now());
}
static int g_bh_tour; /* the autotour owns the camera */
static int bh_flight_active(void){
 return !g_bh_tour && g_b.flightcam && g_b.sc.scene==BH_SC_SINGLE &&
 (g_b.flyby==0 || g_b.flyby==BH_FLY_DIRECTOR || g_b.flight_plan>=0 || g_b.flight_shot>=0);
}
/* 512-entry Planck x CIE 1931 table for the disk-blackbody option. The scene
 * shader samples it by log temperature, so an observed temperature g*T selects
 * the blackbody chromaticity directly. Entries are normalised to unit
 * luminance: the table supplies hue only and the shader's transport keeps the
 * brightness law (beaming and gravitational redshift). Baked on first use, so
 * the default path never pays for the table or the texture. */
static double bh_cie_g(double x,double mu,double s1,double s2){
 double t=(x-mu)/(x<mu?s1:s2);
 return exp(-.5*t*t);
}
static int bh_bb_bake(State *s){
 /* 1 baked, -1 failed (not tried again: one bake per run). */
 if(s->bb_lut_ready)return s->bb_lut_ready>0;
 float *tex=(float*)calloc(512*4,sizeof *tex);
 if(!tex){s->bb_lut_ready=-1;return 0;}
 const double lo=900.,hi=32000.,hc=6.62607015e-34*2.99792458e8,kl=1.380649e-23;
 for(int i=0;i<512;i++){
  double kelvin=lo*pow(hi/lo,(double)i/511.),X=0.,Y=0.,Z=0.;
  for(int nm=380;nm<=780;nm+=5){
   double lam=nm*1e-9;
   double planck=2.*hc*2.99792458e8/pow(lam,5.)/(exp(hc/(lam*kl*kelvin))-1.);
   double xb=1.056*bh_cie_g(nm,599.8,37.9,31.0)+0.362*bh_cie_g(nm,442.0,16.0,26.7)-0.065*bh_cie_g(nm,501.1,20.4,26.2);
   double yb=0.821*bh_cie_g(nm,568.8,46.9,40.5)+0.286*bh_cie_g(nm,530.9,16.3,31.1);
   double zb=1.217*bh_cie_g(nm,437.0,11.8,36.0)+0.681*bh_cie_g(nm,459.0,26.0,13.8);
   X+=planck*xb;Y+=planck*yb;Z+=planck*zb;
  }
  double r=fmax(3.2406*X-1.5372*Y-0.4986*Z,0.);
  double g=fmax(-0.9689*X+1.8758*Y+0.0415*Z,0.);
  double b=fmax(0.0557*X-0.2040*Y+1.0570*Z,0.);
  double lum=0.2126*r+0.7152*g+0.0722*b;
  if(lum<1e-12)lum=1.;
  tex[4*i+0]=(float)(r/lum);tex[4*i+1]=(float)(g/lum);tex[4*i+2]=(float)(b/lum);tex[4*i+3]=1.f;
 }
 /* An error left by an earlier call must not count against the upload. */
 for(int k=0;k<16&&glGetError()!=GL_NO_ERROR;k++){}
 glGenTextures(1,&s->bb_lut_tx);
 glBindTexture(GL_TEXTURE_2D,s->bb_lut_tx);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,512,1,0,GL_RGBA,GL_FLOAT,tex);
 free(tex);
 s->bb_lut_ready=glGetError()==GL_NO_ERROR?1:-1;
 if(s->bb_lut_ready<0){
  glDeleteTextures(1,&s->bb_lut_tx);s->bb_lut_tx=0;
  fprintf(stderr,"[diag] blackhole disk-blackbody: color table upload failed; the disk keeps its own ramp\n");
 }
 return s->bb_lut_ready>0;
}
static int bh_bb_bind(State *s){
 if(!bh_bb_bake(s))return 0;
 glActiveTexture(GL_TEXTURE15);glBindTexture(GL_TEXTURE_2D,s->bb_lut_tx);
 glUniform1i(s->bb_lut,15);
 glActiveTexture(GL_TEXTURE0);
 return 1;
}
static void bh_palette_cycle(State *s,const BhOpts *b,long k){
 if(b->npal<1)return;
 int normal=b->pal_seq[k%b->npal];
 s->palette_prev=k>0&&s->palette_cycle==k-1?s->palette_now:
                 b->seasonal>=0?b->seasonal:b->pal_seq[k>0?(k-1)%b->npal:0];
 s->palette_now=b->seasonal>=0?b->seasonal:normal;
 s->palette_cycle=k;
}
#define BH_QG_GAIN_MAX 9.f          // peak gain over the range at glare=2
#define BH_QG_GAIN_MIN 0.111111f    // deep-far floor, 1/BH_QG_GAIN_MAX
#define BH_QG_RATE_MAX 0.05f        // max gain change per real second
#define BH_QG_RAMP_SECONDS 6.f      // ramp-in window after the first frame

// Quasar glare (quasar scene only): the gain state. qg_ready gates the first
// frame; qg_prev_wall anchors the per-frame wall delta for the rate cap;
// qg_gain is the rate-limited gain this frame. These are file-static, like
// the other frame-time globals: one screensaver process, one scene at a
// time, so a single gain state is correct.
static int qg_ready;
static double qg_prev_wall;
static float qg_gain;

// Target gain for one distance. d is the camera distance in the shader's own
// units; gmax = BH_QG_GAIN_MAX^glare. Inverse-square over [BH_SC_DMIN,
// BH_SC_DMAX]: the near end reaches gmax, the far end BH_QG_GAIN_MIN.
static float bh_quasar_gain_at(float d,float gmax){
 float dmin=(float)BH_SC_DMIN[BH_SC_QUASAR],dmax=(float)BH_SC_DMAX[BH_SC_QUASAR];
 float u=(dmax-d)/fmax(dmax-dmin,1.f);
 u=u<0.f?0.f:(u>1.f?1.f:u);
 float g=pow(BH_QG_GAIN_MAX,g_b.quasar_glare*u);
 return g>BH_QG_GAIN_MIN?(g<gmax?g:gmax):(g>0.f?BH_QG_GAIN_MIN:gmax);
}

// The rate-limited gain for this frame, in [BH_QG_GAIN_MIN, gmax]. The gain
// moves at most BH_QG_RATE_MAX per real second: the budget is computed from
// the per-frame wall delta, so the cap holds at any frame pacing, and a
// target jump larger than the per-second rate is spread over the ramp window
// instead of stepping. No frame-mean luminance step can flash or strobe.
static float bh_quasar_glare_gain(State*s,float t){
 float gmax=pow(BH_QG_GAIN_MAX,g_b.quasar_glare);
 float target=1.f;
 int active=g_b.sc.scene==BH_SC_QUASAR||(g_b.sc.scene==BH_SC_GALAXY&&bh_feeding_on()&&(s->host.counter>0.f||bhg_radio_quiet_quasar(g_b.object)));
 if(active&&g_b.quasar_glare>0.f){
  // Camera distance when known; fall back to the scene midpoint so the
  // first frames before the camera is valid do not use scene time as distance.
  float dmin=(float)BH_SC_DMIN[BH_SC_QUASAR],dmax=(float)BH_SC_DMAX[BH_SC_QUASAR];
  float d=s->cam_rs>0.f?s->cam_rs:(dmin+dmax)*.5f;
  target=bh_quasar_gain_at(d,gmax);
 }
 double wall=now();
 if(!qg_ready){
  // Initialize to the first-frame target so the ramp starts from the
  // correct value instead of a hardcoded 1.0.
  qg_ready=1;
  qg_prev_wall=wall;
  qg_gain=target;
 }else{
  float dt=(float)(wall-qg_prev_wall);
  if(dt<0.f)dt=0.f;
  qg_prev_wall=wall;
  if(dt>0.f&&target!=qg_gain){
   // Budget: at most BH_QG_RATE_MAX * dt per frame. This is the hard cap.
   float budget=BH_QG_RATE_MAX*dt;
   float step=target-qg_gain;
   if(step>budget)step=budget;
   if(step<-budget)step=-budget;
   qg_gain+=step;
  }
 }
 if(qg_gain<BH_QG_GAIN_MIN)qg_gain=BH_QG_GAIN_MIN;
 return qg_gain;
}

static State *g_tour_state; /* the live engine, for the host's controls */
/* The camera options whose use means the user has framed the picture: under
 * --autotour=auto the tour stays out of their way. A preset does not count. */
static int bh_tour_pinned(void){
 static const char*const names[]={"flyby","flightplan","flight-shot","flightcam","orbit-e","periapsis","lens",
  "frame-x","frame-y","distance-min","distance-max","inclination","disk-inclination","disk-position-angle",
  "spin-axis-inclination","spin-axis-position-angle","framing","duration"};
 const char *list=getenv("NCZ_HACK_PINNED");
 for(size_t i=0;i<sizeof names/sizeof names[0];i++){
  if(list){
   size_t n=strlen(names[i]);
   for(const char*p=list;(p=strstr(p,names[i]));p+=n)
    if((p==list||p[-1]==','||p[-1]==' ')&&(!p[n]||p[n]==','||p[n]==' '||p[n]=='='))return 1;
  }else{
   int src=ncz_opts_source(&g_o,names[i]);
   if(src!=NCZ_SRC_DEFAULT&&src!=NCZ_SRC_PRESET)return 1;
  }
 }
 return 0;
}
static int bh_tour_wanted(void){
 const char*mode=ncz_opts_get(&g_o,"autotour");
 return !strcmp(mode,"on")||(!strcmp(mode,"auto")&&!ncz_opts_get(&g_o,"capture")[0]&&
   !getenv("NCZ_HARNESS_HEADLESS")&&!bh_tour_pinned());
}
static void bh_tour_start(State*s){
 int on=bh_tour_wanted()&&!(s->kerr.enabled&&!s->kerr.autom); /* --kerr=on: baked for one viewpoint */
 bha_init(&s->tour,on,0,ncz_opts_get_bool(&g_o,"reduce-motion"),ncz_opts_get_float(&g_o,"autotour-pace"));
 s->tour_objects=ncz_opts_get_bool(&g_o,"autotour-objects");
 /* Test hook, not a user option: NCZ_BH_FLIGHT=<n> flies tour n of the scene. */
 bha_fly_start(&s->tour,s->launch_seed*2654435761u);
 const char*flight=getenv("NCZ_BH_FLIGHT");
 if(flight&&*flight)bha_fly_choose(&s->tour,atoi(flight));
 s->tour_on=0;s->tour_cam.index=-1;
 g_bh_tour=on;g_tour_state=s;
 if(on)fprintf(stderr,"[diag] blackhole autotour scene=%s views=%d pace=%.2g\n",g_bh_scene_name,
   bha_sets[g_b.sc.scene].count,s->tour.pace);
}
static double g_cycle_clock,g_cycle_len; /* seconds of play; 0 length: no event */
static double g_share_time; /* the scene's clock, seconds */
int ncz_bh_share_state(uint32_t*seed,double*seconds){
 State*s=g_tour_state;if(!s)return 0;
 *seed=s->launch_seed;*seconds=g_share_time;return 1;
}
const char*ncz_bh_share_palette(void){return ncz_opts_get(&g_o,"palette");}
long ncz_bh_scene_cycle(double *cycle_seconds,double *into_seconds){
 long done=g_cycle_len>0?(long)floor(g_cycle_clock/g_cycle_len):-1;
 if(cycle_seconds)*cycle_seconds=g_cycle_len;
 if(into_seconds)*into_seconds=g_cycle_len>0?g_cycle_clock-done*g_cycle_len:0.;
 return done;
}
/* Seconds of play until the scene has been seen whole, and how far it is: its
 * event cycle; for a scene without one, a full round of the authored views, or
 * longer where its own orbit or camera takes longer. For a host that moves on. */
static double g_round_len;
double ncz_bh_scene_length(double*played){
 if(played)*played=g_cycle_clock;
 return g_cycle_len>0?g_cycle_len:g_round_len;
}
/* Once per frame, before either engine draws. bt: scene time. */
static void bh_tour_frame(State*s,double bt){
 s->tour_clock=bt/(g_b.speed>0?g_b.speed:1.f);
 g_share_time=bt;
 g_cycle_clock=s->tour_clock;g_cycle_len=g_b.sc.cycle/(g_b.speed>0?g_b.speed:1.f);
 {int sc=g_b.sc.scene;
  double round=sc>=0&&sc<BHA_SET_COUNT&&s->tour.pace>0?bha_sets[sc].count*(BHA_DWELL_S+BHA_MOVE_S)/s->tour.pace:0;
  g_round_len=fmax(round,bhx_length(sc)/(g_b.speed>0?g_b.speed:1.f));}
 int before=s->tour_cam.index;
 s->tour_on=bha_step(&s->tour,g_b.sc.scene,s->tour_clock,bt,g_b.sc.cycle,&s->tour_cam);
 g_bh_tour=s->tour_on;
 if(s->tour_on&&bha_touring(&s->tour)&&s->tour_cam.index!=before)
  fprintf(stderr,"[diag] blackhole autotour view=%d \"%s\" t=%.1f\n",s->tour_cam.index,s->tour_cam.view->caption,bt);
}
void ncz_bh_autotour_drag(double daz,double del,double zoom){
 State*s=g_tour_state;if(s&&s->tour.enabled)bha_user_input(&s->tour,s->tour_clock,daz,del,zoom);
}
void ncz_bh_autotour_resume(void){State*s=g_tour_state;if(s)bha_resume(&s->tour,s->tour_clock);}
void ncz_bh_autotour_small_screen(int on){State*s=g_tour_state;if(s)s->tour.watch=on!=0;}
void ncz_bh_autotour_set(int on){
 State*s=g_tour_state;if(!s)return;
 if(on&&s->kerr.enabled&&!s->kerr.autom)return;
 if(on&&!s->tour.enabled)bha_resume(&s->tour,s->tour_clock);
 s->tour.enabled=on!=0;
}
void ncz_bh_autotour_choose(int i){State*s=g_tour_state;if(s)bha_fly_choose(&s->tour,i);}
#ifdef BH_TOUCH_VIEW
/* A new palette for the running picture, rays or cells: the palette is
 * uniforms only, so no program changes. */
void ncz_bh_set_compare(int on){g_bh_compare=on;}
void ncz_bh_refresh_colors(void){
 bh_apply_look(1);
 if(g_tour_state)g_tour_state->palette_cycle=-1;
}
void ncz_bh_set_palette(const char *name){
 g_b.seasonal=BH_SEASON_NONE;
 ncz_opts_clear(&g_o,"seasonal");
 ncz_opts_clear(&g_o,"palette");ncz_opts_put(&g_o,"palette",name);
 g_b.seasonal=bh_palette_settle(&g_o);
 bh_palette_list(&g_b);
 State*s=g_tour_state;
 if(s&&!ncz_opts_is_set(&g_o,"temperature")){
  const float was=g_bh_mass_temp;
  g_bh_mass_temp=bh_mass_temperature(s->mass,!strcmp(ncz_opts_get(&g_o,"palette"),"thermal"));
  if(was>0.f)s->v[2]*=g_bh_mass_temp/was;
 }
 if(undo.on)undo.pal=g_b.pal_seq[0];
 if(g_tour_state)g_tour_state->palette_cycle=-1;
}
#endif
int ncz_bh_autotour_state(void){State*s=g_tour_state;return !s||!s->tour.enabled?0:s->tour.user_off?2:1;}
const char *ncz_bh_autotour_caption(void){
 State*s=g_tour_state;
 return s&&s->tour_on&&!s->tour.user_off&&s->tour_cam.view?s->tour_cam.view->caption:"";
}
int ncz_bh_autotour_pose(double out[4]){
 State*s=g_tour_state;
 if(!s||!s->tour_on||s->tour.user_off||!s->tour_cam.view)return 0;
 out[0]=s->tour_cam.az;out[1]=s->tour_cam.el;out[2]=s->tour_cam.fill;out[3]=s->tour_cam.progress;
 return 1;
}
long ncz_bh_autotour_rounds(void){State*s=g_tour_state;return s?s->tour.rounds:0;}
/* The ray marcher's tour camera for this frame: the eye on u_camo, and the
 * lens the distance was computed for (0: leave the lens alone). base_lens: the
 * zoom this launch drew. */
static double bh_tour_lens(void){
 double z=g_b.sc.scene==BH_SC_SINGLE?BH_ENH_LENS:BH_SC_ZOOM[g_b.sc.scene];
 return z>0?z:1.;
}
static double bh_tour_eye(State*s,double t,int w,int h,float p[3]){
 BhSceneFrame f;bh_scene_frame(&g_b.sc,t,&f);
 double lens=bh_tour_lens();
 BhTourPose base={.az=.35+.021*t,.el=.2,.dist=BHB_VIEW_DISTANCE},pose;
 bha_resolve(&s->tour_cam,&g_b.sc,&f,g_b.disk_out,lens,h>0?(double)w/h:1.,&base,&pose);
 p[0]=(float)(pose.dist*cos(pose.el)*cos(pose.az));p[1]=(float)(pose.dist*cos(pose.el)*sin(pose.az));
 p[2]=(float)(pose.dist*sin(pose.el));
 return lens;
}
static void bh_tour_ray(State*s,double t,int w,int h){
 if(g_b.sc.scene==BH_SC_GALAXY||g_b.sc.scene==BH_SC_WORMHOLE)return; /* their own cameras: offsets applied to the scene frame */
 float p[3];double lens=bh_tour_eye(s,t,w,h,p);
 glUniform4f(s->camo,p[0],p[1],p[2],1.f);
 glUniform1f(s->radius,(float)lens);
 if(getenv("NCZ_BH_CAMERA_LOG")) /* the cells log theirs where they build it */
  fprintf(stderr,"[camera] t=%.3f pos=%.5f,%.5f,%.5f ray=1\n",t,p[0],p[1],p[2]);
 for(int i=0;i<3;i++)s->geom_cam[i]=p[i];
 s->geom_cam[3]=1.f;s->frame[0]=s->frame[1]=0.f;
}

static void bh_flight_ready(State*s){
 const BhOpts*b=&g_b;
 if(s->flight_ready)return;
 bhf_init(&s->flight,s->launch_seed,b->flight_shot,b->flight_plan,b->dmin,b->dmax,
     ncz_opts_get_float(&g_o,"orbit-e"),ncz_opts_get_float(&g_o,"periapsis"),b->incl>=0?b->incl*M_PI/180.:-1.);
 s->flight_ready=1;
}

static int bh_stellar_look(const State*s);
static float bh_disk_swirl(const State*s,float asked);
static void bh_frame_uniforms(State*s,double t,double treal){
 const BhOpts*b=&g_b;
 float exposure=b->exposure,bloom=b->bloom;
 if(b->sc.scene==BH_SC_GALAXY){
  bh_scene_frame(&b->sc,t,&s->sf);
  float k=bh_zoom_near(s);
  exposure*=powf(bh_nucleus_near("exposure",exposure)/exposure,k);
  bloom+=k*(bh_nucleus_near("bloom",bloom)-bloom);
 }
 if(s->meter_gain>0)exposure*=s->meter_gain;
 float aexp,ajet;
 bh_audio_factors(&aexp,&ajet);
 /* palette sequence with smooth cross-fades */
 long k=(long)(treal/b->interval);
 if(k!=s->palette_cycle)bh_palette_cycle(s,b,k);
 int pb=s->palette_now,pa=pb;
 float pm=0.f;
 double tb=treal-k*b->interval;
 double tr=fmin(b->ptrans,b->interval*.5);
 if(k>0&&tr>0&&tb<tr&&((b->seasonal<0&&b->npal>1)||s->palette_prev!=pb)){
  pa=s->palette_prev;
  pm=sstep(0,(float)tr,(float)tb);
 }
 /* Rows 0-8 carry u_pal_a's new-palette block and rows 9-17 u_pal_b's. An
  * endpoint that is not a new palette uploads a zeroed block, so the shader
  * never reads a stale or uninitialised row. */
 if(s->palette_data>=0&&(pa!=s->palette_bound_a||pb!=s->palette_bound_b)){
  float data[2][BH_PALETTE_PARAMS][4];
  bh_palette_uniforms(bh_new_palette(pa),data[0]);
  bh_palette_uniforms(bh_new_palette(pb),data[1]);
  glUniform4fv(s->palette_data,2*BH_PALETTE_PARAMS,&data[0][0][0]);
  s->palette_bound_a=pa;
  s->palette_bound_b=pb;
 }
 glUniform1f(s->pal_a,(float)pa);glUniform1f(s->pal_b,(float)pb);glUniform1f(s->pal_mix,pm);
 /* Runtime palette gates: ember and frost are flagged per palette pair. */
 if(s->pal_ember>=0){
  int ember=(pa==BH_PALETTE_EMBER||pb==BH_PALETTE_EMBER);
  int frost=(pa==BH_PALETTE_FROST||pb==BH_PALETTE_FROST);
  glUniform1f(s->pal_ember,ember?1.f:0.f);
  glUniform1f(s->pal_frost,frost?1.f:0.f);
  glUniform1f(s->ember_transport,(float)BH_EMBER_TRANSPORT);
  glUniform1f(s->frost_transport,(float)BH_FROST_TRANSPORT);
 }
 float edge=bh_disk_edge(b->spin,s->v[4]);
 glUniform1f(s->spin,b->spin);glUniform1f(s->isco,edge);
 if(s->thermal_tx&&(pa==BH_PALETTE_THERMAL||pb==BH_PALETTE_THERMAL)){
  s->thermal_gain=bh_thermal_disk_gain(s->v[2],edge,b->disk_out,strcmp(ncz_opts_get(&g_o,"temperature-profile"),"legacy")!=0,s->thermal);
  glUniform1f(s->thermal_exposure,s->thermal_gain);
 }
 if(s->thermal_tx&&(pa==BH_PALETTE_EMBER||pb==BH_PALETTE_EMBER))
  glUniform1f(s->ember_exposure,bh_hybrid_disk_gain(edge,b->disk_out,0));
 if(s->thermal_tx&&(pa==BH_PALETTE_FROST||pb==BH_PALETTE_FROST))
  glUniform1f(s->frost_exposure,bh_hybrid_disk_gain(edge,b->disk_out,1));
 glUniform1f(s->exposure,exposure*aexp);glUniform1f(s->beaming,b->beaming);
 glUniform1f(s->doppler,b->doppler);glUniform1f(s->doppler_shift,b->doppler_shift);
 glUniform1f(s->jet_axis,b->jet_axis);glUniform1f(s->jet_opening,b->jet_opening);glUniform1f(s->jet_asymmetry,b->jet_asymmetry);
 glUniform1f(s->bloom,bloom);glUniform1f(s->fringe,b->fringe);
 glUniform1f(s->disk_out,b->disk_out);glUniform1f(s->jet_len,(b->sc.scene==BH_SC_QUASAR||b->sc.scene==BH_SC_GALAXY)&&!ncz_opts_is_set(&g_o,"jet-length")&&
   b->jet_len>1.f&&b->jet_len<=30.f?BH_QUASAR_JET_LEN:
   /* a quasar with its own look varies around that length */
   (b->sc.scene==BH_SC_QUASAR||b->sc.scene==BH_SC_GALAXY)&&g_look&&b->object->jet&&b->jet_len==g_look->jet_len&&!ncz_opts_is_set(&g_o,"jet-length")?BH_QUASAR_JET_LEN*b->jet_len/140.f:
   /* a short jet of the record still has to reach past its own disk; a
    * stellar hole's stays short, far below a galactic nucleus's */
   bh_record_jet()&&bh_jet_class_now()==BHJ_STELLAR&&!ncz_opts_is_set(&g_o,"jet-length")?fminf(16.f,fmaxf(10.f,.4f*b->jet_len)):
   bh_record_jet()&&!ncz_opts_is_set(&g_o,"jet-length")?fmaxf(b->jet_len,70.f):b->jet_len); /* the zoom arrives at the quasar's own jets */glUniform1f(s->jet_end,b->sc.scene==BH_SC_SINGLE&&bh_record_jet()&&bh_jet_class_now()==BHJ_RADIO?2.2f:(b->sc.scene==BH_SC_QUASAR||b->sc.scene==BH_SC_GALAXY)&&!ncz_opts_is_set(&g_o,"jet-length")?-2.f:0.f);glUniform1f(s->torus,b->torus);glUniform1f(s->torus_r,b->disk_out*2.6f);glUniform1f(s->comp,(b->effects&BH_LAYER_COMPANION)?b->comp:0.f);glUniform1f(s->flow,b->flow);glUniform1f(s->flow_extent,b->flow_extent);glUniform1f(s->disk_emission,b->disk_emission);glUniform1f(s->turbulence,b->turbulence);glUniform1f(s->corona,b->corona);glUniform1f(s->corona_extent,b->corona_extent);glUniform1f(s->corona_temp,b->corona_temp);
 glUniform1f(s->tonemap,b->tonemap);glUniform1f(s->structure,b->structure);glUniform1f(s->disk_swirl,bh_disk_swirl(s,b->disk_swirl));glUniform2f(s->xrb,bh_stellar_look(s)>=2?1.f:0.f,bh_stellar_look(s)==3?1.f:0.f);
 {float tint[3];
  /* A merger has no disk: a chosen palette colors the sky its holes bend,
   * over the object's own sky color. */
  bh_look_sky(tint);
  if(b->sc.scene==BH_SC_MERGER){
   const BhPalette*p=bh_new_palette(pb);BhVoxelLook v={.palette=pb};
   if(p){v.has_ramp=1;memcpy(v.ramp,p->ramp,sizeof v.ramp);}
   /* The sky's cloud takes the tint three times over: soften it here. */
   if(bvp_sky_tint(&v,tint))for(int i=0;i<3;i++)tint[i]=sqrtf(tint[i]);
  }
  glUniform3fv(s->sky_tint,1,tint);}
glUniform1f(s->disk_blackbody,b->disk_blackbody);glUniform1f(s->disk_core,b->disk_core);glUniform1f(s->pr_glow,b->pr_glow);glUniform1f(s->noise_dual,b->noise_dual);glUniform1f(s->thickness_floor,b->thickness_floor);
 /* Without the table the disk keeps its own color ramp. */
 if(b->disk_blackbody>0.f&&!bh_bb_bind(s))glUniform1f(s->disk_blackbody,0.f);
glUniform1f(s->photon_ring,b->photon_ring);glUniform1f(s->bright_stars,b->bright_stars);glUniform1f(s->images,b->images);glUniform1f(s->enh,(float)b->enh);
{/* Quasar jet precession. Observed precessing jets (OJ 287, 3C 84, M87) sweep a cone of a few to about ten degrees
  * over periods of roughly 10 to 25 years, and the brightness follows the viewing angle through Doppler beaming.
  * Here the cone half-angle is 8 degrees and one turn takes 60 s, so 1 s stands for about 73 days of a 12-year
  * period. The jets stay tightly collimated; only their direction moves. A user-set jet-precession wins. */
 int user=ncz_opts_is_set(&g_o,"jet-precession"),feeding=bh_feeding_on();
 int sweep=g_b.sc.scene==BH_SC_QUASAR&&!user&&!feeding&&b->jet_precess>0.f;
 float rate=sweep?(float)(2.*M_PI/60.):0.f,cone=sweep?.14f:0.f;
 /* The feeding quasar has straight, steady jets, as imaged over decades. */
 if(feeding&&user&&b->jet_precess>0.f){rate=.045f;cone=.09f*b->jet_precess;}
 glUniform1f(s->jet_sweep_rate,rate);glUniform1f(s->jet_sweep_amp,cone);}
glUniform1f(s->jet_beaming,b->jet_beaming);glUniform1f(s->jet_precess,b->jet_precess);glUniform1f(s->jet_width,b->jet_width);glUniform1f(s->jet_color,(float)b->jet_color);
 glUniform1f(s->lensing,b->lensing);glUniform1f(s->nebula_amt,(b->effects&BH_LAYER_NEBULA)?b->nebula:0.f);glUniform1f(s->hot_sector,b->hot);
 float fade=1.f,flyid=0.f,flyt=0.f,flyv=0.f;double dmin=6,dmax=20;
 if(b->flyby&&b->flyby<BH_FLY_DIRECTOR){
  /* Fixed flyby types 1..8 (orbit..sweep); the random roll (9) re-rolls
   * into 1..7 per cycle below; the director (10), legacy (11) and probe (12)
   * have their own cameras and never reach this block. The sweep (type 8)
   * resolves to itself below (ft is not 9, so it is not re-rolled), so
   * flyid=8 and bh_view_geom / the shader take the ty==8 sweep branch; its
   * distance/period come from FLY_DMIN/FLY_DMAX/FLY_T[8]. */
  int ft=b->flyby,type=ft;
  double T=b->duration>0?b->duration:FLY_T[ft];
  long k=(long)floor(t/T);
  uint32_t sd=s->launch_seed;
  if(ft==9){type=1+(int)(hash32(sd,(uint32_t)k)%7u);int prev=k>0?1+(int)(hash32(sd,(uint32_t)(k-1))%7u):-1;if(type==prev)type=type%7+1;T=b->duration>0?b->duration:FLY_T[type]*0.6;k=(long)floor(t/T);}
  int wrap=(ft==9)||b->duration>0||(type>=3&&type<=6);
  /* An explicit plunge starts mid-dive (see bh_flyphase.h); every other path keeps phase t/T. */
  BhFlyPhase ph=bh_fly_phase(ft,t,T);
  if(ft==BH_FLY_PLUNGE)k=ph.k;
  flyid=(float)type;
  flyt=(float)ph.u;
  flyv=(hash32(sd,(uint32_t)(wrap?k:0))>>8)/16777216.f;
  if(wrap){double sec=ft==BH_FLY_PLUNGE?ph.sec:t-k*T;fade=fminf(sstep(0,1.2f,(float)sec),sstep(0,1.2f,(float)(T-sec)));}
  int sc=b->sc.scene;
  dmin=b->dmin>0?b->dmin:(sc?BH_SC_DMIN[sc]:FLY_DMIN[type]);dmax=b->dmax>0?b->dmax:(sc?BH_SC_DMAX[sc]:FLY_DMAX[type]);
  /* The birth scenes keep one distance for the whole story unless a distance
   * was asked for. Distances the mass law derived are not a request: the
   * subject is a star or a pair of stars, not one hole of that mass. */
  if(bh_scene_birth(sc)&&(b->dmin<=0||(b->dist_mass&1))&&(b->dmax<=0||(b->dist_mass&2))){
   dmin=BHB_VIEW_DISTANCE-.5;dmax=BHB_VIEW_DISTANCE+.5;
  }
  if(dmin<3.2)dmin=3.2;if(dmax<dmin+1.)dmax=dmin+1.;
  /* Same idea for the distance band: a pinned plan says "about this close",
   * not "exactly 26.0 r_s every single time". */
  {float jf=(float)ncz_opts_get_float(&g_o,"plan-jitter");
   if(jf>0.f&&b->duration>0){
    uint32_t cz=hash32(sd,(uint32_t)k*2654435761u+3u);
    float ua=(cz>>8)/16777216.f,ub=((cz>>16)&0xFFFF)/65536.f;
    if(b->dmin>0)dmin*=1.0+0.6*jf*(ua*2.0-1.0);
    if(b->dmax>0)dmax*=1.0+0.6*jf*(ub*2.0-1.0);
    if(dmin<3.2)dmin=3.2;
    if(dmax<dmin+1.)dmax=dmin+1.;
   }}
 }
 /* Director camera: scenes retain their distances and timing. The enhanced
  * single hole uses a closer establishing shot unless distances are explicit. */
 glUniform4f(s->flight_view,0,0,0,0);glUniform3f(s->flight_beta,0,0,0);
 glUniform1f(s->flight_dust,0);glUniform2f(s->flight_film,0,0);
 if(s->tour_on){
  /* Placed after the branches below so their scene set-up is skipped. */
  s->geom_cam[3]=0.f;
  int vp[4];glGetIntegerv(GL_VIEWPORT,vp);
  bh_tour_ray(s,t,vp[2],vp[3]);
  if(s->tour_cam.fade<1.)fade=(float)s->tour_cam.fade;
  flyid=0.f;
  if(g_b.sc.scene==BH_SC_GALAXY||g_b.sc.scene==BH_SC_WORMHOLE)glUniform4f(s->camo,0,0,0,0);
 }else if(bh_flight_active()){
  bh_flight_ready(s);
  BhFlight *f=&s->flight;
  /* Use real presentation seconds so --speed cannot defeat comfort bounds. */
  bhf_camera(f,treal);
  glUniform4f(s->camo,f->pos[0],f->pos[1],f->pos[2],1);
  glUniform4f(s->flight_view,f->yaw,f->pitch,f->roll,1);
  glUniform3f(s->flight_velocity,f->vel[0]/4.,f->vel[1]/4.,f->vel[2]/4.);
  if(strcmp(ncz_opts_get(&g_o,"flight-aberration"),"off"))glUniform3f(s->flight_beta,f->beta[0],f->beta[1],f->beta[2]);
  double sp=sqrt(f->vel[0]*f->vel[0]+f->vel[1]*f->vel[1]+f->vel[2]*f->vel[2]);
  /* Dust streaks at half the camera speed: at full length they flashed past. */
  if(strcmp(ncz_opts_get(&g_o,"flight-dust"),"off"))glUniform1f(s->flight_dust,.5*sp);
  glUniform2f(s->flight_film,ncz_opts_get_float(&g_o,"vignette"),ncz_opts_get_float(&g_o,"film-grain"));
  double lens=ncz_opts_get_float(&g_o,"lens");
  glUniform1f(s->radius,lens>0?lens:1./tan(f->fov*M_PI/360.));
  glUniform1f(s->exposure,exposure*(strcmp(ncz_opts_get(&g_o,"auto-exposure"),"off")?f->exposure:1.));
  for(int i=0;i<3;i++)s->geom_cam[i]=f->pos[i];s->geom_cam[3]=1;
  s->frame[0]=s->frame[1]=0;fade=1;flyid=0;
 }else if(b->flyby==BH_FLY_DIRECTOR){
  if(!s->dir_ready){
   int sc=b->sc.scene;
   /* The opening shot is framed with the opening distances; when the mass
    * law supplied the distances, the shown object's own mass takes over
    * from the second shot on (below). */
   double umin=b->dist_mass?b->open_dmin:b->dmin,umax=b->dist_mass?b->open_dmax:b->dmax;
   double nr=sc?BH_SC_DMIN[sc]:fmax(b->disk_out*0.95,6.),fr=sc?BH_SC_DMAX[sc]*1.2:fmin(b->disk_out*1.9,48.);
   if(umin>0)nr=fmax(umin,3.4);
   if(umax>0)fr=umax;
   if(fr<nr*1.3)fr=nr*1.3;
   if(b->enh&&sc==BH_SC_SINGLE&&umin<=0&&umax<=0)
    bhd_enhanced_init(&s->dir,s->launch_seed^0x5bd1e995u);
   else bhd_init(&s->dir,s->launch_seed^0x5bd1e995u,nr,fr);
   /* Opening camera: start the first shot at the closest framing that still
    * shows a shadow of at least BFW_MIN_SHADOW_FRAC of the frame height
    * (src/bh_framing.h), never wider than the shot's own near distance. A
    * preset's declared open_rs is a CLOSER option only: it wins when it sits
    * inside the scene's near distance and is ignored when it would open the
    * shot wider than the scene allows. */
   {double lens=ncz_opts_get_float(&g_o,"lens");
    if(!(lens>0))lens=(b->enh&&sc==BH_SC_SINGLE&&b->flyby==BH_FLY_DIRECTOR)?(double)BH_ENH_LENS:1.0;
    /* An exempt shot (a deliberate dolly, e.g. galaxy-zoom) opens at the
     * open_rs its table entry declares -- the dive's far start, 26000 r_s
     * for galaxy-zoom -- NOT at the scene's near distance: the 25%
     * first-frame floor and the furthest-ok boundary deliberately do not
     * apply to it (docs/BLACKHOLE-FRAMING.md), so the shadow cap is not
     * clamped onto it. Only the director's own floor (BFW_MIN_OPEN_RS
     * inside bhd_open) still applies. bfw_opening_for_cam() is the one
     * place this decision lives, so the engine and the tests cannot drift
     * apart. */
    const BhOpenCam*cam=bh_open_cam_find(ncz_opts_get(&g_o,"preset"));
    s->open_rs=bfw_opening_for_cam(cam,nr,BFW_DEFAULT_FOV,lens);
    bhd_open(&s->dir,s->open_rs);
    const char *pname=ncz_opts_get(&g_o,"preset");
    fprintf(stderr,"[diag] opening camera: %s opens at %.2f r_s (near %.1f, lens %.2f), "
                   "shadow %.0f%% of frame height (floor %.0f%%)\n",
            pname&&pname[0]?pname:"(no preset)",
            s->open_rs,nr,lens,
            100.0*bfw_shadow_height_frac(s->open_rs,BFW_DEFAULT_FOV,lens),
            100.0*BFW_MIN_SHADOW_FRAC);
   }
   /* The first shot is planned; every later shot reads the director's
    * near and far distances, which follow the mass law when it set them. */
   if(b->dist_mass){
    double mn=fmax(b->dmin,3.4),mf=b->dmax>0?b->dmax:s->dir.far_;
    if(mf<mn*1.3)mf=mn*1.3;
    s->dir.near_=mn;s->dir.far_=mf;
   }
   s->dir_ready=1;
  }
  float cp[3];
  if(b->enh&&b->sc.scene==BH_SC_SINGLE)bhd_enhanced_camera(&s->dir,t,cp,s->frame);
  else bhd_camera(&s->dir,t,cp,s->frame);
  glUniform4f(s->camo,cp[0],cp[1],cp[2],1.f);
  /* Automatic geometry reads the eye it just drew (bh_view_geom). */
  s->geom_cam[0]=cp[0];s->geom_cam[1]=cp[1];s->geom_cam[2]=cp[2];s->geom_cam[3]=1.f;
 }else if(b->flyby==BH_FLY_PROBE){
  /* The probe: a hyperbolic flyby with the camera as the spacecraft. The
   * distances follow the director's resolution rules so the scene still frames
   * the way the presets expect. */
  if(!s->probe_ready){
   int sc=b->sc.scene;
   double nr=sc?BH_SC_DMIN[sc]:fmax(b->disk_out*0.95,6.),fr=sc?BH_SC_DMAX[sc]*1.2:fmin(b->disk_out*1.9,48.);
   if(b->dmin>0)nr=fmax(b->dmin,3.4);
   if(b->dmax>0)fr=b->dmax;
   if(fr<nr*1.3)fr=nr*1.3;
   bhp_init(&s->probe,s->launch_seed^0x9e3779b9u,nr,fr,1.0);
   s->probe_enc_seen=-1;
   s->probe_ready=1;
  }
  double cp[3],fr2[2],expo=1.0,pfade=1.0;
  bhp_camera(&s->probe,t,cp,fr2,&expo,&pfade);
  /* One line per encounter: the elements a capture or a bug report needs. */
  if(s->probe.enc!=s->probe_enc_seen){
   s->probe_enc_seen=s->probe.enc;
   fprintf(stderr,"[diag] blackhole probe encounter=%ld e=%.3f rp=%.1f incl=%.1f deg "
                  "node=%.1f argp=%.1f T=%.1f s periapsis_at=%.1f s\n",
           s->probe.enc,s->probe.e,s->probe.rp,s->probe.inc*57.29578,
           s->probe.node*57.29578,s->probe.argp*57.29578,s->probe.T,
           s->probe.t0+s->probe.T*0.5);
  }
  glUniform4f(s->camo,(float)cp[0],(float)cp[1],(float)cp[2],1.f);
  s->frame[0]=(float)fr2[0];s->frame[1]=(float)fr2[1];
  /* The auto-iris is the exposure here: the audio factor is deliberately left
   * out, so a loud passage cannot blow out a close periapsis. */
  glUniform1f(s->exposure,exposure*(float)expo);
  fade*= (float)pfade;
  s->geom_cam[0]=(float)cp[0];s->geom_cam[1]=(float)cp[1];s->geom_cam[2]=(float)cp[2];s->geom_cam[3]=1.f;
 }else{
  glUniform4f(s->camo,0,0,0,0);
  s->geom_cam[3]=0.f;
  s->scene_rs=bh_cam_rs(s);
  s->scene_lens=s->v[1]>0.f?s->v[1]:1.f;
  /* The runtime clamp (src/gles3_harness.h): hold the legacy pass's published
   * eye at or inside the furthest distance the shadow allows, for its actual
   * lens, so the harness readout and any holder of this camera cannot drift
   * past the boundary into a sub-floor shadow. The clamp itself refuses any
   * non-positive distance (ncz_harness_clamp_camera returns it unchanged for
   * r_rs <= 1), so a negative scene_rs (the shader-side camera, unresolved on
   * the CPU) is left alone here by the > 1.f guard below -- there is no
   * distance to clamp, and bh_shadow_reading() reports no single eye for it. */
  if(s->scene_rs>1.f)s->scene_rs=(float)ncz_harness_clamp_camera(s->scene_rs,BFW_DEFAULT_FOV,s->scene_lens);
 }
 /* Explicit framing (--frame-x/--frame-y) adds to the director's framing. */
 float fox=(float)ncz_opts_get_float(&g_o,"frame-x"),foy=(float)ncz_opts_get_float(&g_o,"frame-y");
 /* Unattended runs: slow composition drift and occasional dim passages. */
 if(b->drift){
  double tw=treal;
  glUniform2f(s->drift,fox+s->frame[0]+(float)(0.08*sin(tw*6.2831853/300.)),foy+s->frame[1]+(float)(0.06*sin(tw*6.2831853/420.+1.)));
  double ph=fmod(tw,420.)-300.;                          /* a 45 s dip every 7 minutes */
  float dim=ph>0&&ph<45?(float)(1.0-0.22*sin(ph/45.*M_PI)):1.f;
  if(!bh_flight_active()&&b->flyby!=BH_FLY_PROBE)glUniform1f(s->exposure,exposure*dim*aexp);
 }else glUniform2f(s->drift,fox+s->frame[0],foy+s->frame[1]);
 /* Jets come and go: on for the duty fraction of a ~190 s cycle, 8 s fades. */
 {
  double duty=(b->effects&BH_LAYER_JET)?b->jet_duty:0.,env=1;
  if(b->sc.scene==BH_SC_GALAXY&&s->host.counter>0&&!ncz_opts_is_set(&g_o,"jet-duty"))duty=1.;
  if(duty<0.999){
   double P=190.,x=fmod(treal+P*(double)(s->launch_seed%997u)/997.,P),on=duty*P;
   env=duty<=0?0:fmin(sstep(0,8,(float)x),sstep(0,8,(float)(on-x)));
   if(x>on)env=0;
  }
  s->frame_jet_duty=(float)(env*ajet);
  glUniform1f(s->jet_duty,s->frame_jet_duty);
 }
 glUniform1f(s->flyby,flyid);glUniform1f(s->fly_t,flyt);glUniform1f(s->fly_var,flyv);
 glUniform1f(s->dmin,(float)dmin);glUniform1f(s->dmax,(float)dmax);
 glUniform1f(s->incl,b->incl>=0?b->incl*0.01745329f:BH_SC_INCL[b->sc.scene]);
 glUniform1f(s->sweep_range,b->sweep_range);glUniform1f(s->sweep_phase,b->sweep_phase);
 /* Keep the camera the shader now has, so the automatic viewing geometry
  * (bh_view_geom) reads exactly the angles this frame was drawn at. */
 s->geom_fly=b->enh&&b->sc.scene==BH_SC_SINGLE&&b->flyby==BH_FLY_DIRECTOR?9.f:flyid;
 s->geom_flyt=flyt;s->geom_flyv=flyv;
 s->cam_rs=bh_cam_rs(s);
 s->geom_incl=b->incl>=0?b->incl*0.01745329f:BH_SC_INCL[b->sc.scene];
 if(b->sc.scene){
  BhSceneFrame*f=&s->sf;
  bh_scene_frame(&b->sc,t,f);
  if(s->tour_on&&b->sc.scene==BH_SC_WORMHOLE){ /* glances: the passage itself is the flight */
   f->scn[2]+=(float)s->tour_cam.off;
   f->scn[3]+=(float)s->tour_cam.el;
  }
  if(s->tour_on&&b->sc.scene==BH_SC_GALAXY)f->gal[3]+=(float)(2.*s->tour_cam.off);
  glUniform4fv(s->sc_holes,3,f->holes);glUniform4fv(s->sc_scn,1,f->scn);
 /* The object's own luminosity, a constant: nothing flashes. */
 glUniform1f(s->quasar_glare,bh_quasar_glare_gain(s,t)*
  (g_look&&b->object&&b->quasar_glare>0.f?bhif_glare_of(b->object->catalog_id).core:1.f));
  if(s->feed>=0){
   int on=bh_feeding_on();
   double clock=bh_feeding_clock(s,t);
   float outer=fminf(1.75f*b->disk_out,46.f),body[BHQ_VICTIMS][4]={{0}};
   int fed=on&&strcmp(ncz_opts_get(&g_o,"infall"),"off");
   for(int i=0;fed&&i<BHQ_VICTIMS;i++){
    BhqVictim v=bhq_victim(s->launch_seed,i,clock);
    if(v.kind==BHQ_SMALL_STAR)continue; /* swallowed whole: no debris */
    body[i][0]=(float)v.arrival;body[i][1]=(float)v.angle;
    body[i][2]=(float)(v.size*bhs_sstep(BHQ_START,BHQ_START-4.,v.r));body[i][3]=(float)v.stretch;
   }
   glUniform4f(s->feed,on?(float)bhq_detail(s->mass):0.f,(float)clock,fed?(float)bhq_flare(s->launch_seed,clock):0.f,outer);
   if(s->victims>=0)glUniform4fv(s->victims,BHQ_VICTIMS,body[0]);
  }
  glUniform4fv(s->sc_gw,1,f->gw);glUniform4fv(s->sc_gw2,1,f->gw2);glUniform4fv(s->sc_fx,1,f->fx);
  glUniform4fv(s->sc_tde,1,f->tde);glUniform4fv(s->sc_tde2,1,f->tde2);glUniform4fv(s->sc_tde3,1,f->tde3);
  if(s->sc_tidal>=0)glUniform4fv(s->sc_tidal,1,f->tidal);
  glUniform4fv(s->sc_gal,1,f->gal);glUniform4fv(s->sc_gal2,1,f->gal2);glUniform4fv(s->sc_zoom,1,f->zoom);
  glUniform1f(s->nebula_amt,(b->effects&BH_LAYER_NEBULA)?b->nebula*f->zoom[2]:0.f);
  /* The dive owns the camera, including the fades at loop boundaries. */
  fade=b->sc.scene==BH_SC_GALAXY?f->fade:fminf(fade,f->fade);
 }else{s->sf.zoom[1]=1.f;}
 if(s->sc_star>=0)glUniform2f(s->sc_star,g_bh_star_T,g_bh_star_sz);
 /* Disk state follows the same frame as the hole centers. The first
  * two slots in a binary become inactive as their minidisks fade. */
 int sc=b->sc.scene;
 int multi=bh_disk_multi(sc);
 int active=bh_disk_active(sc,b->flow);
 if(active&&s->sc_disk>=0){
  float supply=(float)ncz_opts_get_float(&g_o,"accretion-rate");
  float exposureData[4]={0,0,0,supply};
  int fixedTemp=ncz_opts_is_set(&g_o,"temperature");
  int src=ncz_opts_source(&g_o,"spin");
  int pinned=src!=NCZ_SRC_DEFAULT&&!(src==NCZ_SRC_PRESET&&sc==BH_SC_MERGER&&b->object);
  float physical=b->disk_blackbody>0.f?1.f:
                 (1.f-pm)*(pa==BH_PALETTE_THERMAL)+pm*(pb==BH_PALETTE_THERMAL);
  float model[3][4], tide[9][4]={{0}}, mini[3][4]={{0}};
  for(int i=0;i<(multi?3:1);i++){
   double fraction=bh_disk_mass_fraction(sc,&s->sf,i);
   double mass=s->mass*fraction;
   float spin=bh_disk_spin(sc,b->sc.seed,i,b->spin,pinned);
   if(sc==BH_SC_MERGER&&i==2)
    spin*=(float)bhs_sstep(0.,.8,s->sf.gw2[0]-s->sf.gw2[1]);
   float color=bh_disk_color_scale(mass,supply,0);
   color+=physical*(bh_disk_color_scale(mass,supply,1)-color);
   model[i][0]=bh_disk_edge(spin,s->v[4]);
   model[i][1]=spin;
   model[i][2]=bh_disk_clock(s->mass,fraction);
   if(multi&&(i<2||sc==BH_SC_THREE)){
    /* The pair's own disks differ by the true ratio, not the palette's
     * compressed one, which is too small to see between two holes. */
    BhMiniDisk own=bh_mini_disk(&s->sf,i);
    double heavy=s->mass*fraction/own.light; /* mass of the heaviest hole */
    float base=bh_disk_color_scale(heavy,supply,0);
    base+=physical*(bh_disk_color_scale(heavy,supply,1)-base);
    color=base*own.temp;
    for(int k=0;k<3;k++)mini[i][k]=own.tint[k]*own.surface*own.shade;
    mini[i][3]=own.size;
   }
   model[i][3]=fixedTemp?1.f:color/g_bh_mass_temp;
   /* A stellar-mass hole's disk turns thousands of times within any real
   * exposure and averages to a smooth glow. Its strands are drawn as if the
   * picture were instantaneous: an illustration, like the rest of its look. */
   exposureData[i]=bh_stellar_look(s)?0.f:bh_disk_exposure(mass);
   if(multi&&(i<2||sc==BH_SC_THREE)){
    BhDiskTide d=bh_disk_tide(&b->sc,&s->sf,i,t,b->disk_tilt,spin);
    memcpy(tide[3*i],d.core,sizeof d.core);
    memcpy(tide[3*i+1],d.rim,sizeof d.rim);
    memcpy(tide[3*i+2],d.wave,sizeof d.wave);
   }
  }
  if(multi){glUniform4fv(s->sc_tide,9,tide[0]);glUniform4fv(s->sc_mini,3,mini[0]);}
  glUniform4fv(s->sc_disk,multi?3:1,model[0]);
  glUniform4fv(s->sc_exposure,1,exposureData);
  if(supply<=0.f)glUniform1f(s->disk_emission,0.f);
 }
 if(s->sc_fold>=0){
  int enabled=b->folded_disk&&(multi||sc==BH_SC_SINGLE||sc==BH_SC_QUASAR||sc==BH_SC_GALAXY);
  float rate=active?copysignf((float)ncz_opts_get_float(&g_o,"rotation-speed"),s->v[4]):1.f;
  float fr=b->disk_out*.35f;if(fr<4.f)fr=4.f;if(fr>12.f)fr=12.f;
  glUniform4f(s->sc_fold,enabled?1.f:0.f,fr,40.f+(float)t*rate,(float)(b->sc.seed%977u));
 }
 /* Captures represent scene radiance, not the presentation fade at a cycle cut. */
 if(ncz_opts_get(&g_o,"capture")[0])fade=1.f;
 glUniform1f(s->fade,fade);
 s->last_fade=fade;
}

/* The shared harness's opening-camera hook (src/gles3_harness.h): the shadow
 * height as a fraction of the frame height for the frame about to be drawn,
 * with the telemetry angle in degrees written to *deg_out (the HUD's "shadow
 * N deg", the shadow's angular diameter), or a negative value when this frame
 * has no single resolved eye (the legacy analytic and flight paths, and every
 * frame before the first draw). The harness logs it on frame 1; the engine
 * itself prints the same readout once per launch. */
static State *g_bh_state;   /* the live engine, for the harness hook */
static double bh_shadow_reading(State *s, double *deg_out) {
    int sc = g_b.sc.scene;
    /* The shader's projection is a fixed BFW_DEFAULT_FOV; the zoom lives in
     * u_radius (the `lens` below), which is exactly the geometry the framing
     * rule in src/bh_framing.h uses. Reading the same two numbers here keeps
     * the HUD's "shadow N deg" and the opening rule from disagreeing. */
    const double fov = BFW_DEFAULT_FOV;
    double rs, lens;
    int single = 1;                       /* resolve a single-hole shadow angle? */
    if (s->geom_cam[3] > 0.5f) {          /* director, probe, flight: a single eye in r_s */
        rs = sqrt((double)s->geom_cam[0] * s->geom_cam[0] +
                  (double)s->geom_cam[1] * s->geom_cam[1] +
                  (double)s->geom_cam[2] * s->geom_cam[2]);
        lens = s->v[1] > 0.f ? s->v[1] : 1.0;
    } else if (g_b.flyby == 0) {
        /* The legacy analytic pass: the eye is solved inside the shader, so
         * the only eye this frame has is the one the legacy pass published
         * per frame into scene_rs/scene_lens. The publication is guarded:
         * a non-positive scene_rs (the pass left the eye unresolved, a
         * shader-side camera) or a non-positive scene_lens is refused HERE,
         * before any use, so neither stale nor uninitialised state can reach
         * the fraction below. */
        if (!(s->scene_rs > 0.f) || !(s->scene_lens > 0.f)) return -1.0;
        rs = s->scene_rs;
        lens = s->scene_lens;
        /* The scenes draw several holes, so a single-hole "shadow deg"
         * would be a lie: the angle is resolved for the single hole only. */
        single = (sc == BH_SC_SINGLE);
    } else {
        return -1.0;                      /* no single resolved eye */
    }
    if (!(rs > 1.0) || !(lens > 0.0)) return -1.0;
    if (deg_out && single) *deg_out = bh_mass_shadow(rs);
    return bfw_shadow_height_frac(rs, fov, lens);
}

double ncz_hack_shadow_height_frac(double *deg_out) {
    if (deg_out) *deg_out = 0.0;
    if (!g_bh_state) return -1.0;
    return bh_shadow_reading(g_bh_state, deg_out);
}

/* The spiral-arm galaxy also renders as a host galaxy behind a quasar or a
 * supermassive single-hole scene, not only in the dedicated BH_SC_GALAXY zoom. */
static int bh_galaxy_host(void){
 return (g_b.effects&BH_LAYER_HOST_GALAXY)&&
        (g_b.sc.scene==BH_SC_QUASAR||
         (g_b.sc.scene==BH_SC_SINGLE&&!strcmp(ncz_opts_get(&g_o,"environment"),"supermassive")));
}
/* The zoom already has two dust maps. Only march an additional shell when
 * requested. Keep the nucleus enabled for the independently drawn cluster. */
static int bh_zoom_baked_dust(void){
 return g_b.sc.scene==BH_SC_GALAXY && !bh_user_pinned("torus-density") &&
        !bh_user_pinned("torus-opening") && !bh_user_pinned("torus");
}
#ifdef NCZ_SDL
#define bh_free_shader_source SDL_free
#else
#define bh_free_shader_source free
#endif
static char *load(const State *s,int sprite){
#ifdef NCZ_SDL
 char path[4096];
 size_t n;
 char *source=ncz_asset_path("blackhole.frag",path,sizeof path)?SDL_LoadFile(path,&n):NULL;
 if(!source){fprintf(stderr,"blackhole: cannot locate shader\n");return NULL;}
#else
 char *source=NULL;
 const char *path=NULL;
 size_t n=0;
#ifdef BH_EMBED_ZOOM
 if(g_b.sc.scene==BH_SC_GALAXY){
  path="vendor/blackhole/blackhole.frag (embedded)";
  n=sizeof bh_zoom_shader-1;
  source=malloc(n+1);
  if(!source)return NULL;
  memcpy(source,bh_zoom_shader,n+1);
 }else
#endif
 {
  const char *paths[]={"vendor/blackhole/blackhole.frag","../vendor/blackhole/blackhole.frag",
                       "../../vendor/blackhole/blackhole.frag","/usr/share/ncz-screensavers/shaders/blackhole.frag"};
  FILE *f=NULL;
  for(size_t i=0;i<sizeof paths/sizeof paths[0];i++){
   f=fopen(paths[i],"rb");
   if(f){path=paths[i];break;}
  }
  if(!f){fprintf(stderr,"blackhole: cannot locate shader\n");return NULL;}
  long length=fseek(f,0,SEEK_END)==0?ftell(f):-1;
  if(length<0 || (uintmax_t)length>=SIZE_MAX || fseek(f,0,SEEK_SET)!=0){
   fclose(f);return NULL;
  }
  n=(size_t)length;
  source=malloc(n+1);
  if(!source||fread(source,1,n,f)!=n){free(source);fclose(f);return NULL;}
  fclose(f);
  source[n]=0;
 }
#endif
 fprintf(stderr,"[diag] blackhole shader=%s\n",path);
 if(g_b.sc.scene==BH_SC_GALAXY&&!strstr(source,"vec3 radioOutflow("))
  fprintf(stderr,"blackhole: galaxy shader lacks host jets, check the shader installation\n");
 int body_camera=!s->kerr.enabled && (s->nucleus || g_b.sc.tidal_ratio>1. ||
                 (g_b.sc.scene==BH_SC_SINGLE && strcmp(ncz_opts_get(&g_o,"infall"),"off")
                  && s->profile!=BHI_OFF));
 int tidal=sprite?s->tidal_strength>0.&&g_b.sc.scene==BH_SC_SINGLE:g_b.sc.tidal_strength>0.;
 double streaks=sqrt(bh_disk_streaks_ratio(ncz_opts_get_float(&g_o,"disk-streaks")));
 char disk[128]="";
 if(streaks>1.)
  snprintf(disk,sizeof disk,"#define BH_DISK_STREAKS 1\n#define BH_STREAK_RADIAL %.9f\n"
           "#define BH_STREAK_AZIMUTH %.9f\n",streaks,1./streaks);
 /* Solid bodies in the tidal disruption: irregular sphere-traced fragments, a tearing star and
  * volumetric tails. The lite class, and quality=low anywhere, keep the cheap path. */
 const char*tde_quality=ncz_opts_get(&g_o,"quality");
 int tde_solid=!sprite&&!s->voxel_lensed&&g_b.sc.scene==BH_SC_TDE&&(g_b.effects&BH_LAYER_TDE_SOLID)&&bh_tde_solid_allowed((const char*)glGetString(GL_RENDERER),tde_quality,bh_lite());
 if(!sprite&&g_b.sc.scene==BH_SC_TDE)fprintf(stderr,"[diag] blackhole tidal bodies=%s\n",tde_solid?"solid":"ellipsoid");
 /* Fold and emission settings stay off for the whole program lifetime.
  * Let the compiler omit their unused shading paths, including on the CPU renderer. */
 const char *extra=!sprite&&g_b.sc.scene==BH_SC_WORMHOLE?bh_wormhole_glsl:"";
 char def[768];
 int dl=snprintf(def,sizeof def,"#define BH_SCENE %d\n#define BH_LIGHT %d\n#define BH_THERMAL 1\n"
                 "#define BH_INFALL_CAMERA %d\n#define BH_HOST_GALAXY %d\n" BH_TOUCH_DEFINE "%s%s%s%s%s%s%s%s%s%s%s%s",
                 g_b.sc.scene,g_b.sc.light,body_camera,!sprite&&bh_galaxy_host(),
                 s->nucleus&&(sprite||!bh_zoom_baked_dust())?"#define BH_AMBIENT_VOLUMES 1\n":"",
                 sprite?"#define BH_INFALL_SPRITE 1\n":"",
                 disk,s->kerr.enabled?"#define BH_KERR 1\n":"",
                 tidal?"#define BH_TIDAL 1\n":"",
                 bh_lite()?"#define BH_LITE 1\n":"",
                 tde_solid?"#define BH_TDE_SOLID 1\n":"",
                 g_b.folded_disk?"":"#define BH_NO_DISK_FOLDS 1\n",
                 g_b.disk_emission>0.f?"":"#define BH_NO_DISK_EMISSION 1\n",
                 s->voxel_lensed&&!sprite?"#define BH_VOXEL_DDA 1\n":"",
                 !sprite&&g_b.sc.scene==BH_SC_GALAXY&&s->host.counter<=0.f?"#define BH_ZOOM_NO_JET 1\n":"",
                 !sprite&&g_b.sc.scene==BH_SC_GALAXY&&s->noise_ready&&strcmp(ncz_opts_get(&g_o,"baked-noise"),"off")?"#define BH_ZOOM_BAKED_NOISE 1\n":"");
 char *nl=strchr(source,'\n');
 if(!nl||strncmp(source,"#version",8)){
  fprintf(stderr,"blackhole: shader must start with a #version line\n");bh_free_shader_source(source);return NULL;
 }
 if(dl<0||(size_t)dl>=sizeof def||n>SIZE_MAX-(size_t)dl-1){
  fprintf(stderr,"blackhole: shader defines exceed buffer size\n");bh_free_shader_source(source);return NULL;
 }
 size_t header=(size_t)(nl-source)+1;
 /* The scene shader of the wormhole goes in just before main(). */
 const char *entry=*extra?strstr(source+header,"\nvoid main(){"):NULL;
 size_t before=entry?(size_t)(entry+1-source)-header:0,more=entry?strlen(extra):0;
 if(*extra&&!entry){fprintf(stderr,"blackhole: shader has no place for the wormhole\n");bh_free_shader_source(source);return NULL;}
 char *result=malloc(n+(size_t)dl+more+1);
 if(result){
  char *at=result;
  memcpy(at,source,header);at+=header;
  memcpy(at,def,(size_t)dl);at+=dl;
  memcpy(at,source+header,before);at+=before;
  memcpy(at,extra,more);at+=more;
  memcpy(at,source+header+before,n-header-before+1);
 }
 bh_free_shader_source(source);
 return result;
}
/* --dump-shaders: write every assembled source exactly as it is handed to
 * glShaderSource, one file per stage and scene specialization, into the
 * directory named by NCZ_BH_DUMP_SHADERS (or the default directory
 * "shaders-dump"). Off by default: nothing is written unless the option or
 * the environment variable asks for it. The dump is diagnostics only;
 * engine behaviour does not change. The directory - and every missing level
 * above it, so a nested path such as build/shaders-dump works - is created
 * when it does not exist, the file name carries the stage (vert/frag), and
 * a per-stage counter keeps repeated dumps of the same stage and scene
 * (sprite vs main shader in load()) from overwriting each other. */
static void bh_mkdirs(const char *path){
 char tmp[4096];
 size_t n=strlen(path);
 if(n==0||n>=sizeof tmp)return;
 memcpy(tmp,path,n+1);
 for(char *p=tmp+1;*p;p++){
  if(*p!='/')continue;
  *p=0;
  mkdir(tmp,0755); /* EEXIST is fine: the level is already there */
  *p='/';
 }
 mkdir(tmp,0755);
}
static void bh_dump_shader(const char *stage,const char *src){
 const char *dir=getenv("NCZ_BH_DUMP_SHADERS");
 if(!dir||!*dir)return;
 static int n_vert=0,n_frag=0;
 int *n=strcmp(stage,"vert")==0?&n_vert:&n_frag;
 char path[4096];
 snprintf(path,sizeof path,"%s/%s-%d-%d.glsl",dir,stage,g_b.sc.scene,(*n)++);
 char *slash=strrchr(path,'/');
 if(slash){*slash=0;bh_mkdirs(path);*slash='/';}
 FILE *f=fopen(path,"wb");
 if(!f){fprintf(stderr,"blackhole: cannot write shader dump %s\n",path);return;}
 fwrite(src,1,strlen(src),f);
 fclose(f);
 fprintf(stderr,"[diag] blackhole dumped %s\n",path);
}
static GLuint comp(GLenum t,const char*x){GLuint s=glCreateShader(t);glShaderSource(s,1,&x,0);if(getenv("NCZ_BH_DUMP_SHADERS"))bh_dump_shader(t==GL_VERTEX_SHADER?"vert":"frag",x);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char l[8192];glGetShaderInfoLog(s,sizeof l,0,l);fprintf(stderr,"blackhole compile: %s\n",l);glDeleteShader(s);return 0;}return s;}

static uint64_t bh_fnv64(uint64_t h,const void*d,size_t n){const unsigned char*b=d;for(size_t i=0;i<n;i++){h^=b[i];h*=1099511628211ull;}return h;}
static int bh_pref_dir(char*dir,size_t cap){
#if defined(NCZ_SDL) && defined(_WIN32)
 const char*base=ncz_path_env("LOCALAPPDATA");
 if(!base||!*base)return 0;
 int n=snprintf(dir,cap,"%s\\ncz-os\\blackhole\\",base);
 return n>0&&(size_t)n<cap&&SDL_CreateDirectory(dir);
#elif defined(NCZ_SDL)
 char*pref=SDL_GetPrefPath("ncz-os","blackhole");
 if(!pref)return 0;
 int n=snprintf(dir,cap,"%s",pref);SDL_free(pref);
 return n>0&&(size_t)n<cap;
#else
 const char*base=getenv("XDG_CACHE_HOME"),*home=getenv("HOME");
 int n;
 if(base&&base[0]=='/')n=snprintf(dir,cap,"%s/ncz-os/blackhole/",base);
 else if(home&&home[0]=='/')n=snprintf(dir,cap,"%s/.cache/ncz-os/blackhole/",home);
 else return 0;
 if(n<=0||(size_t)n>=cap)return 0;
 bbg_mkdirs(dir);
 return 1;
#endif
}
static int bh_cache_path(char*out,size_t cap,const char*vs,const char*fs){
 const char*off=getenv("NCZ_BLACKHOLE_PROGRAM_CACHE");
 if(off&&!strcmp(off,"off"))return 0;
 /* A driver that offers no binary format has nothing to keep. */
 GLint formats=0;glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS,&formats);
 if(formats<1)return 0;
 char dir[1024];if(!bh_pref_dir(dir,sizeof dir))return 0;
 const char*r=(const char*)glGetString(GL_RENDERER),*v=(const char*)glGetString(GL_VERSION);
 uint64_t h=1469598103934665603ull;
 h=bh_fnv64(h,r?r:"",r?strlen(r):0);h=bh_fnv64(h,v?v:"",v?strlen(v):0);
#ifdef BHM_OPTIONS_H
 const char*variant=bhm_shader_key();
 h=bh_fnv64(h,variant,strlen(variant));
#endif
 h=bh_fnv64(h,vs,strlen(vs));h=bh_fnv64(h,fs,strlen(fs));
 int n=snprintf(out,cap,"%sprog-%016llx.bin",dir,(unsigned long long)h);
 return n>0&&(size_t)n<cap;
}
static GLuint bh_cache_load(const char*path){
 size_t n=0;unsigned char*d=bbg_read(path,&n);
 if(!d)return 0;
 GLuint p=0;
 if(n>8){
  uint32_t fmt,len;memcpy(&fmt,d,4);memcpy(&len,d+4,4);
  if(len==n-8&&len<=INT_MAX){
   p=glCreateProgram();
   glProgramBinary(p,fmt,d+8,(GLsizei)len);
   GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);
   if(!ok){(void)glGetError();glDeleteProgram(p);p=0;}
  }
 }
 free(d);
 /* A binary the driver no longer takes must not count as built. */
 if(!p)bbg_remove(path);
 return p;
}
static void bh_cache_store(GLuint p,const char*path){
 GLint len=0;glGetProgramiv(p,GL_PROGRAM_BINARY_LENGTH,&len);
 if(len<=0)return;
 unsigned char*d=malloc((size_t)len+8);
 if(!d)return;
 GLsizei got=0;GLenum fmt=0;
 glGetProgramBinary(p,len,&got,&fmt,d+8);
 if(got>0){uint32_t f=(uint32_t)fmt,l=(uint32_t)got;memcpy(d,&f,4);memcpy(d+4,&l,4);
  (void)bbg_write(path,d,(size_t)got+8);}
 free(d);
}
#define BH_COMPLETION_STATUS 0x91B1
static int bh_has_async_link(void){
 const char*ex=(const char*)glGetString(GL_EXTENSIONS);
 return ex&&strstr(ex,"GL_KHR_parallel_shader_compile");
}
/* The builder process: one queued program, from source to the cache. */
/* The note that the ray marcher of a scene has been built here: named after
 * this GPU and driver, holding the path of the program. */
static int bh_ready_note(char*out,size_t cap,const char*vs,int scene){
 char base[1100];
 if(!bh_cache_path(base,sizeof base,vs,vs))return 0;
 int n=snprintf(out,cap,"%s.scene%d",base,scene);
 return n>0&&(size_t)n<cap;
}
static int bh_scene_ready(const char*vs,int scene){
 if(bh_ray_hidden())return 0;
 char note[1200];
 if(!bh_ready_note(note,sizeof note,vs,scene))return 0;
 size_t n=0;char*path=(char*)bbg_read(note,&n);
 int ready=path&&bbg_exists(path);
 free(path);
 return ready;
}
/* For the settings program and the launcher, which cannot ask the GPU: the
 * wormhole is listed only while this file exists. Left alone when there is no
 * program cache to judge by. */
static void bh_wormhole_mark(const char*vs){
 char note[1200],dir[1024],path[1100];
 if(!bh_ready_note(note,sizeof note,vs,BH_SC_WORMHOLE)||!bh_pref_dir(dir,sizeof dir))return;
 snprintf(path,sizeof path,"%swormhole.ready",dir);
 if(bh_scene_ready(vs,BH_SC_WORMHOLE))(void)bbg_write(path,"1",1);
 else remove(path);
}
/* Seconds the last finished ray marcher build took here, beside the cache; the
 * only estimate a waiting view shows. 0: none measured. */
static int bh_beside(char*f,size_t size,const char*path,const char*name){
 snprintf(f,size,"%s",path);
 char*c=strrchr(f,'/');char*d=strrchr(f,'\\');if(d&&(!c||d>c))c=d;
 if(!c)return 0;
 snprintf(c+1,size-(size_t)(c+1-f),"%s",name);
 return 1;
}
static double bh_est_read(const char*path){
 char f[1100];
 if(!bh_beside(f,sizeof f,path,"compile-seconds.txt"))return 0;
 unsigned char*t=bbg_read(f,NULL);
 if(!t)return 0;
 const double v=atof((const char*)t);free(t);return v>0&&v<3600?v:0;
}
static void bh_est_write(const char*path,double sec){
 char f[1100],t[32];
 if(!bh_beside(f,sizeof f,path,"compile-seconds.txt"))return;
 const int k=snprintf(t,sizeof t,"%.1f\n",sec);(void)bbg_write(f,t,(size_t)k);
}
static int bh_build_job_run(const char*path,const char*vs,const char*fs){
 char own[1100];
 /* Another GPU or driver than the saver's: its binary would be of no use. */
 if(!bh_cache_path(own,sizeof own,vs,fs)||strcmp(own,path)){
  fprintf(stderr,"blackhole: background build is for another GPU or driver\n");return BBG_OTHER_GPU;}
 const double from=now();
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs);
 if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return -1;}
 GLuint p=glCreateProgram();
 glProgramParameteri(p,GL_PROGRAM_BINARY_RETRIEVABLE_HINT,GL_TRUE);
 glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
 glDeleteShader(v);glDeleteShader(f);
 if(bh_has_async_link()){
  GLint done=0;
  for(;;){
   glGetProgramiv(p,BH_COMPLETION_STATUS,&done);if(done)break;
#ifdef NCZ_SDL
   SDL_Delay(200);
#else
   usleep(200000);
#endif
  }
 }
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);
 if(ok){bh_cache_store(p,path);bh_est_write(path,now()-from);}
 char failed[1120];snprintf(failed,sizeof failed,"%s.failed",path);
 if(ok)bbg_remove(failed);else(void)bbg_write(failed,"1\n",2);
 const char*scene=ok?strstr(fs,"#define BH_SCENE "):NULL;
 char note[1200];
 if(scene&&bh_ready_note(note,sizeof note,vs,atoi(scene+17))){(void)bbg_write(note,path,strlen(path));bh_wormhole_mark(vs);}
 else{char l[8192];glGetProgramInfoLog(p,sizeof l,0,l);fprintf(stderr,"blackhole link: %s\n",l);}
 glDeleteProgram(p);
 return ok&&bbg_exists(path)?0:-1;
}
static int bh_build_job(const char*path,const char*vs,const char*fs){
#if defined(NCZ_SDL) && defined(_WIN32)
 const char*at=strstr(fs,"#define BH_SCENE ");
 const int scene=at?atoi(at+17):-1;
 const Uint64 from=SDL_GetTicks();
 char own[1100];
 /* A job left by the other graphics path or an old driver: not a failure. */
 if(!bh_cache_path(own,sizeof own,vs,fs)||strcmp(own,path))return bh_build_job_run(path,vs,fs);
 /* Left set if this process ends here: a crash or the time limit. */
 if(bh_gl_route_is_wgl())bh_wgl_building(true);
 bh_report_note_build(scene,0.,"started");
 const int r=bh_build_job_run(path,vs,fs);
 bh_report_note_build(scene,(double)(SDL_GetTicks()-from)/1000.,r?"failed":"built");
 if(bh_gl_route_is_wgl()){bh_wgl_building(false);if(r)bh_wgl_failed();}
 return r;
#else
 return bh_build_job_run(path,vs,fs);
#endif
}
#ifdef __ANDROID__
/* The app's builder process, with a context current: builds every queued job
 * beside cache_path, then returns. */
#include <sys/resource.h>
static int bh_android_build(const char*path,const char*vs,const char*fs){
 /* bbg_run goes to the lowest priority, which on a phone triples the wait. */
 (void)setpriority(PRIO_PROCESS,0,5);
 return bh_build_job(path,vs,fs);
}
void bh_android_ray_builder(const char*cache_path){bbg_run(cache_path,bh_android_build);}
#endif
/* Set when the ray marcher is left to the builder process. */
static int g_ray_building;
/* A ray marcher linked beside the cells is in the program cache. The next scene
 * starts on it; only a scene that cells cannot draw (the wormhole) is restarted
 * for it at once. */
static int g_ray_ready,g_ray_awaited,g_ray_failed;
static char g_ray_path[1100]; /* the program the builder was last asked for */
#include "blackhole_splash.h"
#ifdef NCZ_SDL
int ncz_harness_splash_frame(int*w,int*h);
void ncz_harness_splash_present(void);
/* The multi-variant warm-up pass (src/ncz_sdl_warm.h): the variant the pass is
 * on, and the counters it reports. A run without --warm-cache=all never sets
 * bh_warm_variant, so every other path is exactly as before. */
#include "ncz_sdl_warm.h"
#include "bh_warm_source.h"
static const BhShaderVariant *bh_warm_variant;   /* NULL: the ordinary path */
/* What the pass reached on this variant: -1 the compile or the link failed,
 * 0 the pass compiled it here, 1 the program was in the cache already.
 * bh_build_program reports it; the pass reads it. The pass starts each variant
 * at -1, so only an explicit report ever counts as built or cached. */
static int bh_warm_outcome;
static int bh_splash_mode(void){
 const char*m=getenv("NCZ_BLACKHOLE_SPLASH");
 if(m&&!strcmp(m,"off"))return 0;
 if(m&&!strcmp(m,"on"))return 2;
 /* The multi-variant warm-up pass never covers the screen: it runs in a hidden
  * window and draws nothing. */
 if(bh_warm_variant)return 0;
 return 1;
}
static int bh_splash_frame(const char*fs,double est,double el){
 int lines=1;for(const char*c=fs;*c;c++)if(*c=='\n')lines++;
 bhs_info in={(const char*)glGetString(GL_RENDERER),(const char*)glGetString(GL_VERSION),lines,SDL_GetNumLogicalCPUCores(),est,"COMPILING",0};
 int w,h;
 if(!ncz_harness_splash_frame(&w,&h))return -1;
 bhs_draw(&in,el,w,h);
 ncz_harness_splash_present();
 return 0;
}
/* A ray marcher that is still being built when the wait for it is over. The
 * build goes on beside the cells and ends in the program cache, so that a
 * later start has it at once. */
/* ran: seconds this process has really been at it, est: what the last finished
 * build took on this device (0: none yet). */
/* A phone or TV host starts every scene in a new context of one share group,
 * and clears the engine's globals. What is being linked, and what comes after
 * it, stay. */
#if defined(BH_TOUCH_VIEW)&&defined(__APPLE__)
#define BH_ACROSS_SCENES __attribute__((section("__DATA,__bh_keep")))
#elif defined(BH_TOUCH_VIEW)&&defined(__ANDROID__)
#define BH_ACROSS_SCENES __attribute__((section("bh_keep")))
#else
#define BH_ACROSS_SCENES
#endif
static struct {GLuint p;char path[1100];Uint64 seen;double ran,est;}g_late BH_ACROSS_SCENES={0};
#ifdef BH_TOUCH_VIEW
/* The program to link next: the latest scene that asked. One at a time. */
static struct {char*vs,*fs;char path[1100];}g_next BH_ACROSS_SCENES={0};
/* Outside the kept section, so every new scene starts with 0. Invariants: a
 * queued link starts only when none is in flight (bh_build_poll calls
 * bh_build_next only then), so a finished link is always stored under its own
 * path; and bh_build_is_late() is false once nothing is in flight or queued,
 * whatever this says. */
static int g_waiting;   /* this scene's program is being linked, or is next */
static void bh_next_drop(void){free(g_next.vs);free(g_next.fs);g_next.vs=g_next.fs=NULL;g_next.path[0]=0;}
#ifdef __ANDROID__
/* The program another process of the app is compiling for this scene, "" when
 * none: a driver that cannot link beside the drawing never compiles the ray
 * marcher here. */
static char g_away[1100];
#endif
#endif
/* Seconds the progress picture may stay up before the cells take over; 0 = no
 * limit. Only the Direct3D compiler on Windows is known to need minutes. */
static double bh_build_limit(void){
 const char*e=getenv("NCZ_BLACKHOLE_BUILD_LIMIT");
 if(e&&*e)return atof(e);
#ifdef _WIN32
 return 30.;
#else
 return 0.;
#endif
}
/* Returns 0 when linked, 1 when the time is up, -1 when the saver should end. */
static int bh_wait_link(GLuint p,const char*fs,double est,int mode,double limit){
 if(!bh_has_async_link())return 0;
 Uint64 t0=SDL_GetTicks();
 for(;;){
  double el=(double)(SDL_GetTicks()-t0)/1000.0;
  GLint done=0;
  glGetProgramiv(p,BH_COMPLETION_STATUS,&done);
  if(done&&!(mode==2&&el<8.0))break;
  if(!done&&limit>0.&&el>=limit)return 1;
  if(mode&&(mode==2||el>1.0)){if(bh_splash_frame(fs,est,el)<0)return -1;}
  else{int w,h;if(!ncz_harness_splash_frame(&w,&h))return -1;}
  SDL_Delay(40);
 }
 return 0;
}
#endif
#ifdef __APPLE__
/* The Metal renderer ships compiled pipelines. This links a program from them,
 * or from what the builder has compiled, without ever compiling: 0 when they do
 * not have it, and then the builder is asked as anywhere else. */
#define BH_LINK_CACHED_ONLY 0x4D48424F /* NCZ Metal's own program parameter */
static GLuint bh_link_compiled(const char*vs,const char*fs){
 const char*version=(const char*)glGetString(GL_VERSION);
 if(!version||!strstr(version,"NCZ Metal"))return 0; /* anything else would compile */
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs),p=glCreateProgram();
 glProgramParameteri(p,BH_LINK_CACHED_ONLY,1);
 glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
 glDeleteShader(v);glDeleteShader(f);
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);
 if(!ok){(void)glGetError();glDeleteProgram(p);return 0;}
 return p;
}
#endif
/* This GPU is offered no ray marcher (bh_gpu_ray_hidden). A capture is a still
 * asked for on purpose and keeps it. */
static int bh_ray_hidden(void){
 return !ncz_opts_get(&g_o,"capture")[0]&&bh_gpu_ray_hidden((const char*)glGetString(GL_RENDERER));
}
static GLuint bh_build_program(const char*vs,const char*fs){
 if(bh_ray_hidden()){
  if(getenv("NCZ_BLACKHOLE_WARM"))ncz_harness_die(0);
  return 0;
 }
 char path[1100];
 int cached=bh_cache_path(path,sizeof path,vs,fs);
#ifdef NCZ_SDL
 int mode=bh_splash_mode();
#endif
 if(cached){
  GLuint p=bh_cache_load(path);
  if(p){fprintf(stderr,"[diag] blackhole program cache hit\n");
#ifdef NCZ_SDL
   /* The pass counts a hit and carries on to the next variant. */
   if(bh_warm_variant){bh_warm_outcome=1;glDeleteProgram(p);return 0;}
#endif
   if(getenv("NCZ_BLACKHOLE_WARM")){glDeleteProgram(p);ncz_harness_die(0);return 0;}
   return p;}
 }
 /* The ray marcher is never compiled by the process that draws: without a
  * built program the cells draw and a process of its own compiles it. Only a
  * warm-up, which is such a compile, and NCZ_BLACKHOLE_BACKGROUND=off (tests
  * and diagnostics) compile here. */
 int here=!bbg_enabled();
#ifdef NCZ_SDL
 if(bh_warm_variant)here=1;
#endif
 if(!here){
#ifdef __APPLE__
  if(!getenv("NCZ_BLACKHOLE_WARM")){
   GLuint p=bh_link_compiled(vs,fs);
   if(p)return p;
  }
#endif
  if(getenv("NCZ_BLACKHOLE_WARM")){
   if(cached&&bbg_queue(path,vs,fs))bbg_run(path,bh_build_job);
   ncz_harness_die(0);return 0;
  }
  if(cached&&bbg_request(path,vs,fs)){
   fprintf(stderr,"[engine] blackhole ray marcher not built yet: it is built in the background\n");
   g_ray_building=1;
   snprintf(g_ray_path,sizeof g_ray_path,"%s",path);
  }else fprintf(stderr,"[engine] blackhole ray marcher cannot be built in the background here: not used\n");
  return 0;
 }
#ifdef NCZ_SDL
 double est=cached?bh_est_read(path):0;
 if(est<=0){
#ifdef _WIN32
  {const char*rr=(const char*)glGetString(GL_RENDERER);
   est=(rr&&strcasestr(rr,"intel"))?240:120;}   /* measured: about 4 minutes for the default scene on an Iris Xe */
#endif
 }
 Uint64 b0=SDL_GetTicks();
#endif
#ifdef __ANDROID__
 /* The app sees the job and starts its builder process (bbg_run there). Without
  * a cache to hand the program over in, there is no ray marcher. */
 if(!bh_has_async_link()){
  if(cached&&bbg_queue(path,vs,fs)){snprintf(g_away,sizeof g_away,"%s",path);g_waiting=1;}
  else g_ray_failed=1;
  return 0;
 }
#endif
#ifdef BH_TOUCH_VIEW
 if(g_late.p&&cached){
  if(strcmp(g_late.path,path)){
   bh_next_drop();
   g_next.vs=strdup(vs);g_next.fs=strdup(fs);snprintf(g_next.path,sizeof g_next.path,"%s",path);
   if(!g_next.vs||!g_next.fs)bh_next_drop();
   g_waiting=g_next.fs!=NULL;
  }else{bh_next_drop();g_waiting=1;}
  return 0;
 }
#endif
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs);
 if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);
#ifdef NCZ_SDL
  if(bh_warm_variant)bh_warm_outcome=-1;
#endif
  return 0;}
 fprintf(stderr,"[diag] blackhole compiling the ray marcher in this process\n");
 GLuint p=glCreateProgram();
 if(cached)glProgramParameteri(p,GL_PROGRAM_BINARY_RETRIEVABLE_HINT,GL_TRUE);
 glAttachShader(p,v);glAttachShader(p,f);
#ifdef NCZ_SDL
 if(mode&&!bh_has_async_link()&&bh_splash_frame(fs,est,0)<0){glDeleteProgram(p);ncz_harness_die(0);return 0;}
#endif
 glLinkProgram(p);
 glDeleteShader(v);glDeleteShader(f);
#ifdef NCZ_SDL
 /* Installation waits for the ray marcher, and a capture shows nothing else. */
 /* The wormhole has no cells to stand in: it waits. */
 double limit=getenv("NCZ_BLACKHOLE_WARM")||ncz_opts_get(&g_o,"capture")[0]||g_b.sc.scene==BH_SC_WORMHOLE?0.:bh_build_limit();
 int waited=bh_wait_link(p,fs,est,mode,limit);
 if(waited<0){ncz_harness_die(0);return 0;}
 if(waited>0){
  fprintf(stderr,"[engine] blackhole ray marcher not ready after %.0f s: it is built in the background\n",limit);
  g_late.p=p;g_late.seen=SDL_GetTicks();g_late.ran=(double)(g_late.seen-b0)/1000.0;g_late.est=est;snprintf(g_late.path,sizeof g_late.path,"%s",cached?path:"");
#ifdef BH_TOUCH_VIEW
  bh_next_drop(); /* the latest request wins over one still queued */
  g_waiting=1;
#endif
  return 0;
 }
#endif
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);
 if(!ok){char l[8192];glGetProgramInfoLog(p,sizeof l,0,l);fprintf(stderr,"blackhole link: %s\n",l);glDeleteProgram(p);
#ifdef NCZ_SDL
  if(bh_warm_variant)bh_warm_outcome=-1;
#endif
  return 0;}
#ifdef NCZ_SDL
 if(cached){bh_cache_store(p,path);bh_est_write(path,(double)(SDL_GetTicks()-b0)/1000.0);}
 fprintf(stderr,"[diag] blackhole program build %.1f s\n",(double)(SDL_GetTicks()-b0)/1000.0);
 /* The pass counts the build and carries on; the cache write above has already
  * happened, so the next variant starts from a cache this one filled. */
 if(bh_warm_variant){bh_warm_outcome=0;glDeleteProgram(p);return 0;}
 if(getenv("NCZ_BLACKHOLE_WARM")){glDeleteProgram(p);ncz_harness_die(0);return 0;}
#else
 if(cached)bh_cache_store(p,path);
 if(getenv("NCZ_BLACKHOLE_WARM")){glDeleteProgram(p);ncz_harness_die(0);return 0;}
#endif
 return p;
}
#ifdef NCZ_SDL
#ifdef BH_TOUCH_VIEW
#ifdef __ANDROID__
static int bh_build_away(void){return g_away[0]!=0;}
/* The builder writes the program before it removes the job, so a job that is
 * gone without one could not be built (or the app gave the build up). */
static void bh_build_away_poll(void){
 char job[1120];
 if(!g_away[0])return;
 snprintf(job,sizeof job,"%s.job",g_away);
 const int gone=!bbg_exists(job),built=bbg_exists(g_away);
 if(!built&&!gone)return;
 if(g_waiting){g_ray_ready=built;g_ray_failed=!built;}
 g_away[0]=0;
}
#else
static int bh_build_away(void){return 0;}
#endif
static int bh_build_is_late(void){return g_waiting&&(g_late.p||g_next.fs||bh_build_away());}
/* Starts the queued link, unless the device is warm. */
static void bh_build_next(void){
 if(!g_next.fs||g_heat.level>=BHT_WARM)return;
 if(!bbg_exists(g_next.path)){
  GLuint v=comp(GL_VERTEX_SHADER,g_next.vs),f=comp(GL_FRAGMENT_SHADER,g_next.fs);
  GLuint p=v&&f?glCreateProgram():0;
  if(p){
   glProgramParameteri(p,GL_PROGRAM_BINARY_RETRIEVABLE_HINT,GL_TRUE);
   glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
   g_late.p=p;g_late.seen=SDL_GetTicks();g_late.ran=0.;g_late.est=bh_est_read(g_next.path);
   snprintf(g_late.path,sizeof g_late.path,"%s",g_next.path);
  }else if(g_waiting)g_ray_failed=1;
  if(v)glDeleteShader(v);
  if(f)glDeleteShader(f);
 }else if(g_waiting)g_ray_ready=1;
 bh_next_drop();
}
#else
static int bh_build_is_late(void){return g_late.p!=0;}
#endif
/* About once a second while the cells draw. */
static void bh_build_poll(void){
 GLint done=0,ok=0;
#ifdef __ANDROID__
 bh_build_away_poll();
#endif
#ifdef BH_TOUCH_VIEW
 if(!g_late.p){bh_build_next();return;}
#else
 if(!g_late.p)return;
#endif
 /* A suspended app does no compiling: a long gap between polls is not time spent. */
 Uint64 t=SDL_GetTicks();
 g_late.ran+=fmin((double)(t-g_late.seen)/1000.0,2.0);g_late.seen=t;
 glGetProgramiv(g_late.p,BH_COMPLETION_STATUS,&done);
 if(!done)return;
 glGetProgramiv(g_late.p,GL_LINK_STATUS,&ok);
 double sec=g_late.ran;
 if(ok&&g_late.path[0]){bh_cache_store(g_late.p,g_late.path);bh_est_write(g_late.path,sec);}
#ifdef BH_TOUCH_VIEW
 /* This scene's only if it waits and nothing else is queued for it. */
 int mine=g_waiting&&!g_next.fs;
#else
 int mine=1;
#endif
 if(mine){g_ray_ready=ok&&g_late.path[0]&&bbg_exists(g_late.path);g_ray_failed=!ok;}
 fprintf(stderr,"[engine] blackhole ray marcher %s after %.0f s\n",ok?"is in the program cache":"could not be built",sec);
 /* Not deleted: that could wait for what the driver still builds for it. */
 g_late.p=0;
}
static int bh_pin_shader_variant(void);
/* Compile the program of one warm-up variant: the defines block of
 * bh_warm_variants.h, the same vertex shader init_blackhole uses, and the same
 * cache write. Nothing is drawn and nothing is shown, so a pass over the whole
 * scene list costs one process and no window on the screen.
 *
 * The options the variant needs are applied as defaults, so a value the user
 * set on the command line still wins, and the scene the variant names is applied
 * after the resolve: the program must be the one the table names, or the cache
 * key would not match the scene that selects it.
 *
 * Returns 0 when the program reached the cache, 1 when it was already there,
 * and -1 when the compile or the link failed. */
static int bh_warm_compile(const BhShaderVariant *v, const char *vs)
{
    if (!v || !vs) return -1;
    const ncz_opts *o = ncz_harness_opts();
    if (!o) return -1;
    /* A warm-up pass compiles the scene program only: a --screen-role=data
     * command line would otherwise build the panel instead of a scene. */
    ncz_opts_set_default((ncz_opts *)o, "screen-role", "scene");
    char source[1024];
    if (bh_variant_defines(v, source, sizeof source) < 0) {
        fprintf(stderr, "blackhole: warm variant defines do not fit\n");
        return -1;
    }
    /* What the variant asks the options for, as defaults: the scene it warms,
     * the light tier, the paths the table switches on. */
    ncz_opts_set_default((ncz_opts *)o, "scene", ncz_warm_scene_names[v->scene]);
    if (v->lite) ncz_opts_set_default((ncz_opts *)o, "scene-quality", "light");
    /* The paths the table switches on. The stable-variant pin turns the Kerr
     * and the infall path off for a predictable first run (Intel on Windows),
     * so a warm-up that honoured the pin would cache nothing for those scenes;
     * the pass asks for them instead, and the axes below name the program the
     * table means whatever the resolve chose. */
    if (v->kerr) ncz_opts_set_default((ncz_opts *)o, "kerr", "on");
    if (v->tidal) ncz_opts_set_default((ncz_opts *)o, "infall", "low");
    if (v->ambient_volumes) ncz_opts_set_default((ncz_opts *)o, "environment", "supermassive");
    /* Re-resolve from those defaults for this variant: the first variant of the
     * pass resolves the launch options, every later one resolves its own. */
    g_o_ready = 0;
    memset(&g_b, 0, sizeof g_b);
    g_bh_scene_random = 0;
    g_bh_scene_rotate_s = 0;
    bh_resolve();
    bh_pin_shader_variant();
    /* The variant's own axes, applied last so the program is the one the table
     * names whatever the resolve chose. */
    g_b.sc.scene = v->scene;
    g_b.sc.light = v->light;
    /* Fail closed: only an explicit report from bh_build_program moves this
     * variant off failed, to built (0) or to cached (1). */
    bh_warm_outcome = -1;
    bh_warm_variant = v;
    char path[4096];
    size_t n = 0;
    char *base = ncz_asset_path("blackhole.frag", path, (int)sizeof path)
                     ? (char *)SDL_LoadFile(path, &n) : NULL;
    if (!base) { fprintf(stderr, "blackhole: cannot locate shader\n"); bh_warm_variant = NULL; return -1; }
    if (strncmp(base, "#version", 8)) {
        fprintf(stderr, "blackhole: shader must start with a #version line\n");
        SDL_free(base); bh_warm_variant = NULL; return -1;
    }
    /* The header is the first line, the defines block goes in after it, and the
     * tail is everything from there to the NUL SDL_LoadFile appended. The three
     * copies, the two rules they depend on and the size they are checked
     * against all live in bh_warm_source.h, so one place states them and
     * tests/test_bh_warm_source.c proves them without a GPU. */
    char *frag = ncz_warm_splice(base, n, source);
    SDL_free(base);
    if (!frag) {
        fprintf(stderr, "blackhole: warm shader source does not fit\n");
        bh_warm_variant = NULL; return -1;
    }
    GLuint program = bh_build_program(vs, frag);
    /* The pass only wanted the program in the cache, so nothing keeps it. */
    if (program) glDeleteProgram(program);
    /* bh_build_program deletes the program for a warm variant, so its return
     * value says only that the pass ran; the outcome lives in bh_warm_outcome. */
    int outcome = bh_warm_outcome;
    free(frag);
    bh_warm_variant = NULL;
    return outcome;
}
/* The multi-variant warm-up pass: every variant of the plan, one after another,
 * each in the cache before the next one starts. The harness calls this once the
 * context is live; the process ends when the pass ends. */
void ncz_bh_warm_all(const NczWarmPlan *plan)
{
    static const char *vs =
        "#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}\n";
    if (!plan || !plan->n) return;
    int built = 0, cached = 0, failed = 0;
    for (size_t i = 0; i < plan->n; i++) {
        const BhShaderVariant *v = &plan->variant[i];
        fprintf(stderr, "[diag] blackhole warm variant %s (lite=%d)\n",
                ncz_warm_variant_scene(v), v->lite);
        int outcome = bh_warm_compile(v, vs);
        if (outcome < 0) failed++;
        else if (outcome == 0) built++;
        else cached++;
    }
    fprintf(stderr, "[diag] blackhole warm cache: %d built, %d cached, %d failed\n",
            built, cached, failed);
    fflush(stderr);
}
#else
static int bh_build_is_late(void){return 0;}
static void bh_build_poll(void){}
#endif
#ifdef BH_TOUCH_VIEW
/* 0: no ray marcher wanted; 1: being built; 2: built; 3: could not be. */
static _Atomic double g_hole_rs_km,g_unit_rs_km;
/* Read on the render thread when publishing the frame status. */
void bh_mobile_draw_readouts(int shown){
 g_b.telemetry=shown;
 g_b.scale_reference=shown;
}
int bh_mobile_camera_id(bool *flight){
 State*s=g_tour_state;
 *flight=s&&s->tour_on&&s->tour.flying&&!s->tour.watch&&!s->tour.reduced_motion&&bha_flights[g_b.sc.scene].count;
 return s&&s->tour_on&&!s->tour.user_off&&s->tour_cam.view?s->tour_cam.index:-1;
}
const char *bh_mobile_readouts(void){
 if(!g_b.telemetry||!g_bho_valid||g_bh_host_text_off||bh_hud_style()==BHH_OFF)return "";
 if(bh_hud_style()==BHH_CLASSIC){
  size_t at=0;int n=0;
  g_hud.snapshot[0]=0;
  for(int i=0;i<g_bho_lay.n;i++){
   const bho_block*b=&g_bho_lay.b[i];
   for(int j=0;j<b->line_count&&at<sizeof g_hud.snapshot;j++)
    at+=(size_t)snprintf(g_hud.snapshot+at,sizeof g_hud.snapshot-at,"hud%d\t|%s|VIEW\n",n++,b->lines[j]);
  }
 }
 return g_hud.snapshot;
}
double bh_mobile_unit_rs_km(void){return g_unit_rs_km;}
double bh_mobile_hole_rs_km(void){return g_hole_rs_km;}
int bh_mobile_ray_build(void){return bh_build_is_late()?1:g_ray_failed?3:g_ray_ready?2:0;}
const char*bh_mobile_scene_object(const char*scene,uint32_t seed){
 if(!scene||!seed)return NULL;
 int id=bh_scene_id(scene);
 const bh_object*o=bhc_scene(id)?bhc_object(id):bh_object_for_scene(scene,seed);
 return o?o->preset:NULL;
}
/* What the running scene really is: the engine may draw another scene than it
 * was asked for, and ties a catalog object to some. "" where there is none. */
void bh_mobile_drawn(char*scene,size_t scene_cap,char*object,size_t object_cap,char*palette,size_t palette_cap){
 snprintf(scene,scene_cap,"%s",g_bh_scene_name);
 snprintf(object,object_cap,"%s",g_b.object&&g_b.object->preset?g_b.object->preset:"");
 /* An object's own look or a holiday may replace the palette asked for. */
 snprintf(palette,palette_cap,"%s",bh_palette_name(g_b.pal_seq[0]));
}
/* Called between frames, whatever draws, so a link ends and the next begins. */
void bh_mobile_ray_tick(void){bh_build_poll();}
const char*bh_mobile_spin_source(void){
 if(!strcmp(g_bh_spin_basis,"set")||!strcmp(g_bh_spin_basis,"est"))return g_bh_spin_basis;
 return "generated";
}
const char*bh_mobile_flow(void){
 if(g_b.disk_emission<=0.f||(bh_disk_active(g_b.sc.scene,g_b.flow)&&ncz_opts_get_float(&g_o,"accretion-rate")<=0.))return "off";
 return g_b.flow==flow_id("riaf")?"dim":g_b.flow==flow_id("disk")?"disk":"gas";
}
int bh_mobile_burst(void){
 return g_b.sc.scene!=BH_SC_GRB?0:bhcl_kind(&g_b.sc)==BHCL_SHORT?-1:1;
}
/* The build's own measure: there are no steps to count, only time. */
void bh_mobile_ray_times(double*elapsed,double*estimate){
 *elapsed=bh_build_is_late()?g_late.ran:0.;*estimate=bh_build_is_late()?g_late.est:0.;
}
#endif
/* Bake the noise texture and upload it as an RGBA8 mipmapped, GL_REPEAT
 * texture.
 *
 * Channels (see src/bh_noise_bake.h):
 *   R = the base value-noise octave.
 *   G = the four-octave fbm sum.
 *   B = the base octave at twice the frequency.
 *   A = the base octave at four times the frequency.
 *
 * The shader samples it with GL_LINEAR_MIPMAP_LINEAR, so the mip chain is
 * what keeps a minified disk from aliasing into a shimmering moire.
 *
 * A failure here is NOT fatal: the shader keeps its procedural noise path
 * and the frame looks the same, just slower. That is the fallback the task
 * asks for, and it is why the bake's failure path only logs. */
static void bh_noise_upload(State*s){
 s->noise_tx=0;
 s->noise_ready=0;
 /* "off" is the only value that turns the baked path off; anything else
  * (including an unset option) uses it. */
 if(!s->nucleus&&!strcmp(ncz_opts_get(&g_o,"baked-noise"),"off"))return;
 const int size=BH_NOISE_TEX_SIZE;
 const int cells=BH_NOISE_CELLS;
 size_t bytes=(size_t)size*(size_t)size*4u;
 uint8_t*px=(uint8_t*)malloc(bytes);
 if(!px){fprintf(stderr,"blackhole: baked noise buffer failed; using the procedural path\n");return;}
 if(bh_noise_bake(px,size,cells,BH_NOISE_SEED)!=0){
  fprintf(stderr,"blackhole: baked noise bake failed; using the procedural path\n");
  free(px);return;
 }
 GLint texture,buffer,row,skip_x,skip_y;
 glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
 glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&buffer);
 glGetIntegerv(GL_UNPACK_ROW_LENGTH,&row);glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&skip_x);
 glGetIntegerv(GL_UNPACK_SKIP_ROWS,&skip_y);
 if(glGetError()!=GL_NO_ERROR){free(px);return;}
 glGenTextures(1,&s->noise_tx);
 if(!s->noise_tx){free(px);return;}
 glBindTexture(GL_TEXTURE_2D,s->noise_tx);
 glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
 glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,px);
 free(px);
 glGenerateMipmap(GL_TEXTURE_2D);
 /* REPEAT in both axes: the field is tileable by construction, and the
  * shader addresses it in a domain that spans many tiles. */
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 s->noise_ready=glGetError()==GL_NO_ERROR;
 glBindTexture(GL_TEXTURE_2D,(GLuint)texture);
 glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)buffer);
 glPixelStorei(GL_UNPACK_ROW_LENGTH,row);glPixelStorei(GL_UNPACK_SKIP_PIXELS,skip_x);glPixelStorei(GL_UNPACK_SKIP_ROWS,skip_y);
 if(!s->noise_ready){
  glDeleteTextures(1,&s->noise_tx);s->noise_tx=0;
  fprintf(stderr,"blackhole: noise upload failed; using the procedural path\n");return;
 }
 fprintf(stderr,"[diag] blackhole baked noise %dx%d cells=%d seed=%u\n",size,size,cells,BH_NOISE_SEED);
}
/* Fragment surface maps for the tidal-disruption scene (src/bh_fragment_maps.h,
 * baked by tools/bh-fragment-maps.py). The header stores heights only; the
 * slopes are derived here. One RGBA8 array texture: R height, GB normal xy.
 * No mip chain: the shader reads it with an explicit LOD inside its
 * integrator loop. Texture unit 13. A failure leaves the texture at 0 and the
 * fragments render black-mapped, which is harmless. */
static void bh_fragment_maps_upload(State*s){
 const int n=BH_FRAGMENT_MAP_SIZE,layers=BH_FRAGMENT_MAPS;
 uint8_t*px=(uint8_t*)malloc((size_t)n*(size_t)n*(size_t)layers*4u);
 if(!px)return;
 for(int l=0;l<layers;l++){
  const unsigned char*h=bh_fragment_maps[l];
  uint8_t*o=px+(size_t)l*(size_t)n*(size_t)n*4u;
  for(int y=0;y<n;y++)for(int x=0;x<n;x++){
   int xm=(x+n-1)%n,xp=(x+1)%n,ym=(y+n-1)%n,yp=(y+1)%n;
   float dx=(h[y*n+xm]-h[y*n+xp])*(6.f/255.f),dy=(h[ym*n+x]-h[yp*n+x])*(6.f/255.f);
   float inv=1.f/sqrtf(dx*dx+dy*dy+1.f);
   uint8_t*q=o+((size_t)y*(size_t)n+(size_t)x)*4u;
   q[0]=h[y*n+x];
   q[1]=(uint8_t)lrintf((dx*inv*.5f+.5f)*255.f);
   q[2]=(uint8_t)lrintf((dy*inv*.5f+.5f)*255.f);
   q[3]=255;
  }
 }
 glGenTextures(1,&s->frag_maps_tx);
 if(s->frag_maps_tx){
  glActiveTexture(GL_TEXTURE13);
  glBindTexture(GL_TEXTURE_2D_ARRAY,s->frag_maps_tx);
  glPixelStorei(GL_UNPACK_ALIGNMENT,1);
  glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,n,n,layers,0,GL_RGBA,GL_UNSIGNED_BYTE,px);
  glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 }
 free(px);
}
/* Body volumes for the tidal-disruption scene (src/bh_body_volumes.h, baked
 * by tools/bh-body-volumes.py): eight signed-distance volumes, stored as
 * base64. They are decoded here and uploaded side by side along x into one
 * R8 3D texture on unit 14, linear, clamped. A failure leaves the texture at
 * 0; the shader then finds no surface and draws no solid bodies. */
static int bh_b64_value(int ch){
 if(ch>='A'&&ch<='Z')return ch-'A';
 if(ch>='a'&&ch<='z')return ch-'a'+26;
 if(ch>='0'&&ch<='9')return ch-'0'+52;
 if(ch=='+')return 62;
 if(ch=='/')return 63;
 return -1;
}
static void bh_body_volumes_upload(State*s){
 const int n=BH_BODY_VOLUME_SIZE,count=BH_BODY_VOLUMES;
 const size_t per=(size_t)n*(size_t)n*(size_t)n;
 uint8_t*one=(uint8_t*)malloc(per);
 uint8_t*px=(uint8_t*)malloc(per*(size_t)count);
 if(!one||!px){free(one);free(px);return;}
 memset(px,255,per*(size_t)count);
 for(int v=0;v<count;v++){
  const char*t=bh_body_volumes_b64[v];
  size_t got=0;unsigned acc=0;int bits=0;
  for(;*t&&got<per;t++){
   int d=bh_b64_value((unsigned char)*t);
   if(d<0)continue;
   acc=(acc<<6)|(unsigned)d;bits+=6;
   if(bits>=8){bits-=8;one[got++]=(uint8_t)((acc>>bits)&255u);}
  }
  if(got!=per){fprintf(stderr,"blackhole: body volume %d is short (%zu of %zu bytes)\n",v,got,per);continue;}
  for(int z=0;z<n;z++)for(int y=0;y<n;y++)
   memcpy(px+((size_t)z*(size_t)n+(size_t)y)*(size_t)n*(size_t)count+(size_t)v*(size_t)n,
          one+((size_t)z*(size_t)n+(size_t)y)*(size_t)n,(size_t)n);
 }
 glGenTextures(1,&s->body_vol_tx);
 if(s->body_vol_tx){
  glActiveTexture(GL_TEXTURE14);
  glBindTexture(GL_TEXTURE_3D,s->body_vol_tx);
  glPixelStorei(GL_UNPACK_ALIGNMENT,1);
  glTexImage3D(GL_TEXTURE_3D,0,GL_R8,n*count,n,n,0,GL_RED,GL_UNSIGNED_BYTE,px);
  glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 }
 free(one);free(px);
}
static GLint bh_infall_uniform(State*s,const char*name){
 return glGetUniformLocation(s->infall_program,name);
}

static void bh_nucleus_uniforms(const State *s, GLuint program)
{
 if(!s->nucleus)return;
 glUniform1i(glGetUniformLocation(program,"u_nucleus_noise"),1);
 glUniform4fv(glGetUniformLocation(program,"u_nucleus"),1,s->nucleus_dust);
 glUniform2fv(glGetUniformLocation(program,"u_dust_seed"),1,s->dust_seed);
 glUniform1f(glGetUniformLocation(program,"u_cluster_dust"),s->cluster_count>0&&!bh_zoom_baked_dust());
}

/* The quasar's inflow replaces the folded disk; folded-disk=off and the
 * volumetric flows keep their own look. */
static int bh_feeding_on(void){
 return (g_b.sc.scene==BH_SC_QUASAR||(g_b.sc.scene==BH_SC_GALAXY&&!g_b.sc.gal_true))&&g_b.folded_disk&&g_b.flow<.5f;
}
/* The zoom's scene time runs at its own speed; the gas keeps the pace it has in
 * the scene of its preset. */
static double bh_feeding_clock(const State*s,double bt){
 if(g_b.sc.scene==BH_SC_GALAXY&&g_nucleus.ready){
  double own=ncz_opts_get_float(&g_o,"speed");
  if(own>0.)bt*=ncz_opts_get_float(&g_nucleus.o,"speed")/own;
 }
 return bhq_clock(bt,s->mass);
}
/* Rows for the stars of the feeding queue, in the disk frame of the sprite
 * pass. A star fades as its gas is drawn out; the disk shader has the stream. */
static void bh_feeding_rows(const State *s,double bt,float rows[][BHI_TEXELS][4]){
 double clock=bh_feeding_clock(s,bt),sense=s->v[4]<0.f?-1.:1.;
 for(int i=0;i<BHQ_VICTIMS;i++){
  BhqVictim v=bhq_victim(s->launch_seed,i,clock);
  float (*row)[4]=rows[i];
  memset(row,0,sizeof(float)*BHI_TEXELS*4);
  row[0][0]=1e3f;row[1][3]=7.f;row[3][0]=4000.f;
  if(v.kind==BHQ_GAS_CLOUD||v.r<1.15)continue;
  double a=sense*(v.angle-bhq_wind(v.r)),c=cos(a),n=sin(a),beta=sqrt(.5/fmax(v.r-1.,2.));
  double seen=(1.-v.stretch)*fmin(1.,(BHQ_START-v.r)/3.)*fmin(1.,(v.r-1.15)/1.5);
  row[0][0]=(float)(v.r*c);row[0][1]=(float)(v.r*n);row[0][2]=.02f;
  row[0][3]=v.kind==BHQ_GIANT?(float)(6.5+3.*v.seed):4.f;
  row[1][0]=(float)(-n*sense*beta);row[1][1]=(float)(c*sense*beta);
  int giant=v.kind==BHQ_GIANT;
  row[2][0]=giant?1.f:.75f;row[2][1]=giant?.52f:.86f;row[2][2]=giant?.26f:1.f;
  row[2][3]=(float)(seen*(giant?2.6:2.));
  row[3][0]=giant?3700.f:9500.f;row[3][1]=(float)(97.*v.seed);
 }
}

static void bh_infall_setup(State*s){
 if(s->kerr.enabled)return;
 int tde_sprites=g_b.sc.tidal_ratio>1.&&s->trajectory_tx[0];
 const char *density=ncz_opts_get(&g_o,"infall");
 int profile=s->profile;
 if(!tde_sprites&&!s->nucleus&&(profile==BHI_OFF||!strcmp(density,"off")||g_b.sc.scene!=BH_SC_SINGLE))return;
 const ncz_gpu_tier_t *gpu_tier=ncz_gpu_tier_current();
 const char *gpu_class=ncz_gpu_class_current();
 int tier=gpu_tier->tier;
 if(!strcmp(gpu_class,"weak")&&!strcmp(ncz_opts_get(&g_o,"quality"),"auto"))
  tier=NCZ_TIER_LOW;
 if(s->nucleus){
  const char *torus=ncz_opts_get(&g_o,"torus"),*clouds=ncz_opts_get(&g_o,"clouds");
  int cloud_quality=!strcmp(clouds,"off")?0:!strcmp(clouds,"light")?1:!strcmp(clouds,"rich")?3:2;
  int nucleus_tier=gpu_tier->tier;
  if(!gpu_tier->forced)
   nucleus_tier=!strcmp(gpu_class,"weak")?NCZ_TIER_LOW:
                !strcmp(gpu_class,"mid")?NCZ_TIER_MEDIUM:NCZ_TIER_HIGH;
  bhi_nucleus_caps(nucleus_tier,cloud_quality,&s->cluster_count,&s->cloud_count);
  {int soft=bh_lite()?BHI_DEFAULT_CLOUDS_LITE:BHI_DEFAULT_CLOUDS_FULL;
   if(cloud_quality<3&&s->cloud_count>soft)s->cloud_count=soft;}
  if(bh_feeding_on()){
   /* The bodies being torn apart take the place of the default clouds. */
   if(ncz_opts_source(&g_o,"clouds")<=NCZ_SRC_PRESET)s->cloud_count=0;
   if(s->cloud_count>BHI_LINE_MAX-BHQ_VICTIMS)s->cloud_count=BHI_LINE_MAX-BHQ_VICTIMS;
   s->feeding=BHQ_VICTIMS;
   s->cloud_count+=BHQ_VICTIMS;
   if(s->mass>0.)fprintf(stderr,"[diag] blackhole feeding: a Sun-like star reaches its tidal radius at %.3g r_s; "
     "a 1 Msun giant is torn apart outside the hole above %.3g Rsun; orbits drawn %.3g times faster than nature\n",
     bhq_tidal_ratio(s->mass,1.,1.),bhq_min_giant(s->mass,1.),bhq_compression(s->mass,bhq_pace(s->mass)));
  }
  /* The nuclear cluster and clouds here are drawn a few horizons out; the
   * real ones are thousands of times farther. */
  if(g_b.sc.gal_true){s->cluster_count=0;s->cloud_count=0;s->feeding=0;}
  fprintf(stderr,"[diag] blackhole nucleus clouds=%d cluster stars=%d clock=%.2f of scene time\n",
          s->cloud_count,s->cluster_count,BHI_SCENE_TIME_SCALE*ncz_opts_get_float(&g_o,"infall-time-scale"));
  s->cluster=calloc((size_t)s->cluster_count,sizeof *s->cluster);
  if(!s->cluster)s->cluster_count=0;
  bhi_nucleus_seed(s->launch_seed^0x391ed3f5u,s->cluster,s->cluster_count,
                   s->line_clouds,s->cloud_count,g_b.disk_out);
  float opening=ncz_opts_get_float(&g_o,"torus-opening");
  if(opening<0)opening=30.f+30.f*bhs_u(s->launch_seed,0,996);
  float dust_density=!strcmp(torus,"off")||opening==0?0.f:ncz_opts_get_float(&g_o,"torus-density");
  /* The dust wall hid the reservoir that feeds the disk. Keep it for the
   * obscured preset, which looks through it, and for an explicit density. */
  if(s->feeding&&ncz_opts_source(&g_o,"torus-density")<=NCZ_SRC_DEFAULT&&
     strcmp(ncz_opts_get(&g_o,"preset"),"quasar-edge-on"))dust_density*=.1f;
  if(bh_zoom_baked_dust())dust_density=0.f;
  int samples=!strcmp(torus,"light")||(!strcmp(torus,"auto")&&nucleus_tier==NCZ_TIER_LOW)?3:8;
  s->cloud_light=ncz_opts_get_float(&g_o,"disk-brightness");
  s->nucleus_dust[0]=g_b.disk_out;
  s->nucleus_dust[1]=sinf(opening*.01745329252f);
  s->nucleus_dust[2]=dust_density;
  s->nucleus_dust[3]=samples;
  s->dust_seed[0]=bhs_u(s->launch_seed,0,994);
  s->dust_seed[1]=bhs_u(s->launch_seed,0,995);
  glUseProgram(s->program);
  bh_nucleus_uniforms(s,s->program);
  fprintf(stderr,"[diag] blackhole nucleus stars=%d clouds=%d torus_samples=%d opening=%.2f density=%.2f\n",
          s->cluster_count,s->cloud_count,samples,opening,dust_density);
 }
 if(tier==NCZ_TIER_LOW&&!ncz_opts_is_set(&g_o,"infall"))density="light";
 const BhiProfile *p=&bhi_profiles[profile];
 const char *classes=ncz_opts_get(&g_o,"infall-classes");
 unsigned mask=bhi_class_mask(classes);
 int cap=p->cap[tier];
 if(tier>NCZ_TIER_LOW&&!strcmp(density,"light"))cap=(cap+1)/2;
 if(tier>NCZ_TIER_LOW&&!strcmp(density,"normal"))cap=(4*cap+4)/5;
 int limit=ncz_opts_get_float(&g_o,"infall-max");
 if(limit)cap=cap<limit?cap:limit;
 /* A handful of slow bodies by default; infall=rich or infall-max asks for more. */
 {int soft=bh_lite()?BHI_DEFAULT_CAP_LITE:BHI_DEFAULT_CAP_FULL;
  if(!limit&&strcmp(density,"rich")&&cap>soft)cap=soft;}
 /* Heavy holes stay busy with small pieces: with scale-bodies=auto the cap grows with mass
  * toward BHI_MAX. An explicit infall-max, scale-bodies=off and mass=off keep the legacy cap. */
 int scale_bodies=s->mass>0.&&!strcmp(ncz_opts_get(&g_o,"scale-bodies"),"auto");
 if(!limit&&scale_bodies)cap=bhi_body_cap(cap,s->mass);
 double class_roll[BHI_CLASSES],*weights=NULL;
 if(strcmp(ncz_opts_get(&g_o,"randomize"),"off")){
  double density_roll=bh_randomize_infall(s->launch_seed,class_roll,BHI_CLASSES);
  if(!ncz_opts_is_set(&g_o,"infall")&&!limit)cap=(int)ceil(cap*density_roll);
  if(!ncz_opts_is_set(&g_o,"infall-classes"))weights=class_roll;
 }
 /* A dormant or lone hole has nothing falling in. */
 int quiet=bh_record_dormant()&&ncz_opts_source(&g_o,"infall")<=NCZ_SRC_PRESET&&!limit;
 fprintf(stderr,"[diag] blackhole infall bodies cap=%d clock=%.2f of scene time, spawn rate=%.2f\n",
         g_b.sc.scene==BH_SC_SINGLE&&!quiet?cap:0,BHI_SCENE_TIME_SCALE*ncz_opts_get_float(&g_o,"infall-time-scale"),ncz_opts_get_float(&g_o,"infall-rate"));
 bhi_init(&s->infall,s->launch_seed^0xa5f39591u,profile,g_b.sc.scene==BH_SC_SINGLE&&!quiet?cap:0,mask,
          ncz_opts_get_float(&g_o,"infall-rate"),weights,scale_bodies?s->mass:-1.);
 s->infall_companion=tde_sprites?0.f:ncz_opts_is_set(&g_o,"companion")?g_b.comp:(profile==BHI_STELLAR&&!g_bh_star_none?1.f:0.f);
 if(s->infall_companion>0.f)
  /* An unnamed system may draw a second companion. A catalog object keeps
   * the one donor its record and caption describe. */
  /* part 0 is the star; the others are its gas stream */
  {
   s->infall_stream=bh_stellar_look(s)?56:9;
   s->infall_companion_parts=quiet?1:1+s->infall_stream+(!g_b.object&&bhs_u(s->launch_seed,0,999)<.06f);
  }
 if(!tde_sprites&&!s->nucleus&&!s->infall.cap&&s->infall_companion<=0.f)return;
 static const char *fs="#version 300 es\nprecision highp float;"
  "flat in float v_cloud_seed;uniform highp sampler2D u_nucleus_noise;"
  "uniform vec2 u_dust_seed;"
  "in vec2 v_shape;flat in vec3 v_light;flat in float v_kind,v_curve;"
  "in vec2 v_rel;flat in vec3 v_shadow;flat in float v_gain;"
  "uniform float u_linear;out vec4 color;"
  "void main(){vec2 shape=v_kind>5.5?2.*gl_PointCoord-1.:v_shape;"
  "shape.y=shape.y*(1.+abs(v_curve))+v_curve*shape.x*shape.x;"
  "float r=dot(shape,shape);if(r>=1.)discard;"
  "float core=sqrt(1.-r);float profile=(v_kind<.5||v_kind>5.5)?core*(.32+.68*core):"
    "exp(-3.8*r)*(1.-smoothstep(.65,1.,r));"
  "if(v_kind>4.5&&v_kind<5.5){"
  "vec2 uv=u_dust_seed+vec2(v_cloud_seed*.16)+shape*.032;"
  "profile*=.32+.95*texture(u_nucleus_noise,uv).g;}"
  "if(v_kind>2.5&&v_kind<4.5)profile*=mix(.38,1.,smoothstep(-.85,.4,v_shape.x));"
  "vec3 light=max(v_light*profile,vec3(0.));"
  /* Companion star (kind 0): a self-lit disc, not a shaded ball. Linear limb darkening, a cooler and redder
   * limb, convection granulation, and a hot centre that clips toward white. Hue comes from the sprite tint. */
  "if(v_kind<.5){"
  "float rs=sqrt(r)*1.9;"
  "float mx=max(max(v_light.r,v_light.g),max(v_light.b,1e-4));vec3 hue=v_light/mx;hue=max(mix(vec3(dot(hue,vec3(.3333))),hue,1.7),vec3(0.));hue/=max(max(hue.r,hue.g),max(hue.b,1e-4));"
  "vec3 halo=hue*(.50*exp(-(max(rs,1.)-1.)*3.6)+.12*exp(-(max(rs,1.)-1.)*1.3))*(1.-smoothstep(1.1,1.9,rs));"
  "if(rs>=1.){light=halo;}"
  "else{"
  "float mu=sqrt(1.-rs*rs);float limb=1.-.60*(1.-mu);"
  "vec2 g=shape*17.+vec2(v_cloud_seed*.37,v_cloud_seed*.19);"
  "vec2 gi=floor(g),gf=fract(g);gf=gf*gf*(3.-2.*gf);"
  "float n0=fract(sin(dot(gi,vec2(127.1,311.7)))*43758.5453),n1=fract(sin(dot(gi+vec2(1.,0.),vec2(127.1,311.7)))*43758.5453);"
  "float n2=fract(sin(dot(gi+vec2(0.,1.),vec2(127.1,311.7)))*43758.5453),n3=fract(sin(dot(gi+vec2(1.,1.),vec2(127.1,311.7)))*43758.5453);"
  "float gran=mix(mix(n0,n1,gf.x),mix(n2,n3,gf.x),gf.y)-.5;"
  "float cool=1.-smoothstep(.45,.9,hue.b);"
  "vec3 rim=hue*vec3(1.15,.80,.55);vec3 cen=mix(hue,vec3(1.),.30);"
  "vec3 body=mix(rim,cen,mu)*limb*(1.+.35*cool*gran);"
  "float edge=1.-smoothstep(.985,1.,rs);"
  "light=mix(halo,body*2.3,edge);}light*=v_gain;}\n"
  "if(v_shadow.z>0.)light*=smoothstep(.97*v_shadow.z,1.03*v_shadow.z,length(v_rel-v_shadow.xy));"
  "if(u_linear>.5)color=vec4(min(light,vec3(128.)),0.);else color=vec4(1.-exp(-light),0.);}";
 char *vertex=load(s,1);
 if(!vertex){
  fprintf(stderr,"blackhole: infall shader source unavailable\n");return;
 }
 /* The sprite shader is made of the ray marcher's source: the same rule
  * applies. Until it is built, the launch goes without the bodies. */
 s->infall_program=bh_build_program(vertex,fs);
 free(vertex);
 if(!s->infall_program)return;
 GLint texture,target;
 glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
 glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&target);
 glGenTextures(1,&s->infall_bodies);glBindTexture(GL_TEXTURE_2D,s->infall_bodies);
 glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA32F,BHI_TEXELS,
                BHI_MAX+s->cloud_count+s->cluster_count+s->debris_limit);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 GLenum error=glGetError();
 glGenTextures(1,&s->infall_camera);glBindTexture(GL_TEXTURE_2D,s->infall_camera);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 glGenFramebuffers(1,&s->infall_fbo);
 int ok=0;
 if(error==GL_NO_ERROR && s->infall_bodies && s->infall_camera && s->infall_fbo){
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->infall_fbo);
  glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->infall_camera,0);
  const GLenum formats[]={GL_RGBA32F,GL_RGBA16F};
  const GLenum types[]={GL_FLOAT,GL_HALF_FLOAT};
  for(size_t i=0;i<sizeof formats/sizeof formats[0];i++){
   glTexImage2D(GL_TEXTURE_2D,0,formats[i],7,1,0,GL_RGBA,types[i],NULL);
   if(glGetError()==GL_NO_ERROR &&
      glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
    ok=1;break;
   }
  }
 }
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,target);
 glBindTexture(GL_TEXTURE_2D,texture);
 if(!ok){
  while(glGetError()!=GL_NO_ERROR){}
  fprintf(stderr,"blackhole: infall texture or camera framebuffer setup failed\n");
  glDeleteFramebuffers(1,&s->infall_fbo);s->infall_fbo=0;
  glDeleteTextures(1,&s->infall_camera);s->infall_camera=0;
  glDeleteTextures(1,&s->infall_bodies);s->infall_bodies=0;
  glDeleteProgram(s->infall_program);s->infall_program=0;
  return;
 }
 if(profile==BHI_STELLAR&&ncz_opts_source(&g_o,"nebula")<=NCZ_SRC_PRESET)g_b.nebula=0.f;
 glUseProgram(s->infall_program);
 bh_nucleus_uniforms(s,s->infall_program);
 glUniform1i(bh_infall_uniform(s,"u_tr_forward"),2);
 glUniform1i(bh_infall_uniform(s,"u_tr_inverse"),3);
 glUniform1i(bh_infall_uniform(s,"u_tr_ends"),4);
 glUniform1i(bh_infall_uniform(s,"u_bodies"),10);
 glUniform1i(bh_infall_uniform(s,"u_camera"),11);
 glUniform1f(bh_infall_uniform(s,"u_phase"),6.2831853f*bhs_u(s->launch_seed,0,998));
 glUseProgram(s->program);
 fprintf(stderr,"[diag] blackhole environment=%s infall=%s cap=%d classes=%s\n",
         p->name,density,s->infall.cap,classes);
}

static int bh_tde_sprites(const State *s,int cap,float data[][BHI_TEXELS][4]){
 return bh_tde_debris_rows(&s->sf,g_b.sc.tidal_regime,s->tidal_strength,g_b.sc.body_scale,cap,data);
}

static void bh_infall_frame(State*s,double bt){
 if(!s->infall_program)return;
 double t=bt*ncz_opts_get_float(&g_o,"infall-time-scale")*BHI_SCENE_TIME_SCALE;
 /* Mass scaling belongs to the camera and disk. Use the user's animation
  * speed, independently of the mass-dependent framing scale. */
 if(s->mass>0.)t/=bh_mass_speed(s->mass);
 s->infall_clock=t;
 bhi_update(&s->infall,t);
 int cap=0;
 if(s->debris_limit){
  int tier=ncz_gpu_tier_current()->tier;
  if(!strcmp(ncz_gpu_class_current(),"weak")&&!strcmp(ncz_opts_get(&g_o,"quality"),"auto"))
   tier=NCZ_TIER_LOW;
  cap=tidal_debris_cap(tier,s->debris_limit);
 }
 float debris[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
 s->debris_sprites=0;
 if(s->infall.cap){
  float data[BHI_MAX][BHI_TEXELS][4];
  if(s->tidal_strength>0.)
   s->debris_sprites=bhi_pack_tidal(&s->infall,s->mass,s->tidal_strength,cap,data,debris);
  else
   bhi_pack(&s->infall,data);
  for(int i=0;i<s->infall.cap;i++)data[i][2][3]=(float)bhi_soft_light(data[i][2][3]);
  glActiveTexture(GL_TEXTURE10);glBindTexture(GL_TEXTURE_2D,s->infall_bodies);
  glTexSubImage2D(GL_TEXTURE_2D,0,0,0,BHI_TEXELS,s->infall.cap,GL_RGBA,GL_FLOAT,data);
 }
 if(g_b.sc.tidal_ratio>1.){
  bh_scene_frame(&g_b.sc,bt,&s->sf);
  s->debris_sprites=bh_tde_sprites(s,cap,debris);
 }
 if(s->debris_sprites){
  glActiveTexture(GL_TEXTURE10);glBindTexture(GL_TEXTURE_2D,s->infall_bodies);
  glTexSubImage2D(GL_TEXTURE_2D,0,0,s->infall.cap,BHI_TEXELS,s->debris_sprites,
                  GL_RGBA,GL_FLOAT,debris);
 }
 if(s->nucleus){
  /* Texture rows contain infall, debris, cloud quads, then cluster points. */
  float data[BHI_NUCLEUS_MAX+BHI_LINE_MAX][BHI_TEXELS][4];
  if(t<s->nucleus_clock){
   bhi_nucleus_seed(s->launch_seed^0x391ed3f5u,s->cluster,s->cluster_count,
                    s->line_clouds,s->cloud_count,g_b.disk_out);
   s->nucleus_clock=0.;
  }
  bhi_nucleus_pack(s->cluster,s->cluster_count,s->line_clouds,s->cloud_count,
                   t,t-s->nucleus_clock,g_b.disk_out,data);
  s->nucleus_clock=t;
  if(s->feeding)bh_feeding_rows(s,bt,data+s->cloud_count-s->feeding);
  glActiveTexture(GL_TEXTURE10);glBindTexture(GL_TEXTURE_2D,s->infall_bodies);
  glTexSubImage2D(GL_TEXTURE_2D,0,0,s->infall.cap+s->debris_sprites,BHI_TEXELS,
                  s->cluster_count+s->cloud_count,GL_RGBA,GL_FLOAT,data);
 }
 s->infall_frame_ready=!s->tidal_strength||glGetError()==GL_NO_ERROR;
}

static int bh_record_feed(void);
static void bh_infall_draw(State*s,int w,int h,float jx,float jy,int linear){
 if(!s->infall_program||!s->infall_frame_ready||(g_b.sc.tidal_ratio>1.&&!s->debris_sprites))return;
 GLint target;glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&target);
 GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
 glDisable(GL_SCISSOR_TEST);
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->infall_fbo);
 glViewport(0,0,7,1);glUniform1f(s->observer_probe,2);
 glDrawArrays(GL_TRIANGLES,0,6);
 glUniform1f(s->observer_probe,0);
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,target);glViewport(0,0,w,h);
 if(scissor)glEnable(GL_SCISSOR_TEST);
 glUseProgram(s->infall_program);
 glActiveTexture(GL_TEXTURE10);glBindTexture(GL_TEXTURE_2D,s->infall_bodies);
 glActiveTexture(GL_TEXTURE11);glBindTexture(GL_TEXTURE_2D,s->infall_camera);
 glUniform2f(bh_infall_uniform(s,"u_size"),w,h);
 bh_touch_upload(bh_infall_uniform(s,"u_touch"));
 glUniform2f(bh_infall_uniform(s,"u_sprite_jitter"),jx,jy);
 glUniform1i(bh_infall_uniform(s,"u_count"),s->infall.cap+s->debris_sprites+s->cloud_count);
 if(s->nucleus){
  glUniform1i(bh_infall_uniform(s,"u_cluster_points"),0);
  glUniform1i(bh_infall_uniform(s,"u_nucleus_offset"),s->infall.cap+s->debris_sprites+s->cloud_count);
  glUniform1f(bh_infall_uniform(s,"u_cloud_light"),g_b.disk_emission*s->cloud_light);
 }
 glUniform1f(bh_infall_uniform(s,"u_companion"),s->infall_companion);
 glUniform1f(bh_infall_uniform(s,"u_stream"),(float)(s->infall_stream?s->infall_stream:9));
 glUniform1f(bh_infall_uniform(s,"u_gust"),s->infall_stream>9&&bh_record_feed()==BHC_FEED_WIND?1.f:0.f);
 glUniform2f(bh_infall_uniform(s,"u_companion_star"),g_bh_star_T,g_bh_star_sz);
 glUniform1f(bh_infall_uniform(s,"u_clock"),s->infall_clock);
 glUniform1f(bh_infall_uniform(s,"u_linear"),linear);
 glUniform1f(bh_infall_uniform(s,"u_fade"),s->last_fade);
 glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);
 glBlendFunc(linear?GL_ONE:GL_ONE_MINUS_DST_COLOR,GL_ONE);
 glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,2*(s->infall.cap+s->debris_sprites+s->cloud_count+s->infall_companion_parts));
 if(s->cluster_count){
  glUniform1i(bh_infall_uniform(s,"u_cluster_points"),1);
  glDrawArraysInstanced(GL_POINTS,0,1,s->cluster_count);
 }
 glDisable(GL_BLEND);
 glUseProgram(s->program);
}

/* The program cache keys on the whole shader source, and the per-launch choices (infall bodies, the nucleus,
 * the Kerr atlas) change that source. Where one compile takes minutes (Intel graphics on Windows, measured
 * 259 s on an Iris Xe), a different variant on every launch means a fresh compile on nearly every launch and
 * the cache never helps. There the defaults are pinned to one variant, so the second launch loads the cached
 * program. Anything the user set stays as set. NCZ_BLACKHOLE_STABLE_SHADER=on|off overrides the decision. */
static int bh_pin_shader_variant(void){
 const char*m=getenv("NCZ_BLACKHOLE_STABLE_SHADER");
 int pin=0;
 if(m&&!strcmp(m,"on"))pin=1;
 else if(m&&!strcmp(m,"off"))pin=0;
#ifdef _WIN32
 else{const char*r=(const char*)glGetString(GL_RENDERER);pin=r&&strcasestr(r,"intel");}
#endif
 if(!pin)return 0;
 ncz_opts*o=(ncz_opts*)g_op;
 int a=ncz_opts_set_default(o,"infall","off"),k=ncz_opts_set_default(o,"kerr","off");
 fprintf(stderr,"[diag] blackhole stable shader variant: infall=%s kerr=%s (changed: infall=%d kerr=%d)\n",
         ncz_opts_get(&g_o,"infall"),ncz_opts_get(&g_o,"kerr"),a,k);
 return 1;
}

/* Program-location binding shared by init_blackhole and the baked-variant
 * swap (step 2b of the uniform specialization). Queries every uniform
 * location that depends on s->program and re-applies the sampler/unit
 * bindings the engine set up once at init (the nucleus one-time uniforms;
 * the per-frame draw re-uploads every sampler + value uniform each frame in
 * bh_draw_pass/bh_frame_uniforms). Texture objects themselves (thermal,
 * trajectory, noise, VBO) are created once in init and stay valid: they are
 * not program state. Pure location queries + glUniform under glUseProgram;
 * no texture uploads, no buffer setup. */
static void bh_program_bind(State*s){
 bh_cap_set_target(s->program);
 /* The palette table (u_palette_data) is a uniform array: it is uploaded only
  * when the palette pair changes, and arrays are never baked. A program swap
  * must therefore upload it again. */
 s->palette_bound_a=-1;s->palette_bound_b=-1;
 if(s->kerr.enabled){
  s->kerr.sampler=glGetUniformLocation(s->program,"u_kerr_atlas");
  s->kerr.geometry=glGetUniformLocation(s->program,"u_kerr_geometry");
  s->kerr.inclination=glGetUniformLocation(s->program,"u_kerr_inclination");
  s->kerr.edge=glGetUniformLocation(s->program,"u_kerr_edge");
  s->kerr.grid=glGetUniformLocation(s->program,"u_kerr_grid");
  s->kerr.direction=glGetUniformLocation(s->program,"u_kerr_direction");
  s->kerr.blend=glGetUniformLocation(s->program,"u_kerr_blend");
 }
#define L(n) s->n=glGetUniformLocation(s->program,"u_"#n)
 L(galaxy_tex);L(galaxy_near_tex);L(galaxy_stars_tex);L(galaxy_kind);L(galaxy_nucleus);L(gal_eye);L(ejecta);L(ejecta_rate);L(ejecta_burst);L(wind);L(lens_boost);L(sky_tex);L(sky_ready);L(flight_view);L(flight_beta);L(flight_velocity);L(flight_dust);L(flight_film);
 L(close_distance);L(observer_probe);L(stars);L(temperature_profile);L(disk_detail);L(framing);L(time);L(resolution);L(seed);L(radius);L(temperature);L(density);L(rotation);L(inclination);L(orbit_rate);L(jet);L(star_density);L(camera_mode);L(palette);L(approach);L(periapsis);L(nebula);L(nebula_axis);L(pal_a);L(pal_b);L(pal_mix);L(spin);L(isco);L(exposure);L(beaming);L(doppler);L(doppler_shift);L(jet_axis);L(jet_opening);L(jet_asymmetry);L(bloom);L(fringe);L(lensing);L(nebula_amt);L(hot_sector);L(disk_out);L(jet_len);L(torus);L(torus_r);L(comp);L(flow);L(flow_extent);L(disk_emission);L(turbulence);L(corona);L(corona_extent);L(corona_temp);L(fade);L(flyby);L(fly_t);L(fly_var);L(dmin);L(dmax);L(incl);L(sweep_range);L(sweep_phase);
 L(palette_phase);L(palette_rate);L(palette_contrast);L(nebula_scheme);L(tonemap);L(structure);L(disk_swirl);L(xrb);
 L(sky_tint);L(disk_blackbody);L(disk_core);L(pr_glow);L(noise_dual);L(thickness_floor);L(bb_lut);
 L(path_d_base);L(path_d_swing);L(path_d_harm_amp);L(path_d_harm_freq);
 L(path_o_rate);L(path_o_harm_amp);L(path_o_harm_freq);L(path_o_count);L(path_sign);
 L(path_e_swing);L(path_e_freq);L(path_phase_jitter);
 L(disk_axis);L(disk_precess);L(camera_family);
 L(orbit_q);L(orbit_e);L(orbit_omega);
 L(max_steps);s->lite_u=glGetUniformLocation(s->program,"u_lite");s->victim_u=glGetUniformLocation(s->program,"u_victim");s->victim2_u=glGetUniformLocation(s->program,"u_victim2");L(hardening);L(thermal_exposure);L(ember_exposure);L(frost_exposure);
 L(pal_ember);L(pal_frost);L(ember_transport);L(frost_transport);
 L(palette_data);
#undef L
#define LS(n,u) s->n=glGetUniformLocation(s->program,u)
 LS(sc_holes,"u_holes");LS(sc_tide,"u_tide[0]");LS(sc_disk,"u_disk_model[0]");LS(sc_exposure,"u_disk_exposure");LS(sc_mini,"u_mini_light[0]");LS(sc_scn,"u_scn");LS(sc_gw,"u_gw");LS(sc_gw2,"u_gw2");LS(sc_fx,"u_fx");
 LS(quasar_glare,"u_quasar_glare");LS(gal_off,"u_gal_off");LS(feed,"u_feed");LS(victims,"u_victim");LS(closing,"u_closing");
 LS(sc_star,"u_star");LS(sc_tde,"u_tde");LS(sc_tde2,"u_tde2");LS(sc_tde3,"u_tde3");LS(sc_tidal,"u_tidal");LS(sc_gal,"u_gal");LS(sc_gal2,"u_gal2");LS(sc_zoom,"u_zoom");LS(sc_fold,"u_fold");
 LS(jitter,"u_jitter");LS(dither,"u_dither");LS(camo,"u_camo");LS(drift,"u_drift");LS(touch,"u_touch");LS(jet_duty,"u_jet_duty");LS(photon_ring,"u_photon_ring");LS(bright_stars,"u_bright_stars");LS(images,"u_images");LS(enh,"u_enh");LS(view_geom,"u_view_geom");LS(spin_axis,"u_spin_axis");LS(noise_tex_loc,"u_noise_tex");LS(frag_maps_loc,"u_frag_maps");LS(body_vol_loc,"u_body_vol");LS(bb_noise_loc,"u_bb_noise");LS(noise_size_loc,"u_noise_size");LS(noise_on_loc,"u_noise_on");
 LS(delay_loc,"u_delay");LS(delay_on,"u_delay_on");LS(radio,"u_radio");LS(shear,"u_shear");LS(thermal_loc,"u_thermal");
 LS(jet_sweep_rate,"u_jet_sweep_rate");LS(jet_sweep_amp,"u_jet_sweep_amp");LS(jet_beaming,"u_jet_beaming");LS(jet_precess,"u_jet_precess");LS(jet_width,"u_jet_width");LS(jet_end,"u_jet_end");LS(jet_color,"u_jet_color");
#undef LS
 bh_resolve();
 s->shear_phase=glGetUniformLocation(s->program,"u_shear_phase[0]");
 {
  const char*_tnames[]={"u_tr_forward","u_tr_inverse","u_tr_ends"};
  for(int _ti=0;_ti<3;_ti++)s->trajectory_loc[_ti]=glGetUniformLocation(s->program,_tnames[_ti]);
 }
 /* Re-apply the one-time sampler/unit bindings under the new program. The
  * draw loop re-uploads every per-frame uniform (samplers included: see
  * bh_draw_pass/bh_frame_uniforms/bh_kerr_frame), so nothing value-like
  * needs copying here; this only covers uniforms the engine sets once at
  * init and never touches per frame. */
 {
  GLint prev=0;glGetIntegerv(GL_CURRENT_PROGRAM,&prev);
  glUseProgram(s->program);
  bh_nucleus_uniforms(s,s->program);
  glUseProgram((GLuint)prev);
 }
}

/* Async specialization state machine (step 2b + speed gate).
 * Enabled by default unless NCZ_BH_SPEC=0.
 * IDLE (0) observes uniforms unless a scene record is available, then
 * rewrites and links the variant on eligible renderers. PENDING (1)
 * polls BH_COMPLETION_STATUS for async links and checks GL_LINK_STATUS
 * before the trial.
 * The swap binds the variant but keeps the fallback (the generic program on
 * the first swap, the previous variant on recompiles) until the verdict.
 * TRIAL (2): the variant renders while 30 frame intervals accumulate. On the
 * 30th the speed gate decides: at least NCZ_BH_SPEC_MIN_GAIN (default 0.15)
 * faster keeps the variant (READY, 4; the fallback is deleted), otherwise
 * the fallback is bound again, the variant deleted and (first trial only)
 * the renderer fail-marked (FAILED, 3). Recompile trials that fail return to
 * READY with the previous variant still live.
 * The watchdog drops an unfinished async link after bhsp_timeout()
 * seconds. A completed link can wait for the baseline to fill.
 * Frame intervals are CPU deltas between ticks (no glFinish) and
 * the baseline ring only tracks steady states, never TRIAL frames. */
/* Tie the scene to a real catalog object when no preset chose one (picked by
 * the launch seed, so each launch can show a different object), and take the
 * object's measured values for whatever the user left automatic. Runs after
 * the launch seed is drawn and before the mass is resolved. */
/* Companion star class: colour temperature (K) and radius relative to the default sprite. A catalog X-ray
 * binary names its donor in the record (Wolf-Rayet, blue or red supergiant, red giant, A-type star); every
 * other hole draws a class from a population weighted toward small cool stars. Both the sprite companion
 * and the lensed companion read these values. */
static void bh_pick_star(const bh_object*o,uint32_t seed){
 static const struct{const char*name;float T,sz;}C[]={
  {"red dwarf",3300.f,.45f},{"orange dwarf",4800.f,.6f},{"sun-like star",5800.f,.75f},{"A-type star",9500.f,.95f},
  {"blue giant",20000.f,1.25f},{"blue supergiant",26000.f,1.8f},{"Wolf-Rayet star",42000.f,.7f},
  {"red giant",3900.f,2.0f},{"red supergiant",3500.f,2.6f},
  {"hot subdwarf",30000.f,.3f},{"white dwarf",8500.f,.18f}};
 int k=-1;
 g_bh_star_none=0;
 if(g_look&&g_look->companion[0]){
  if(!strcmp(g_look->companion,"none"))g_bh_star_none=1;
  else for(int i=0;i<11;i++)if(!strcmp(g_look->companion,C[i].name)){k=i;break;}
 }
 if(k<0&&o&&o->companion){
  if(!strcmp(o->companion,"none"))g_bh_star_none=1;
  else for(int i=0;i<11;i++)if(!strcmp(o->companion,C[i].name)){k=i;break;}
 }
 if(k<0&&o&&o->group&&!strcmp(o->group,"stellar")){
  char buf[640];snprintf(buf,sizeof buf,"%s %s",o->type?o->type:"",o->caption);
  for(char*p=buf;*p;p++)if(*p>='A'&&*p<='Z')*p+=32;
  if(strstr(buf,"wolf-rayet"))k=6;
  else if(strstr(buf,"red supergiant"))k=8;
  else if(strstr(buf,"blue supergiant")||strstr(buf,"supergiant"))k=5;
  else if(strstr(buf,"red giant"))k=7;
  else if(strstr(buf,"blue giant")||strstr(buf,"giant star"))k=4;
  else if(strstr(buf,"a-type"))k=3;
  else if(strstr(buf,"small companion"))k=1;
 }
 if(k<0){
  static const float cum[]={.30f,.50f,.60f,.70f,.80f,.86f,.89f,.97f,1.f};
  float u=bhs_u(seed,0,972);k=8;
  for(int i=0;i<9;i++)if(u<cum[i]){k=i;break;}
 }
 float j=.85f+.3f*bhs_u(seed,0,973);   /* individual stars of one class differ a little */
 g_bh_star_T=C[k].T*(.93f+.14f*bhs_u(seed,0,974));g_bh_star_sz=C[k].sz*j*(g_look?g_look->companion_scale:1.f);g_bh_star_name=C[k].name;
 fprintf(stderr,"[diag] blackhole companion star=%s T=%.0fK size=%.2f\n",C[k].name,g_bh_star_T,g_bh_star_sz);
}
/* Jets asked for with this launch or by its preset. A saved or a random setting
 * does not give jets to an object that has none. */
static int bh_jet_asked(void){
 return ncz_opts_is_set(&g_o,"jet")&&!g_bh_jet_rolled&&ncz_opts_source(&g_o,"jet")!=NCZ_SRC_CONFIG;
}
/* The wind of a quasar without jets, 0 for every other object. */
static float bh_quasar_wind(void){
 if(g_b.sc.scene!=BH_SC_QUASAR&&g_b.sc.scene!=BH_SC_GALAXY)return 0.f;
 if(!bhg_radio_quiet_quasar(g_b.object)||g_bh_obj_jet>0.f)return 0.f;
 const char*wind=ncz_opts_get(&g_o,"ejecta");
 return !strcmp(wind,"off")||ncz_opts_get_float(&g_o,"ejecta-rate")<=0?0.f:!strcmp(wind,"rich")?1.6f:1.f;
}
/* How the record's companion feeds the hole. */
static int bh_record_feed(void){
 const bh_object*o=g_b.object;
 return bh_companion_feed(o?o->type:NULL,o?o->companion:NULL);
}
/* The disk style of a stellar-mass hole, 0 for any other. NCZ_BH_XRB_LOOK
 * picks among the candidates (1 strands, 2 hot spots, 3 tidal arms, 0 plain). */
static int bh_stellar_look(const State*s){
 static int look=-1;
 if(look<0){const char*e=getenv("NCZ_BH_XRB_LOOK");look=e&&*e>='0'&&*e<='3'?*e-'0':1;}
 const bh_object*o=g_b.object;
 return (o&&o->group?!strcmp(o->group,"stellar"):s->profile==BHI_STELLAR)?look:0;
}
/* The fine spiral strands are part of a stellar-mass disk's own look, so it
 * keeps them on the lite tier too. */
static float bh_disk_swirl(const State*s,float asked){
 int look=bh_stellar_look(s);
 if(look)return fmaxf(bh_lite()?0.f:asked,look==3?.45f:.65f);
 return bh_lite()?0.f:asked;
}
/* What the catalog record says about the single hole on screen. */
/* The size class of the jet on screen (bh_jet_class.h). */
static int bh_jet_class_now(void){
 const bh_object*o=g_b.object;const int quasar=g_b.sc.scene==BH_SC_QUASAR;
 if(!o)return quasar?BHJ_QUASAR:BHJ_PLAIN;
 return bh_jet_class(o->group,o->type,o->catalog_id?o->catalog_id:o->preset,o->mass_msun,quasar);
}
static int bh_record_jet(void){return g_b.sc.scene==BH_SC_SINGLE&&g_b.object&&g_b.object->jet&&g_bh_obj_jet>0.f;}
static int bh_record_dormant(void){
 return g_b.sc.scene==BH_SC_SINGLE&&g_b.object&&g_b.object->accretion&&!strcmp(g_b.object->accretion,"none");
}
static void bh_tie_object(uint32_t seed){
 BhOpts*b=&g_b;BhSceneCfg*c=&b->sc;
 /* Each launch (and each scene of a rotation in one process) picks again: an
  * object an earlier tie chose, and the jet, flow, disk, spin, inclination
  * and mass ratio it set, do not carry over. A
  * preset's object is never replaced. */
 static const bh_object*tied;
 static struct{int on;float flow,extent,disk,spin,incl,q;}undo; /* what the last tie overrode */
 if(undo.on){b->flow=undo.flow;b->flow_extent=undo.extent;b->disk_emission=undo.disk;
  b->spin=undo.spin;b->incl=undo.incl;c->q=undo.q;undo.on=0;}
 if(tied&&b->object==tied)b->object=NULL;
 tied=NULL;g_bh_obj_jet=1.f;c->remnant_fraction=0.f;
 if(c->scene==BH_SC_GALAXY){
  const bh_object *named=bh_galaxy_nucleus(ncz_opts_get(&g_o,"galaxy-object"));
  if(named)b->object=tied=named;
 }
 if(!b->object&&!*ncz_opts_get(&g_o,"preset")&&strcmp(ncz_opts_get(&g_o,"catalog-object"),"off"))b->object=tied=bh_object_for_scene(g_bh_scene_name,seed);
 if(bhc_scene(c->scene))b->object=tied=strcmp(ncz_opts_get(&g_o,"catalog-object"),"off")?bhc_object(c->scene):NULL;
 /* Named galaxy zooms also change the flow later in launch setup. */
 if(!b->object&&c->scene!=BH_SC_GALAXY&&!bh_disk_multi(c->scene))return;
 const bh_object*o=b->object;
 undo.on=1;undo.flow=b->flow;undo.extent=b->flow_extent;undo.disk=b->disk_emission;
 undo.spin=b->spin;undo.incl=b->incl;undo.q=c->q;
 b->disk_emission=bh_scene_disk_emission(c->scene,b->disk_emission);
 /* The gas of several holes is drawn as disks and streams only. A flow saved
  * for the single hole would leave them bare, so it does not apply here; one
  * asked for with this launch still does. */
 if(bh_saved_flow_ignored(c->scene,b->flow,ncz_opts_source(&g_o,"flow")==NCZ_SRC_CONFIG)){
  b->flow=(float)flow_id("disk");
  fprintf(stderr,"[diag] blackhole saved flow ignored: this scene draws disks\n");
 }
 if(!o)return;
 if(!ncz_opts_is_set(&g_o,"spin")&&o->spin_max>0)b->spin=(float)fmin(.998,.5*(o->spin_min+o->spin_max));
 if(!ncz_opts_is_set(&g_o,"inclination")&&o->view_elevation_deg>=0)b->incl=(float)o->view_elevation_deg;
 if(!ncz_opts_is_set(&g_o,"mass-ratio")&&o->primary_msun>0&&o->secondary_msun>0)
  c->q=(float)(fmin(o->primary_msun,o->secondary_msun)/fmax(o->primary_msun,o->secondary_msun));
 if(c->scene==BH_SC_MERGER&&o->primary_msun>0&&o->secondary_msun>0){
  double total=o->primary_msun+o->secondary_msun;
  double q=fmin(o->primary_msun,o->secondary_msun)/fmax(o->primary_msun,o->secondary_msun);
  if(fabs(c->q-q)<1e-5&&o->mass_msun>0&&o->mass_msun<total)
   c->remnant_fraction=(float)(o->mass_msun/total);
 }
 /* Accretion state and jets from the record: a quiescent nucleus has a hot,
  * thick, dim flow and no luminous thin disk; a dormant hole has no flow. */
 const char*acc=o->accretion?o->accretion:"disk";
 if(!strcmp(acc,"riaf")&&!ncz_opts_is_set(&g_o,"flow")){
  b->flow=(float)flow_id("riaf");
  if(!ncz_opts_is_set(&g_o,"flow-extent"))b->flow_extent=.6f;
 }
 if(!strcmp(acc,"none")&&!ncz_opts_is_set(&g_o,"disk-emission"))b->disk_emission=0.f;
 if(!o->jet&&!bh_jet_asked())g_bh_obj_jet=0.f;
 fprintf(stderr,"[diag] blackhole object=%s scene=%s mass=%.4g basis=%s accretion=%s jet=%d\n",o->preset,g_bh_scene_name,o->mass_msun,o->confidence?o->confidence:"-",acc,o->jet);
}
/* Uniform specialization is on by default (validated on screen on Linux,
 * Windows and macOS); NCZ_BH_SPEC=0 turns it off. Software renderers are
 * still excluded by the gate. */
static int bh_spec_on(void){
 /* A variant is a compile in this process, which the ray marcher never gets:
  * only with the builder switched off (tests and diagnostics). */
 if(bbg_enabled())return 0;
 const char*e=getenv("NCZ_BH_SPEC");
 if(e&&*e)return strcmp(e,"0")!=0;
#ifdef BH_METAL_LIBRARY
 /* The Metal shader library holds the generic programs only. */
 return 0;
#endif
#ifdef _WIN32
 /* The Direct3D compiler needs longer for the variant than it may take, and
  * dropping an unfinished one waits for it: the picture and the input stood
  * still for half a minute, 20 seconds into every start. */
 return 0;
#endif
 /* The galaxy zoom gains little from it on Metal (1080p on an M1 Max: 1 to 14
  * percent of the draw, most of it at the hole), and the price is 1.5 s at every
  * launch, because each launch bakes other values and Metal compiles the variant
  * anew at its first draws. The generic program comes from the cache, so the
  * scene can appear and move at once. NCZ_BH_SPEC=1 forces it. */
 if(g_b.sc.scene==BH_SC_GALAXY){
  const char*renderer=(const char*)glGetString(GL_RENDERER);
  if(renderer&&strstr(renderer,"ANGLE Metal"))return 0;
 }
 return 1;
}
/* Drivers without parallel shader compile (Mali) still take the variant:
 * the link then blocks once, behind the bake splash. Measured on
 * Mali-G720 (o6n), tidal: one 1.2 s frame, then 1.9x faster frames, and the
 * render size held at 1040x584 instead of 800x450. On by default;
 * NCZ_BH_SPEC_SYNC=0 turns it off. */
static int bh_spec_sync(void){const char*e=getenv("NCZ_BH_SPEC_SYNC");return !e||!*e||strcmp(e,"0");}
/* Frames watched before the first bake (NCZ_BH_SPEC_OBSERVE_FRAMES, 3..600,
 * default 20): uniforms that move during the window stay dynamic from the
 * start instead of being baked stale. The drift learner catches the rest. */
static int bh_spec_observe_frames(void){
 const char*e=getenv("NCZ_BH_SPEC_OBSERVE_FRAMES");
 int n=e&&*e?atoi(e):20;
 if(n<3)n=3;if(n>600)n=600;
 return n;
}
static const char *bh_spec_scene_name(int scene){
 switch(scene){
  case BH_SC_SINGLE: return "single";
  case BH_SC_BINARY: return "binary";
  case BH_SC_MERGER: return "merger";
  case BH_SC_TDE: return "tde";
  case BH_SC_GALAXY: return "galaxy";
  case BH_SC_THREE: return "three-body";
  case BH_SC_QUASAR: return "quasar";
  case BH_SC_PULSAR: return "pulsar";
  case BH_SC_MAGNETAR: return "magnetar";
  default: return NULL; /* the wormhole is not specialized */
 }
}
/* Per-scene bake record (SDL builds). After a first bake passes the speed
 * gate, the engine writes spec-<scene>-<hash>.txt next to the program cache:
 * the generic frame time and the names that must stay dynamic. A later run
 * of the same scene on the same renderer and driver reads it, skips the
 * observation window and the generic baseline, and goes straight to the
 * link and the trial (the speed gate still decides). The key also hashes
 * the scene's base dynamic set, so an engine change that moves the set
 * invalidates old records. */
/* Folder for the bake records: the SDL preference folder (macOS, Windows),
 * else $XDG_CACHE_HOME/ncz-os/blackhole/ or ~/.cache/ncz-os/blackhole/. */
static int bh_spec_dir(char*dir,size_t cap){
#ifdef NCZ_SDL
 return bh_pref_dir(dir,cap);
#else
 const char*x=getenv("XDG_CACHE_HOME"),*home=getenv("HOME");
 char base[900];
 if(x&&*x)snprintf(base,sizeof base,"%s",x);
 else if(home&&*home)snprintf(base,sizeof base,"%s/.cache",home);
 else return 0;
 char p1[960],p2[980];
 snprintf(p1,sizeof p1,"%s/ncz-os",base);snprintf(p2,sizeof p2,"%s/ncz-os/blackhole",base);
 mkdir(base,0700);mkdir(p1,0700);mkdir(p2,0700);
 struct stat st;if(stat(p2,&st)!=0||!S_ISDIR(st.st_mode))return 0;
 int n=snprintf(dir,cap,"%s/",p2);
 return n>0&&(size_t)n<cap;
#endif
}
/* Whole small file as a NUL-terminated string (bake records are a few hundred bytes). */
static char*bh_slurp(const char*path){
 FILE*f=fopen(path,"rb");if(!f)return NULL;
 char*t=(char*)malloc(65537);size_t n=t?fread(t,1,65536,f):0;
 fclose(f);
 if(!t)return NULL;
 t[n]=0;return t;
}
static int bh_spec_rec_path(char*out,size_t cap,const char*scene,const char*const*dyn,int ndyn){
 const char*off=getenv("NCZ_BLACKHOLE_PROGRAM_CACHE");
 if(off&&!strcmp(off,"off"))return 0;
 char dir[1024];if(!bh_spec_dir(dir,sizeof dir))return 0;
 const char*r=(const char*)glGetString(GL_RENDERER),*v=(const char*)glGetString(GL_VERSION);
 uint64_t h=1469598103934665603ull;
 h=bh_fnv64(h,r?r:"",r?strlen(r):0);h=bh_fnv64(h,v?v:"",v?strlen(v):0);
 for(int i=0;i<ndyn;i++)h=bh_fnv64(h,dyn[i],strlen(dyn[i])+1);
 int n=snprintf(out,cap,"%sspec-%s-%016llx.txt",dir,scene,(unsigned long long)h);
 return n>0&&(size_t)n<cap;
}
/* Returns a malloc'd merged name list (base set plus recorded extras) and
 * the recorded generic time, or NULL when there is no usable record. */
static char**bh_spec_rec_load(const char*scene,const char*const*dyn,int ndyn,int*out_n,double*gen_ms){
 char path[1100];if(!bh_spec_rec_path(path,sizeof path,scene,dyn,ndyn))return NULL;
 char*t=bh_slurp(path);
 if(!t)return NULL;
 double g=0;
 char**out=NULL;int n=0,cap=0,ok=0;
 for(char*line=t,*next;line&&*line;line=next){
  next=strchr(line,'\n');if(next)*next++=0;
  {size_t L=strlen(line);if(L&&line[L-1]=='\r')line[L-1]=0;}
  if(!ok){if(sscanf(line,"gen %lf",&g)==1&&g>0&&g<10000)ok=1;else break;continue;}
  if(!*line||strlen(line)>64)continue;
  if(n==cap){cap=cap?cap*2:32;char**nn=(char**)realloc(out,(size_t)cap*sizeof*out);if(!nn)break;out=nn;}
  if(!(out[n]=strdup(line)))break;
  n++;
 }
 free(t);
 if(!ok){for(int i=0;i<n;i++)free(out[i]);free(out);return NULL;}
 /* base names first, then recorded names not already in the base set */
 char**m=(char**)malloc((size_t)(ndyn+n)*sizeof*m);int mc=0;
 int oom=!m;
 if(m){
  for(int i=0;i<ndyn&&!oom;i++)if(!(m[mc++]=strdup(dyn[i])))oom=1;
  for(int i=0;i<n&&!oom;i++){int dup=0;for(int k=0;k<mc;k++)if(!strcmp(m[k],out[i])){dup=1;break;}if(!dup&&!(m[mc++]=strdup(out[i])))oom=1;}
 }
 for(int i=0;i<n;i++)free(out[i]);free(out);
 if(oom){bhsp_merged_free(m,mc);return NULL;} /* out of memory: no record */
 *out_n=mc;*gen_ms=g;
 return m;
}
static void bh_spec_rec_store(const char*scene,const char*const*dyn,int ndyn,const char*const*names,int nn,double gen_ms){
 char path[1100];if(!bh_spec_rec_path(path,sizeof path,scene,dyn,ndyn))return;
 size_t cap=64;for(int i=0;i<nn;i++)cap+=strlen(names[i])+1;
 char*b=(char*)malloc(cap);if(!b)return;
 size_t k=(size_t)snprintf(b,cap,"gen %.3f\n",gen_ms);
 for(int i=0;i<nn&&k<cap;i++)k+=(size_t)snprintf(b+k,cap-k,"%s\n",names[i]);
 if(k>=cap){free(b);return;} /* did not fit: write nothing */
 char tmp[1110];int m=snprintf(tmp,sizeof tmp,"%s.tmp",path);
 if(m>0&&(size_t)m<sizeof tmp){FILE*f=fopen(tmp,"wb");
  if(f){int w=fwrite(b,1,k,f)==k;w&=fclose(f)==0;
#ifdef _WIN32
   if(w)remove(path); /* rename() does not replace an existing file on Windows */
#endif
   if(!w||rename(tmp,path)!=0)remove(tmp);}}
 free(b);
}
static void bh_spec_rec_drop(const char*scene,const char*const*dyn,int ndyn){
 char path[1100];if(bh_spec_rec_path(path,sizeof path,scene,dyn,ndyn))remove(path);
}
/* Look the scene's bake record up once per process. Called from the first
 * frame's cover as well as from the tick, so a known scene never shows the
 * splash, not even for the first few frames. */
static void bh_spec_rec_check(State*s){
 if(s->spec_rec_checked)return;
 s->spec_rec_checked=1;
 const char*scene=bh_spec_scene_name(g_b.sc.scene);
 int ndyn=0;const char*const*dyn=scene?bhsp_dynamic_set(scene,&ndyn):NULL;
 if(!scene||!dyn)return;
 int kn=0;double kg=0;char**km=bh_spec_rec_load(scene,dyn,ndyn,&kn,&kg);
 if(km){
  s->spec_known=1;s->spec_known_gen=kg;
  s->spec_pre_dyn=km;s->spec_pre_n=kn;
  fprintf(stderr,"[diag] blackhole spec: known scene, gen %.2f ms, %d dynamic, skipping observation\n",kg,kn);
 }
}
/* Trial entry: the pending program linked and the baseline ring is full.
 * The fallback (generic on the first swap, previous variant on recompiles)
 * stays alive until the verdict. */
static void bh_spec_enter_trial(State*s){
 s->spec_base_ms=bhsp_median(s->spec_ring,s->spec_ring_n);
 s->spec_generic=s->program;
 s->program=s->spec_program;s->spec_program=0;
 bh_program_bind(s);
 glUseProgram(s->program);
 s->spec_trial_n=0;s->spec_trial_warm=0;
 s->spec_state=2;
 fprintf(stderr,"[diag] blackhole spec: TRIAL swap base=%.2f ms (baked=%d kept=%d)\n",s->spec_base_ms*s->spec_mpix,s->spec_baked,s->spec_kept);
}
/* A Metal pipeline belongs to one target format and is compiled at the first
 * draw that needs it. The first change of the render size moves the scene from
 * the window to an RGBA8 target, or back, which froze the picture for 0.1 to
 * 0.8 s a few seconds into the scene. Draw one pixel in the other one before the
 * picture appears; the scaled frame covers the pixel in the window.
 * Called after a frame, so the uniforms and textures are in place. */
static void bh_warm_scaled(State*s){
 s->warmed=1;
#ifdef NCZ_SDL
 GLint target,renderbuffer,program,vbo,vp[4];GLuint fb,rb;
 glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer);
 glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&vbo);glGetIntegerv(GL_VIEWPORT,vp);
 glGenRenderbuffers(1,&rb);glBindRenderbuffer(GL_RENDERBUFFER,rb);glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,1,1);
 glGenFramebuffers(1,&fb);glBindFramebuffer(GL_FRAMEBUFFER,fb);
 glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
 glViewport(0,0,1,1);glUseProgram(s->program);
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 for(int window=0;window<=(target!=0);window++){
  if(window)glBindFramebuffer(GL_FRAMEBUFFER,0);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE)glDrawArrays(GL_TRIANGLES,0,6);
 }
 glDisableVertexAttribArray(0);
 glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)target);glBindRenderbuffer(GL_RENDERBUFFER,(GLuint)renderbuffer);
 glDeleteFramebuffers(1,&fb);glDeleteRenderbuffers(1,&rb);
 glUseProgram((GLuint)program);glBindBuffer(GL_ARRAY_BUFFER,(GLuint)vbo);glViewport(vp[0],vp[1],vp[2],vp[3]);
#endif
}
/* Bind the fallback again and drop the losing variant. */
static void bh_spec_revert(State*s,int keep){
 GLuint loser=s->program;
 s->program=s->spec_generic;s->spec_generic=0;
 bh_program_bind(s);
 glUseProgram(s->program);
 if(keep)s->spec_program=loser;
 else{bh_cap_map_drop_program(loser);glDeleteProgram(loser);}
 s->spec_ring_n=0;
}
/* The 30th trial frame decides. Pass: delete the fallback (generic or old
 * variant) and go READY. Fail: revert; a first variant is timed again up to
 * BHSP_TRIALS times against a new baseline, because a busy machine can hide
 * the gain, then fail-marks the renderer and goes FAILED. Recompile trials
 * return to READY on the old variant. */
static void bh_spec_trial(State*s){
 double var_ms,bar;
 if(s->spec_trial_n<BHSP_TRIAL_N)return;
 var_ms=bhsp_median(s->spec_trial,s->spec_trial_n);
 bar=bhsp_trial_gain(bhsp_min_gain(),s->spec_first?s->spec_trials:0);
 /* The first trial must beat the generic program by the gain bar. A recompile
  * trial replaces a variant that is already fast: it only has to not be
  * meaningfully slower (the rebuild exists for correctness, not speed). */
 if(s->spec_first?bhsp_gate_pass(s->spec_base_ms,var_ms,bar):(var_ms>0&&var_ms<=s->spec_base_ms*1.25)){
  GLuint dead=s->spec_generic;s->spec_generic=0;
  bh_cap_map_drop_program(dead);
  glDeleteProgram(dead);
  if(s->spec_first&&!s->spec_known){
   const char*rsc=bh_spec_scene_name(g_b.sc.scene);int rn=0;const char*const*rd=rsc?bhsp_dynamic_set(rsc,&rn):NULL;
   if(rsc&&rd){
    const char*const*names=s->spec_pre_dyn?(const char*const*)s->spec_pre_dyn:rd;
    int nn=s->spec_pre_dyn?s->spec_pre_n:rn;
    bh_spec_rec_store(rsc,rd,rn,names,nn,s->spec_base_ms*s->spec_mpix);
   }
  }
  s->spec_state=4;s->spec_first=0;s->spec_ring_n=0;
  /* Snapshot what this variant baked so the drift monitor can watch for
   * engine values that later move. */
  bhsp_table_copy(&s->spec_snap,&s->spec_kick_tab);
  if(!s->spec_learn_live){
   const char*sc2=bh_spec_scene_name(g_b.sc.scene);
   int nd2=0;const char*const*dy2=NULL;
   if(sc2)dy2=bhsp_dynamic_set(sc2,&nd2);
   if(s->spec_pre_dyn){dy2=(const char*const*)s->spec_pre_dyn;nd2=s->spec_pre_n;}
   bhsp_learner_init(&s->spec_learn,dy2?(&s->spec_snap):NULL,dy2,dy2?nd2:0,NULL,NULL);
   s->spec_learn_live=1;
  }else{
   int nd2=s->spec_learn.dyn_count;const char*const*dy2=s->spec_learn.dyn;
   bhsp_learner_retarget(&s->spec_learn,&s->spec_snap,dy2,nd2);
  }
  fprintf(stderr,"[diag] blackhole spec: READY gen=%.2f ms var=%.2f ms ratio=%.2fx (baked=%d kept=%d)\n",
   s->spec_base_ms*s->spec_mpix,var_ms*s->spec_mpix,s->spec_base_ms/var_ms,s->spec_baked,s->spec_kept);
 }else{
  int first=s->spec_first;
  fprintf(stderr,"[diag] blackhole spec: trial too slow gen=%.2f ms var=%.2f ms bar=%.2f, reverting\n",
   s->spec_base_ms*s->spec_mpix,var_ms*s->spec_mpix,bar);
  if(first&&++s->spec_trials<BHSP_TRIALS){
   bh_spec_revert(s,1);
   s->spec_state=1;s->spec_t0=now();
   return;
  }
  bh_spec_revert(s,0);
  if(first){
   bhsp_renderer_fail_mark((const char*)glGetString(GL_RENDERER));
   if(s->spec_known){const char*rsc=bh_spec_scene_name(g_b.sc.scene);int rn=0;const char*const*rd=rsc?bhsp_dynamic_set(rsc,&rn):NULL;if(rsc&&rd)bh_spec_rec_drop(rsc,rd,rn);}
   s->spec_state=3;
   fprintf(stderr,"[diag] blackhole spec: FAILED speed gate, generic kept (baked=%d kept=%d)\n",s->spec_baked,s->spec_kept);
  }else{
   s->spec_state=4;s->spec_learn_stop=1;
   fprintf(stderr,"[diag] blackhole spec: recompile too slow, previous variant kept, learning stopped (baked=%d kept=%d)\n",s->spec_baked,s->spec_kept);
  }
 }
}
/* Build one variant from `dyn` and kick an async link. first=1 is the
 * initial build (any failure goes FAILED on the generic program); first=0
 * is a learner recompile (failures keep the live variant in READY and stop
 * learning). Returns 1 when the link was kicked. */
static int bh_spec_kick(State*s,const char*const*dyn,int ndyn,int first){
 BhspTable*t=bh_cap_table();
 if(!t||!t->n){if(first)s->spec_state=3;else s->spec_learn_stop=1;return 0;}
 BhspRewrite r;memset(&r,0,sizeof r);
 if(!bhsp_rewrite(s->spec_src,t,dyn,ndyn,&r)||!r.out){
  fprintf(stderr,"[diag] blackhole spec: %s rewrite failed\n",first?"initial":"recompile");
  if(first)s->spec_state=3;else{s->spec_learn_stop=1;s->spec_state=4;}
  return 0;
 }
 s->spec_baked=r.baked;s->spec_kept=r.kept;
 bhsp_table_copy(&s->spec_kick_tab,t);
 {
  static const char*vspec="#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}\n";
  GLuint v=comp(GL_VERTEX_SHADER,vspec),f=comp(GL_FRAGMENT_SHADER,r.out);
  bhsp_rewrite_free(&r);
  if(!v||!f){
   fprintf(stderr,"[diag] blackhole spec: %s variant compile failed\n",first?"initial":"recompile");
   if(v)glDeleteShader(v);if(f)glDeleteShader(f);
   if(first)s->spec_state=3;else{s->spec_learn_stop=1;s->spec_state=4;}
   return 0;
  }
  GLuint p=glCreateProgram();
  glAttachShader(p,v);glAttachShader(p,f);
  glDeleteShader(v);glDeleteShader(f);
  glLinkProgram(p);
  s->spec_program=p;
  s->spec_state=1;s->spec_t0=now();
  if(first){s->spec_first=1;s->spec_trials=0;}
  s->spec_ready_frames=0;
  fprintf(stderr,"[diag] blackhole spec: %s link kicked (baked=%d kept=%d)\n",
   first?"initial":"recompile",s->spec_baked,s->spec_kept);
 }
 return 1;
}
/* One value for the promotion log: kind-aware, at most 4 components. */
static void bh_spec_fmt_val(const BhspValue*v,char*out,size_t cap){
 size_t n=0;
 for(int c=0;c<v->n&&n+1<cap;c++){
  char lit[32];
  if(v->kind==BHSP_I32)snprintf(lit,sizeof lit,"%d",v->i[c]);
  else if(v->kind==BHSP_BOOL)snprintf(lit,sizeof lit,"%s",v->i[c]?"true":"false");
  else if(!bhsp_fmt_float(v->f[c],lit))snprintf(lit,sizeof lit,"?");
  n+= (size_t)snprintf(out+n,cap-n,"%s%s",c?",":"",lit);
 }
}
/* READY drift monitor: every 4th live frame, feed every baked name's current
 * captured value to the learner. A requested rebuild adopts the merged
 * dynamic set and goes through the same async path and speed gate; the
 * previous variant stays live until the verdict. No allocation per frame
 * (only the rebuild allocates). */
static void bh_spec_ready(State*s){
 if(s->spec_learn_stop||!s->spec_learn_live)return;
 s->spec_ready_frames++; /* every frame: a 4th-frame stride aliases with the period-4 TAA jitter */
 BhspTable*cur=bh_cap_table();
 if(!cur||!cur->n)return;
 double t=now();
 int want=0;
 for(size_t i=0;i<s->spec_snap.n;i++){
  const BhspValue*o=&s->spec_snap.v[i];
  const BhspValue*c=bhsp_table_find(cur,o->name);
  if(!c)continue;
  int was=bhsp_learner_dynamic(&s->spec_learn,o->name);
  int rc=bhsp_learner_observe(&s->spec_learn,o->name,c->kind,c->f,c->n,t);
  if(!was&&bhsp_learner_dynamic(&s->spec_learn,o->name)){
   char a[96]={0},b[96]={0};
   bh_spec_fmt_val(o,a,sizeof a);
   bh_spec_fmt_val(c,b,sizeof b);
   fprintf(stderr,"[diag] blackhole spec: promoted %s old=%s new=%s\n",o->name,a,b);
  }
  if(rc)want=1;
 }
 if(!want&&bhsp_learner_rebuild_due(&s->spec_learn,t))want=1;
 if(!want)return;
 int mc=0;char**merged=bhsp_learner_merged(&s->spec_learn,&mc);
 if(!merged||!mc){
  if(merged)bhsp_merged_free(merged,mc);
  fprintf(stderr,"[diag] blackhole spec: recompile set failed, learning stopped\n");
  s->spec_learn_stop=1;
  return;
 }
 bhsp_learner_adopt(&s->spec_learn,merged,mc);
 fprintf(stderr,"[diag] blackhole spec: recompile %d of %d (every %.0f s)\n",
  s->spec_learn.recompiles,BH_SPEC_RECOMPILE_MAX,BH_SPEC_RECOMPILE_MIN_S);
 /* The merged set holds every promotion so far, so nothing is left pending
  * (a second name that moved this same frame is already in it). */
 s->spec_learn.rebuild_pending=0;
 bh_spec_kick(s,(const char*const*)merged,mc,0);
}
/* The first variant of the scene is still to come. A later rebuild does not count:
 * the scene runs on a fast variant already. */
static int g_spec_warming;
int ncz_hack_warming_up(void){return g_spec_warming;}
static void bh_spec_tick(State*s,double mpix){
 if(!bh_spec_on())return;
 if(!s->spec_src)return;
 if(s->spec_state==3)return; /* FAILED: terminal */
 /* Frame-cost sample for the speed gate, by pixel, because the resolution
  * moves while the variant links. The harness's work time where it has one:
  * an interval also holds waits, and a paced scene shows the same interval
  * with both programs. Else CPU deltas, no glFinish. The ring only tracks
  * steady states (IDLE/PENDING/READY), never TRIAL frames; the trial keeps
  * its own samples. */
 {double t=now();
  if(s->spec_last>0.){
   double work=ncz_harness_frame_work_ms?ncz_harness_frame_work_ms():0.;
   double dt=(work>0.?work:(t-s->spec_last)*1000.0)/s->spec_mpix;
   if(s->spec_state==2){if(s->spec_trial_warm<3)s->spec_trial_warm++;else if(s->spec_trial_n<BHSP_TRIAL_N)s->spec_trial[s->spec_trial_n++]=dt;}
   else if(s->spec_ring_n<BHSP_TRIAL_N)s->spec_ring[s->spec_ring_n++]=dt;
   else{memmove(s->spec_ring,s->spec_ring+1,sizeof s->spec_ring-sizeof s->spec_ring[0]);s->spec_ring[BHSP_TRIAL_N-1]=dt;}
  }
  s->spec_last=t;s->spec_mpix=mpix;}
 if(s->spec_state==4){bh_spec_ready(s);return;} /* READY: variant live, drift monitor watches */
 if(s->spec_state==2){if(!s->warmed)bh_warm_scaled(s);bh_spec_trial(s);return;}
 s->spec_frames++;
 if(s->spec_state==0){
  if(s->spec_frames<3)return;
  static int gate_logged;if(!gate_logged){gate_logged=1;{const char*_sc=bh_spec_scene_name(g_b.sc.scene);BhspTable*_t=bh_cap_table();
   fprintf(stderr,"[diag] blackhole spec: gate async=%d allows=%d failed=%d cap=%d table=%zu scene=%s\n",bh_has_async_link()?1:0,bhsp_renderer_allows((const char*)glGetString(GL_RENDERER)),bhsp_renderer_failed((const char*)glGetString(GL_RENDERER)),bh_cap_enabled(),_t?_t->n:(size_t)0,_sc?_sc:"(null)");}}
  if(!bh_has_async_link()&&!bh_spec_sync()){s->spec_state=3;return;}
  const char*rend=(const char*)glGetString(GL_RENDERER);
  if(!bhsp_renderer_allows(rend)){s->spec_state=3;return;}
  if(bhsp_renderer_failed(rend)){s->spec_state=3;return;}
  if(!bh_cap_enabled())return;
  const char*scene=bh_spec_scene_name(g_b.sc.scene);
  int ndyn=0;const char*const*dyn=NULL;
  if(scene)dyn=bhsp_dynamic_set(scene,&ndyn);
  if(!scene||!dyn){fprintf(stderr,"[diag] blackhole spec: no dynamic set for scene\n");s->spec_state=3;return;}
  bh_spec_rec_check(s);
  if(s->spec_known){bh_spec_kick(s,(const char*const*)s->spec_pre_dyn,s->spec_pre_n,1);return;}
  {
   BhspTable*pt=bh_cap_table();
   if(s->spec_frames<bh_spec_observe_frames()){
    if(!s->spec_pre_live){
     if(!pt||!pt->n)return;
     if(!bhsp_table_copy(&s->spec_pre,pt))return;
     bhsp_learner_init(&s->spec_pre_learn,&s->spec_pre,dyn,ndyn,NULL,NULL);
     s->spec_pre_live=1;
     return;
    }
    double tn=now();
    for(size_t i=0;i<s->spec_pre.n;i++){
     const BhspValue*o=&s->spec_pre.v[i];
     const BhspValue*c=pt?bhsp_table_find(pt,o->name):NULL;
     if(c)bhsp_learner_observe(&s->spec_pre_learn,o->name,c->kind,c->f,c->n,tn);
    }
    return;
   }
   if(s->spec_pre_live){
    int mc=0;char**merged=bhsp_learner_merged(&s->spec_pre_learn,&mc);
    if(merged&&mc){
     fprintf(stderr,"[diag] blackhole spec: observed %d frames, %d extra dynamic\n",s->spec_frames,mc-ndyn);
     for(int i=0,shown=0;i<mc&&shown<8;i++){
      int base=0;for(int k=0;k<ndyn;k++)if(!strcmp(dyn[k],merged[i])){base=1;break;}
      if(!base){fprintf(stderr,"[diag]   dynamic: %s\n",merged[i]);shown++;}
     }
     s->spec_pre_dyn=merged;s->spec_pre_n=mc;
     dyn=(const char*const*)merged;ndyn=mc;
    }
    s->spec_pre_live=0;
    bhsp_learner_free(&s->spec_pre_learn);
    bhsp_table_free(&s->spec_pre);
   }
  }
  bh_spec_kick(s,dyn,ndyn,1);
  return;
 }
 /* PENDING */
 {
  double el=now()-s->spec_t0;
  double to=bhsp_timeout();
  GLint done=0;
  if(bh_has_async_link())glGetProgramiv(s->spec_program,BH_COMPLETION_STATUS,&done);
  else done=1; /* sync mode: the LINK_STATUS query below blocks until the link ends */
  /* A completed link can wait several slow frames for the baseline. */
  if(!done&&to>0&&el>to){
   if(s->spec_program){glDeleteProgram(s->spec_program);s->spec_program=0;}
   if(s->spec_first){
    s->spec_state=3;
    fprintf(stderr,"[diag] blackhole spec: watchdog %.1f s, generic kept (baked=%d kept=%d)\n",el,s->spec_baked,s->spec_kept);
   }else{
    s->spec_learn_stop=1;s->spec_state=4;
    fprintf(stderr,"[diag] blackhole spec: recompile watchdog %.1f s, previous variant kept, learning stopped (baked=%d kept=%d)\n",el,s->spec_baked,s->spec_kept);
   }
   return;
  }
  if(!done)return;
  GLint ok=0;glGetProgramiv(s->spec_program,GL_LINK_STATUS,&ok);
  if(ok){
   if(s->spec_known&&s->spec_first){
    /* known scene: the generic frames timed on this run while the variant
     * linked are the baseline, at least 10 of them before the trial. */
    if(s->spec_ring_n<10)return;
   }else if(s->spec_ring_n<BHSP_TRIAL_N)return; /* link done early: wait for the full baseline */
   bh_spec_enter_trial(s);
  }else{
   char l[512];glGetProgramInfoLog(s->spec_program,sizeof l,0,l);
   fprintf(stderr,"blackhole spec link: %s\n",l);
   glDeleteProgram(s->spec_program);s->spec_program=0;
   if(s->spec_first){
    bhsp_renderer_fail_mark((const char*)glGetString(GL_RENDERER));
    s->spec_state=3;
    fprintf(stderr,"[diag] blackhole spec: FAILED link %.1f s, generic kept (baked=%d kept=%d)\n",el,s->spec_baked,s->spec_kept);
   }else{
    s->spec_learn_stop=1;s->spec_state=4;
    fprintf(stderr,"[diag] blackhole spec: recompile link failed, previous variant kept, learning stopped (baked=%d kept=%d)\n",s->spec_baked,s->spec_kept);
   }
  }
 }
}

/* ---- second screen (docs/BLACKHOLE-DATA-SCREEN.md) ----------------------------
 * scene role: about once a second the resolved state goes to the session file.
 * data role:  no scene is built at all; draw_blackhole draws the CPU panel. */
static struct{
 int on;char path[560];bhd_state st;double read_t,start,frame_t;
 unsigned char*buf;int bw,bh,k,fps;
}g_dp;
static int bh_data_role(void){
 const ncz_opts*o=ncz_harness_opts();
 return o&&!strcmp(ncz_opts_get(o,"screen-role"),"data");
}
/* The session id: the option, else NCZ_SESSION_AUTO (set by the SDL harness for the
 * processes it starts itself). Empty = no sharing. */
static const char*bh_session_id(const ncz_opts*o){
 const char*id=o?ncz_opts_get(o,"session"):"";
 if(id&&*id)return id;
 const char*e=getenv("NCZ_SESSION_AUTO");
 return e&&*e?e:"";
}
static void bh_sleep_s(double s){
 if(s<=0.)return;
#ifdef NCZ_SDL
 SDL_DelayNS((Uint64)(s*1e9));
#else
 struct timespec ts={(time_t)s,(long)((s-(double)(time_t)s)*1e9)};
 nanosleep(&ts,NULL);
#endif
}
static void init_data_role(ModeInfo*m){
 const ncz_opts*o=ncz_harness_opts();
 memset(&g_dp,0,sizeof g_dp);
 g_dp.on=1;m->data=&g_dp;
 g_op=o; /* the data screen uses the readouts' color and opacity choices */
 const char*id=bh_session_id(o);
 if(!*id||bhd_state_path(g_dp.path,sizeof g_dp.path,id))g_dp.path[0]=0;
 g_dp.fps=o?ncz_opts_get_int(o,"data-fps"):BHD_DEFAULT_FPS;
 if(g_dp.fps<1)g_dp.fps=BHD_DEFAULT_FPS;
 g_dp.start=now();
 bhd_state_init(&g_dp.st);
 fprintf(stderr,"[diag] blackhole screen-role=data session=%s fps=%d\n",g_dp.path[0]?id:"(none)",g_dp.fps);
}
/* The data page (blackhole_infopage.h): the apps' Info content in large type.
 * In the data process it is the whole screen; on a single screen the scene
 * process draws it over the picture. */
#ifdef NCZ_INFOPAGE
static struct{bhi*page;int tried;}g_info;
static bhi*bh_info(const char*state_path){
 if(!g_info.tried){
  g_info.tried=1;
  char marker[600];marker[0]=0;
  if(state_path&&*state_path)snprintf(marker,sizeof marker,"%s.defs",state_path);
  g_info.page=bhi_new(NULL,marker);
  int units=bhh_name("auto,metric,imperial,rs",ncz_opts_get(&g_o,"hud-units"),BHH_U_AUTO);
  if(units==BHH_U_AUTO){
   const char*l=getenv("LC_ALL");
   if(!l||!*l)l=getenv("LC_MEASUREMENT");
   if(!l||!*l)l=getenv("LANG");
   units=bhh_locale_units(l);
  }
  bhi_set_imperial(g_info.page,units==BHH_U_IMPERIAL);
  bhi_set_snapshot(g_info.page,state_path);
 }
 return g_info.page;
}
static void bh_info_free(void){bhi_free(g_info.page);g_info.page=NULL;g_info.tried=0;}
static int bh_info_show(const bhd_state*st,const char*state_path,double age,double t,int w,int h,int overlay){
 bhi_image im;
 if(bhi_frame(bh_info(state_path),st,age,t,w,h,overlay,&im))return 0;
 if(!overlay){
  glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);
  glClearColor(4.f/255.f,5.f/255.f,10.f/255.f,1.f);glClear(GL_COLOR_BUFFER_BIT);
 }
 bhdg_present_at(im.rgba,im.w,im.h,im.x,im.y,h,im.changed,overlay);
 return 1;
}
#endif
static void draw_data_role(ModeInfo*m){
 int w=m->xgwa.width,h=m->xgwa.height;
 if(w<1)w=1;if(h<1)h=1;
 double t0=now(),t=t0-g_dp.start;
 if(g_dp.path[0]&&t0-g_dp.read_t>=.5){
  g_dp.read_t=t0;
  bhd_state fresh;
  if(bhd_state_read(g_dp.path,&fresh)==0)g_dp.st=fresh;
 }
 double age=g_dp.st.valid?(double)(bhd_wall_ms()-g_dp.st.wall_ms)/1000.:0.;
 bhd_view v;
#ifdef NCZ_INFOPAGE
 if(age<BHD_STALE_S&&bh_info_show(&g_dp.st,g_dp.path,age,t,w,h,0)){
#ifndef NCZ_SDL
  bh_sleep_s(1./(double)g_dp.fps-(now()-t0));
#endif
  return;
 }
#endif
 bhd_compose_ex(&g_dp.st,age,t,t,bhf_aspect_of(w,h),&v);
 if(g_op&&bhds_draw(&v,g_dp.st.palette,t,w,h)){
#ifndef NCZ_SDL
  bh_sleep_s(1./(double)g_dp.fps-(now()-t0));
#endif
  return;
 }
 /* No readout shader: the panel drawn on the CPU. */
 int k=bhd_logical_scale(w,h),lw=(w+k-1)/k,lh=(h+k-1)/k;
 if(lw!=g_dp.bw||lh!=g_dp.bh||!g_dp.buf){
  free(g_dp.buf);g_dp.buf=malloc((size_t)lw*(size_t)lh*4);
  g_dp.bw=lw;g_dp.bh=lh;g_dp.k=k;
  if(!g_dp.buf){g_dp.bw=g_dp.bh=0;return;}
 }
 bhd_compose_ex(&g_dp.st,age,t,t,bhf_aspect_of(lw,lh),&v);
 if(bhd_render(&v,lw,lh,t,g_dp.buf)==0)bhdg_present(g_dp.buf,lw,lh,w,h,1);
#ifndef NCZ_SDL
 /* hold the redraw rate: the panel is cheap, so the frame loop sleeps instead of spinning */
 double spent=now()-t0,budget=1./(double)g_dp.fps;
 bh_sleep_s(budget-spent);
#endif
}
static void free_data_role(ModeInfo*m){
#ifdef NCZ_INFOPAGE
 bh_info_free();
#endif
 bhdg_release();
 free(g_dp.buf);
 memset(&g_dp,0,sizeof g_dp);
 m->data=NULL;
}

/* Scene side: publish what this frame resolved for the data screen, once a second. */
static void bh_data_state(State*s,double bt,bhd_state*out);
static void bh_session_publish(State*s,double bt){
 static double last=-1e9;static char path[560];static int init;
 double t=now();
 if(t-last<1.)return;
 last=t;
 if(!init){
  init=1;
  const char*id=bh_session_id(&g_o);
  if(!*id||bhd_state_path(path,sizeof path,id))path[0]=0;
 }
#if !defined(BH_SCORE_MAC) && !(defined(NCZ_SDL) && defined(_WIN32))
 if(!path[0])return;
#endif
 bhd_state st;
 bh_data_state(s,bt,&st);
#ifdef BH_SCORE_MAC
 bh_score_mac_note(g_bh_scene_name,st.shot);
 if(!path[0])return;
#elif defined(NCZ_SDL) && defined(_WIN32)
 bh_audio_scene(g_bh_scene_name,st.shot);
 if(!path[0])return;
#endif
 bhd_state_write(path,&st);
}
static void bh_data_state(State*s,double bt,bhd_state*out){
 bho_fields keep=g_bho;int keep_valid=g_bho_valid;
 if(s->voxel_active)bh_observer_query(s);
 bh_telemetry_fields(s,bt,bt,g_bho.render_w,g_bho.render_h,s->voxel_active?s->observer_R:bh_cam_rs(s));
 bho_fields f=g_bho;
 g_bho=keep;g_bho_valid=keep_valid;
 bhd_state st;bhd_state_init(&st);
 st.valid=1;
 if(g_b.object)snprintf(st.preset,sizeof st.preset,"%s",g_b.object->preset);
 snprintf(st.scene,sizeof st.scene,"%s",g_bh_scene_name);
 if(g_b.sc.scene==BH_SC_GRB)st.burst=bhcl_kind(&g_b.sc)==BHCL_SHORT?-1:1;
 st.seed=s->launch_seed;
 st.mass_msun=s->mass_illustrative?0.:s->mass;st.mass_illustrative=s->mass_illustrative;
 st.has_spin=f.has_spin;st.spin=f.spin;snprintf(st.spin_basis,sizeof st.spin_basis,"%s",f.spin_basis);
 /* The probe measures from the normal. A configured camera elevation
  * is already measured from the plane, including the edge-on value zero. */
 if(s->observer_R>1.f){st.has_view=1;st.view_deg=fabsf(90.f-s->observer_inc);}
 else if(g_b.incl>=0.f){st.has_view=1;st.view_deg=g_b.incl;}
 snprintf(st.rendered_flow,sizeof st.rendered_flow,"%s",f.flow_on?bhd_rendered_flow_label(g_b.flow):"off");
 st.rendered_jet=bhc_scene(g_b.sc.scene)||bhb_scene(g_b.sc.scene)||g_b.sc.scene==BH_SC_WINDS?-1:s->frame_jet;
 if(bh_object_no_hole(g_b.object))st.rendered_flow[0]=0; /* no flow around a hole to report */
 if(g_b.object){snprintf(st.accretion,sizeof st.accretion,"%s",g_b.object->accretion?g_b.object->accretion:"disk");st.jet=g_b.object->jet;}
 snprintf(st.shot,sizeof st.shot,"%s",f.phase);
 if(f.phase_id)snprintf(st.phase_id,sizeof st.phase_id,"%s",f.phase_id);
 else if(f.phase[0]&&(s->voxel_lensed||s->voxel_active)){
  snprintf(st.phase_id,sizeof st.phase_id,"fallback");
  f.phase_value=s->voxel.fallback;
 }
 if(g_b.sc.scene==BH_SC_COLLAPSE){
  int type=bhcl_type(&g_b.sc);
  snprintf(st.phase_variant,sizeof st.phase_variant,"%s",type==BHCL_II?"II":type==BHCL_IB?"Ib":"Ic");
 }else if(!strcmp(st.phase_id,"approach")||!strcmp(st.phase_id,"departure"))
  snprintf(st.phase_variant,sizeof st.phase_variant,"%s",bhf_shots[s->flight.shot]);
 st.phase_value=f.phase_value;st.phase_period=f.phase_period;
 snprintf(st.encounter,sizeof st.encounter,"%s",f.encounter);
 if(f.traj_e>1.f&&f.has_periapsis){st.traj_e=f.traj_e;st.traj_rp_rs=f.periapsis_rs;}
 snprintf(st.palette,sizeof st.palette,"%s",f.palette);
 st.sim_s=f.sim_s;st.time_rate=f.time_rate;
 st.has_fps=f.has_fps;st.fps=f.fps;
 st.render_w=f.render_w;st.render_h=f.render_h;
 st.render_scale=g_nat.w>0&&g_nat.scene_w>0?(float)g_nat.scene_w/(float)g_nat.w:1.f;
 snprintf(st.gpu_class,sizeof st.gpu_class,"%s",f.gpu_class);
 {const GLubyte*gr=glGetString(GL_RENDERER);snprintf(st.renderer,sizeof st.renderer,"%s",gr?(const char*)gr:f.renderer);}
 st.scene_time_s=f.scene_time_s;
 st.wall_ms=bhd_wall_ms();
 st.writer_pid=(long)getpid();
 *out=st;
}

/* The data page's picture of this run: one frame for each scene, object and
 * theme, taken once the scene has settled and before the readouts are drawn. */
static void bh_snapshot(State*s,int w,int h,double bt){
#ifdef NCZ_INFOPAGE
 static char path[560];static int init,done;static double due;static int scene=-1,palette=-1;
 if(!init){
  init=1;
  const char*id=bh_session_id(&g_o);
  if(!*id||!ncz_opts_get_bool(&g_o,"data-screen")||bh_data_role()||bhd_state_path(path,sizeof path,id))path[0]=0;
 }
 if(!path[0])return;
 double t=now();
 if(scene!=g_b.sc.scene||palette!=s->palette_now){scene=g_b.sc.scene;palette=s->palette_now;done=0;due=t+8.;}
 if(done||t<due||w<16||h<16)return;
 due=t+4.;
 unsigned char*px=malloc((size_t)w*(size_t)h*4);
 if(!px)return;
 bhd_state st;bh_data_state(s,bt,&st);
 GLint read,draw,pack,align;
 glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
 glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);glGetIntegerv(GL_PACK_ALIGNMENT,&align);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)draw);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ALIGNMENT,4);
 glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)pack);glPixelStorei(GL_PACK_ALIGNMENT,align);
 done=bhi_snapshot_write(path,st.scene,st.preset,px,w,h)==0;
 free(px);
#else
 (void)s;(void)w;(void)h;(void)bt;
#endif
}

/* One screen only: the data page over the picture, in place of the readouts and
 * captions whose content it carries. Returns 1 when it was drawn. */
static int bh_data_overlay(State*s,int w,int h,double bt){
#ifdef NCZ_INFOPAGE
 static bhd_state st;static double read_t=-1e9,start;static char path[560];static int init;
 if(!ncz_opts_get_bool(&g_o,"data-overlay")||!ncz_opts_get_bool(&g_o,"data-screen"))return 0;
 double t=now();
 if(!init){
  init=1;start=t;
  const char*id=bh_session_id(&g_o);
  if(!*id||bhd_state_path(path,sizeof path,id))path[0]=0;
 }
 if(t-read_t>=1.){read_t=t;bh_data_state(s,bt,&st);st.valid=1;}
 GLint program,vao,texture,unit,viewport[4];
 glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
 glGetIntegerv(GL_ACTIVE_TEXTURE,&unit);glActiveTexture(GL_TEXTURE0);
 glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(GL_VIEWPORT,viewport);
 int drawn=bh_info_show(&st,path,t-read_t,t-start,w,h,1);
 glBindTexture(GL_TEXTURE_2D,(GLuint)texture);glActiveTexture((GLenum)unit);
 glBindVertexArray((GLuint)vao);glUseProgram((GLuint)program);
 glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
 return drawn;
#else
 (void)s;(void)w;(void)h;(void)bt;return 0;
#endif
}

/* Capture returns before the adaptive specializer ever observes a frame.
 * Give both paths the same initial zoom shader. Only bake launch switches,
 * never camera, clocks, seed, palette, texture availability or heat state.
 * The live learner can still specialize this source further. */
static char *bh_zoom_launch_shader(const char *source){
 const char *renderer=(const char *)glGetString(GL_RENDERER);
 if(!bh_spec_on()||!bhsp_renderer_allows(renderer)||bhsp_renderer_failed(renderer))return NULL;
 BhspTable table;
 bhsp_table_init(&table);
 const struct {const char *name;float value[4];} fixed[]={
  {"u_radio",{bh_radio_flow()}},{"u_flow",{g_b.flow}},
  {"u_disk_detail",{strcmp(ncz_opts_get(&g_o,"disk-detail"),"legacy")!=0}},
  {"u_temperature_profile",{strcmp(ncz_opts_get(&g_o,"temperature-profile"),"legacy")!=0}},
  {"u_noise_dual",{g_b.noise_dual}},
  {"u_disk_swirl",{bh_lite()?0.f:g_b.disk_swirl}}
 };
 for(size_t i=0;i<sizeof fixed/sizeof *fixed;i++)
  bhsp_table_set(&table,fixed[i].name,BHSP_F32,fixed[i].value,1);
 BhspRewrite result={0};
 char *variant=NULL;
 if(bhsp_rewrite(source,&table,NULL,0,&result)&&result.out){
  variant=result.out;
  result.out=NULL;
 }
 bhsp_rewrite_free(&result);
 bhsp_table_free(&table);
 return variant;
}

/* Distance and height the zoom ends at. A thin disk is shown low, so the far
 * side rises over the shadow as a lensed arc, whatever sightline the catalog
 * gives; the wide view keeps the catalog's. */
static void bh_nucleus_view(State*s){
 g_b.sc.gal_hold=0.;s->closing_el=0.f;
 if(!g_nucleus.ready)return;
 double near_=ncz_opts_get_float(&g_nucleus.o,"distance-min"),el=ncz_opts_get_float(&g_nucleus.o,"inclination");
 g_b.sc.gal_hold=near_>0.?near_:BH_SC_DMIN[BH_SC_QUASAR];
 const BhtsTarget*dive=g_b.sc.gal_true?g_b.sc.dive:NULL;
 const bh_object*own=dive&&dive->row&&!dive->row->stellar?bh_object_find(dive->row->id):NULL;
 if((bh_feeding_on()||dive)&&(el<0.||el>11.))el=11.;
 /* a galaxy's nucleus is seen from its measured height, as the cells draw it */
 if(own&&own->view_elevation_deg>=0)el=own->view_elevation_deg;
 if(el>0.)s->closing_el=(float)el*.0174532925f;
}
static int bh_voxel_begin(State*s,int w,int h){
 if(bh_wants_voxel())bh_cells_start(s);
 if(bh_wants_voxel()&&bvp_prepare(&s->voxel.points,w>1?w:1,h>1?h:1))bh_cells_failed();
 bhcl_settle(s->launch_seed);
 if(bh_cells_lost()&&bh_cells_only(g_b.sc.scene)){
  fprintf(stderr,"[engine] blackhole cells failed earlier: showing the single hole instead of %s\n",g_bh_scene_name);
  g_cells_failed=1;
  bh_note_set(g_bh_scene_name,"cannot run on this graphics chip (voxel setup failed)","a single black hole");
  bhb_fall_back(s);
 }
 if(bhb_voxel(g_b.sc.scene)&&(g_cells_failed||bvb_prepare(&s->voxel.points.bursts,&g_b.sc,s->launch_seed))){
  /* This GPU cannot draw the gas: show the plain ray-marched black hole. */
  if(!g_cells_failed)bh_cells_failed();
  bh_note_set(g_bh_scene_name,"cannot run on this graphics chip (voxel setup failed)","a single black hole");
  bhb_fall_back(s);
 }
 if(!bh_wants_voxel())return 0;
 s->voxel_active=1;
 s->started=now();
 g_b.sc.seed=s->launch_seed;
 fprintf(stderr,"[diag] blackhole render=voxel scene=%s seed=%u (artistic)\n",g_bh_scene_name,s->launch_seed);
 /* --warm-cache: the cells are ready, and the ray marcher is not wanted here. */
 if(getenv("NCZ_BLACKHOLE_WARM"))ncz_harness_die(0);
 return 1;
}
/* Nothing can draw yet: hold a star field. The voxel setting never gets here. */
static void bh_prepare_begin(State*s){
 s->preparing=1;s->voxel_active=0;s->wait_checked=0.;
 snprintf(s->wait_path,sizeof s->wait_path,"%s",g_ray_path);
 g_engine.voxel=0;g_engine.since=now();
 g_engine.why=g_ray_building?BHE_WHY_WAIT:BHE_WHY_BUILD;
 bh_engine_report(now(),g_bh_scene_name);
 fprintf(stderr,"[engine] blackhole preparing view: %s\n",g_ray_building?"a star field until the ray marcher is built":"no renderer on this GPU");
}
/* There is no ray marcher: the cells take the session. Without cells only the
 * voxel setting has the old cube view; every other setting waits for the ray
 * marcher behind a star field. */
static void init_blackhole(ModeInfo*m);
static void free_blackhole(ModeInfo*m);
static void bh_without_ray(State*s,ModeInfo*m){
 if(getenv("NCZ_BLACKHOLE_WARM")||(!bbg_enabled()&&(g_cells_failed||ncz_opts_get(&g_o,"capture")[0]))){ncz_harness_die(1);return;}
 /* A link beside the frames has no builder to wait behind a star field for:
  * without cells the cube view is drawn until it ends. */
 /* (The cube view the voxel setting draws needs no cells.) */
 /* Not the burst scenes: they have no cube view (bh_voxel_wanted). */
 if(g_cells_failed&&bh_build_is_late()&&!bhb_voxel(g_b.sc.scene))g_engine.mode=BHE_VOXEL;
 /* The apps show the scene that was chosen or say that they cannot: under a
  * touch screen the wormhole, which has no cells, waits on that notice. */
#ifdef BH_TOUCH_VIEW
 const int stand_in=g_b.sc.scene!=BH_SC_WORMHOLE;
#else
 const int stand_in=1;
#endif
 if(stand_in&&(!g_cells_failed||g_engine.mode==BHE_VOXEL)){
  const int scene=(int)g_b.sc.scene,lensed=s->voxel_lensed;
  const bh_object*object=g_b.object;
  char name[sizeof g_bh_scene_name];
  memcpy(name,g_bh_scene_name,sizeof name);
  s->voxel_lensed=0;
  /* The wormhole has no cells: the single black hole takes its place. */
  if(g_b.sc.scene==BH_SC_WORMHOLE){
   g_ray_awaited=bh_build_is_late();
   fprintf(stderr,"[engine] blackhole scene %s: ray marcher unavailable, showing the single black hole\n",g_bh_scene_name);
   /* The wormhole's settings (no gas, no mass, its own look) would leave the
    * single hole black: start over so that it loads its own. The wormhole's
    * build stays queued. Nothing resolves the options again after a start
    * (g_o_ready), and the start below resolves "single", so this cannot come
    * back here. */
   g_wormhole_fallback=1;
   free(s->spec_src);s->spec_src=NULL;
   free_blackhole(m);
   g_o_ready=0;memset(&g_b,0,sizeof g_b);
   init_blackhole(m);
   g_wormhole_fallback=0; /* for this start only: a later one reads the scene again */
   return;
  }
  if(g_ray_building||bh_build_is_late())bh_engine_wait_ray(&g_engine,now());
  else bh_engine_no_ray(&g_engine,now());
  bh_engine_report(now(),g_bh_scene_name);
  if(bh_voxel_begin(s,m->xgwa.width,m->xgwa.height)){free(s->spec_src);s->spec_src=NULL;return;}
  if(!g_cells_failed||g_engine.mode==BHE_VOXEL){ncz_harness_die(1);return;}
  /* The cells have only now failed: wait for the program that was asked for. */
  g_b.sc.scene=scene;g_b.object=object;g_engine.scene=scene;s->voxel_lensed=lensed;
  memcpy(g_bh_scene_name,name,sizeof name);
 }
 /* Held on purpose even where no builder is at work: a ray program is never
  * compiled in the foreground, there is nothing else to draw with, and the
  * picture then says that the view is unavailable on this GPU. voxel_lensed is
  * back to what the program was asked with, so its uniforms are found when the
  * program arrives. */
 /* A still cannot wait. */
 if(ncz_opts_get(&g_o,"capture")[0]){ncz_harness_die(1);return;}
 bh_prepare_begin(s);
}
/* The exotic binary scenes are drawn with cells only. Asked for with the ray
 * marcher, or on a GPU that cannot build the cells, the X-ray binary becomes
 * the ray-marched close view of the same object (a hole, its disk, the donor
 * and its stream); the other two, which are far too wide to show a hole,
 * become the single black hole under its own name. */
static void bh_binaries_resolve(State*s,ModeInfo*m){
 if(!bhx_scene(g_b.sc.scene))return;
 int w=m->xgwa.width>1?m->xgwa.width:1,h=m->xgwa.height>1?m->xgwa.height:1;
 int xray=g_b.sc.scene==BH_SC_XRAY,ray=xray&&!strcmp(ncz_opts_get(&g_o,"render"),"raymarch");
 /* Both prepare calls return 0 when ready. */
 if(!ray&&!bvp_prepare(&s->voxel.points,w,h)){
  if(!bvp_binaries_prepare(&s->voxel.points))return;
  s->voxel.points.failed=1;
 }
 fprintf(stderr,"[engine] blackhole scene %s: %s, showing the single black hole\n",g_bh_scene_name,ray?"ray marcher asked for":"cells unavailable");
 bh_note_set(g_bh_scene_name,ray?"has no ray-traced view":"cannot run on this graphics chip (voxel setup failed)",
             xray?"Cygnus X-1 up close":"a single black hole");
 snprintf(g_bh_scene_name,sizeof g_bh_scene_name,"single");
 g_b.sc.scene=BH_SC_SINGLE;
 if(xray){
  g_b.object=bh_object_find("cygnus-x-1");
  if(!ncz_opts_is_set(&g_o,"companion"))g_b.comp=1.f;
 }else if(g_b.object&&bhx_scene(bh_scene_id(g_b.object->scene?g_b.object->scene:"")))g_b.object=NULL;
}
/* Resolve the named flow and the noise fallback before compiling the zoom
 * shader, so the unused volume and procedural fBm can drop out. */
static void bh_galaxy_prepare(State*s){
 const char *object=ncz_opts_get(&g_o,"galaxy-object");
 if((!strcmp(object,"sgra")||!strcmp(object,"m87"))&&!ncz_opts_is_set(&g_o,"flow")){
  g_b.flow=2.f;
  if(!g_nucleus.ready&&!ncz_opts_is_set(&g_o,"flow-extent"))g_b.flow_extent=.6f;
 }
 if(g_b.sc.gal_true&&ncz_opts_source(&g_o,"flow")<=NCZ_SRC_PRESET)g_b.flow=0.f; /* the plain disk, as the cells draw it */
 bh_noise_upload(s);
}
/* Leaves the builder the ray marcher of the scene that g_b names. */
static void bh_queue_scene(State*s,const char*vs){
 /* The galaxy settings must be those of a ray-marched launch, or the program
  * built here is not the one looked for later. The cells keep theirs. */
 const float flow=g_b.flow,extent=g_b.flow_extent;
 if(g_b.sc.scene==BH_SC_GALAXY)bh_galaxy_prepare(s);
 char*x=load(s,0);
 char path[1100];
#ifdef BH_APP_VIEW
 if(x&&(int)g_b.sc.scene==(int)g_engine.scene&&bh_cache_path(path,sizeof path,vs,x))snprintf(g_app_ray_path,sizeof g_app_ray_path,"%s",path);
#endif
 if(x&&bh_cache_path(path,sizeof path,vs,x)&&!bbg_exists(path)&&bbg_request(path,vs,x))
  fprintf(stderr,"[engine] blackhole ray marcher not built yet: it is built in the background\n");
 free(x);
 g_b.flow=flow;g_b.flow_extent=extent;
}
/* The cells draw. Have built beside the saver what a later start may want: the
 * ray marcher of this scene under auto, so that choosing it starts at once, and
 * the wormhole, which has no other view and joins the rotation only when
 * built. Nothing is built for a saved voxel choice or a still. */
static void bh_queue_ray(State*s,const char*vs){
 if(bh_ray_hidden()||!bbg_enabled()||ncz_opts_get(&g_o,"capture")[0])return;
 const int auto_cells=g_engine.mode==BHE_AUTO_CELLS&&!bh_cells_only(g_b.sc.scene);
 if(auto_cells)bh_queue_scene(s,vs);
 if(g_bh_scene_random&&g_b.sc.scene!=BH_SC_WORMHOLE&&!bh_scene_ready(vs,BH_SC_WORMHOLE)){
  const int scene=(int)g_b.sc.scene,light=(int)g_b.sc.light;
  g_b.sc.scene=BH_SC_WORMHOLE;g_b.sc.light=0;
  bh_queue_scene(s,vs);
  g_b.sc.scene=scene;g_b.sc.light=light;
 }
}
/* Ties a freshly loaded ray marcher to this state. */
static void bh_program_attach(State*s){
 if(s->voxel_lensed){
  s->voxel_density=glGetUniformLocation(s->program,"u_vox_density");
  s->voxel_origin=glGetUniformLocation(s->program,"u_vox_origin");
  s->voxel_min=glGetUniformLocation(s->program,"u_vox_min");
  s->voxel_max=glGetUniformLocation(s->program,"u_vox_max");
  s->voxel_present=glGetUniformLocation(s->program,"u_vox_present");
 }
 bh_program_bind(s);
}
/* Loads the ray marcher once the builder has written it. It never compiles
 * here: a program the driver refuses is asked for again. */
static void bh_prepare_poll(State*s){
 const double t=now();
 if(!s->wait_src||!s->wait_path[0]||t-s->wait_checked<1.)return;
 s->wait_checked=t;
 if(!bbg_exists(s->wait_path))return;
 s->program=bh_build_program(BH_QUAD_VS,s->wait_src);
 if(!s->program)return;
 bh_program_attach(s);
 free(s->wait_src);s->wait_src=NULL;
 s->preparing=0;s->prev_t=0.;s->started=t;s->clock_restart=1;
 g_engine.why=BHE_WHY_START;g_engine.since=t;
 fprintf(stderr,"[engine] blackhole ray marcher ready: switching from the preparing view\n");
 bh_engine_report(t,g_bh_scene_name);
}
/* A fixed star field and one line of text: clears only, no shader of its own. */
static void bh_draw_preparing(State*s,int w,int h){
 const GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
 glViewport(0,0,w,h);
 glDisable(GL_SCISSOR_TEST);
 glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
 glEnable(GL_SCISSOR_TEST);
 unsigned r=s->launch_seed*2654435761u|1u;
 const int dot=h>1000?h/720:1;
 for(int i=0;i<300;i++){
  r^=r<<13;r^=r>>17;r^=r<<5;
  const int x=(int)(r%(unsigned)w);
  r^=r<<13;r^=r>>17;r^=r<<5;
  const int y=(int)(r%(unsigned)h),size=i%25?dot:2*dot;
  const float v=.2f+(float)(r>>20&255)/255.f*.6f;
  glScissor(x,y,size,size);
  glClearColor(v,v,v*1.1f,1);glClear(GL_COLOR_BUFFER_BIT);
 }
 glDisable(GL_SCISSOR_TEST);
 glClearColor(0,0,0,1);
 char line[160];
 char note[96]="view unavailable on this GPU";
 if(s->wait_src){
  const int t=(int)(now()-g_engine.since),e=(int)ceil(bh_est_read(s->wait_path));
  if(e>0)snprintf(note,sizeof note,"Preparing Ray... %d:%02d of about %d:%02d",t/60,t%60,e/60,e%60);
  else snprintf(note,sizeof note,"Preparing Ray... %d:%02d",t/60,t%60);
 }
 if(g_b.object&&g_b.object->name)snprintf(line,sizeof line,"%s - %s",g_b.object->name,note);
 else snprintf(line,sizeof line,"%s",note);
 bh_object named={0};named.name=line;
 bho_layout empty={.font=BHO_FONT_HUD},layout;
 bho_caption_layout_above(&layout,&empty,bho_caption_anchor(w,h,0,0),&named,w,h,NULL);
 bh_draw_outlined(&layout,w,h,NULL);
 if(scissor)glEnable(GL_SCISSOR_TEST);
}
/* The builder waits while the machine reads warm. */
static int bh_builder_hot(void){return bh_heat_read().level>=BHT_WARM;}
static void init_blackhole(ModeInfo*m){
 if(bh_data_role()){init_data_role(m);return;}
 static const char*vs=BH_QUAD_VS;
 /* The mark reads the options, so they must be in hand before it. */
 g_op=ncz_harness_opts();
 if(g_op)bh_wormhole_mark(vs);
 State*s=calloc(1,sizeof*s);
 if(!s){ncz_harness_die(1);return;}
 m->data=s;
#ifdef BH_METAL_LIBRARY
 /* The shader library holds only the programs recorded runs linked, and no
  * run without a film would link the Credits film's. */
 bh_film_prepare();
#endif
 g_ray_building=0;
 g_ray_path[0]=0;
 /* Started by a saver to build what it queued: build, then end. */
 if(getenv("NCZ_BH_BUILDER")){
  char path[1100];
  if(bh_cache_path(path,sizeof path,vs,vs)){
   char log[1200],*cut=path+strlen(path);
   while(cut>path&&cut[-1]!='/'&&cut[-1]!='\\')cut--;
   snprintf(log,sizeof log,"%.*sbuilder.log",(int)(cut-path),path);
   if(!freopen(log,"w",stderr))fprintf(stdout,"blackhole: no builder log\n");
   else setvbuf(stderr,NULL,_IONBF,0);
   bbg_set_busy(bh_builder_hot);
   bbg_run(path,bh_build_job);
  }
  ncz_harness_die(0);return;
 }
 bh_resolve();   /* the scene selects the shader variant */
 bh_binaries_resolve(s,m);
 bh_thermal_poll();
 bh_pin_shader_variant();
 uint32_t z=seed();
 s->launch_seed=z;
 bh_tie_object(z);
 bh_apply_look(0);
 /* An object looks the same every time; a seed the user gave still varies it. */
 if(g_look&&!g_b.seed)z=g_look->seed;
 s->host=bhg_host(g_b.object);
 if(g_b.sc.scene==BH_SC_GALAXY){
  s->host.counter=bhg_jets(g_b.object,s->host.counter);
  if(ncz_opts_is_set(&g_o,"jet")&&!g_bh_jet_rolled){
   if(ncz_opts_get_float(&g_o,"jet")<=0)s->host.counter=0.f;
   else if(!s->host.counter&&bh_jet_asked())s->host.counter=.55f;
  }
  /* A true-size dive draws any jet itself, at its measured length. */
  if(!(g_b.effects&BH_LAYER_JET)||g_b.sc.gal_true||(s->host.id&&!strcmp(s->host.id,"sgr-a-star")))s->host.counter=0.f;
  g_bh_obj_jet=s->host.counter>0.f?1.f:0.f;
 }
 bh_pick_star(g_b.object,z);
 /* The palette state is uninitialised until the first cycle runs: with the
  * zero initial values a frame 0 with configured palette 0 would skip the
  * uniform upload (bound_a==bound_b==0) and leave the shader ramp zeroed,
  * and telemetry would read palette zero instead of the configured palette. The
  * sentinel forces the first upload and keeps the endpoint comparison quiet
  * until bh_palette_cycle fills the real values. */
 s->palette_cycle=-1;
 s->palette_now=-1;
 s->palette_prev=-1;
 s->palette_bound_a=-1;
 s->palette_bound_b=-1;
 const char *mass=ncz_opts_get(&g_o,"mass"),*preset=ncz_opts_get(&g_o,"preset");
 s->mass_illustrative=0;
 s->open_mass=0.;
 if(!strcmp(mass,"off")||bhb_scene(g_b.sc.scene))s->mass=0.;
 else if(!strcmp(mass,"auto")&&bh_scene_birth(g_b.sc.scene)){
  /* A newborn hole is a stellar one, never a draw from the whole range: a
   * collapsed star leaves about 5 to 20 solar masses, two neutron stars about
   * 2.6 to 2.8. No single object is shown, so the value is illustrative. */
  double u=bhs_u(z,0,992);
  s->mass=s->open_mass=g_b.sc.scene==BH_SC_BIRTH_NS?2.6+.2*u:5.+15.*u;
  s->mass_illustrative=1;
 }
 else if(!strcmp(mass,"auto")){
  const bh_object*ob=g_b.object;
  if(ob&&ob->mass_msun>0)s->mass=ob->mass_msun;
  else if(ob&&g_b.sc.scene==BH_SC_MERGER&&ob->primary_msun>0&&ob->secondary_msun>0){
   /* No final mass published. Use the animation's generic radiated fraction. */
   s->mass=.95*(ob->primary_msun+ob->secondary_msun);
   s->mass_illustrative=1;
  }
  else if(ob&&ob->mass_lo_msun>0&&ob->mass_hi_msun>ob->mass_lo_msun)
  {
   /* A value inside a published interval is still not a published value. */
   s->mass=bh_mass_nominal(ob->mass_lo_msun,ob->mass_hi_msun);
   s->mass_illustrative=1;
  }
  else if(ob||g_b.sc.scene==BH_SC_TDE){
   /* No measured value: the picture takes a nominal one for the object's
    * class, inside any one-sided bound the catalog gives. A Sun-like star is
    * torn apart outside the horizon only below about 1e8 solar masses, so a
    * tidal event stays in 1e5..1e7. A scene with no object draws one. */
   double lo=5.,hi=1e10;
   const char*g=ob&&ob->group?ob->group:"";
   if(g_b.sc.scene==BH_SC_TDE){lo=1e5;hi=1e7;}
   else if(!strcmp(g,"stellar")){lo=3.;hi=30.;}
   else if(!strcmp(g,"gw")){lo=5.;hi=150.;}
   /* Keep illustrative nuclear masses below the most massive estimates. */
   else if(bh_object_nuclear_mass(ob)){lo=1e6;hi=1e9;}
   else if(!strcmp(g,"exotic")){lo=1e2;hi=1e6;}
   if(ob&&ob->mass_lo_msun>lo)lo=ob->mass_lo_msun;
   if(ob&&ob->mass_hi_msun>0&&ob->mass_hi_msun<hi)hi=ob->mass_hi_msun;
   if(hi<lo)hi=lo;
   s->mass=ob?bh_mass_nominal(lo,hi):lo*exp(log(hi/lo)*bhs_u(z,0,993));
   s->mass_illustrative=1;
  }
  else{s->mass=5.*exp(log(2e9)*bhs_u(z,0,992));s->mass_illustrative=1;}
  /* The opening shot's mass: the seed's own draw, whatever object is shown. */
  s->open_mass=5.*exp(log(2e9)*bhs_u(z,0,992));
  if(g_b.sc.scene==BH_SC_GALAXY){
   const bh_object*core=bh_galaxy_nucleus(ncz_opts_get(&g_o,"galaxy-object"));
   if(core&&core->mass_msun>0){s->mass=s->open_mass=core->mass_msun;s->mass_illustrative=0;}
  }
 }else {char *end;s->mass=strtod(mass,&end);if(end==mass||*end||!isfinite(s->mass)||s->mass<5||s->mass>1e11){fprintf(stderr,"mass must be auto, off, or 5..1e11 Msun\n");ncz_harness_die(2);return;}
  }
 /* a dive row carries the measured mass of the hole it goes to */
 if(g_b.sc.gal_true&&g_b.sc.dive->row&&ncz_opts_source(&g_o,"mass")<=NCZ_SRC_PRESET){
  s->mass=s->open_mass=g_b.sc.dive->row->mass_msun;s->mass_illustrative=0;}
 if(g_b.sc.scene==BH_SC_WINDS)s->mass=0.; /* two stars: nothing here has a horizon */
 /* A nominal draw above stays illustrative. Any other number is judged against
  * the object record, whether a preset file or the command line wrote it. */
 if(s->mass>0.&&!s->mass_illustrative){
  int typed=strcmp(mass,"auto")&&ncz_opts_source(&g_o,"mass")>NCZ_SRC_PRESET;
  bh_mass_kind kind=bh_mass_classify(s->mass,g_b.object?g_b.object->mass_msun:0.,g_b.object!=NULL,typed);
  /* The galaxy zoom's nucleus is its own record, with no object tied. */
  int nucleus=g_b.sc.scene==BH_SC_GALAXY&&!g_b.object&&!strcmp(mass,"auto");
  s->mass_illustrative=!nucleus&&kind!=BH_MASS_PUBLISHED&&kind!=BH_MASS_USER;
 }
 if(bhc_scene(g_b.sc.scene)&&s->mass>0.){s->mass=BHC_MSUN;s->mass_illustrative=1;}
 s->profile=bhi_profile(s->mass,ncz_opts_get(&g_o,"environment"));
 /* Disk size, jet and temperature follow the mass smoothly: stellar holes carry compact, hot disks, supermassive ones
  * wide, flared, cooler disks. A small seeded spread keeps equal masses from looking identical. Only values the user
  * did not fix are adjusted. environment=off removes the falling objects, not the disk, so the mass still decides here. */
 {
  int by_mass=s->profile!=BHI_OFF?s->profile:bhi_profile(s->mass,"auto");
  float lm=(float)log10(fmax(s->mass,5.));
  float k=lm<=.7f?0.f:lm>=9.5f?1.f:(lm-.7f)/8.8f;
  k=k*k*(3.f-2.f*k);
  int thermal=!strcmp(ncz_opts_get(&g_o,"palette"),"thermal");
  g_bh_mass_temp=bh_mass_temperature(s->mass,thermal);
  int spin_src=ncz_opts_source(&g_o,"spin");
  if(spin_src==NCZ_SRC_DEFAULT||spin_src==NCZ_SRC_PRESET)
   g_bh_spin_basis=g_b.object&&g_b.object->spin_max>0.?"est":"model";
  else g_bh_spin_basis="set";
  if(!ncz_opts_is_set(&g_o,"spin")&&!g_b.object){
   g_b.spin=bh_disk_draw_spin(z,0);g_bh_spin_basis="drawn";
  }
  {
   float spread=.92f+.16f*(float)bhs_u(z,0,971);
   float outer=(.7f+.9f*k)*spread;
   /* g_b persists across launches: scale from the option value each time, never from the last launch's result. */
   static float base_disk=-1.f;
   if(base_disk<0.f)base_disk=g_b.disk_out;
   if(!bh_user_pinned("disk-outer")){g_b.disk_out=base_disk*outer;if(g_b.disk_out>80.f)g_b.disk_out=80.f;}
   g_bh_mass_jet=(by_mass==BHI_INTERMEDIATE&&!bh_user_pinned("jet"))?.5f:1.f;
  }
 }
 g_b.sc.tidal_ratio=0.;
 g_b.sc.tidal_strength=0.;
 const char *tidal=ncz_opts_get(&g_o,"tidal");
 const char *debris_level=ncz_opts_get(&g_o,"debris-level");
 int tidal_scene=g_b.sc.scene==BH_SC_TDE||
                 (g_b.sc.scene==BH_SC_SINGLE&&strcmp(ncz_opts_get(&g_o,"infall"),"off"));
 if(tidal_scene&&s->mass>0.&&s->profile!=BHI_OFF&&strcmp(tidal,"off")){
  s->tidal_strength=!strcmp(tidal,"strong")?1.5:1.;
  s->debris_limit=!strcmp(debris_level,"low")?8:
                  !strcmp(debris_level,"medium")?24:BH_TIDAL_DEBRIS_MAX;
  if(g_b.sc.scene==BH_SC_TDE){
   g_b.sc.tidal_ratio=tidal_radius_ratio(s->mass,1.,1.);
   g_b.sc.tidal_strength=s->tidal_strength;
   g_b.sc.tidal_regime=tidal_regime(s->profile,g_b.sc.tidal_ratio);
  }
  g_b.sc.body_scale=s->mass>0.&&!strcmp(ncz_opts_get(&g_o,"scale-bodies"),"auto")?bhi_body_scale(s->mass):0.;
 }
 /* A hole too heavy to tear a Sun-like star apart outside its capture orbit
  * (above about 4e7 solar masses) swallows the star whole, whatever the tidal option
  * says: the scene never shows a disruption that cannot happen. */
 if(g_b.sc.scene==BH_SC_TDE&&s->mass>0.&&g_b.sc.tidal_strength<=0.&&bh_tde_swallows(s->mass)){
  if(s->tidal_strength<=0.)s->tidal_strength=1.;
  g_b.sc.tidal_ratio=tidal_radius_ratio(s->mass,1.,1.);
  g_b.sc.tidal_strength=s->tidal_strength;
  g_b.sc.tidal_regime=BH_TIDAL_CAPTURE;
  g_b.sc.body_scale=!strcmp(ncz_opts_get(&g_o,"scale-bodies"),"auto")?bhi_body_scale(s->mass):0.;
  fprintf(stderr,"[diag] blackhole tidal: %.3g Msun is above the disruption limit, the star is swallowed whole\n",s->mass);
 }
 const char *kerr=ncz_opts_get(&g_o,"kerr");
 const char *gpu=ncz_gpu_class_current();
 /* Kerr showcase: a spinning hole is not round (its shadow is flattened on the side the hole drags light toward),
  * and only the ray-traced path shows that. On a mid or strong GPU, a seeded share of the launches of a fast-spinning
  * single hole that the user did not steer is shown that way: no infalling bodies (the path draws a thin disk only)
  * and a stable orbit camera at a tilted view. g_b outlives the launch, so the camera fields are restored first. */
 static struct{int on,flyby;float disk_incl;}kundo;
 if(kundo.on){g_b.flyby=kundo.flyby;g_b.disk_incl=kundo.disk_incl;kundo.on=0;}
 int showcase=0;
 if(!strcmp(kerr,"auto")&&!bh_tour_wanted()&&gpu&&(!strcmp(gpu,"mid")||!strcmp(gpu,"strong"))&&g_b.spin>=.5f&&
    g_b.sc.scene==BH_SC_SINGLE&&g_b.flow<.5f&&!ncz_opts_is_set(&g_o,"flyby")&&!ncz_opts_is_set(&g_o,"infall")&&
    !ncz_opts_is_set(&g_o,"disk-inclination")&&!ncz_opts_is_set(&g_o,"flightcam")&&
    /* the same scene conditions the Kerr path itself requires (kerr.enabled below), so a showcase is never
     * applied to a scene that would then not render ray-traced */
    g_b.flight_plan<0&&g_b.flight_shot<0&&g_b.disk_tilt<=0.f&&g_b.comp<=0.f&&g_b.corona<=0.f&&
    !ncz_opts_get_bool(&g_o,"synchrotron")&&bhs_u(z,0,975)<.4f){
  showcase=1;
  kundo.on=1;kundo.flyby=g_b.flyby;kundo.disk_incl=g_b.disk_incl;
  g_b.flyby=1;g_b.disk_incl=62.f+22.f*bhs_u(z,0,976);
  s->profile=BHI_OFF;
  fprintf(stderr,"[diag] blackhole Kerr showcase: spin=%.3f disk-inclination=%.1f\n",g_b.spin,g_b.disk_incl);
 }
 int stable_orbit=(g_b.flyby==1||g_b.flyby==2)&&g_b.duration<=0. &&
    (g_b.disk_incl>=0.f||(g_b.incl>=0.f&&g_b.spin_incl<0.f));
 int populated=s->profile!=BHI_OFF&&strcmp(ncz_opts_get(&g_o,"infall"),"off");
 int requested=!strcmp(kerr,"on") ||
    (!strcmp(kerr,"auto")&&!populated&&gpu&&
     (!strcmp(gpu,"mid")||!strcmp(gpu,"strong")));
 /* A capture keeps its fixed rules, so the picture never depends on the host.
  * A live run takes any camera and decides frame by frame (bh_kerr_auto.h). */
 int live_auto=!strcmp(kerr,"auto")&&!ncz_opts_get(&g_o,"capture")[0];
 if(!strcmp(kerr,"auto")&&!live_auto&&(bh_tour_wanted()||!stable_orbit))requested=0;
 int bodies=(ncz_opts_is_set(&g_o,"infall")&&strcmp(ncz_opts_get(&g_o,"infall"),"off")&&
             s->profile!=BHI_OFF) ||
            (ncz_opts_is_set(&g_o,"environment")&&s->profile!=BHI_OFF&&
             strcmp(ncz_opts_get(&g_o,"infall"),"off"));
 int requested_flight=bh_flight_active() &&
    (ncz_opts_is_set(&g_o,"flightcam")||g_b.flight_plan>=0||g_b.flight_shot>=0);
 s->kerr.enabled=requested&&g_b.spin>0.f&&g_b.sc.scene==BH_SC_SINGLE&&
    !requested_flight&&g_b.disk_tilt<=0.f&&!bodies&&
    g_b.comp<=0.f&&g_b.corona<=0.f&&g_b.flow<.5f&&
    !ncz_opts_get_bool(&g_o,"synchrotron");
 /* Automatic takes nothing from the scene: not where a nucleus is drawn. */
 if(live_auto&&(g_b.effects&BH_LAYER_AMBIENT_VOLUMES)&&s->profile==BHI_SUPERMASSIVE&&
    strcmp(ncz_opts_get(&g_o,"infall"),"off"))s->kerr.enabled=0;
 s->kerr.autom=s->kerr.enabled&&live_auto;
 /* The automatic camera can use the thin-disk path. A live automatic run with
  * the tour off keeps that too: a stable orbit is then a still view. */
 s->kerr.locked=-1.;
 if(s->kerr.autom&&stable_orbit&&!bh_tour_wanted()){
  /* the same angle a forced table uses (bh_program_bind's u_kerr_inclination) */
  float fixed=g_b.disk_incl>=0.f?g_b.disk_incl:90.f-g_b.incl;
  s->kerr.locked=fixed*(M_PI/180.);
 }
 if(s->kerr.enabled&&(!s->kerr.autom||s->kerr.locked>=0.))g_b.flightcam=0;
 memset(&s->kerr.gate,0,sizeof s->kerr.gate);
 g_kerr_state[0]=0;
 s->kerr.spin=g_b.spin;
 s->kerr.step_scale=BHK_STEP_SCALE;
 s->kerr.capture=ncz_opts_get(&g_o,"capture")[0]!=0;
 atomic_init(&s->kerr.done,0);
 atomic_init(&s->kerr.cancel,0);
 if(!strcmp(kerr,"on")&&g_b.spin>0.f&&!s->kerr.enabled)
  fprintf(stderr,"[diag] blackhole Kerr unavailable for this scene\n");

 s->nucleus=(g_b.effects&BH_LAYER_AMBIENT_VOLUMES) && !s->kerr.enabled && s->profile==BHI_SUPERMASSIVE &&
     (g_b.sc.scene==BH_SC_SINGLE || g_b.sc.scene==BH_SC_QUASAR || g_b.sc.scene==BH_SC_GALAXY) &&
     strcmp(ncz_opts_get(&g_o,"infall"),"off");
 s->voxel_lensed=g_b.sc.scene==BH_SC_TDE&&!strcmp(ncz_opts_get(&g_o,"render"),"voxel-lensed");
 bh_tour_start(s);
 /* The cells keep the clock and, for the zoom, the closing view of the ray
  * marcher. Both are resolved again below if the cells cannot start. */
 if(bh_wants_voxel()){
  if(g_b.sc.scene==BH_SC_GALAXY)bh_nucleus_view(s);
  g_b.speed=ncz_opts_get_float(&g_o,"speed");
  if(s->mass>0.){
   g_b.speed*=bh_mass_speed(s->mass);
   g_b.sc.gal_near=bh_mass_distance(s->mass);
  }
 }
 /* The cells start before the ray path draws its geometry: draw it now from
  * a copy of the stream, so the camera, disk clock and figures match. */
 if(bh_wants_voxel()){
  /* The stylized palette is part of that draw: skip the six geometry values
   * ahead of it, in the order the ray path takes them. */
  uint32_t style=z;
  rnd(&style,.82,1.15); rnd(&style,.45,1); rnd(&style,.72,1.3);
  bh_draw_rotation(&style,g_b.spin_sign);
  rnd(&style,.18,.48); rnd(&style,.055,.125);
  bh_draw_style(s,&style);
  bh_redraw_geometry(s,z);
 }
 if(bh_voxel_begin(s,m->xgwa.width,m->xgwa.height)){bh_queue_ray(s,vs);return;}
 if(g_b.sc.scene==BH_SC_GALAXY)bh_galaxy_prepare(s);
 char*x=load(s,0);
 if(!x){bh_without_ray(s,m);return;}
 if(g_b.sc.scene==BH_SC_GALAXY){
  char *variant=bh_zoom_launch_shader(x);
  if(variant){
   s->program=bh_build_program(vs,variant);
   /* Keep the source of whichever program was asked for. */
   if(s->program||g_ray_building){free(x);x=variant;}
   else free(variant);
  }
  if(getenv("NCZ_BH_FRAME_TIMING"))
   fprintf(stderr,"[diag] zoom launch_spec=%d baked_noise=%d radio=%d folds=%d\n",
           s->program!=0,s->noise_ready&&strcmp(ncz_opts_get(&g_o,"baked-noise"),"off"),
           bh_radio_flow(),g_b.folded_disk&&g_b.flow<.5f);
 }
 if(!s->program&&!bh_build_is_late()&&!g_ray_building)s->program=bh_build_program(vs,x);
 if(!s->program&&g_ray_building){
  const size_t n=strlen(x)+1;
  free(s->wait_src);s->wait_src=malloc(n);
  if(s->wait_src)memcpy(s->wait_src,x,n);
 }
 if(!s->voxel_lensed&&bh_spec_on()){
  s->spec_src=x;
 }else free(x);
 if(!s->program){
  bh_without_ray(s,m);
  /* A waiting view still needs everything else the ray marcher draws with. */
  if(!s->preparing)return;
 }

 const float q[]={-1,-1,1,-1,-1,1,-1,1,1,-1,1,1};
 glGenBuffers(1,&s->vbo);
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);
 glBufferData(GL_ARRAY_BUFFER,sizeof q,q,GL_STATIC_DRAW);
 glBindBuffer(GL_ARRAY_BUFFER,0);
 if(s->program)bh_program_attach(s);

 /* Always: the palette may change under the running scene. */
 {
  GLint previous_texture=0;
  glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous_texture);
  bh_thermal_bake(s->thermal);
  glGenTextures(1,&s->thermal_tx);
  glBindTexture(GL_TEXTURE_2D,s->thermal_tx);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGB16F,BH_THERMAL_SIZE,1,0,GL_RGB,GL_FLOAT,s->thermal);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D,(GLuint)previous_texture);
  GLenum error=glGetError();
  if(!s->thermal_tx||error!=GL_NO_ERROR){
   fprintf(stderr,"blackhole: thermal palette upload failed (GL 0x%x)\n",error);
   ncz_harness_die(1);
   return;
  }
 }
 /* Shared forward/inverse trajectories, independent of palette and camera. */
 int scene_trajectories=g_b.sc.scene==BH_SC_SINGLE||g_b.sc.scene==BH_SC_MERGER||g_b.sc.scene==BH_SC_GALAXY||s->nucleus;
 if(scene_trajectories||g_b.sc.tidal_ratio>1.){
  BhtTable tab;
  if(!bh_trajectory_build(&tab)){fprintf(stderr,"blackhole: trajectory construction failed\n");ncz_harness_die(1);return;}
  const char *names[]={"u_tr_forward","u_tr_inverse","u_tr_ends"};
  const float *data[]={tab.forward,tab.inverse,tab.ends};
  (void)names;
  glGenTextures(3,s->trajectory_tx);
  for(int i=0;i<3;i++){
   GLenum target=i==2?GL_TEXTURE_2D:GL_TEXTURE_2D_ARRAY;
   glBindTexture(target,s->trajectory_tx[i]);
   if(i==2)glTexImage2D(target,0,GL_RG32F,BHT_NB,2,0,GL_RG,GL_FLOAT,data[i]);
   else glTexImage3D(target,0,GL_R32F,BHT_NS,BHT_NB,2,0,GL_RED,GL_FLOAT,data[i]);
   /* Array layers fit the ES3 minimum 2048 texture-size limit. Manual
    * interpolation also works without float-linear texture support. */
   glTexParameteri(target,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
   glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
   glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
   glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  }
  if(scene_trajectories&&ncz_opts_get_bool(&g_o,"light-travel-time")&&!ncz_opts_get_bool(&g_o,"synchrotron")){
   for(int j=0;j<2*BHT_NB;j++)
    bh_delay_row(tab.forward+j*BHT_NS,tab.inverse+j*BHT_NS,bht_impact(j),tab.ends[2*j+1]);
   glGenTextures(1,&s->delay_tx);
   glBindTexture(GL_TEXTURE_2D_ARRAY,s->delay_tx);
   glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_R32F,BHT_NS,BHT_NB,2,0,GL_RED,GL_FLOAT,tab.forward);
   glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
  }
  bht_free(&tab);
  GLenum tableError=glGetError();
  if(tableError!=GL_NO_ERROR){
   fprintf(stderr,"blackhole: trajectory upload failed (GL 0x%x)\n",tableError);
   if(scene_trajectories){ncz_harness_die(1);return;}
   glDeleteTextures(3,s->trajectory_tx);
   memset(s->trajectory_tx,0,sizeof s->trajectory_tx);
   while(glGetError()!=GL_NO_ERROR){}
  }
 }
 {const char*q=ncz_opts_get(&g_o,"quality");if(strcmp(q,"auto"))setenv("NCZ_GPU_TIER",q,1);}
 /* Baked noise texture (src/bh_noise_bake.h). The shader used to evaluate
  * the value-noise fbm per pixel from hash21; this bakes the same four
  * octaves once on the CPU into a tileable RGBA8 texture the shader samples
  * instead. The bake is deterministic from a fixed seed, so every launch of
  * a build sees the same field and the look is stable. */
 if(g_b.sc.scene!=BH_SC_GALAXY)bh_noise_upload(s);
 /* The obscured preset observes through the near dust wall. */
 if(s->nucleus&&g_b.sc.scene==BH_SC_QUASAR&&!strcmp(preset,"quasar-edge-on")){
  if(ncz_opts_source(&g_o,"distance-min")<=NCZ_SRC_PRESET)g_b.dmin=4.f*g_b.disk_out;
  if(ncz_opts_source(&g_o,"distance-max")<=NCZ_SRC_PRESET)g_b.dmax=4.4f*g_b.disk_out;
 }
 /* The EHT telescope blur (`eht-look` toggle + `eht-beam` advanced override).
  * Effective beam FWHM: an explicit `eht-beam` > 0 (command line, preset, env
  * or saved config; captures keep passing --eht-beam=20) wins, else the 20 uas
  * telescope beam when `eht-look` is on, else 0 (sharp image). The toggle is
  * off by default. A scene without a physical mass and source distance keeps
  * the sharp image and says so on stderr; it never crashes. */
 s->beam_fwhm=bh_beam_effective(ncz_opts_get_float(&g_o,"eht-beam"),ncz_opts_get_bool(&g_o,"eht-look"));
 if(s->beam_fwhm>0.){
  double mpc=ncz_opts_get_float(&g_o,"eht-distance");
  if(s->mass>0.&&mpc>0.&&g_b.sc.scene==BH_SC_SINGLE)s->beam_uas=bh_beam_shadow_uas(s->mass,mpc);
  else fprintf(stderr,"blackhole: EHT beam requires a single hole with physical mass and source distance\n");
 }
 if(g_b.sc.scene==BH_SC_GALAXY){
  const char *object=ncz_opts_get(&g_o,"galaxy-object");
  if(!strcmp(object,"m87")||!strcmp(object,"sgra")){
   if(!ncz_opts_is_set(&g_o,"palette"))g_b.pal_seq[0]=6;
   if(!ncz_opts_is_set(&g_o,"jet-length"))g_b.jet_len=!strcmp(object,"m87")?80.f:1.f;
  }
  bh_nucleus_view(s);
 }
 /* The quasar is the jet-forward scene: keep the lobes long enough to read as a jet, whatever the roll drew. */
 if(bh_feeding_on()&&g_b.jet_len<30.f)g_b.jet_len=30.f;
 /* Recompute the animation rate from the option on every launch. */
 g_b.speed=ncz_opts_get_float(&g_o,"speed");
 s->lens_gain=(float)ncz_opts_get_float(&g_o,"lens-boost");
 if(!strcmp(mass,"auto")&&!ncz_opts_is_set(&g_o,"lens-boost")&&
    !(g_nucleus.ready&&ncz_opts_is_set(&g_nucleus.o,"mass")))s->lens_gain=1.25f;
 if(s->mass>0.){
  /* Distances an earlier pass derived from a mass are derived again. */
  if(g_b.dist_mass&1)g_b.dmin=0.;
  if(g_b.dist_mass&2)g_b.dmax=0.;
  g_b.dist_mass=0;
  g_b.open_dmin=g_b.dmin;g_b.open_dmax=g_b.dmax;
  /* The mass law frames one hole of radius r_s. Several holes, or a star
   * passing one, span many r_s, so those scenes keep the distances of
   * blackhole_scenes.h that hold the whole subject (0 = the scene's own range). */
  /* A quasar is a disk and two jets around the hole: it keeps its own range too. */
  int group=bh_scene_group(g_b.sc.scene)||g_b.sc.scene==BH_SC_QUASAR;
  if(g_b.dmin<=0&&!group){
   double dfar=g_b.sc.scene==BH_SC_SINGLE?BH_SINGLE_DISTANCE_MAX:1e9;
   g_b.dmin=fmin(dfar,bh_mass_distance(s->mass));g_b.dist_mass|=1;
   g_b.open_dmin=s->open_mass>0.?fmin(dfar,bh_mass_distance(s->open_mass)):g_b.dmin;
  }
  if(g_b.dmax<=0&&!group){g_b.dmax=2.*g_b.dmin;g_b.dist_mass|=2;g_b.open_dmax=2.*g_b.open_dmin;}
  g_b.speed*=bh_mass_speed(s->mass);
  g_b.sc.gal_near=bh_mass_distance(s->mass);
  fprintf(stderr,"[diag] mass=%.9g Msun rs_km=%.9g tg_s=%.9g schwarzschild_isco_s=%.9g light_crossing_s=%.9g distance_rs=%.6g lens_boost=%.3f\n",s->mass,bh_mass_rs(s->mass),bh_mass_tg(s->mass),2.*M_PI*sqrt(216.)*bh_mass_tg(s->mass),2.*bh_mass_tg(s->mass),g_b.dmin>0?g_b.dmin:BH_SC_DMIN[g_b.sc.scene],s->lens_gain);
 }

 if(g_b.nebula<0)g_b.nebula=2.f*powf(bhs_u(z,0,991),2.f);
 g_b.sc.seed=z; /* Auto-seeded scenes must use the actual launch seed too. */
 fprintf(stderr,"[diag] blackhole launch seed=%u (reproduce with NCZ_BLACKHOLE_SEED=%u or --seed=%u)\n",z,z,z);
 s->v[0]=(float)z;
 s->v[1]=rnd(&z,.82,1.15);
 s->v[2]=rnd(&z,.45,1);
 s->v[3]=rnd(&z,.72,1.3);
 s->v[4]=bh_draw_rotation(&z,g_b.spin_sign);
 if(!ncz_opts_is_set(&g_o,"spin-direction")&&bh_object_prograde(g_b.object))
  s->v[4]=fabsf(s->v[4]);
 s->v[5]=rnd(&z,.18,.48);
 s->v[6]=rnd(&z,.055,.125);
 bh_draw_style(s,&z);
 // Contrast toe: 0.95..1.25 randomised; high values restore the deep blacks
 // and contrast that the Reinhard tonemap was flattening.
 s->v[21]=rnd(&z,.95,1.25);
 // Decorrelation scheme for nebula hue vs disk hue: 0=complement, 1=triad,
 // 2=split-complement. Drawn per-launch so the relationship is visible.
 s->v[22]=(float)(z%3);
 // ---------------------------------------------------------------------
 // Per-launch flight-path parameters (v[23..34]).
 // These replace the hardcoded curve coefficients that used to live in
 // disk_color's camera block. Each launch now draws a different shape, not
 // a rescaled copy. The mode still selects the *character* (diving arc,
 // slingshot, polar pass, enveloped arrival); the magnitudes / harmonics
 // are randomised within each so the specific path varies.
 // ---------------------------------------------------------------------
 // Base distance from the BH for the arc. The four modes used 9.8..18;
 // widen so even mode 3's "fast arrival" can be a slow one.
 s->v[23]=rnd(&z,9.2,18.5);
 // Radial swing amplitude (the coefficient in front of cos(phase) in dist).
 // 2.8..4.8 covers everything the four modes used and beyond; too low and
 // the camera is essentially stationary, too high and the path crosses
 // u_periapsis (clamped later at 5.4).
 s->v[24]=rnd(&z,2.8,4.8);
 // Secondary dist harmonic: amplitude and frequency multiplier on a sin(2*ph)
 // style wiggle. Modes 0/1 used this directly; mode 2 used a cos(.91*ph)
 // stretch and mode 3 uses envelopes (this term is only used for modes 0/1).
 s->v[25]=rnd(&z,0.5,1.4);
 s->v[26]=rnd(&z,1.6,2.4);
 // Orbital rate multiplier on the phase ramp. Modes used 1.0..1.35; widen
 // so some launches trace a leisurely arc and others a fast sweep.
 s->v[27]=rnd(&z,0.85,1.55);
 // Orbital secondary-harmonic amplitude (the .28/.34/.55 in front of the
 // trig term on orbit). Widen so some arcs wobble visibly, others are clean.
 s->v[28]=rnd(&z,0.18,0.55);
 // Orbital secondary-harmonic frequency multiplier on phase.
 s->v[29]=rnd(&z,1.6,2.4);
 // How many orbits the arc covers before phase wraps. 1 = single pass,
 // 2 = double, 3 = triple. Combined with the slow orbit_rate this
 // determines how long the user sees a coherent shot.
 s->v[30]=rnd(&z,1.0,3.0);
 // Prograde (+1) or retrograde (-1) relative to the disk's spin. Flips
 // orbit direction and (for mode 3) roll direction. Equal probability;
 // the rnd() call is always made so a fixed seed draws the same stream
 // regardless of the option. spin-direction pins the sign; auto (the
 // default) keeps exactly the draw of before, with the path sign then
 // following the disk's own draw, as it always has.
 s->v[31]=bh_draw_path_sign(&z,g_b.spin_sign);
 // Elevation swing amplitude and frequency. Modes used .48..78 and
 // .69..1.17; widen so the arc climbs/falls more or less.
 s->v[32]=rnd(&z,0.32,0.92);
 s->v[33]=rnd(&z,0.65,1.35);
 // Deterministic per-launch phase offset so two launches of the same mode
 // aren't sitting at the same point on the curve at t=0.
 s->v[34]=rnd(&z,0,6.2831853);
 // ---------------------------------------------------------------------
 // Disk axis tilt + slow precession (v[35..38] as the four vec4 components
 // u_disk_axis.xyz + wobble, u_disk_precess.xyz + rate; then v[37] used as
 // the scalar camera_family at draw time).
 //
 // u_disk_axis: v[35..38]
 //   v[35,36,37] = spin axis (uniform on the sphere, Marsaglia)
 //   v[38]       = wobble half-angle in [-1,1] (0=disk perp to axis,
 //                 |w|=1 tilts the disk up to ~pi/2 from the axis)
 // u_disk_precess: stored at v[35..38] then MOVED to the drawing step —
 // for clarity we lay both vec4s side-by-side using v[35..42]: v[35..38]
 // is disk_axis, v[39..42] is disk_precess. The v[] array is float[38],
 // so we need 8 floats. Recompute: v[35..38] = disk_axis, v[39..42] =
 // disk_precess, v[43] = camera_family. That requires extending v[] to
 // 44 floats; see State struct above. The layout used here is:
 //   v[35,36,37] spin axis x,y,z     v[38] wobble
 //   v[39,40,41] precession axis x,y,z v[42] precession rate rad/s
 //   v[43] camera_family (0 bound, 1 unbound)
 // ---------------------------------------------------------------------
 {
  // Spin axis: uniform on the sphere via Marsaglia (cos^2 + sin^2 = 1,
  // and z=1-2u1 gives a uniform z distribution).
  float u1=rnd(&z,0,1),u2=rnd(&z,0,1);
  float cz=1.f-2.f*u1;
  float sn=sqrtf(fmaxf(0.f,1.f-cz*cz));
  float th=6.2831853f*u2,ct=cosf(th),st=sinf(th);
  s->v[35]=ct*sn;
  s->v[36]=st*sn;
  s->v[37]=cz;
  // Small seeded tilt, with either sign for the camera geometry.
  { float sign=rnd(&z,0,1), magnitude=rnd(&z,0,1);
   s->v[38]=bh_auto_disk_tilt(sign,magnitude); }
  // Keep the seeded precession axis for explicit disk tilts.
  u1=rnd(&z,0,1); u2=rnd(&z,0,1);
  cz=1.f-2.f*u1;
  sn=sqrtf(fmaxf(0.f,1.f-cz*cz));
  th=6.2831853f*u2; ct=cosf(th); st=sinf(th);
  s->v[39]=ct*sn;
  s->v[40]=st*sn;
  s->v[41]=cz;
  // Rate in rad/s: slow enough that a 60s capture shows a visible but
  // unhurried motion (60s * 0.05 rad/s = 3 rad ~ 172 deg).
  s->v[42]=rnd(&z,0.02,0.08);
  // Camera trajectory family: 50/50 between the two real families.
  // Bound = zoom-whirl, unbound = hyperbolic flyby. Both families
  // must be reachable; this is the family selector.
  s->v[43]=(rnd(&z,0,1)<.5)?0.f:1.f;
 }
 // ---------------------------------------------------------------------
 // Real trajectory family parameters (v[44..46]).
 // zoom-whirl ratio q is the angular/rev-frequency ratio per radial
 // cycle. Rational -> closed rosette, irrational -> aperiodic. Drawn
 // in [1.4, 5.5]: sub-1.5 looks like a circle and is boring; above 5.5
 // the whirls blur. The interval is mostly irrational so most launches
 // trace a path that never repeats.
 //   v[44]: orbit_q (zoom-whirl ratio, drawn if family=0; otherwise 1)
 // orbit_e is eccentricity. Family=0 draws [0.15, 0.7] for the bound
 // zoom-whirl; family=1 draws (1.05, 3.0] for the hyperbolic flyby.
 // orbit_omega is the argument of periapse: drawn [0, 2pi].
 // ---------------------------------------------------------------------
 {
  int family=(int)s->v[43];
  if(family==0){
   // Zoom-whirl. q in [1.4, 5.5] mostly avoids rational coincidences;
   // the spread covers loose 3-leaf clovers through tight precessing
   // rosettes. Combined with eccentricity this draws a different
   // rosette essentially every launch.
   s->v[44]=rnd(&z,1.15,2.8);
   // Eccentricity: 0.15 keeps the orbit nearly circular (mild zoom);
   // 0.7 is strongly elongated (deep periapsis dips). Both visible.
   s->v[45]=rnd(&z,0.15,0.7);
  }else{
   // Hyperbolic flyby. q does not apply (only one traversal). We
   // still set it so the shader has a defined value; the shader
   // ignores it in the flyby branch.
   s->v[44]=1.f;
   // Eccentricity > 1 for a hyperbola. deflection = 2*asin(1/e):
   // e=1.05 -> deflection ~ 144 deg (extreme slingshot);
   // e=3.0 -> deflection ~ 39 deg (gentle drift-by). 1.05..3.0 spans
   // the full useful range from "violent whip-around" to
   // "barely-bent drift past".
   s->v[45]=rnd(&z,1.05,3.0);
  }
  // Argument of periapse: 0..2pi draws the periapse direction in the
  // orbital plane uniformly. Combined with the disk's own tilt this
  // gives the family a different sweep orientation every launch.
  s->v[46]=rnd(&z,0,6.2831853);
 }
 // ---------------------------------------------------------------------
 // Audit (revalidation-2026-09-26): every uniform's draw, range, and the
 // visible variety it produces. Reachable / distribution / change-of-mind.
 //   u_seed             uint32       full       random per launch
 //   u_radius           0.82..1.15   uniform     ~40% zoom-in variation,
 //                                                visible in disk angular size
 //   u_temperature      0.45..1.0    uniform     maps to disk "heat" and
 //                                                paletteT (Reinhard input
 //                                                warmth), clearly different
 //   u_density          0.72..1.3    uniform     disk surface brightness;
 //                                                doubles are obvious
 //   u_rotation         +/- 0.65..1.35  symmetric  spin direction and rate,
 //                                                visible Doppler band motion
 //   u_inclination      0.18..0.48   uniform     ~30° elevation range;
 //                                                disk silhouette changes
 //   u_orbit_rate       0.140..0.265 uniform     widened from 0.175..0.235
 //                                                so a path_o_count=1 launch
 //                                                can take ~24s or ~45s;
 //                                                combined with path_o_count
 //                                                1..3 the period spans
 //                                                ~7.9..44.9s
 //   u_jet              0.15..0.95   uniform     FIXED: was 58% chance of 0
 //                                                (maintainer observed 0.000);
 //                                                now always-on with varied
 //                                                intensity. The shader
 //                                                branches on u_jet>0 so
 //                                                every launch sees a jet
 //   u_star_density     0.55..1.25   uniform     star coverage; 2.3x spread
 //   u_camera_mode      0..3         uniform     (z>>8)%4: all four modes
 //                                                equally likely (~25% each)
 //   u_palette          0..5         uniform     (z>>16)%6: five named + one
 //                                                psychedelic, ~16.7% each
 //   u_approach         +/- 0.82..1.22  symmetric  direction and approach
 //                                                intensity; both signs
 //                                                equiprobable
 //   u_periapsis        5.4..6.35    uniform     close approach distance;
 //                                                dist is clamped >=5.4
 //                                                so the camera never crosses
 //                                                the event horizon
 //   u_nebula.x         0..1         uniform     nebula base hue
 //   u_nebula.y         2.8..6.5     uniform     nebula spatial scale; 2.3x
 //                                                spread visibly varies cloud
 //                                                size
 //   u_nebula.z         0.28..0.95   uniform     nebula coverage; previous
 //                                                range 0..1 wasted the
 //                                                0..0.28 segment, fixed
 //                                                earlier
 //   u_nebula.w         0..2pi       uniform     nebula yaw
 //   u_nebula_axis.x    -1.4..1.4    symmetric   nebula tilt; can flip sign
 //   u_nebula_axis.y    0..128       uniform     nebula noise offset
 //   u_palette_phase    0..1         uniform     hue rotation start
 //   u_palette_rate     0.0084..0.0196  uniform  ~53..123s cycle period
 //                                                (2pi / rate)
 //   u_palette_contrast 0.95..1.25   uniform     toe contrast; shader clamps
 //                                                to 0.85..1.35 so the
 //                                                0.95 floor is just above
 //                                                the clamp floor. Intentionally
 //                                                narrow because too-wide
 //                                                contrast makes the disk
 //                                                wash to black or blow to
 //                                                white.
 //   u_nebula_scheme    0..2         uniform     z%3: complement / triad /
 //                                                split-complement, equal
 //   u_path_d_base      9.2..18.5    uniform     widened so even mode 3 can
 //                                                be a slow arrival
 //   u_path_d_swing     2.8..4.8     uniform     visible radial swing
 //   u_path_d_harm_amp  0.5..1.4     uniform     secondary dist harmonic
 //   u_path_d_harm_freq 1.6..2.4     uniform     secondary dist harmonic
 //   u_path_o_rate      0.85..1.55   uniform     orbital rate multiplier
 //   u_path_o_harm_amp  0.18..0.55   uniform     orbital harmonic amplitude
 //   u_path_o_harm_freq 1.6..2.4     uniform     orbital harmonic frequency
 //   u_path_o_count     1..3         uniform     orbits before phase wraps
 //   u_path_sign        -1 or +1     binomial   prograde/retrograde,
 //                                                equiprobable; the
 //                                                spin-direction option
 //                                                pins the sign (auto =
 //                                                the draw as-is)
 //   u_path_e_swing     0.32..0.92   uniform     elevation swing amplitude
 //   u_path_e_freq      0.65..1.35   uniform     elevation swing frequency
 //   u_path_phase_jitter 0..2pi      uniform     per-launch phase offset
 // Deliberately left narrow:
 //   u_palette_contrast 0.95..1.25 - the shader clamps to 0.85..1.35; below
 //       0.95 the S-curve collapses and the disk washes to grey, above 1.25
 //       the dark stops blow out. This band is the safe range.
 //   u_periapsis 5.4..6.35 - close enough to the event horizon (2.598) for a
 //       dramatic lensing pass, but high enough that the floor clamp at 5.4
 //       never bites.
 // ---------------------------------------------------------------------
 /* ---- option overrides of the per-launch draws (defaults change nothing) */
 s->v[3]*=(float)ncz_opts_get_float(&g_o,"disk-brightness");
 s->v[7]*=(float)ncz_opts_get_float(&g_o,"jet")*g_bh_obj_jet*g_bh_mass_jet;
 s->v[8]*=(float)ncz_opts_get_float(&g_o,"star-density")*((!strcmp(ncz_gpu_class_current(),"weak")&&!ncz_opts_is_set(&g_o,"star-density"))?0.5f:1.f);
 s->v[2]*=(float)ncz_opts_get_float(&g_o,"temperature")*(ncz_opts_is_set(&g_o,"temperature")?1.f:g_bh_mass_temp);
 s->v[4]*=bh_rotation_scale();
 s->v[42]*=(float)ncz_opts_get_float(&g_o,"precession");
 if(g_b.incl>=0)s->v[5]=g_b.incl*0.01745329f;
 if(g_b.flyby==0&&g_b.dmin>0)s->v[12]=fmaxf((float)g_b.dmin,5.4f);
 bh_look_draws(s);
 s->v[1]*=BH_SC_ZOOM[g_b.sc.scene];
 if(bh_scene_birth(g_b.sc.scene))s->v[1]=(float)BHB_VIEW_LENS*BH_SC_ZOOM[g_b.sc.scene]; /* one framing for every seed */
 {double lens=ncz_opts_get_float(&g_o,"lens");
  if(lens>0)s->v[1]=(float)lens;
  else if(g_b.enh&&g_b.sc.scene==BH_SC_SINGLE&&g_b.flyby==BH_FLY_DIRECTOR)s->v[1]=BH_ENH_LENS;}
 /* Resolve the viewing geometry. Automatic (negative) means the original
  * per-launch behaviour, and for the disk inclination and position angle that
  * means "read them off the camera": the camera azimuth is the disk's line of
  * nodes, so the auto inclination is its elevation out of the disk plane and
  * the auto position angle is that azimuth. The host fills both from the
  * camera it drew, so an unset launch is identical to the previous look.
  * An explicit spin axis drops the per-launch one; the tilt then comes from
  * disk-tilt (auto keeps the drawn frame-dragging precession amplitude). */
 s->di=g_b.disk_incl;s->dpang=g_b.disk_pa;s->dtilt=g_b.disk_tilt;
 s->si=g_b.spin_incl;s->spang=g_b.spin_pa;
 s->axis_override=g_b.spin_incl>=0.f||g_b.spin_pa>=0.f||g_b.disk_tilt>=0.f?1:0;
 /* The quasar's jets lie along the disk axis; a randomly drawn axis often points at the camera and hides them.
  * Keep the axis on the orbit pole (as a fixed flyby does) so the camera sits above the disk plane and both lobes show. */
 bh_flyby_axis(s->v,(g_b.sc.scene==BH_SC_QUASAR&&g_b.flyby==0)?1:g_b.flyby,s->axis_override);
 fprintf(stderr,"[diag] blackhole nebula_hue=%.9g nebula_scale=%.9g nebula_coverage=%.9g nebula_yaw=%.9g nebula_tilt=%.9g nebula_offset=%.9g nebula_scheme=%d\n",
  s->v[13],s->v[14],s->v[15],s->v[16],s->v[17],s->v[18],(int)s->v[22]);
 s->started=now();
 /* Initialise the adaptive quality tier module. Reads NCZ_GPU_TIER
  * override, queries GL hints, and arms the rolling-median frame
  * timer. The static prior appears in the [diag] line below as
  * "tier=" so a capture can be attributed to a tier after the fact. */
 ncz_gpu_tier_init();
 bh_infall_setup(s);
 fprintf(stderr,"[diag] blackhole seed=%u radius=%.3f temp=%.3f density=%.3f rotation=%.3f inclination=%.3f flyby=%d camera_rate=%.4f palette=%d approach=%.3f periapsis=%.3f jet=%.3f stars=%.3f palette_phase=%.4f palette_rate=%.5f palette_contrast=%.3f path_d_base=%.3f path_d_swing=%.3f path_d_harm_amp=%.3f path_d_harm_freq=%.3f path_o_rate=%.3f path_o_harm_amp=%.3f path_o_harm_freq=%.3f path_o_count=%.2f path_sign=%.0f path_e_swing=%.3f path_e_freq=%.3f path_phase_jitter=%.4f disk_axis=(%.3f,%.3f,%.3f,wobble=%.3f) precess_rate=%.4f camera_family=%d orbit_q=%.4f orbit_e=%.4f orbit_omega=%.3f GL=%s\n",
  s->launch_seed,s->v[1],s->v[2],s->v[3],s->v[4],s->v[5],(int)s->v[9],s->v[6],(int)s->v[10],s->v[11],s->v[12],s->v[7],s->v[8],s->v[19],s->v[20],s->v[21],
  s->v[23],s->v[24],s->v[25],s->v[26],s->v[27],s->v[28],s->v[29],s->v[30],s->v[31],s->v[32],s->v[33],s->v[34],
  s->v[35],s->v[36],s->v[37],s->v[38],s->v[42],(int)s->v[43],s->v[44],s->v[45],s->v[46],glGetString(GL_VERSION));
  fprintf(stderr,"[diag] blackhole disk_inclination=%.2f disk_position_angle=%.2f disk_tilt=%.2f spin_axis_inclination=%.2f spin_axis_position_angle=%.2f (negative = auto)\n",
   s->di,s->dpang,s->dtilt,s->si,s->spang);
  /* Tier attribution: every [diag] line includes the chosen tier and a
   * short reason. The runtime may later downgrade if frame-time is over
   * budget; the next [diag] line will reflect it. */
  const ncz_gpu_tier_t *_tier=ncz_gpu_tier_current();
  /* Start at the tier's static prior but let the adaptive controller climb
   * to the full step budget when frames have headroom (it used to be capped
   * at the prior: Mali-G720 sat at level 0.33, 139 steps, for a whole run). */
  s->level=_tier->scalar;s->levelmax=1.f;
  fprintf(stderr,"[diag] blackhole tier=%s scalar=%.2f reason=\"%s\"\n",
   _tier->name,_tier->scalar,_tier->reason);
  fprintf(stderr,"[diag] blackhole scene=%s quality=%s cycle=%.0fs flyby=%d\n",ncz_opts_get(&g_o,"scene"),
   g_b.sc.light?"light":"rich",g_b.sc.cycle,g_b.flyby);
}

/* ---- frame pacing and adaptive quality ---------------------------------
 * The GPU tier module's frame-time hook was never wired to this hack, so the
 * quality was the static prior for the whole run: on a heavy panel that misses
 * vsync every few frames and looks like stutter. This controller measures the
 * frame period, estimates the display refresh from the first frames, counts
 * frames that miss it and moves one "level" knob (0..1 = ray steps 80..260)
 * with hysteresis. Resolution is handled by the shared harness (render-scale).
 * It steps down when more than 10% of the last 60 frames missed, steps up
 * slowly after 10 s without a miss, and never returns to a level that failed
 * until 90 s have passed, so it converges instead of oscillating.
 *
 * The miss / near decision uses the ACTIVE feed cadence (the budget the
 * renderer publishes through ncz_time_offset_frame before each draw), not
 * just the panel period. Without that, an intentional 30 fps cap (33.33 ms
 * inter-frame) or a warm-15 fallback (66.67 ms) is misclassified as missed
 * display frames on a 60 Hz panel and the controller drops ray steps all
 * the way to the floor. Standalone / on-screen runs (ncz_time_offset not
 * armed) keep the original panel-only behaviour. A change in the active
 * budget rebases the miss / near window and the budget-specific failure
 * history without forcing quality back up. */
/* The feeding quasar is paced at an even 30 frames a second, with 24 as the
 * least: its cost buys resolution instead of a rate nobody sees in so slow a
 * scene. Every motion follows the clock, not the frame count. */
static int bh_quasar_pace(void){return g_b.sc.scene==BH_SC_QUASAR&&bh_feeding_on();} /* the zoom keeps 60 */
int ncz_hack_frame_rate(void){
#ifdef NCZ_SDL
 /* The harness holds the data screen's rate. A sleep inside the draw call counted
  * as frame work: the panel was shrunk and then rested on top of the wait. */
 if(bh_data_role())return g_harness_pace=g_dp.fps;
#endif
 return g_harness_pace=bh_quasar_pace()&&!g_engine.voxel?30:0; /* the cells pace themselves */
}
static double bh_pace_target(void){return bh_quasar_pace()?46.:BH_PACE_TARGET_MS;}
static int cmpf(const void*a,const void*b){float x=*(const float*)a,y=*(const float*)b;return x<y?-1:x>y;}
static void bh_level_split(float level,float*q,float*scale){*q=level;*scale=1.f;}
/* Reset the adaptive controller's budget-specific failure history without
 * touching the current ray-step level. Called when the active feed budget
 * changes (warm <-> 30 <-> 60) so the previous mode's misses do not poison
 * the new mode's first window. The shared seam lives in bh_pacer_state.h so
 * the unit test can exercise the same code path. */
static void bh_pace(State*s,double tn){
 static int perf=-1;
 if(perf<0){const char*e=getenv("NCZ_BLACKHOLE_PERF_LOG");perf=e?(atoi(e)>=2?2:1):0;}
 /* The active feed budget the renderer publishes through ncz_time_offset_frame
  * BEFORE drawing. 0 when the renderer is not in off-screen frame-source mode
  * (standalone / harness / capture): the controller falls back to the panel
  * period only. */
 long long eff_budget_ns=ncz_time_offset_budget_ns();
 /* On a budget change (warm-15 <-> capped-30 <-> 60) rebase the miss/near
  * window and the budget-specific failure history without forcing quality. */
 int budget_changed=ncz_time_offset_budget_changed();
 if(budget_changed){
  fprintf(stderr,"[diag] blackhole pace budget change eff_ns=%lld panel_ms=%.2f\n",
   (long long)eff_budget_ns,s->refr);
  s->dtn=0;
 }
 if(s->prev_t>0){
  double dt=(tn-s->prev_t)*1000.;
  s->nfr++;
  if(s->nfr>3){
   /* An intentional 15 fps feed is not a renderer missing 20 fps. */
   int at_floor=(!g_b.adaptive||s->level<=0.f)&&(!ncz_harness_scale_at_floor||ncz_harness_scale_at_floor());
   if(bh_engine_paced_frame(&g_engine,tn,dt,at_floor,eff_budget_ns,budget_changed)){
    bh_engine_report(tn,g_bh_scene_name);
    s->prev_t=0.;
    return;
   }
   bh_budget_frame(dt);bh_scene_watch(dt);
  }
  if(s->nfr>30&&s->nfr<=150){s->wdt[s->nfr-31]=(float)dt;
   if(s->nfr==150){float t[120];memcpy(t,s->wdt,sizeof t);qsort(t,120,sizeof(float),cmpf);
    /* The pacing target is 60 fps on every panel. It used to follow a faster
     * panel's own period (10.5 ms on a 95 Hz display), which this scene misses
     * on nearly every frame, so the controller kept stepping quality down and
     * the view churned. The measured median is reported for diagnostics. */
    s->refr=bh_pace_target();
    fprintf(stderr,"[diag] blackhole pace panel median %.2f ms, target %.2f ms\n",(double)t[60],s->refr);}}
  bh_pacer_state_update(&s->pace,s->nfr,dt,s->refr,eff_budget_ns,budget_changed);
  if(!budget_changed){
   if(perf>=2&&dt>25.&&s->nhit<16)s->hit[s->nhit++]=s->nfr;
   s->dtring[s->dtn++%300]=(float)dt;
  }
  if(s->nfr>150&&(s->nfr%30)==0){
   double miss_rate=s->pace.mcnt/60.;
   double target_ms=s->refr;
   if(eff_budget_ns>0){double m=(double)eff_budget_ns/1.0e6;if(m>target_ms)target_ms=m;}
   if(g_b.adaptive&&!budget_changed){
    /* step down on real misses, or when a quarter of the frames run over the
     * active cadence (a panel that is not vsync-locked shows long frames
     * instead of missed ones) */
    if((miss_rate>0.10||s->pace.ncnt>15)&&tn-s->last_change>1.0&&s->level>0.f){
     s->pace.cur_fail_level=s->level;s->level=fmaxf(0.f,s->level-0.08f);s->last_change=tn;
     float q,sc;bh_level_split(s->level,&q,&sc);
     fprintf(stderr,"[diag] blackhole adapt down level=%.2f steps=%d scale=%.2f miss=%.0f%% panel_ms=%.1f target_ms=%.1f\n",
      s->level,80+(int)(180*q+.5f),sc,miss_rate*100,s->refr,target_ms);
    }else if(s->pace.mcnt==0&&s->pace.ncnt==0&&tn-s->last_change>10.&&s->level<s->levelmax){   /* climb only with headroom */
     float cand=fminf(s->levelmax,s->level+0.04f);
     if(s->pace.cur_fail_level<=0.||cand<=s->pace.cur_fail_level-0.06){
      s->level=cand;s->last_change=tn;
      float q,sc;bh_level_split(s->level,&q,&sc);
      fprintf(stderr,"[diag] blackhole adapt up level=%.2f steps=%d scale=%.2f\n",s->level,80+(int)(180*q+.5f),sc);
     }
    }
    if(s->pace.cur_fail_level>0.&&tn-s->last_change>90.){s->pace.cur_fail_level+=0.1;if(s->pace.cur_fail_level>=1.)s->pace.cur_fail_level=0.;s->last_change=tn;}
   }
  }
  if(perf>=2&&s->nfr%300==0&&s->dtn>0){
   double target_ms=s->refr;
   if(eff_budget_ns>0){double m=(double)eff_budget_ns/1.0e6;if(m>target_ms)target_ms=m;}
   float w[300];int n=s->dtn<300?s->dtn:300;memcpy(w,s->dtring,sizeof(float)*n);qsort(w,n,sizeof(float),cmpf);
   int m=0;for(int k=0;k<n;k++)if(w[k]>target_ms*1.3)m++;
   float q,sc;bh_level_split(s->level,&q,&sc);
   fprintf(stderr,"[diag] blackhole pace frames=%lu p50=%.2f p95=%.2f p99=%.2f max=%.2f ms miss=%d/%d panel_ms=%.2f target_ms=%.2f level=%.2f steps=%d scale=%.2f\n",
    s->nfr,w[n/2],w[(int)(n*0.95)],w[(int)(n*0.99)],(double)w[n-1],m,n,s->refr,target_ms,s->level,g_b.adaptive?80+(int)(180*q+.5f):-1,sc);
   if(s->nhit){fprintf(stderr,"[diag] blackhole hitches(>25ms) at frames:");for(int k=0;k<s->nhit;k++)fprintf(stderr," %lu",s->hit[k]);fprintf(stderr,"\n");s->nhit=0;}
  }
 }else{s->refr=33.3;}
 s->prev_t=tn;
}
/* One full-screen pass with every uniform set: the screensaver frame and each
 * capture-quality sample go through exactly this code. dither: 1 = output
 * dither on, 0 = off, -1 = write linear radiance (capture accumulation). */
/* Bake only on the first frame, after the launch seed and all options resolve.
 * Unit 5 is separate from the trajectory atlas (2..4) and disk noise (1).
 * Linear RGBA8 radiance uses a fixed 4x encoding, with linear alpha extinction.
 * No gamma transform is applied to the texture; filtering and mipmaps remain
 * in radiance space. 393216 texels, 1.5 MiB base / 2 MiB with mipmaps. */
static void bh_sky_upload(State *s){
 if(s->sky_attempted)return;
 s->sky_attempted=1;
 int extras=strcmp(ncz_opts_get(&g_o,"sky-extras"),"off")!=0;
 if(!extras && g_b.nebula==0.f && !getenv("NCZ_BH_SKY_HASH"))return;
 double started=now();
 GLint framebuffer,viewport[4],program;
 glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&framebuffer);
 glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
 const char *vs="#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(2.*p-1.,0,1);}";
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,bh_sky_fs),p=0,fb=0;
 if(!v||!f)goto done;
 p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
 GLint linked=0;glGetProgramiv(p,GL_LINK_STATUS,&linked);if(!linked)goto done;
 glUseProgram(p);
 glUniform1f(glGetUniformLocation(p,"seed"),s->v[0]);
 glUniform1f(glGetUniformLocation(p,"amount"),g_b.nebula);
 glUniform1f(glGetUniformLocation(p,"extras"),extras);
 const char *pal=ncz_opts_get(&g_o,"nebula-palette");
 glUniform1f(glGetUniformLocation(p,"palette"),!strcmp(pal,"cool")?1.f:!strcmp(pal,"warm")?2.f:!strcmp(pal,"mixed")?3.f:0.f);
 glGenTextures(1,&s->sky_tx);glActiveTexture(GL_TEXTURE5);glBindTexture(GL_TEXTURE_CUBE_MAP,s->sky_tx);
 glTexStorage2D(GL_TEXTURE_CUBE_MAP,9,GL_RGBA8,256,256);
 glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
 glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
 glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
 glGenFramebuffers(1,&fb);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fb);glViewport(0,0,256,256);
 GLboolean blend=glIsEnabled(GL_BLEND),scissor=glIsEnabled(GL_SCISSOR_TEST),depth=glIsEnabled(GL_DEPTH_TEST),dither=glIsEnabled(GL_DITHER);
 glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_DITHER);
 unsigned char *pixels=getenv("NCZ_BH_SKY_HASH")?malloc(256*256*4):NULL;
 uint64_t hash=UINT64_C(14695981039346656037);
 for(int face=0;face<6;face++){
  glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,s->sky_tx,0);
  if(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){glDeleteTextures(1,&s->sky_tx);s->sky_tx=0;break;}
  glUniform1i(glGetUniformLocation(p,"face"),face);glDrawArrays(GL_TRIANGLES,0,3);
  if(pixels){
   if(bh_read_draw_pixels(0,0,256,256,GL_UNSIGNED_BYTE,pixels))hash=bh_fnv64(hash,pixels,256*256*4);
   else{fprintf(stderr,"[diag] sky hash readback failed\n");free(pixels);pixels=NULL;}
  }
 }
 if(s->sky_tx)glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
 if(!pixels&&getenv("NCZ_BH_FRAME_TIMING")){glFinish();fprintf(stderr,"[diag] sky bake_ms=%.3f (includes compile)\n",(now()-started)*1000.);}
 if(pixels&&s->sky_tx){glFinish();fprintf(stderr,"[diag] sky hash=%016llx bake_ms=%.3f (includes compile and readback)\n",(unsigned long long)hash,(now()-started)*1000.);}
 free(pixels);
 if(blend)glEnable(GL_BLEND);if(scissor)glEnable(GL_SCISSOR_TEST);if(depth)glEnable(GL_DEPTH_TEST);if(dither)glEnable(GL_DITHER);
 done:
 if(v)glDeleteShader(v);if(f)glDeleteShader(f);if(p)glDeleteProgram(p);if(fb)glDeleteFramebuffers(1,&fb);
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glUseProgram(program);
}
static int bh_galaxy_choice(State *s,long cycle){
 const char *object=ncz_opts_get(&g_o,"galaxy-object"),*type=ncz_opts_get(&g_o,"galaxy-type");
 int pin=bhg_pin(type);
 const bh_object *named=bh_galaxy_nucleus(object);
 if(g_b.sc.gal_true&&(!g_b.sc.dive->row||g_b.sc.dive->row->stellar))pin=BHG_BARRED; /* the Milky Way */
 if(pin<0&&strcmp(object,"random"))pin=named?bhg_host(named).kind:s->host.kind;
 return bh_galaxy_type(s->launch_seed,cycle,pin);
}
/* 0 in the wide view, 1 once the nucleus has its own scene's look. Even steps
 * in the logarithm of the distance match the constant rate of the dive. */
static float bh_zoom_near(const State*s){
 if(!g_nucleus.ready||g_b.sc.scene!=BH_SC_GALAXY||g_b.sc.gal_hold<=0.)return 0.f;
 /* The true-size camera stops farther out (BHTS_HOLE_NEAR); the blend into
  * the nucleus settings is complete where it stops. */
 const double end=g_b.sc.gal_true?BHTS_HOLE_NEAR:1.3*g_b.sc.gal_hold;
 return (float)bhs_sstep(log(1400.),log(end),log(fmax(s->sf.zoom[0],1.)));
}
/* Test hook: the float uniforms the frame is drawn with, as the driver holds them. */
static void bh_dump_uniforms(void){
 GLint prog=0,n=0;
 glGetIntegerv(GL_CURRENT_PROGRAM,&prog);
 glGetProgramiv(prog,GL_ACTIVE_UNIFORMS,&n);
 for(GLint i=0;i<n;i++){
  char name[96];GLint size=0;GLenum type=0;float v[4]={0};
  glGetActiveUniform(prog,(GLuint)i,sizeof name,NULL,&size,&type,name);
  int c=type==GL_FLOAT?1:type==GL_FLOAT_VEC2?2:type==GL_FLOAT_VEC3?3:type==GL_FLOAT_VEC4?4:0;
  GLint loc=c?glGetUniformLocation(prog,name):-1;
  if(loc<0)continue;
  glGetUniformfv(prog,loc,v);
  fprintf(stderr,"[uniform] %s",name);
  for(int k=0;k<c;k++)fprintf(stderr," %.6g",v[k]);
  fputc('\n',stderr);
 }
}
static void bh_galaxy_upload(State *s,double t,float aspect,float lens){
 int zoom=g_b.sc.scene==BH_SC_GALAXY;
 if(!zoom&&!bh_galaxy_host())return;
 const char *object=ncz_opts_get(&g_o,"galaxy-object");
 glUniform1i(s->galaxy_tex,6);
 glUniform1i(s->galaxy_near_tex,7);
 glUniform1i(s->galaxy_stars_tex,12);
 if(!strcmp(object,"off")){
  s->galaxy_geometry.scale=0.f;
  glUniform4f(s->sc_gal,0,0,1,0);
  glUniform4f(s->sc_zoom,s->sf.zoom[0],s->sf.zoom[1],s->sf.zoom[2],0);
  return;
 }
 double period=g_b.sc.cycle>0?g_b.sc.cycle:80.;
 long cycle=zoom?(long)floor(t/period):0;
 int kind=bh_galaxy_choice(s,cycle);
 int nucleus=!strcmp(object,"sgra")?BHG_SGRA:!strcmp(object,"m87")?BHG_M87:bhg_nucleus(s->host.id);
 /* The enlarged nuclear stars do not belong in a true-size picture. */
 if(g_b.sc.gal_true)nucleus=0;
 glUniform1f(s->gal_eye,1.f);
 glUniform2f(s->gal_off,0.f,0.f);
 glUniform1f(s->galaxy_kind,(float)kind);
 glUniform1f(s->galaxy_nucleus,(float)nucleus);
 float bake_seed=(float)(bhs_hash(s->launch_seed,(uint32_t)cycle)%8191u);
 float winding=bhg_winding(bake_seed);
 if(zoom){
  /* Fit the opening field independently of the rolled focal length. Keep
   * the projected jet ends in frame. An explicit lens still zooms freely. */
  float pa=(s->host.pa>=0?s->host.pa:62.f)*.0174532925f;
  float extent=bhg_extent(kind,aspect,pa,s->host.counter>0);
  if(s->host.counter>0&&(nucleus==BHG_M87||nucleus==BHG_CEN_A||nucleus==BHG_TON618))
   extent=(nucleus==BHG_CEN_A?4770.f:5630.f)*fminf(1.f,aspect/1.6f);
  float rd=extent/(ncz_opts_get_float(&g_o,"lens")>0?1.f:fmaxf(.65f,lens));
  float angle=s->sf.gal[3];
  if(kind==BHG_BARRED||kind==BHG_RINGED||kind==BHG_WEAK)angle=2.08f+.52f*s->sf.gal2[0];
  if(kind==BHG_PAIR||kind==BHG_MAGELLANIC||kind==BHG_BURST)angle=2.94f;
  angle+=winding*(float)bhs_galaxy_turn(fmod(t,period));
  s->galaxy_geometry=(BhGalaxyGeometry){kind,bhg_arms(kind),rd,bhg_pitch(kind,bake_seed,1.f)};
  glUniform4f(s->sc_gal,winding,s->host.counter,rd,angle);
  float elevation=s->sf.gal2[0];
  if(s->host.counter>0){
   /* Jet viewing geometry in radians above the plane. Honor the
    * catalog sightline where it exists (e.g. M87, 3C 273). */
   elevation=s->host.counter<.03f?1.43f:s->host.counter>.65f?.29f:.63f;
   if(g_b.object&&g_b.object->view_elevation_deg>=0)
    elevation=fminf(1.48f,(float)g_b.object->view_elevation_deg*.0174532925f);
  }
  glUniform4f(s->sc_gal2,elevation,pa,rd*.35f,s->sf.gal2[3]);
  /* The drawn disk ends about 4.7 scale lengths out: that is the Milky Way's
   * 100,000 light-years. The cells engine has its own galaxy model, drawn to
   * 4.2 of its own scale lengths (bh_voxel_points.c), so its constant differs;
   * gal_focal is set by the caller just before this upload, and
   * bh_frame_uniforms has just refreshed s->sf for this same t. */
  if(g_b.sc.gal_true&&s->sf.zoom[0]>0.f){
   const BhtsTarget*d=g_b.sc.dive;
   glUniform1f(s->gal_eye,(float)(bhts_galaxy_distance(d,bhts_view_at(d,t,g_b.sc.cycle),g_b.sc.gal_focal,9.4*rd)/s->sf.zoom[0]));
   /* the galaxy's center, seen from the hole the camera looks at */
   glUniform2f(s->gal_off,(float)(d->center_u*9.4*rd/d->disk_m),(float)(d->center_v*bhts_tip(s)*9.4*rd/d->disk_m));
  }
 }
 else{
  glUniform4f(s->sc_gal,winding,0,2800,0);
  glUniform4f(s->sc_gal2,0,.75f,700,.5f);
 }
 float brightness=zoom?s->sf.zoom[3]:.35f;
 float nearv=zoom?s->sf.zoom[2]:0.f;
 if(s->galaxy_tx&&s->galaxy_cycle==cycle){
  glActiveTexture(GL_TEXTURE6);glBindTexture(GL_TEXTURE_2D,s->galaxy_tx);
  glActiveTexture(GL_TEXTURE7);glBindTexture(GL_TEXTURE_2D,s->galaxy_near_tx);
  glActiveTexture(GL_TEXTURE12);glBindTexture(GL_TEXTURE_2D,s->galaxy_stars_tx);
  glUniform4f(s->sc_zoom,s->sf.zoom[0],s->sf.zoom[1],nearv,brightness);
  return;
 }
 glUniform4f(s->sc_zoom,s->sf.zoom[0],s->sf.zoom[1],s->sf.zoom[2],0);
 GLint fb0,vp[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&fb0);glGetIntegerv(GL_VIEWPORT,vp);
 GLuint vs=comp(GL_VERTEX_SHADER,"#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(2.*p-1.,0,1);}"),fs=comp(GL_FRAGMENT_SHADER,bh_galaxy_fs);
 if(!vs||!fs){if(vs)glDeleteShader(vs);if(fs)glDeleteShader(fs);return;}
 GLuint prog=glCreateProgram();glAttachShader(prog,vs);glAttachShader(prog,fs);glLinkProgram(prog);glDeleteShader(vs);glDeleteShader(fs);
 GLint linked;glGetProgramiv(prog,GL_LINK_STATUS,&linked);if(!linked){glDeleteProgram(prog);return;}
 glUseProgram(prog);glUniform1f(glGetUniformLocation(prog,"seed"),bake_seed);glUniform1i(glGetUniformLocation(prog,"kind"),kind);glUniform1f(glGetUniformLocation(prog,"nucleus"),(float)nucleus);
 glUniform1f(glGetUniformLocation(prog,"zoomPlate"),zoom?1.f:0.f);
 if(!s->galaxy_tx){glGenTextures(1,&s->galaxy_tx);s->galaxy_cycle=-1;}
 if(!s->galaxy_near_tx)glGenTextures(1,&s->galaxy_near_tx);
 if(!s->galaxy_stars_tx)glGenTextures(1,&s->galaxy_stars_tx);
 GLuint fb;glGenFramebuffers(1,&fb);glBindFramebuffer(GL_FRAMEBUFFER,fb);
 GLboolean blend=glIsEnabled(GL_BLEND),scissor=glIsEnabled(GL_SCISSOR_TEST),depth=glIsEnabled(GL_DEPTH_TEST),dither=glIsEnabled(GL_DITHER);
 glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_DITHER);
 double bake_start=now();
 const GLuint textures[]={s->galaxy_tx,s->galaxy_near_tx,s->galaxy_stars_tx};
 const GLenum units[]={GL_TEXTURE6,GL_TEXTURE7,GL_TEXTURE12};
 int baked=1;
 for(int layer=0;layer<3;layer++){
  int stars=layer==2,size=stars?1024:2048;
  glViewport(0,0,size,size);
  glActiveTexture(units[layer]);glBindTexture(GL_TEXTURE_2D,textures[layer]);
  glTexImage2D(GL_TEXTURE_2D,0,stars?(zoom?GL_RG8:GL_R8):GL_RGBA8,size,size,0,
               stars?(zoom?GL_RG:GL_RED):GL_RGBA,GL_UNSIGNED_BYTE,NULL);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,stars?GL_REPEAT:GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,stars?GL_REPEAT:GL_CLAMP_TO_EDGE);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[layer],0);
  glUniform1f(glGetUniformLocation(prog,"refinement"),stars?-1.f:(float)layer);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){baked=0;break;}
  glDrawArrays(GL_TRIANGLES,0,3);
  glGenerateMipmap(GL_TEXTURE_2D);
 }
 s->galaxy_cycle=baked?cycle:-1;
 if(getenv("NCZ_BH_FRAME_TIMING")){glFinish();fprintf(stderr,"[diag] galaxy bake_ms=%.3f layers=3\n",(now()-bake_start)*1000.);}
 if(blend)glEnable(GL_BLEND);
 if(scissor)glEnable(GL_SCISSOR_TEST);
 if(depth)glEnable(GL_DEPTH_TEST);
 if(dither)glEnable(GL_DITHER);
 glBindFramebuffer(GL_FRAMEBUFFER,fb0);glViewport(vp[0],vp[1],vp[2],vp[3]);glDeleteFramebuffers(1,&fb);glDeleteProgram(prog);glUseProgram(s->program);
 if(baked){
  glUniform4f(s->sc_zoom,s->sf.zoom[0],s->sf.zoom[1],nearv,brightness);
  fprintf(stderr,"[diag] galaxy cycle=%ld type=%d seed=%u bake_texels=9437184\n",cycle,kind,s->launch_seed);
 }
}
static char g_pace_memory[64][48]; /* where each scene settled */
/* For the on-screen numbers: what the cells draw now. */
const char*ncz_bh_cells_limit(float*ceiling){
 *ceiling=0.f;
 return g_cells.ready?bv_pace_limit(&g_cells.p,ceiling):"";
}
void ncz_bh_cells_numbers(int w,int h,float*cells,float*scale,int*target,unsigned long*drawn){
 *drawn=g_cells_drawn;
 *cells=!g_cells.ready?0.f:g_cells.p.shown>0.f?g_cells.p.shown:bv_pace_cells(&g_cells.p);
 *scale=g_cells.ready?bv_pace_scale(&g_cells.p,w,h):0.f;
 *target=g_cells.ready?bv_pace_fps(&g_cells.p):0;
}
/* The settings for the cells, read once, and the limits that follow from them:
 * before the first programs, cells and buffers are made. */
static char g_pace_memory[64][48]; /* where each scene settled */
static void bh_cells_start(State*s){
 if(g_cells.ready)return;
 g_cells.ready=1;
 const char *q=ncz_opts_get(&g_o,"voxel-quality"),*cls=ncz_gpu_class_current();
 int quality=!strcmp(q,"low")?BVQ_LOW:!strcmp(q,"medium")?BVQ_MEDIUM:!strcmp(q,"high")?BVQ_HIGH:BVQ_AUTO;
 int fps=atoi(ncz_opts_get(&g_o,"voxel-fps"));
#if defined(__APPLE__) && TARGET_OS_TV
 if(!fps)fps=60; /* on a television a fall to 30 reads as judder: give up picture first */
#endif
 bv_pace_init(&g_cells.p,quality,fps,atoi(ncz_opts_get(&g_o,"voxel-resolution")),
              !strcmp(cls,"weak")?0:!strcmp(cls,"mid")?1:2);
#if defined(TARGET_OS_TV) && TARGET_OS_TV
 g_cells.p.steady=1;
#endif
 bv_pace_restore(&g_cells.p,getenv("NCZ_BH_VOXEL_PACE")); /* a new scene goes on where the last one was */
 bv_pace_restore(&g_cells.p,g_pace_memory[g_b.sc.scene&63]); /* or where this one last did */
 /* Streams, jets and ripples turn to dots when thinned: they keep more. */
 g_cells.p.least=g_b.sc.scene==BH_SC_BINARY||g_b.sc.scene==BH_SC_MERGER||g_b.sc.scene==BH_SC_TDE||
  g_b.sc.scene==BH_SC_JETS||g_b.sc.scene==BH_SC_WINDS||g_b.sc.scene==BH_SC_XRAY||g_b.sc.scene==BH_SC_GRB?.30f:0.f;
 if(g_cap.on)return;
 float cells,scale;long pixels;
 bv_pace_bounds(&g_cells.p,&cells,&scale,&pixels);
 bvp_limits(&s->voxel.points,cells,scale,pixels);
 fprintf(stderr,"[diag] blackhole voxel quality=%s tier=%d fps=%d cells=%.2f scale=%.2f\n",q,g_cells.p.tier,
         g_cells.p.target,bv_pace_cells(&g_cells.p),bv_pace_scale(&g_cells.p,g_bho.render_w>0?g_bho.render_w:1920,g_bho.render_h>0?g_bho.render_h:1080));
}
/* GPU timer queries, for the voxel pacing and for captures. Outside the PNG
 * code: a build without PNG paces its cells too. */
static struct {
 void (GL_APIENTRYP begin)(GLenum,GLuint);
 void (GL_APIENTRYP end)(GLenum);
 void (GL_APIENTRYP result)(GLuint,GLenum,GLuint64*);
 int checked;
} g_capture_timer;
static int bh_timer_ready(void){
 if(!g_capture_timer.checked){
  const char *ext=(const char*)glGetString(GL_EXTENSIONS);
  g_capture_timer.checked=1;
  if(ext&&strstr(ext,"GL_EXT_disjoint_timer_query")){
#ifdef NCZ_SDL
#define BH_TIMER_PROC SDL_GL_GetProcAddress
#else
#define BH_TIMER_PROC eglGetProcAddress
#endif
   g_capture_timer.begin=(void (GL_APIENTRYP)(GLenum,GLuint))BH_TIMER_PROC("glBeginQueryEXT");
   g_capture_timer.end=(void (GL_APIENTRYP)(GLenum))BH_TIMER_PROC("glEndQueryEXT");
   g_capture_timer.result=(void (GL_APIENTRYP)(GLuint,GLenum,GLuint64*))BH_TIMER_PROC("glGetQueryObjectui64vEXT");
#undef BH_TIMER_PROC
  }
 }
 return g_capture_timer.begin&&g_capture_timer.end&&g_capture_timer.result;
}
static void bh_timer_begin(GLuint query){g_capture_timer.begin(0x88BF,query);} /* GL_TIME_ELAPSED_EXT */
static void bh_timer_end(void){g_capture_timer.end(0x88BF);}
static double bh_timer_ms(GLuint query,int *voided){
 GLuint64 ns=0;
 GLint disjoint=0;
 g_capture_timer.result(query,GL_QUERY_RESULT,&ns);
 glGetIntegerv(0x8FBB,&disjoint); /* GL_GPU_DISJOINT_EXT */
 *voided=disjoint!=0;
 return (double)ns*1e-6;
}
/* GPU time of the cells, collected some frames later; nothing waits for it. */
static void bh_cells_time(int begin){
 enum { RING=sizeof g_cells.query/sizeof *g_cells.query };
 if(!begin){if(g_cells.open)bh_timer_end();g_cells.open=0;return;}
 g_cells.gpu_ms=-1.;
 if(!bh_timer_ready())return;
 if(!g_cells.query[0])glGenQueries(RING,g_cells.query);
 while(g_cells.read<g_cells.begun){
  GLuint done=0,query=g_cells.query[g_cells.read%RING];
  glGetQueryObjectuiv(query,GL_QUERY_RESULT_AVAILABLE,&done);
  if(!done)break;
  /* Some drivers void every result around a clock change or an idle moment,
   * which is most of them at a steady rate. Such a time counts when it is
   * close to the last one that was not. */
  int disjoint;double ms=bh_timer_ms(query,&disjoint);
  if(!disjoint&&ms>0.)g_cells.sure_ms=ms;
  else if(ms>2.*g_cells.sure_ms||ms<.5*g_cells.sure_ms)ms=-1.;
  if(ms>0.)g_cells.gpu_ms=ms;
  g_cells.read++;
 }
 if(g_cells.begun-g_cells.read<RING){
  bh_timer_begin(g_cells.query[g_cells.begun++%RING]);
  g_cells.open=1;
 }
}
/* The time the last frame was worked on, from a host that waits for the GPU
 * each frame, as a fallback when no GPU time arrived. Negative if absent. */
static double g_host_work_ms=-1.;
void ncz_bh_cells_work_ms(double ms){g_host_work_ms=ms;}
static void bh_cells_pace(State*s){
 BvPace *p=&g_cells.p;
 double t=now(),last=g_cells.last;
 g_cells.last=t;
 p->heat=g_heat.level>=BHT_CRITICAL?3:g_heat.level>=BHT_HOT?2:g_heat.level>=BHT_WARM?1:0;
 long long budget=ncz_time_offset_budget_ns(); /* a lock screen feed shows fewer frames than we ask for */
 p->limit=budget>0?(int)(1e9/(double)budget+.5):0;
 if(g_harness_pace&&(!p->limit||g_harness_pace<p->limit))p->limit=g_harness_pace;
 if((!p->limit||p->limit>30)&&bh_heat_save_power())p->limit=30;
 if(last<=0.)return;
 bv_pace_ease(p,(t-last)*1000.);
 if(bvp_filling(&s->voxel.points)){bv_pace_skip(p);return;}
 bv_pace_ease(p,(t-last)*1000.);
 int before=p->target;
 if(!bv_pace_frame(p,(t-last)*1000.,g_cells.gpu_ms>=0.?g_cells.gpu_ms:g_host_work_ms))return;
 char line[48];
 bv_pace_save(p,line,sizeof line);
 memcpy(g_pace_memory[g_b.sc.scene&63],line,sizeof line);
 setenv("NCZ_BH_VOXEL_PACE",line,1);
 memcpy(g_pace_memory[g_b.sc.scene&63],line,sizeof line);
 if(p->target!=before||getenv("NCZ_BH_FRAME_TIMING"))
  fprintf(stderr,"[voxel] blackhole fps=%d cells=%.2f level=%.2f frame_ms=%.1f gpu_ms=%.1f\n",
          p->target,bv_pace_cells(p),p->level,p->interval_ms,p->gpu_ms);
}
static void bh_cells_free(void){
 if(g_cells.query[0])glDeleteQueries(sizeof g_cells.query/sizeof *g_cells.query,g_cells.query);
 memset(&g_cells,0,sizeof g_cells);g_cells.gpu_ms=-1.;
}
/* The ray marcher's camera for the cells: the tour or the flight director, as
 * bh_frame_uniforms places it, so the two views and their figures agree.
 * Scenes only the cells draw, the galaxy and pairs keep their own cameras. */
static void bh_cells_eye(State*s,double t,int w,int h,BhVoxelLook*look){
 int sc=g_b.sc.scene;
 look->eye_mode=0;
 if(bh_cells_only(sc)||bhx_scene(sc)||bhb_voxel(sc)||sc==BH_SC_GALAXY||sc==BH_SC_WORMHOLE||(s->kerr.enabled&&!s->kerr.autom))return;
 if(bh_flight_active())bh_flight_ready(s); /* its closest approach is a figure the views share */
 if(s->tour_on){
  float p[3];double lens=bh_tour_eye(s,t,w,h,p);
  /* The ray shader's slow probe motion, and its limits on how large the
   * shadow may get. */
  float d=sqrtf(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]),f[3]={p[0]/d,p[1]/d,p[2]/d};
  float a[3]={f[1],-f[0],0},n=hypotf(a[0],a[1]);
  if(n<1e-4f){a[0]=1;a[1]=0;}else{a[0]/=n;a[1]/=n;}
  float c[3]={f[1]*a[2]-f[2]*a[1],f[2]*a[0]-f[0]*a[2],f[0]*a[1]-f[1]*a[0]};
  float lat=sinf((float)t*.0757f)*.022f+sinf((float)t*.0496f+1.7f)*.014f;
  float vert=sinf((float)t*.0431f+.9f)*.020f+sinf((float)t*.0729f+2.3f)*.008f;
  float rad=sinf((float)t*.0298f+2.9f)*.020f;
  for(int i=0;i<3;i++)p[i]=p[i]*(1+rad)+a[i]*lat*d+c[i]*vert*d;
  float mass=fmaxf(s->sf.holes[3],0.f),focus[3]={0,0,0},total=0;
  for(int k=0;k<3;k++){
   float m=fmaxf(s->sf.holes[4*k+3],0.f);
   for(int i=0;i<3;i++)focus[i]+=m*s->sf.holes[4*k+i];
   total+=m;
  }
  if(total>0)for(int i=0;i<3;i++)focus[i]/=total;
  if(mass>0){
   float o[3]={p[0]-focus[0],p[1]-focus[1],p[2]-focus[2]};
   float e=sqrtf(o[0]*o[0]+o[1]*o[1]+o[2]*o[2]),k=1.3f*mass*(float)fmax(lens,1e-4);
   float low=fmaxf(k/.25f,3.2f*mass),want=fminf(fmaxf(e,low),fmaxf(low,k/.05f));
   if(e>1e-4f&&fabsf(want-e)>1e-4f)for(int i=0;i<3;i++)p[i]=focus[i]+o[i]*want/e;
  }
  memcpy(look->eye,p,sizeof p);look->eye_lens=(float)lens;look->eye_mode=1;
 }else if(bh_flight_active()){
  bh_flight_ready(s);
  BhFlight*v=&s->flight;
  bhf_camera(v,g_b.speed>0?t/g_b.speed:t);
  double lens=ncz_opts_get_float(&g_o,"lens");
  float los[3]={(float)(cos(v->pitch)*cos(v->yaw)),(float)(cos(v->pitch)*sin(v->yaw)),(float)sin(v->pitch)};
  float n=hypotf(los[0],los[1]),r[3]={n>1e-4f?-los[1]/n:0,n>1e-4f?los[0]/n:1,0};
  float u[3]={los[1]*r[2]-los[2]*r[1],los[2]*r[0]-los[0]*r[2],los[0]*r[1]-los[1]*r[0]};
  float cb=(float)cos(v->roll),sb=(float)sin(v->roll);
  for(int i=0;i<3;i++){
   look->eye[i]=(float)v->pos[i];look->eye_forward[i]=-los[i];
   look->eye_right[i]=cb*r[i]+sb*u[i];look->eye_up[i]=-sb*r[i]+cb*u[i];
  }
  look->eye_lens=(float)(lens>0?lens:1./tan(v->fov*M_PI/360.));look->eye_mode=2;
 }
}

/* "Birth and Burst": the collapse up close and the long burst it sends out,
 * on one clock. The jets break out of the star in the first view as the flash
 * reaches the second (about BH_COMPARE_LEAD scene seconds into each). */
#define BH_COMPARE_LEAD 2.5
static int bh_draw_compare(State*s,int w,int h,double time,float inclination,const float color[3],
                           const BhVoxelLook*look){
 BhSceneCfg beside=g_b.sc;
 beside.scene=BH_SC_BIRTH;beside.cycle=0.;
 double T=g_b.sc.cycle>0.?g_b.sc.cycle:BHCL_GRB_CYCLE,n=floor(time/T),ts=(time-n*T)*BHCL_GRB_CYCLE/T;
 double birth=n*BH_BIRTH_CYCLE+fmin(ts+BH_COMPARE_LEAD,BH_BIRTH_CYCLE-.5);
 /* Side by side when wide, one above the other when tall; the two share one
  * screen's pixels. */
 int wide=w>=h,vw=wide?w/2:w,vh=wide?h:h/2;
 s->voxel_near.points.at_x=0;s->voxel_near.points.at_y=wide?0:h-vh;
 s->voxel.points.at_x=wide?w-vw:0;s->voxel.points.at_y=0;
 s->voxel_near.exact=s->voxel.exact;
 bh_voxel_look(&s->voxel_near,look);
 int bad=bh_voxel_frame(&s->voxel_near,&beside,birth,vw,vh,0,inclination,color,0.f,0.f);
 if(!bad)bad=bh_voxel_frame(&s->voxel,&g_b.sc,time,vw,vh,0,inclination,color,0.f,0.f);
 s->voxel.points.at_x=s->voxel.points.at_y=0;
 glViewport(0,0,w,h);
 return bad;
}

static int bh_draw_voxel(State*s,int w,int h,double time,float jx,float jy){
 bh_cells_start(s);
 if(!g_cap.on)bh_cells_pace(s);
 if(!s->voxel_active){
  s->voxel_active=1;g_bho_valid=0;
  fprintf(stderr,"[diag] blackhole switched to voxel scene=%s seed=%u\n",
          g_bh_scene_name,s->launch_seed);
 }
 g_b.sc.gal_focal=1./.72; /* the cells' picture plane: .36 half the shorter side */
 bh_scene_frame(&g_b.sc,time,&s->sf); /* the overlays read the hole masses */
 /* The palette of this cycle, as the rays pick it: a rotation and the holiday
  * palettes color the cells too. */
 long k=g_b.interval>0?(long)(time/g_b.interval):0;
 if(k!=s->palette_cycle)bh_palette_cycle(s,&g_b,k);
 const int picked=s->palette_now;
 const BhPalette *palette=bh_new_palette(picked);
 float color[3]={1.f,.76f,.56f};
 if(palette&&palette->ramp[2][0]+palette->ramp[2][1]+palette->ramp[2][2]>0.f)memcpy(color,palette->ramp[2],sizeof color);
 float inclination=g_b.disk_incl<0.f?-1.f:g_b.disk_incl*(float)(M_PI/180.);
 s->voxel.exact=g_cap.on; /* a still must show the debris at its own time */
 BhVoxelLook look={.palette=picked,.cubes=g_engine.mode==BHE_VOXEL&&!bhx_scene(g_b.sc.scene)&&!bhb_voxel(g_b.sc.scene),.variant=bh_binary_variant(),.jet=(float)ncz_opts_get_float(&g_o,"jet")*g_bh_obj_jet*g_bh_mass_jet,
  .wind=bh_quasar_wind()*(g_b.sc.scene==BH_SC_GALAXY?bh_zoom_near(s):1.f),.wind_speed=(float)ncz_opts_get_float(&g_o,"ejecta-rate"),
  .companion=g_b.sc.scene!=BH_SC_SINGLE?0.f:ncz_opts_is_set(&g_o,"companion")?g_b.comp:(s->profile==BHI_STELLAR&&!g_bh_star_none?1.f:0.f),
  .own_jet=bh_record_jet(),.dormant=bh_record_dormant(),.companion_feed=bh_record_feed(),.stellar_look=bh_stellar_look(s),.jet_class=bh_jet_class_now(),
  .companion_kelvin=g_bh_star_T,.companion_size=g_bh_star_sz,.disk_outer=g_b.disk_out,.disk_inner=bh_disk_edge(g_b.spin,s->v[4]),.mini_tilt=g_b.disk_tilt,
  .disk_dim=1.f-g_b.disk_emission,.exposure=g_b.exposure,.beaming=g_b.beaming,.bloom=g_b.bloom,.spin_sign=g_b.spin_sign,
  .quality=g_cap.on?1.f:g_cells.p.shown>0.f?g_cells.p.shown:bv_pace_cells(&g_cells.p),.scale=g_cap.on?1.f:bv_pace_scale(&g_cells.p,w,h),.whole=g_cap.on,.touring=s->tour_on,.tour=s->tour_cam};
 g_bh_facts.cell_w=(int)((float)w*look.scale+.5f);g_bh_facts.cell_h=(int)((float)h*look.scale+.5f);
 if(palette){look.has_ramp=1;memcpy(look.ramp,palette->ramp,sizeof look.ramp);}
 bh_look_voxel(&look,&inclination);
 /* Stylized is seeded and drifts: give the cells the rays' colors of this moment. */
 if(look.palette==0){
  look.has_ramp=1;
  bh_stylized_ramp((int)s->v[10],s->v[19],s->v[20],(float)time,look.ramp);
  for(int i=0;i<3;i++)color[i]=powf(look.ramp[2][i],2.2f);
 }
 bh_cells_eye(s,time,w,h,&look);
 s->cells_eye=look.eye_mode;
 if(g_b.sc.scene==BH_SC_GALAXY){
  double period=g_b.sc.cycle>0?g_b.sc.cycle:80.;
  long cycle=(long)floor(time/period);
  const char *object=ncz_opts_get(&g_o,"galaxy-object"),*type=ncz_opts_get(&g_o,"galaxy-type");
  const char *force=getenv("NCZ_BH_VOXEL_GALAXY"),*host=getenv("NCZ_BH_VOXEL_HOST");
  static const char *const hosts[]={"","cygnus-a","m87","3c-273","centaurus-a","ton-618"};
  look.galaxy_off=!strcmp(object,"off");
  if(!host)host=object;
  for(int i=1;i<6;i++)if(!strcmp(host,hosts[i]))look.galaxy_host=i;
  /* The ray marcher's choice (a pinned type, then the host, then the draw of
   * the cycle), so both engines show the same galaxy. */
  if(force&&bvp_galaxy_shape(force)>=0)look.galaxy_type=bvp_galaxy_shape(force);
  else look.galaxy_type=bh_galaxy_choice(s,cycle);
  static long shown=-1;
  if(shown!=cycle){shown=cycle;fprintf(stderr,"[diag] blackhole voxel galaxy cycle=%ld shape=%s host=%s\n",cycle,look.galaxy_off?"off":bvp_galaxy_name(look.galaxy_type),hosts[look.galaxy_host]);}
 }
 if(getenv("NCZ_BH_FRAME_TIMING")&&!s->voxel.look_set)
  fprintf(stderr,"[diag] blackhole voxel look palette=%d jet=%.2f companion=%.2f disk_outer=%.1f exposure=%.2f\n",look.palette,look.jet,look.companion,look.disk_outer,look.exposure);
 s->frame_jet=look.jet>0.f&&(g_b.sc.scene==BH_SC_JETS||(g_heat.level<BHT_HOT&&
  (g_b.sc.scene==BH_SC_QUASAR||g_b.sc.scene==BH_SC_XRAY||(g_b.sc.scene==BH_SC_SINGLE&&(look.companion>0.f||look.own_jet)))));
 bh_voxel_look(&s->voxel,&look);
 g_b.sc.grb_steady=g_bh_compare;
 /* A warm device gets a dimmer whole-screen flash. */
 s->voxel.points.bursts.hot=g_heat.level>=BHT_HOT;
 if(!g_cap.on)bh_cells_time(1);
 int bad=g_bh_compare&&g_b.sc.scene==BH_SC_GRB?bh_draw_compare(s,w,h,time,inclination,color,&look):
  bh_voxel_frame(&s->voxel,&g_b.sc,time,w,h,g_heat.level<BHT_HOT,inclination,color,jx,jy);
 bh_cells_time(0);
 g_cells_drawn=s->voxel.points.cells+(g_bh_compare?s->voxel_near.points.cells:0);
 return bad;
}

/* The birth scenes' noise lattice, hashed once on the GPU: texel i holds the
 * value at lattice point i-64. 2 MB; the shader wraps it (GL_REPEAT). Draws
 * into its own framebuffer; program, framebuffer, viewport, blend, scissor and
 * active unit are put back. Unit 14 keeps the new texture, which the pass binds
 * there anyway. */
static void bh_birth_noise_bake(State*s){
 enum{N=128};
 static const char*vs="#version 300 es\nvoid main(){gl_Position=vec4(vec2(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.),0.,1.);}\n";
 static const char*fs="#version 300 es\nprecision highp float;uniform float z;out vec4 o;\n"
  "void main(){vec3 p=vec3(floor(gl_FragCoord.xy),z)-64.;p=fract(p*.3183099+vec3(.71,.113,.419));p*=17.;"
  "o=vec4(fract(p.x*p.y*p.z*(p.x+p.y+p.z)));}\n";
 GLint target,view[4],program,unit,linked=0;
 GLboolean blend=glIsEnabled(GL_BLEND),scissor=glIsEnabled(GL_SCISSOR_TEST);
 glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);glGetIntegerv(GL_VIEWPORT,view);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
 glGetIntegerv(GL_ACTIVE_TEXTURE,&unit);
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs),bake=glCreateProgram(),fbo;
 glAttachShader(bake,v);glAttachShader(bake,f);glLinkProgram(bake);glDeleteShader(v);glDeleteShader(f);
 glGetProgramiv(bake,GL_LINK_STATUS,&linked);
 glGenTextures(1,&s->bb_noise_tx);glActiveTexture(GL_TEXTURE14);glBindTexture(GL_TEXTURE_3D,s->bb_noise_tx);
 glTexImage3D(GL_TEXTURE_3D,0,GL_R8,N,N,N,0,GL_RED,GL_UNSIGNED_BYTE,NULL);
 glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_T,GL_REPEAT);
 glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_R,GL_REPEAT);
 glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
 glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glViewport(0,0,N,N);glUseProgram(bake);
 GLint z=glGetUniformLocation(bake,"z");
 for(int i=0;i<N;i++){
  glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,s->bb_noise_tx,0,i);
  if(!i&&(!linked||glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE))
   fprintf(stderr,"[diag] blackhole birth noise: bake failed, the gas loses its structure\n");
  glUniform1f(z,(float)i);glDrawArrays(GL_TRIANGLES,0,3);
 }
 glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)target);glDeleteFramebuffers(1,&fbo);glDeleteProgram(bake);
 glViewport(view[0],view[1],view[2],view[3]);glUseProgram((GLuint)program);
 if(blend)glEnable(GL_BLEND);
 if(scissor)glEnable(GL_SCISSOR_TEST);
 glActiveTexture((GLenum)unit);
}
static void bh_draw_pass(State*s,int rw,int rh,double bt,double treal,int steps,float jx,float jy,float dither){
 g_bh_state=s;
 if(s->bb_noise_loc>=0&&!s->bb_noise_tx)bh_birth_noise_bake(s);
 if(g_heat.level<BHT_WARM)bh_sky_upload(s);
 /* Opt-in diagnostic: synchronized draw time excludes capture readback/PNG.
  * Normal rendering never waits for the GPU here. */
 int measure_frame=getenv("NCZ_BH_FRAME_TIMING")!=NULL;
 if(measure_frame)glFinish();
 double draw_started=measure_frame?now():0.;
 glUseProgram(s->program);
 glActiveTexture(GL_TEXTURE5);glBindTexture(GL_TEXTURE_CUBE_MAP,s->sky_tx);
 glUniform1f(s->lens_boost,s->lens_gain);
 const char *ejecta=ncz_opts_get(&g_o,"ejecta");
 glUniform1f(s->ejecta,!strcmp(ejecta,"off")?0.f:!strcmp(ejecta,"rich")?2.f:1.f);
 double ejecta_time=bt*ncz_opts_get_float(&g_o,"ejecta-rate");
 float event=bhs_u(s->launch_seed,(long)floor(ejecta_time/41.),611);
 double phase=(fmod(ejecta_time,41.)-8.-event*20.)/2.;
 float burst=event>.55f?(float)exp(-phase*phase):0.f;
 glUniform1f(s->ejecta_burst,burst);
 glUniform1f(s->ejecta_rate,(float)ncz_opts_get_float(&g_o,"ejecta-rate"));
 bh_touch_upload(s->touch);
 glUniform1i(s->sky_tex,5);glUniform1f(s->sky_ready,s->sky_tx?bh_heat_keep(BHG_SKY):0.f);
 /* Keep the existing path order for all other presets. Enhanced resolves its
  * automatic viewing angles after bh_frame_uniforms supplies this frame's eye. */
 int enh_director=g_b.enh&&g_b.sc.scene==BH_SC_SINGLE&&g_b.flyby==BH_FLY_DIRECTOR;
 if(!enh_director)bh_view_geom(s,bt,&s->di,&s->dpang);
 /* Shared audio/beat bus: sets only the uniforms this shader declares. Off,
  * or a shader without them, uploads nothing that reacts. */
 ncz_audio_uniforms_upload(s->program);
 glUniform1f(s->stars,strcmp(ncz_opts_get(&g_o,"stars"),"off")!=0);
 glUniform1f(s->temperature_profile,strcmp(ncz_opts_get(&g_o,"temperature-profile"),"legacy")!=0);
 glUniform1f(s->disk_detail,strcmp(ncz_opts_get(&g_o,"disk-detail"),"legacy")!=0);
 glUniform1f(s->close_distance,g_b.dmin>0?fmaxf(g_b.dmin,5.4f):0.f);
 glUniform1f(s->framing,(!strcmp(ncz_opts_get(&g_o,"framing"),"close")&&strcmp(ncz_opts_get(&g_o,"flyby"),"legacy"))?(s->axis_override?2.f:1.f):0.f);
 glUniform1f(s->time,(float)bt);
 glUniform2f(s->resolution,(float)rw,(float)rh);
 glUniform2f(s->jitter,jx,jy);glUniform1f(s->dither,dither);
 glUniform1f(s->seed,s->v[0]);
 float lens=s->v[1];
 if(g_b.flyby==0&&strcmp(ncz_opts_get(&g_o,"flyby"),"legacy")&&!strcmp(ncz_opts_get(&g_o,"framing"),"close")&&ncz_opts_get_float(&g_o,"lens")==0)lens=2.5f;
 glUniform1f(s->radius,lens);
 glUniform1f(s->temperature,s->v[2]);
 /* The ray's picture plane: half the height over the lens. */
 g_b.sc.gal_focal=.5*lens*rh/(rw<rh?rw:rh);
 bh_frame_uniforms(s,bt,treal);
 bh_galaxy_upload(s,bt,(float)rw/(float)rh,lens);
 float zoom_near=bh_zoom_near(s);
 float closing_el=s->closing_el;
 if(s->tour_on&&g_b.sc.scene==BH_SC_GALAXY&&s->tour_cam.pass<1.){
  float own=closing_el>0.f?closing_el:.36f;
  closing_el=own+(float)((s->tour_cam.el-own)*(1.-s->tour_cam.pass));
 }
 glUniform2f(s->closing,zoom_near>0.f?closing_el:0.f,zoom_near);
 if(g_b.sc.scene==BH_SC_GALAXY&&g_b.sc.gal_true){
  /* The path alone sets the width of the view (bh_truescale.h). */
  glUniform1f(s->radius,lens*(float)bhts_tele(g_b.sc.dive,bhts_view_at(g_b.sc.dive,bt,g_b.sc.cycle),g_b.sc.gal_focal));
 }else if(zoom_near>0.f&&ncz_opts_get_float(&g_o,"lens")<=0.){
  float close_=(float)ncz_opts_get_float(&g_nucleus.o,"lens");
  if(close_<=0.f)close_=lens*BH_SC_ZOOM[BH_SC_QUASAR]/BH_SC_ZOOM[BH_SC_GALAXY];
  glUniform1f(s->radius,lens*powf(close_/lens,zoom_near));
 }
 if(bh_radio_flow()&&!ncz_opts_is_set(&g_o,"synchrotron")&&!ncz_opts_is_set(&g_o,"disk-emission"))
  glUniform1f(s->disk_emission,.20f*g_b.disk_emission);
 if(g_b.sc.scene==BH_SC_GALAXY&&((g_b.sc.gal_true&&(!g_b.sc.dive->row||g_b.sc.dive->row->stellar))||!strcmp(ncz_opts_get(&g_o,"galaxy-object"),"sgra"))&&!ncz_opts_is_set(&g_o,"disk-emission"))
  glUniform1f(s->disk_emission,g_b.disk_emission*((g_nucleus.ready?.9f:.18f)+.45f*burst));
 /* Enhanced auto angles are computed from this frame's director eye. */
 if(enh_director){
  s->di=g_b.disk_incl;s->dpang=g_b.disk_pa;
  bh_view_geom(s,bt,&s->di,&s->dpang);
 }
 /* Only an active nucleus feeds at a quasar's rate. */
 glUniform1f(s->density,s->v[3]*(g_b.sc.scene==BH_SC_GALAXY&&bh_feeding_on()&&s->host.counter<=0.f&&!bhg_radio_quiet_quasar(g_b.object)?BH_QUIET_NUCLEUS:1.f));
 glUniform1f(s->wind,bh_quasar_wind()*(g_b.sc.scene==BH_SC_GALAXY?zoom_near:1.f));
 glUniform1f(s->rotation,s->v[4]);
 glUniform1f(s->inclination,s->v[5]);
 glUniform1f(s->orbit_rate,s->v[6]);
 float jet=s->v[7];
 if(g_b.sc.scene==BH_SC_GALAXY){
  /* Keep the same source alive through the handoff to the bent jet. */
  float strength=g_bh_jet_rolled?1.f:(float)ncz_opts_get_float(&g_o,"jet");
  jet=s->host.counter>0?1.55f*strength:0.f;
  if(jet>0.f&&bh_feeding_on()&&g_nucleus.ready){
   /* The jet base is the quasar's, at the strength it has there. */
   float opt=(float)ncz_opts_get_float(&g_o,"jet"),base=s->v[7];
   if(!ncz_opts_is_set(&g_o,"jet")||g_bh_jet_rolled)
    base*=(float)ncz_opts_get_float(&g_nucleus.o,"jet")*(ncz_opts_is_set(&g_nucleus.o,"jet")?1.f:.6f)/fmaxf(opt,1e-3f);
   jet+=zoom_near*(base-jet);
  }
 }else if(bh_lite()&&g_b.sc.scene!=BH_SC_QUASAR&&!bh_record_jet()&&!ncz_opts_is_set(&g_o,"jet"))jet=0; /* a quasar keeps its jets */
 else if(!ncz_opts_is_set(&g_o,"jet")||g_bh_jet_rolled)jet*=.6f;
 /* A jet the record has must be seen, unless the user chose its strength. */
 if(bh_record_jet()&&ncz_opts_source(&g_o,"jet")<=NCZ_SRC_PRESET&&!g_b.sc.light)jet=fmaxf(jet,1.8f);
 if(!(g_b.effects&BH_LAYER_JET))jet=0.f;
 /* One line per launch with what the seed rolled, on stderr and in the system log, so a photo of the
  * screen can be matched to its seed. Captures and headless runs stay out of the system log. */
 {static uint32_t noted;
  if(noted!=s->launch_seed||!noted){
   char line[900];GLint vp[4]={0,0,0,0};
   const char *renderer=(const char*)glGetString(GL_RENDERER);
   glGetIntegerv(GL_VIEWPORT,vp);
   noted=s->launch_seed?s->launch_seed:1;
   snprintf(line,sizeof line,"launch seed=%u cycle=%ld re-roll=0 scene=%s flyby=%d flightcam=%d %s jet=%.3f "
            "stars=%.3f temp=%.3f density=%.3f inclination=%.2f infall_bodies=%d nucleus_clouds=%d cluster_stars=%d "
            "class=%s render=%dx%d renderer=\"%.80s\" (reproduce with NCZ_BLACKHOLE_SEED=%u)",
            s->launch_seed,s->cycle_k,ncz_opts_get(&g_o,"scene"),(int)s->v[9],(int)g_b.flightcam,g_bh_roll_note,jet,
            s->v[8],s->v[2],s->v[3],s->v[5],s->infall.cap,s->cloud_count,s->cluster_count,bh_lite()?"lite":"full",
            vp[2],vp[3],renderer?renderer:"?",s->launch_seed);
   bh_seed_note(line);
  }}
 jet*=g_b.sc.scene==BH_SC_QUASAR?fmaxf(.5f,bh_heat_keep(BHG_JET)):bh_heat_keep(BHG_JET);
 glUniform1f(s->jet,jet);
 if(g_b.sc.scene==BH_SC_GALAXY&&!s->host_logged){
  fprintf(stderr,"[diag] galaxy host=%s counter=%.4f jet=%.3f duty=%.3f mask=%u jet_loc=%d gal_loc=%d\n",
          s->host.id?s->host.id:"custom",s->host.counter,jet,s->frame_jet_duty,(unsigned)g_b.effects,s->jet,s->sc_gal);
  s->host_logged=1;
 }
 s->frame_jet=s->jet>=0&&jet>0.f&&s->frame_jet_duty>0.f;
 if(g_b.sc.scene==BH_SC_TDE)
  s->frame_jet=s->frame_jet&&s->sf.tde3[1]>0.f&&s->sf.tde2[0]>25.f;
 glUniform1f(s->star_density,s->v[8]*s->sf.zoom[1]);
 glUniform1f(s->camera_mode,s->v[9]);
 glUniform1f(s->palette,s->v[10]);
 glUniform1f(s->approach,s->v[11]);
 glUniform1f(s->periapsis,bh_periapsis(s));
 glUniform4fv(s->nebula,1,s->v+13);
 glUniform2fv(s->nebula_axis,1,s->v+17);
 glUniform1f(s->palette_phase,s->v[19]);
 glUniform1f(s->palette_rate,s->v[20]);
 glUniform1f(s->palette_contrast,s->v[21]);
 glUniform1f(s->nebula_scheme,s->v[22]);
 // Per-launch flight-path parameters. The shader uses these in place of
 // the previously-hardcoded curve coefficients in disk_color's camera
 // block; every launch draws a distinct path shape, not a rescaled one.
 glUniform1f(s->path_d_base,s->v[23]);
 glUniform1f(s->path_d_swing,s->v[24]);
 glUniform1f(s->path_d_harm_amp,s->v[25]);
 glUniform1f(s->path_d_harm_freq,s->v[26]);
 glUniform1f(s->path_o_rate,s->v[27]);
 glUniform1f(s->path_o_harm_amp,s->v[28]);
 glUniform1f(s->path_o_harm_freq,s->v[29]);
 glUniform1f(s->path_o_count,s->v[30]);
 glUniform1f(s->path_sign,s->v[31]);
 glUniform1f(s->path_e_swing,s->v[32]);
 glUniform1f(s->path_e_freq,s->v[33]);
 glUniform1f(s->path_phase_jitter,s->v[34]);
 // Disk axis (vec4 = unit spin axis xyz + wobble half-angle) and slow
 // precession (vec4 = unit precession axis xyz + rate rad/s).
 glUniform4fv(s->disk_axis,1,s->v+35);
 if(s->dtilt<0.f) {
  float axis[4]={s->v[35],s->v[36],s->v[37],s->v[42]};
  if(s->si>=0.f){
   float i=s->si*0.01745329f,p=s->spang*0.01745329f;
   axis[0]=cosf(p)*sinf(i);axis[1]=sinf(p)*sinf(i);axis[2]=cosf(i);
  }
  glUniform4fv(s->disk_precess,1,axis);
 }else glUniform4fv(s->disk_precess,1,s->v+39);
 glUniform1f(s->camera_family,ncz_opts_get_float(&g_o,"orbit-e")>0?(ncz_opts_get_float(&g_o,"orbit-e")>=1?1.f:0.f):s->v[43]);
 // Handoff viewing geometry (see diskOrientation in the shader): observer
 // inclination and sky position angle, plus the disk-orientation quaternion.
 // Auto values are negative so the shader falls back to the camera azimuth
 // on the frame the host last drew, which is the original look.
 /* touring: the disk stays put and the observer is exactly where the view says
  * (inclination from the disk normal, position angle = the eye's azimuth), not
  * the launch's own disk angles */
 float view_i=s->di,view_pa=s->dpang;
 if(s->tour_on&&s->geom_cam[3]>.5f){
  view_i=90.f-atan2f(s->geom_cam[2],hypotf(s->geom_cam[0],s->geom_cam[1]))*57.29578f;
  view_pa=fmodf(atan2f(s->geom_cam[1],s->geom_cam[0])*57.29578f+360.f,360.f);
 }
 glUniform2f(s->view_geom,view_i,view_pa);
 {
  float sp[4];
  if(s->si>=0.f){
   float i=s->si*0.01745329f,p=s->spang*0.01745329f;
   sp[0]=cosf(p)*sinf(i);sp[1]=sinf(p)*sinf(i);sp[2]=cosf(i);
  }else{sp[0]=s->v[35];sp[1]=s->v[36];sp[2]=s->v[37];}
  sp[3]=bh_disk_tilt_degrees(s->dtilt,s->v[38])*0.01745329f;
  glUniform4fv(s->spin_axis,1,sp);
 }
 // Real trajectory family params (zoom-whirl ratio, eccentricity,
 // periapse direction). Draws are conditional on the family in
 // init_blackhole; the shader uses whatever values are present.
 glUniform1f(s->orbit_q,s->v[44]);
 if((bh_flight_active()||s->tour_on||g_b.sc.scene==BH_SC_GALAXY)&&!s->axis_override){glUniform4f(s->disk_axis,0,0,1,0);glUniform4f(s->disk_precess,0,0,1,0);glUniform4f(s->spin_axis,0,0,1,0);}
 glUniform1f(s->orbit_e,ncz_opts_get_float(&g_o,"orbit-e")>0?ncz_opts_get_float(&g_o,"orbit-e"):s->v[45]);
 glUniform1f(s->orbit_omega,s->v[46]);
 /* Tier-driven step count. The Schwarzschild Binet integration in the
  * shader is the dominant cost on Intel UHD — 260 steps/pixel at 1080p is
  * the difference between 60fps and 8fps. Per-tier budgets:
  *   low=80, medium=140, high=200, ultra=260.
  * The scalar from the tier module is mapped via ncz_gpu_tier_count so
  * the transition is continuous if the runtime later downgrades/upgrades.
  */
 {
  /* Live frames only: captures keep the step count they asked for. */
  if(steps>0&&!ncz_opts_get(&g_o,"capture")[0]){
   if(bh_pinned())g_bh_step_clamp=1.f;
   steps=(int)((float)steps*g_bh_step_clamp);
   if(bh_lite()&&steps>BH_LITE_STEPS)steps=BH_LITE_STEPS;
   if(steps<BH_STEP_FLOOR)steps=BH_STEP_FLOOR;
  }
  /* The one place the step uniform is set. The effective value is logged so a gate can hold it to the class cap. */
  {
   static int shown=-1;
   if(steps!=shown){
    shown=steps;
    if(getenv("NCZ_BLACKHOLE_PERF_LOG"))
     fprintf(stderr,"[diag] blackhole steps effective=%d clamp=%.2f class=%s trips=%d\n",steps,g_bh_step_clamp,
             bh_lite()?"lite":"full",g_bh_budget_trips);
   }
  }
  if(s->victim_u>=0){
   static unsigned shown_seed=0xffffffffu;
   int id;unsigned seed=(unsigned)ncz_opts_get_int(&g_o,"seed");
   const BhVictim*v=bh_victim_for(seed,&id);
   glUniform4f(s->victim_u,v->kind,v->kelvin,v->size,(float)id);
   /* Giants: a cloud class, a band count and a band contrast, all from the seed, so two rarely match. */
   static const char*const gas_class[]={"I ammonia clouds","II water clouds","III cloudless blue","IV alkali dark","V silicate hot","T-dwarf methane"};
   static const char*const ice_class[]={"cyan","deep blue","green-teal","methane haze"};
   unsigned g=seed+0x7f4a7c15u;g^=g>>16;g*=0x85ebca6bu;g^=g>>13;g*=0xc2b2ae35u;g^=g>>16;
   int cls=v->kind==2.f?(int)(g%6u):v->kind==3.f?(int)(g%4u):0;
   float bands=8.f+(float)((g>>8)%13u),contrast=.45f+.55f*(float)((g>>16)%100u)/99.f;
   if(s->victim2_u>=0)glUniform4f(s->victim2_u,(float)cls,bands,contrast,0.f);
   if(seed!=shown_seed&&(v->kind==2.f||v->kind==3.f))
    fprintf(stderr,"[diag] blackhole giant class=\"%s\" bands=%.0f contrast=%.2f\n",v->kind==2.f?gas_class[cls]:ice_class[cls],bands,contrast);
   if(seed!=shown_seed){shown_seed=seed;
    fprintf(stderr,"[diag] blackhole victim=%s class=\"%s\" size=%.2f fragments=%d seed=%u\n",v->name,v->klass,v->size,v->fragments,seed);}
  }
  if(s->lite_u>=0)glUniform1f(s->lite_u,g_heat.level>=BHT_HOT?2.f:((bh_degraded()&&!bh_lite())?1.f:0.f));
  glUniform1f(s->max_steps,(float)steps);
  g_bh_facts.steps=steps;g_bh_facts.clamp=g_bh_step_clamp;
 }
 glUniform1i(s->delay_loc,9);glUniform1f(s->delay_on,s->delay_tx?1.f:0.f);
 glActiveTexture(GL_TEXTURE9);glBindTexture(GL_TEXTURE_2D_ARRAY,s->delay_tx);
 glUniform1f(s->radio,bh_radio_flow());
 float shear=ncz_opts_get_float(&g_o,"disk-shear");
 glUniform1f(s->shear,shear);
 if(shear>0.f&&g_b.turbulence>0.f){
  float phases[BH_SHEAR_BANDS];
  bh_shear_phases(phases,bt,s->v[4],shear);
  glUniform4fv(s->shear_phase,BH_SHEAR_BANDS/4,phases);
 }
 glActiveTexture(GL_TEXTURE8);glBindTexture(GL_TEXTURE_2D,s->thermal_tx);
 glUniform1i(s->thermal_loc,8);glUniform1f(s->hardening,fmaxf(1.f,ncz_opts_get_float(&g_o,"hardening")));
 for(int i=0;i<3;i++)if(s->trajectory_tx[i]){
  glActiveTexture(GL_TEXTURE2+i);glBindTexture(i==2?GL_TEXTURE_2D:GL_TEXTURE_2D_ARRAY,s->trajectory_tx[i]);
  glUniform1i(s->trajectory_loc[i],2+i);
 }
 /* Baked noise uses texture unit 1.
  * u_noise_on is 0 when the bake failed or was turned off, and the shader
  * then uses its procedural noise path unchanged. */
 glUniform1f(s->noise_on_loc,s->noise_ready&&strcmp(ncz_opts_get(&g_o,"baked-noise"),"off")?1.f:0.f);
 glUniform1f(s->noise_size_loc,(float)BH_NOISE_TEX_SIZE);
 /* Only the tidal-disruption shader variant declares u_frag_maps. */
 if(s->frag_maps_loc>=0){
  if(!s->frag_maps_tx)bh_fragment_maps_upload(s);
  glActiveTexture(GL_TEXTURE13);glBindTexture(GL_TEXTURE_2D_ARRAY,s->frag_maps_tx);glUniform1i(s->frag_maps_loc,13);
 }
 if(s->body_vol_loc>=0){
  if(!s->body_vol_tx)bh_body_volumes_upload(s);
  glActiveTexture(GL_TEXTURE14);glBindTexture(GL_TEXTURE_3D,s->body_vol_tx);glUniform1i(s->body_vol_loc,14);
 }
 /* Unit 14 is free in the birth variants (no bodies, no voxel volume). */
 if(s->bb_noise_loc>=0){glActiveTexture(GL_TEXTURE14);glBindTexture(GL_TEXTURE_3D,s->bb_noise_tx);glUniform1i(s->bb_noise_loc,14);}
 if(s->noise_ready){glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,s->noise_tx);glUniform1i(s->noise_tex_loc,1);}
 if(s->kerr.enabled){
  float inclination=g_b.disk_incl;
  if(inclination<0.f&&g_b.incl>=0.f&&g_b.spin_incl<0.f)inclination=90.f-g_b.incl;
  glUniform1f(s->kerr.inclination,inclination*(float)(M_PI/180.));
  glUniform1f(s->kerr.edge,(float)bh_isco_rs(g_b.spin,s->v[4]));
  glUniform1f(s->kerr.grid,BHK_GRID);
  glUniform1f(s->kerr.direction,signbit(s->v[4])?-1.f:1.f);
  if(s->kerr.autom)bh_kerr_auto_frame(s,rh);
  else{
   glUniform2f(s->kerr.blend,1.f,0.f);
   bh_kerr_frame(s,ncz_opts_get(&g_o,"capture")[0]!=0,bt);
  }
 }
 if(s->voxel_lensed){
  glActiveTexture(GL_TEXTURE14);
  int ready=!bh_voxel_volume(&s->voxel,&g_b.sc,bt);
  glUseProgram(s->program);  /* transform feedback uses its own program */
  glUniform1i(s->voxel_density,14);
  glUniform4fv(s->voxel_origin,1,s->voxel.volume_origin);
  glUniform3fv(s->voxel_min,1,s->voxel.volume_min);
  glUniform3fv(s->voxel_max,1,s->voxel.volume_max);
  glUniform1i(s->voxel_present,ready&&s->voxel.volume_present);
 }
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);
 glEnableVertexAttribArray(0);
 glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 glDisable(GL_DEPTH_TEST);
 {
  /* Bands: on the weak class, after budget trips, and on very large targets the pass is split into
   * scissored strips with a flush between them, so no single draw can outlast the driver's timeout. */
  int bands=bh_degraded()?4:((long)rw*(long)rh>5000000L?2:1);
  /* A performance test row may ask for one draw, to time the split itself. */
  if(bh_pinned()&&getenv("NCZ_BH_ONE_BAND"))bands=1;
  g_bh_facts.bands=ncz_opts_get(&g_o,"capture")[0]?1:bands;
 if(getenv("NCZ_BH_DUMP_UNIFORMS"))bh_dump_uniforms();
  if(bands<=1||ncz_opts_get(&g_o,"capture")[0])glDrawArrays(GL_TRIANGLES,0,6);
  else{
   glEnable(GL_SCISSOR_TEST);
   for(int band=0;band<bands;band++){
    int y0=rh*band/bands,y1=rh*(band+1)/bands;
    glScissor(0,y0,rw,y1-y0);glDrawArrays(GL_TRIANGLES,0,6);
#ifdef BH_METAL_LIBRARY
    /* Keep the same scissored draws and final flush, in one command buffer. */
    if(band+1<bands&&bh_pinned()&&getenv("NCZ_BH_BATCH_BANDS"))continue;
#endif
    glFlush();
   }
   glDisable(GL_SCISSOR_TEST);
  }
 }
 bh_infall_draw(s,rw,rh,jx,jy,dither<0.f);
 if(measure_frame){
  glFinish();fprintf(stderr,"[diag] draw_ms=%.3f\n",(now()-draw_started)*1000.);
  /* Opt-in offscreen benchmark: consecutive identical production draws.
   * No bake, uniform preparation, readback or PNG work between samples.
   * Bound the diagnostic so a malformed environment cannot start a long run. */
  const char *count=getenv("NCZ_BH_BENCH_FRAMES");
  long n=count?strtol(count,NULL,10):0;if(n<0)n=0;if(n>64)n=64;
  for(long i=0;i<n;i++){
   double begun=now();glDrawArrays(GL_TRIANGLES,0,6);glFinish();
   fprintf(stderr,"[bench] sample=%ld gpu_draw_ms=%.3f\n",i,(now()-begun)*1000.);
  }
 }
 glDisableVertexAttribArray(0);
 glBindBuffer(GL_ARRAY_BUFFER,0);
 glUseProgram(0);
}
static void bh_capture(State*s,int w,int h);
static int bh_capture_still(State*s);
/* TAA uses one current target and one retained history. Resolve directly to
 * the harness target, then copy the resolved pixels to history (no third draw).
 * Capture bypasses draw_blackhole before this path. */
/* ---- quality class and frame budget ------------------------------------
 * lite = the weak-GPU class. It drops the extra effects: in the tidal
 * disruption no solid fragments and no surface maps, 10 plane fragments and
 * one grain layer; no disk swirl (the flat disk keeps the palette colour); at
 * most 120 ray steps at an SVGA render size; no TAA; the scene is drawn in bands. full = everything.
 * NCZ_BLACKHOLE_QUALITY=lite|full|auto overrides; auto reads GL_RENDERER:
 *   lite: llvmpipe, softpipe, lavapipe; Intel HD/UHD/Iris (anything Intel that
 *         is not Xe or Arc); Mali, Adreno, PowerVR; old or low-tier Radeon and
 *         GeForce (src/bh_gpu_class.h).
 *   full: Intel Xe and Arc; every other Radeon, GeForce, Quadro and RTX.
 * A full GPU that trips the frame budget three times keeps its look: the step
 * count goes to the floor, the pass is drawn in bands and the small plane
 * fragments thin out. The victim, its solid pieces and the disk swirl stay. */
static int g_bh_budget_trips,g_bh_good_frames;
static float g_bh_step_clamp=.5f;          /* start low and climb */
static int bh_lite(void){
 static int lite=-1;
 if(lite<0){
  const char*e=getenv("NCZ_BLACKHOLE_QUALITY");
  const char*r=(const char*)glGetString(GL_RENDERER);
  if(e&&!strcasecmp(e,"lite"))lite=1;
  else if(e&&!strcasecmp(e,"full"))lite=0;
  else if(!r)return 0;                      /* no context yet: decide later */
  else lite=bh_gpu_is_lite(r);
  fprintf(stderr,"[diag] blackhole quality=%s (NCZ_BLACKHOLE_QUALITY=%s, renderer=%s)\n",lite?"lite":"full",e?e:"auto",r?r:"?");
 }
 return lite;
}
static int bh_degraded(void){return bh_lite()||g_bh_budget_trips>=3;}
/* The lite class renders at SVGA and the compositor scales it to the panel: a fixed target of at most
 * BH_LITE_PIXELS pixels in the surface's aspect ratio (800x600 on 4:3, 876x548 on 16:10, 922x520 on
 * 16:9, rounded down to even numbers). NCZ_BLACKHOLE_RENDER_SIZE=WxH overrides it for testing. */
int ncz_hack_fixed_render_size(int surface_w,int surface_h,int*rw,int*rh){
 if(surface_w<2||surface_h<2||!bh_lite())return 0;
 int w=0,h=0;
 const char*e=getenv("NCZ_BLACKHOLE_RENDER_SIZE");
 if(!(e&&sscanf(e,"%dx%d",&w,&h)==2&&w>=16&&h>=16)){
  h=(int)sqrt((double)BH_LITE_PIXELS*(double)surface_h/(double)surface_w);
  w=(int)((double)h*(double)surface_w/(double)surface_h);
 }
 w&=~1;h&=~1;
 if(w>=surface_w||h>=surface_h)return 0;
 *rw=w;*rh=h;
 return 1;
}
/* One frame took dt_ms. Over 100 ms: halve the step budget now, do not wait
 * for the pacer's window. Ten seconds of good frames: give a quarter back. */
/* ---- scene=random: pick, rotate, and learn which scenes are too heavy ----
 * The scene is fixed for the life of the process (the shader is specialised for
 * it), so a change is a re-exec of the same program with a new pick. A scene
 * that keeps frames above 80 ms for 40 frames in a row is recorded per GPU
 * renderer in ~/.cache/ncz-screensavers/blackhole-heavy-scenes.txt and never
 * picked again on that renderer. NCZ_BLACKHOLE_SCENE_LAST keeps a rotation from
 * repeating the scene it just left. */
extern int ncz_harness_relaunch(void) __attribute__((weak));
#include "bh_scene_pool.h"
static const char*const BH_RANDOM_POOL[]={"single","binary","merger","tidal-disruption","galaxy-zoom","three-body","quasar",
 "pulsar","magnetar","xray-binary","precessing-jets","colliding-winds",
 "supernova-remnant","type-ia","wormhole","birth-collapse","birth-neutron","core-collapse","grb","grb-far"};
#define BH_RANDOM_POOL_N ((int)(sizeof BH_RANDOM_POOL/sizeof *BH_RANDOM_POOL))
#define BH_RANDOM_LOOKS_N 7 /* the first ones follow palettes and disk looks; the exotic objects do not */
static FILE*bh_cache_file(const char*name,const char*mode){
#if defined(NCZ_SDL) && defined(_WIN32)
 char dir[1024],path[1100];if(!bh_pref_dir(dir,sizeof dir))return NULL;
 snprintf(path,sizeof path,"%s%s",dir,name);
 return ncz_fopen(path,mode);
#else
 const char*h=getenv("HOME");
 char path[512];int n=snprintf(path,sizeof path,"%s/.cache/ncz-screensavers/%s",h&&*h?h:".",name);
 if(n<0||(size_t)n>=sizeof path)return NULL;
 if(*mode=='a'||*mode=='w'){
  char*sl=strrchr(path,'/');*sl=0;
  char*p2=strrchr(path,'/');*p2=0;mkdir(path,0755);*p2='/';
  mkdir(path,0755);*sl='/';
 }
 return fopen(path,mode);
#endif
}
static FILE*bh_heavy_file(const char*mode){return bh_cache_file("blackhole-heavy-scenes.txt",mode);}
/* The last scenes this machine showed, newest last. A random pick avoids them so no scene repeats or dominates. */
#define BH_HIST_N 4
/* Captures and runs with NCZ_BH_SCENE_MEMORY=off neither read nor write the per-user scene files (the recent
 * scene list and the heavy scene list), so a random pick depends on the seed and the renderer alone. */
static int bh_scene_memory_off(void){
 const char*e=getenv("NCZ_BH_SCENE_MEMORY");
 if(e&&(!strcmp(e,"off")||!strcmp(e,"0")))return 1;
 return ncz_opts_get(&g_o,"capture")[0]!=0;
}
static int bh_scene_history(char h[BH_HIST_N][32]){
 if(bh_scene_memory_off())return 0;
 FILE*f=bh_cache_file("blackhole-scene-history.txt","r");if(!f)return 0;
 int n=0;char line[64];
 while(fgets(line,sizeof line,f)){
  line[strcspn(line,"\r\n")]=0;if(!*line)continue;
  if(n==BH_HIST_N){memmove(h[0],h[1],(BH_HIST_N-1)*32);n--;}
  snprintf(h[n++],32,"%s",line);
 }
 fclose(f);return n;
}
static void bh_scene_history_add(const char*scene){
 if(bh_scene_memory_off())return;
 char h[BH_HIST_N][32];int n=bh_scene_history(h);
 if(n==BH_HIST_N){memmove(h[0],h[1],(BH_HIST_N-1)*32);n--;}
 snprintf(h[n++],32,"%s",scene);
 FILE*f=bh_cache_file("blackhole-scene-history.txt","w");if(!f)return;
 for(int i=0;i<n;i++)fprintf(f,"%s\n",h[i]);
 fclose(f);
}
static int bh_scene_is_heavy(const char*renderer,const char*scene){
 if(bh_scene_memory_off())return 0;
 FILE*f=bh_heavy_file("r");if(!f)return 0;
 char line[512];int hit=0;
 size_t rl=strlen(renderer);
 while(fgets(line,sizeof line,f)){
  line[strcspn(line,"\r\n")]=0;
  if(!strncmp(line,renderer,rl)&&line[rl]=='\t'&&!strcmp(line+rl+1,scene)){hit=1;break;}
 }
 fclose(f);return hit;
}
static void bh_scene_mark_heavy(const char*renderer,const char*scene){
 if(bh_scene_memory_off())return;
 FILE*f=bh_heavy_file("a");if(!f)return;
 fprintf(f,"%s\t%s\n",renderer,scene);fclose(f);
}
/* ---- GPU capability and scene cost -------------------------------------------------------------------------
 * Each scene costs a roughly fixed time per million pixels (measured on an Apple M1 Max, ANGLE over Metal, in a
 * 1920x1080 window at render scales 1.0, 0.667, 0.5 and 0.333: frame time follows the pixel count for every scene).
 * A GPU's speed is its approximate FP32 throughput relative to the M1 Max (10.4 TFLOPS), from the vendors'
 * published specifications, reduced for dual-issue parts (Ampere, Ada, Blackwell, RDNA 3 and 4) that advertise
 * more than a shader like this one can use. These are estimates: the adaptive render-scale controller still
 * corrects the size from measured frame times. Unlisted GPUs return 0 and keep the old behaviour.
 * NCZ_BLACKHOLE_GPU_SCORE=<x> overrides the score (1 = M1 Max). */
typedef struct{const char*name;double score;}BhGpuScore;
static const BhGpuScore BH_GPU_SCORES[]={
 /* software renderers */
 {"llvmpipe",.01},{"softpipe",.005},{"lavapipe",.01},{"swiftshader",.01},{"microsoft basic",.01},{"warp",.01},
 /* Apple silicon, most specific first */
 {"M1 Ultra",2.0},{"M1 Max",1.0},{"M1 Pro",.5},{"M2 Ultra",2.6},{"M2 Max",1.3},{"M2 Pro",.65},{"M3 Max",1.5},{"M3 Pro",.55},
 {"M4 Max",1.7},{"M4 Pro",.9},{"M1",.25},{"M2",.35},{"M3",.4},{"M4",.43},
 /* iPhone, iPad and Apple TV: estimates, scaled down for what a phone holds
  * once it is warm */
 {"Apple A20",.24},{"Apple A19",.2},{"Apple A18",.17},{"Apple A17",.17},{"Apple A16",.14},{"Apple A15",.12},{"Apple A14",.08},
 {"Apple A13",.07},{"Apple A12",.06},{"Apple A10",.03},
 /* NVIDIA */
 {"RTX 5090",7.0},{"RTX 5080",3.8},{"RTX 5070 Ti",3.0},{"RTX 5070",2.1},{"RTX 5060 Ti",1.5},{"RTX 5060",1.25},
 {"RTX 4090",5.5},{"RTX 4080",3.3},{"RTX 4070 Ti",2.7},{"RTX 4070",2.0},{"RTX 4060 Ti",1.5},{"RTX 4060",1.0},{"RTX 4050",.8},
 {"RTX 3090",2.4},{"RTX 3080",2.0},{"RTX 3070",1.4},{"RTX 3060 Ti",1.1},{"RTX 3060",.85},{"RTX 3050",.6},
 {"RTX 2080",.95},{"RTX 2070",.72},{"RTX 2060",.62},{"GTX 1660",.48},{"GTX 1650",.29},{"GTX 1080",1.0},{"GTX 1070",.62},
 {"GTX 1060",.42},{"GTX 1050",.2},
 /* AMD */
 {"RX 9070",3.2},{"RX 7900",3.8},{"RX 7800",2.3},{"RX 7700",2.2},{"RX 7600",1.4},{"RX 6900",2.2},{"RX 6800",1.8},{"RX 6700",1.3},
 {"RX 6600",.9},{"RX 6500",.56},{"RX 5700",.94},{"RX 5600",.7},{"RX 5500",.5},{"RX Vega",1.0},{"RX 580",.6},{"RX 570",.5},
 {"navi14",.6},{"890M",.65},{"780M",.5},{"760M",.3},{"680M",.3},{"660M",.2},{"Radeon Graphics",.3},{"Vega",.15},
 /* Intel */
 {"Arc(TM) A770",1.5},{"Arc(TM) A750",1.3},{"Arc(TM) A580",.95},{"Arc(TM) A380",.35},{"Arc(TM) B580",1.2},{"Arc(TM) B570",1.1},
 {"Arc(TM) Graphics",.3},{"Iris(R) Xe",.18},{"Iris(R) Plus",.1},{"UHD Graphics",.05},{"HD Graphics",.03},
 {NULL,0}
};
static double bh_gpu_score(const char*r){
 const char*e=getenv("NCZ_BLACKHOLE_GPU_SCORE");
 if(e&&*e){double v=atof(e);if(v>0)return v;}
 if(!r||!*r)return 0;
 for(int i=0;BH_GPU_SCORES[i].name;i++)if(strcasestr(r,BH_GPU_SCORES[i].name))return BH_GPU_SCORES[i].score;
 return 0;
}
/* Whether the GPU is rated for both engines. The measured frame time decides
 * the rest (bh_engine_fast). An unlisted GPU counts unless its class is weak. */
#define BH_FAST_SCORE .45
static int bh_gpu_capable(void){
 double score=bh_gpu_score((const char*)glGetString(GL_RENDERER));
 return score>0?score>=BH_FAST_SCORE:strcmp(ncz_gpu_class_current(),"weak")!=0;
}
/* Milliseconds per million pixels on the M1 Max; 0 = unknown scene. */
static double bh_scene_cost(const char*scene){
 static const struct{const char*n;double k;}t[]={{"single",12.},{"galaxy-zoom",30.},{"quasar",40.},{"merger",81.},{"binary",91.},
  {"tidal-disruption",100.},{"three-body",107.},{"pulsar",12.},{"magnetar",12.},
  {"xray-binary",12.},{"precessing-jets",12.},{"colliding-winds",12.},{"wormhole",30.},{"birth-collapse",96.},{"birth-neutron",110.},
  {"supernova-remnant",12.},{"type-ia",12.},{"core-collapse",12.},{"grb",12.},{"grb-far",12.},{NULL,0}};
 if(bh_quasar_pace())return 9.;  /* one surface instead of the folded gas */
 for(int i=0;t[i].n;i++)if(!strcmp(scene,t[i].n))return t[i].k;
 return 0;
}
/* 18 fps reads as smooth for this slow camera; the display refreshes at its own rate. */
#if defined(__APPLE__) && defined(NCZ_SDL)
#define BH_TARGET_FPS 30.   /* start where the scene is smooth; the work-time control raises it from there */
#else
#define BH_TARGET_FPS 18.
#endif
#define BH_FLOOR_MPIX (960.*540./1e6)
/* Largest frame, in millions of pixels, this GPU draws at the target rate; 0 = no opinion. */
static double bh_scene_max_mpix(const char*renderer,const char*scene){
 double s=bh_gpu_score(renderer),k=bh_scene_cost(scene);
 if(s<=0||k<=0)return 0;
 return (1000./BH_TARGET_FPS)*s/k;
}
static int bh_pool_blocked(const char*renderer,const char*name){
 return bh_scene_is_heavy(renderer,name)||
  (bh_cells_only(bh_scene_id(name))&&(bh_cells_lost()||!strcmp(ncz_opts_get(&g_o,"render"),"raymarch")))|| /* cells only */
  /* Traced only: not in the rotation until its ray marcher is built. */
  (bbg_enabled()&&!strcmp(name,"wormhole")&&!bh_scene_ready(BH_QUAD_VS,BH_SC_WORMHOLE));
}
static const char*bh_pick_random_scene(uint32_t seed,char*out,size_t n){
 const char*renderer=(const char*)glGetString(GL_RENDERER);if(!renderer)renderer="";
 const char*skip=getenv("NCZ_BLACKHOLE_SCENE_LAST");
 const char*sc_env=getenv("NCZ_BLACKHOLE_SCENES");
 (void)sc_env;
 /* Every scene is offered on every GPU: the render-scale controller lowers the resolution to hold the frame rate. */
 const char*ok[BH_RANDOM_POOL_N];int heavy[BH_RANDOM_POOL_N],allowed;
 /* A preset is a look here (one with a scene never gets this far): only scenes that can wear it. */
 int pool=*ncz_opts_get(&g_o,"preset")?BH_RANDOM_LOOKS_N:BH_RANDOM_POOL_N;
 for(int i=0;i<pool;i++)heavy[i]=bh_pool_blocked(renderer,BH_RANDOM_POOL[i]);
 int k=bh_scene_pool(BH_RANDOM_POOL,pool,heavy,skip,ok,&allowed);
 if(!k){snprintf(out,n,"single");return out;}
 /* Rotation stops only when this GPU allows fewer than two scenes in total;
  * with exactly two allowed, excluding the last leaves one and the next pick
  * is the other one, so the two alternate. */
 if(allowed<2)g_bh_scene_rotate_s=0.;
 /* Drop recently shown scenes while enough others remain: at most k-2 of them, so two or more stay to choose from. */
 char hist[BH_HIST_N][32];int hn=bh_scene_history(hist);
 const char*fresh[BH_RANDOM_POOL_N];int fk=0;
 for(int i=0;i<k;i++){
  int seen=0;
  for(int j=hn>k-2?hn-(k-2>0?k-2:0):0;j<hn;j++)if(!strcmp(hist[j],ok[i]))seen=1;
  if(!seen)fresh[fk++]=ok[i];
 }
 if(fk>=2||(fk==1&&k==1)){memcpy(ok,fresh,(size_t)fk*sizeof ok[0]);k=fk;}
 /* SplitMix64 over the launch seed (or, with none, a clock/pid mix), then Lemire's multiply-shift range
  * reduction with rejection, so every candidate is equally likely. A fixed seed still picks the same scene. */
 uint64_t x=seed?(uint64_t)seed:((uint64_t)time(NULL)<<32)^((uint64_t)getpid()<<16)^(uint64_t)clock();
 uint32_t r,z;
 {
  x+=0x9e3779b97f4a7c15ull;uint64_t m=x;m=(m^(m>>30))*0xbf58476d1ce4e5b9ull;m=(m^(m>>27))*0x94d049bb133111ebull;m^=m>>31;
  r=(uint32_t)(m>>32);
  uint64_t prod=(uint64_t)r*(uint64_t)k;uint32_t low=(uint32_t)prod;
  if(low<(uint32_t)k){
   uint32_t t=(uint32_t)(-(uint32_t)k)%(uint32_t)k;
   while(low<t){
    x+=0x9e3779b97f4a7c15ull;m=x;m=(m^(m>>30))*0xbf58476d1ce4e5b9ull;m=(m^(m>>27))*0x94d049bb133111ebull;m^=m>>31;
    r=(uint32_t)(m>>32);prod=(uint64_t)r*(uint64_t)k;low=(uint32_t)prod;
   }
  }
  z=(uint32_t)(prod>>32);
 }
 snprintf(out,n,"%s",ok[z]);
 bh_scene_history_add(out);
 fprintf(stderr,"[diag] blackhole scene=random picked %s from %d candidate(s)\n",out,k);
 return out;
}
/* The render scale this scene starts at on this GPU and display; 0 = no opinion. The controller refines it. */
double ncz_hack_scene_start_scale(int nw,int nh){
 const char*e=getenv("NCZ_BLACKHOLE_SCENES");
 if(e&&!strcasecmp(e,"all"))return 0;
 const char*r=(const char*)glGetString(GL_RENDERER);
 double mp=bh_scene_max_mpix(r,g_bh_scene_name);
 if(mp<=0||nw<2||nh<2)return 0;
 double native=(double)nw*(double)nh/1e6;
 if(mp>=native)return 1.0;
 double sc=sqrt(mp/native);
 fprintf(stderr,"[diag] blackhole scene %s on this GPU: about %.2f Mpix at %.0f fps, starting at render scale %.3f\n",g_bh_scene_name,mp,BH_TARGET_FPS,sc);
 return sc;
}
/* A new scene needs a new process, which the Windows program cannot start in
 * its place: there each start picks one scene and keeps it. */
static int bh_can_restart(void){
#ifdef _WIN32
 return 0;
#else
 return ncz_harness_relaunch!=NULL;
#endif
}
/* A scene with no ray-marched view lost its renderer in mid-run: start again
 * on another scene, so the screen saver does not quit. */
static void bh_replace_cells_scene(void){
 setenv("NCZ_BLACKHOLE_SCENE_LAST",BH_CELLS_LOST,1);
 bh_engine_export(now());
 if(bh_can_restart()&&ncz_harness_relaunch())return; /* deferred by the host */
 /* The lock feed cannot re-exec: a clean exit makes it start a fresh one. */
 ncz_harness_die(getenv("NCZ_FEED_SOCKET")?0:1);
}
static void bh_scene_watch(double dt_ms){
 static double elapsed_s;static int slow_run,done;
 if(g_heat.level>=BHT_WARM||g_heat.voxel||!g_bh_scene_random||done||!bh_can_restart())return;
 elapsed_s+=dt_ms/1000.;
 if(slow_run>=0)slow_run=dt_ms>80.?slow_run+1:0;
 /* On auto a scene too heavy to ray march goes to the cells instead of away. */
 if(slow_run>=40&&elapsed_s>6.&&g_engine.mode==BHE_RAYMARCH){
  const char*renderer=(const char*)glGetString(GL_RENDERER);
  /* Already listed, so it was offered because every scene is: leaving it early would only hurry from one slow scene to the next. */
  if(renderer&&bh_scene_is_heavy(renderer,g_bh_scene_name)){slow_run=-1;return;}
  fprintf(stderr,"[diag] blackhole scene %s is too heavy for this GPU (frames over 80 ms); skipping it from now on\n",g_bh_scene_name);
  if(renderer)bh_scene_mark_heavy(renderer,g_bh_scene_name);
  done=1;setenv("NCZ_BLACKHOLE_SCENE_LAST",g_bh_scene_name,1);bh_engine_export(now());if(!ncz_harness_relaunch()&&getenv("NCZ_FEED_SOCKET"))ncz_harness_die(0);return;
 }
 if(g_bh_scene_rotate_s>0.&&elapsed_s>=g_bh_scene_rotate_s){
  fprintf(stderr,"[diag] blackhole scene rotation after %.0f s\n",elapsed_s);
  done=1;setenv("NCZ_BLACKHOLE_SCENE_LAST",g_bh_scene_name,1);
  bh_engine_export(now());
  /* Under the lock feed the process cannot re-exec itself: exit cleanly and the feed starts a fresh one (new scene, new seed). */
  if(!ncz_harness_relaunch()&&getenv("NCZ_FEED_SOCKET"))ncz_harness_die(0);
 }
}
/* The same for the cells, about once a second: the scene rotation, and the
 * return to the ray marcher once the dwell is over and the machine is cool.
 * A return is a fresh start where the harness can give one (a new scene when
 * they rotate); otherwise the loaded ray marcher takes over in place. */
static void bh_voxel_watch(State*s,double tn){
 static double first,last,prev;static int done;
 if(first<=0.)first=tn;
 /* After a frame-rate switch the cells are timed against the ray marcher
  * they replaced: which is cheaper depends on the scene and on the GPU. */
 if(prev>0.&&bh_engine_cells(&g_engine,tn,g_cells.p.gpu_ms>0.&&!g_cells.p.no_timer?g_cells.p.gpu_ms:(tn-prev)*1000.)) /* not the wait for a steady 30 */
  fprintf(stderr,"[engine] blackhole cells no faster in scene=%s: %.1f ms against %.1f ms ray marched\n",
   g_bh_scene_name,g_engine.cell_ms,g_engine.ray_ms);
 prev=tn;
 if(done||g_cap.on||tn-last<1.)return;
 last=tn;
 bh_build_poll();
 int rotates=g_bh_scene_random&&g_bh_scene_rotate_s>0.&&bh_can_restart();
 int rotate=rotates&&tn-first>=g_bh_scene_rotate_s;
 BhHeat level=g_heat.level;
 if(g_engine.why==BHE_WHY_HEAT&&g_heat.observed==BHT_UNKNOWN)level=BHT_UNKNOWN;
 int back=bh_engine_return(&g_engine,tn,level,rotate?1:rotates?0:-1);
#ifndef BH_TOUCH_VIEW   /* the app does it, when the scene's event has ended */
 if(g_ray_ready&&g_ray_awaited&&bh_can_restart()){g_ray_awaited=0;back=1;}
#endif
 if(!rotate&&!back)return;
 BhEngine drawing=g_engine;
 if(back){
  g_engine.voxel=0;g_engine.why=BHE_WHY_COOL;g_engine.since=tn;g_heat.voxel=0;
  bh_engine_report(tn,g_bh_scene_name);
 }else bh_engine_export(tn);
 if(rotate){
  fprintf(stderr,"[diag] blackhole scene rotation after %.0f s\n",tn-first);
  setenv("NCZ_BLACKHOLE_SCENE_LAST",g_bh_scene_name,1);
 }
 if(ncz_harness_relaunch){
  done=1;
  if(ncz_harness_relaunch()){
   /* SDL may defer exec until Settings closes. Keep drawing with the
    * loaded engine while the exported state awaits the replacement. */
   g_engine=drawing;
   return;
  }
  if(getenv("NCZ_FEED_SOCKET")){ncz_harness_die(0);return;}
  done=0;
 }
 if(!back)return;
 if(s->program){s->prev_t=0.;first=0.;prev=0.;return;}
 /* Nothing to return to in this process: stay on the cells. */
 g_engine.voxel=1;g_engine.why=BHE_WHY_HELD;
 bh_engine_export(tn);
}
static void bh_budget_frame(double dt_ms){
 if(bh_pinned()){g_bh_step_clamp=1.f;g_bh_budget_trips=0;return;}
 if(dt_ms>100.){
  g_bh_budget_trips++;g_bh_good_frames=0;
  g_bh_step_clamp=g_bh_step_clamp>.4f?g_bh_step_clamp*.5f:.2f;
  fprintf(stderr,"[diag] blackhole budget trip %d: frame %.0f ms, step clamp %.2f%s\n",g_bh_budget_trips,dt_ms,g_bh_step_clamp,
          g_bh_budget_trips==3?", thinning the small fragments and drawing in bands":"");
 }else if(dt_ms<34.&&++g_bh_good_frames>=600){
  g_bh_good_frames=0;
  if(g_bh_step_clamp<1.f){g_bh_step_clamp*=1.25f;if(g_bh_step_clamp>1.f)g_bh_step_clamp=1.f;}
 }
}
static int bh_taa_enabled(void){
 if(bh_lite()&&strcmp(ncz_opts_get(ncz_harness_opts()?ncz_harness_opts():&g_o,"taa"),"on"))return 0;
 const ncz_opts *options=ncz_harness_opts();
 if(!options)return 0;
 const char *v=ncz_opts_get(options,"taa"),*tier=ncz_gpu_class_current();
 return !strcmp(v,"on")||(!strcmp(v,"auto")&&tier&&(!strcmp(tier,"mid")||!strcmp(tier,"weak")));
}
double ncz_hack_scale_floor(void){
#if defined(__APPLE__) && defined(NCZ_SDL)
 /* Keep at least a 1080p source on a 4K Mac. An explicit smaller
  * render budget still wins, as do the separate thermal limits. */
 if(ncz_cfg_scale_auto())return fmin(.5,ncz_cfg_render_scale());
#endif
 return bh_taa_enabled()?.25:NCZ_RENDER_SCALE_MIN;
}
static int bh_taa_begin(State*s,int w,int h,int fp){
 BhTaa*t=&s->taa;
 if(g_heat.level>=BHT_WARM){t->valid=0;return 0;}
 if(!bh_taa_enabled())return 0;
 if(!t->program){
  const char *vs="#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}";
  GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,bh_taa_fs);
  if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return 0;}
  t->program=glCreateProgram();glAttachShader(t->program,v);glAttachShader(t->program,f);glLinkProgram(t->program);
  glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(t->program,GL_LINK_STATUS,&ok);
  if(!ok){glDeleteProgram(t->program);t->program=0;return 0;}
  glUseProgram(t->program);
  glUniform1i(glGetUniformLocation(t->program,"currentFrame"),0);
  glUniform1i(glGetUniformLocation(t->program,"historyFrame"),1);
  t->size=glGetUniformLocation(t->program,"size");t->delta=glGetUniformLocation(t->program,"jitterDelta");
  t->valid_loc=glGetUniformLocation(t->program,"valid");t->shutter=glGetUniformLocation(t->program,"shutter");
  glGenFramebuffers(1,&t->fbo);glGenTextures(1,&t->current);glGenTextures(1,&t->history);glGenTextures(1,&t->next);
 }
 glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);
 if(t->w!=w||t->h!=h||t->fp!=fp){
  GLuint tex[]={t->current,t->history,t->next};
  t->ready=1;glActiveTexture(GL_TEXTURE0);
  for(int i=0;i<3;i++){glBindTexture(GL_TEXTURE_2D,tex[i]);
   if(fp)glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_HALF_FLOAT,NULL);
   else glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
   glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex[i],0);
   if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)t->ready=0;}
  t->w=w;t->h=h;t->valid=0;t->fp=fp;
 }
 if(t->ready)glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t->current,0);
 return t->ready;
}
static void bh_taa_end(State*s,GLuint target,double time,float jx,float jy){
 BhTaa*t=&s->taa;
 glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);
 glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t->next,0);glUseProgram(t->program);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,t->current);
 glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,t->history);
 glUniform2f(t->size,t->w,t->h);
 glUniform2f(t->delta,jx-t->jitter[0],jy-t->jitter[1]);
 int valid=t->valid&&time>t->time&&time-t->time<.25&&s->cycle_k==t->cycle&&s->last_fade>.99;
 glUniform1f(t->valid_loc,valid);
 glUniform1f(t->shutter,ncz_opts_get_float(&g_o,"shutter")/360.);
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 glDrawArrays(GL_TRIANGLES,0,6);
 GLuint old=t->history;t->history=t->next;t->next=old;
 /* The destination may be floating point or multisampled: present the resolved
  * history rather than copying the destination back into an RGBA8 texture. */
 glBindFramebuffer(GL_FRAMEBUFFER,target);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,t->history);
 glUniform1f(t->valid_loc,0.f);
 glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
 t->valid=1;t->time=time;t->cycle=s->cycle_k;t->jitter[0]=jx;t->jitter[1]=jy;t->frame++;
}
static int bh_film_begin(State*s,int w,int h){
 /* The voxel path has no quad buffer or scene program, and the live voxel
  * frame has no flight optics, so a capture must not add them either. */
 if(s->voxel_active || !bh_flight_active() || (ncz_opts_get_float(&g_o,"flight-glare")==0 && ncz_opts_get_float(&g_o,"anamorphic")==0 && ncz_opts_get_float(&g_o,"edge-ca")==0))return 0;
 if(!s->film_program){
  GLuint v=comp(GL_VERTEX_SHADER,"#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}"),f=comp(GL_FRAGMENT_SHADER,bh_flight_film_fs);
  if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return 0;}
  s->film_program=glCreateProgram();glAttachShader(s->film_program,v);glAttachShader(s->film_program,f);glLinkProgram(s->film_program);
  glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(s->film_program,GL_LINK_STATUS,&ok);
  if(!ok){glDeleteProgram(s->film_program);s->film_program=0;return 0;}
  glGenTextures(1,&s->film_tex);glGenFramebuffers(1,&s->film_fbo);
 }
 if(s->film_w!=w||s->film_h!=h){
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,s->film_tex);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glBindFramebuffer(GL_FRAMEBUFFER,s->film_fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->film_tex,0);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_HALF_FLOAT,NULL);
  s->film_ready=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
  if(!s->film_ready){
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
   s->film_ready=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
  }
  s->film_w=w;s->film_h=h;
 }else if(s->film_ready)glBindFramebuffer(GL_FRAMEBUFFER,s->film_fbo);
 return s->film_ready;
}
static void bh_film_end(State*s,GLuint target){
 glBindFramebuffer(GL_FRAMEBUFFER,target);glUseProgram(s->film_program);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,s->film_tex);
 glUniform1i(glGetUniformLocation(s->film_program,"source"),0);
 glUniform2f(glGetUniformLocation(s->film_program,"size"),s->film_w,s->film_h);
 glUniform4f(glGetUniformLocation(s->film_program,"optics"),ncz_opts_get_float(&g_o,"flight-glare"),ncz_opts_get_float(&g_o,"anamorphic"),ncz_opts_get_float(&g_o,"edge-ca"),0);
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);
 glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);glUseProgram(0);
}
static int bh_meter_tick(State*s,double t,double *dt){
 if(!ncz_opts_get_bool(&g_o,"adapt"))return 0;
 if(s->meter_started&&t>=s->meter_time&&t-s->meter_time<.5)return 0;
 *dt=s->meter_gain>0&&t>=s->meter_time?t-s->meter_time:.5;
 s->meter_time=t;s->meter_started=1;
 return 1;
}
static void bh_meter_update(State*s,float mean,double dt){
 s->meter_gain=bh_meter_step(s->meter_gain>0?s->meter_gain:1,mean,dt);
}
static void bh_meter_frame(State*s,int w,int h,double t){
 double dt;
 if(w<=0||h<=0||!bh_meter_tick(s,t,&dt))return;
 GLint vp[4],read,draw;
 glGetIntegerv(GL_VIEWPORT,vp);
 int x=fmax(0,vp[0]),y=fmax(0,vp[1]);
 int right=fmin(w,(double)vp[0]+vp[2]),top=fmin(h,(double)vp[1]+vp[3]);
 if(right<=x||top<=y)return;
 glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
 glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
 if(!s->meter_fbo){
  GLint rb;
  glGetIntegerv(GL_RENDERBUFFER_BINDING,&rb);
  glGenRenderbuffers(1,&s->meter_rb);
  glBindRenderbuffer(GL_RENDERBUFFER,s->meter_rb);
  glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,4,4);
  glGenFramebuffers(1,&s->meter_fbo);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->meter_fbo);
  glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,s->meter_rb);
  glBindRenderbuffer(GL_RENDERBUFFER,(GLuint)rb);
 }else glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->meter_fbo);
 if(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
  GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
  glDisable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)draw);
  glBlitFramebuffer(x,y,right,top,0,0,4,4,GL_COLOR_BUFFER_BIT,GL_NEAREST);
  if(scissor)glEnable(GL_SCISSOR_TEST);
  unsigned char px[4*4*4];
  if(glGetError()==GL_NO_ERROR){
   glBindFramebuffer(GL_READ_FRAMEBUFFER,s->meter_fbo);
   if(bh_read_pixels(0,0,4,4,GL_UNSIGNED_BYTE,px))
    bh_meter_update(s,bho_grid_luminance(px,4,4),dt);
  }
 }
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)draw);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read);
}
static double bh_beam_frame_sigma(State*s,int h){
 if(s->observer_R<=1. || s->observer_lens<=0.)return 0.;
 double r=s->observer_R;
 double sine=fmin(2.598076211353316*sqrt(1.-1./r)/r,1.-1e-9);
 return bh_beam_sigma(s->beam_fwhm,h*s->observer_lens*sine/sqrt(1.-sine*sine),s->beam_uas);
}

static int bh_beam_begin(State*s,int w,int h,GLenum format){
 if(!s->beam_uas)return 0;
 if(!s->beam_program){
  static const char *vs="#version 300 es\n"
   "void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(2.*p-1.,0.,1.);}";
  char fs[1024];
  snprintf(fs,sizeof fs,"#version 300 es\nprecision highp float;precision highp int;"
   "uniform highp sampler2D image;uniform ivec2 axis;uniform int radius;"
   "uniform float weight[%d];out vec4 color;"
   "ivec2 reflectPixel(ivec2 p,ivec2 n){p=max(p,-1-p)%%(2*n);return min(p,2*n-1-p);}"
   "void main(){ivec2 p=ivec2(gl_FragCoord.xy),n=textureSize(image,0);"
   "color=weight[0]*texelFetch(image,p,0);for(int i=1;i<=radius;i++){"
   "ivec2 d=i*axis;color+=weight[i]*(texelFetch(image,reflectPixel(p+d,n),0)"
   "+texelFetch(image,reflectPixel(p-d,n),0));}}",BH_BEAM_RADIUS+1);
  GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs);
  if(v&&f){
   s->beam_program=glCreateProgram();glAttachShader(s->beam_program,v);
   glAttachShader(s->beam_program,f);glLinkProgram(s->beam_program);
   GLint linked;glGetProgramiv(s->beam_program,GL_LINK_STATUS,&linked);
   if(!linked){glDeleteProgram(s->beam_program);s->beam_program=0;}
  }
  if(v)glDeleteShader(v);
  if(f)glDeleteShader(f);
  if(!s->beam_program){
   s->beam_uas=0;fprintf(stderr,"blackhole: EHT beam shader unavailable\n");return 0;
  }
  glGenFramebuffers(2,s->beam_fbo);glGenTextures(2,s->beam_tex);
 }
 if(w==s->beam_w&&h==s->beam_h&&s->beam_format==format)return 1;
 glActiveTexture(GL_TEXTURE0);
 for(int i=0;i<2;i++){
  glBindTexture(GL_TEXTURE_2D,s->beam_tex[i]);
  GLenum type=format==GL_RGBA8?GL_UNSIGNED_BYTE:format==GL_RGBA16F?GL_HALF_FLOAT:GL_FLOAT;
  glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,GL_RGBA,type,NULL);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER,s->beam_fbo[i]);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->beam_tex[i],0);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
   if(format!=GL_RGBA8)return bh_beam_begin(s,w,h,GL_RGBA8);
   s->beam_uas=0;fprintf(stderr,"blackhole: EHT beam framebuffer unavailable\n");return 0;
  }
 }
 s->beam_w=w;s->beam_h=h;s->beam_format=format;
 return 1;
}

static void bh_beam_end(State*s,GLuint target,int h,double bt,int exact){
 if(exact||!s->beam_observed||bt<s->beam_probe_at||bt-s->beam_probe_at>=.25){
  bh_observer_query(s);s->beam_probe_at=bt;s->beam_observed=1;
 }
 float weight[BH_BEAM_RADIUS+1];
 int r=bh_beam_kernel(bh_beam_frame_sigma(s,h),weight);
 GLuint p=s->beam_program;
 glUseProgram(p);glActiveTexture(GL_TEXTURE0);
 glUniform1i(glGetUniformLocation(p,"image"),0);
 glUniform1i(glGetUniformLocation(p,"radius"),r);
 glUniform1fv(glGetUniformLocation(p,"weight[0]"),r+1,weight);
 GLint axis=glGetUniformLocation(p,"axis");
 for(int i=0;i<2;i++){
  glBindFramebuffer(GL_FRAMEBUFFER,i?target:s->beam_fbo[1]);
  glBindTexture(GL_TEXTURE_2D,s->beam_tex[i]);glUniform2i(axis,1-i,i);
  glDrawArrays(GL_TRIANGLES,0,3);
 }
 glUseProgram(s->program);
}

static int bh_beam_capture_cpu(State*s,float *rgb,int w,int h){
 bh_observer_query(s);
 float weight[BH_BEAM_RADIUS+1];
 int r=bh_beam_kernel(bh_beam_frame_sigma(s,h),weight);
 if(!r)return 1;
 float *scratch=malloc((size_t)w*h*3*sizeof(*scratch));
 if(!scratch)return 0;
 for(int axis=0;axis<2;axis++){
  const float *src=axis?scratch:rgb;
  float *dst=axis?rgb:scratch;
  for(int y=0;y<h;y++)for(int x=0;x<w;x++)for(int c=0;c<3;c++){
   size_t i=3*((size_t)y*w+x)+c;
   float value=weight[0]*src[i];
   for(int k=-r;k<=r;k++){
    if(!k)continue;
    int xx=axis?x:bh_beam_reflect(x+k,w),yy=axis?bh_beam_reflect(y+k,h):y;
    value+=weight[abs(k)]*src[3*((size_t)yy*w+xx)+c];
   }
   dst[i]=value;
  }
 }
 free(scratch);
 return 1;
}

/* ---- cinematic post (FB1639) -------------------------------------------
 * Opt-in HDR path. The scene writes linear radiance through the shader's
 * existing capture branch (dither < 0), a 6-level Karis-weighted bloom chain
 * is built from that buffer, and one composite program applies exposure,
 * bloom, the selected tone map, the grade and the presentation fade. No post
 * program is compiled, no target allocated and no pixel read back unless a
 * post option is set, so the default render, the program-binary cache and the
 * first-run compile time are what they were. A float target that the driver
 * cannot render to (no EXT_color_buffer_float / _half_float, or an incomplete
 * framebuffer) falls back to the legacy path for the whole launch. */
#define BH_POST_AW 64
#define BH_POST_AH 36
static int bh_post_floats(void){
 const char *e=(const char*)glGetString(GL_EXTENSIONS);
 if(!e)return 0;
 return strstr(e,"EXT_color_buffer_float")!=NULL||strstr(e,"EXT_color_buffer_half_float")!=NULL;
}
static GLuint bh_post_program(const char*fs){
 const char *vs="#version 300 es\nlayout(location=0) in vec2 p;void main(){gl_Position=vec4(p,0,1);}";
 GLuint v=comp(GL_VERTEX_SHADER,vs),f=comp(GL_FRAGMENT_SHADER,fs);
 if(!v||!f){if(v)glDeleteShader(v);if(f)glDeleteShader(f);return 0;}
 GLuint p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
 glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);
 if(!ok){glDeleteProgram(p);return 0;}
 return p;
}
static void bh_post_draw(State*s){
 glBindBuffer(GL_ARRAY_BUFFER,s->vbo);glEnableVertexAttribArray(0);
 glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);glDrawArrays(GL_TRIANGLES,0,6);
 glDisableVertexAttribArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
}
static void bh_post_target(GLuint*tex,GLuint*fbo,int w,int h){
 if(*tex)glDeleteTextures(1,tex);
 glGenTextures(1,tex);glBindTexture(GL_TEXTURE_2D,*tex);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_HALF_FLOAT,NULL);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 if(!*fbo)glGenFramebuffers(1,fbo);
 glBindFramebuffer(GL_FRAMEBUFFER,*fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,*tex,0);
}
static int bh_post_ready(State*s,int w,int h){
 BhPost*p=&s->post;
 if(!g_b.post)return 0;
 if(p->refused)return 0;
 if(!bh_post_floats()){
  p->refused=1;
  fprintf(stderr,"blackhole: cinematic post needs EXT_color_buffer_float or EXT_color_buffer_half_float; keeping the legacy path\n");
  return 0;
 }
 if(!p->program){
  p->program=bh_post_program(bh_post_composite_fs);
  p->down=bh_post_program(bh_post_down_fs);
  p->up=bh_post_program(bh_post_up_fs);
  p->luma_program=bh_post_program(bh_post_luma_fs);
  if(!p->program||!p->down||!p->up||!p->luma_program){
   fprintf(stderr,"blackhole: cinematic post shader failed to build; keeping the legacy path\n");
   p->refused=1;return 0;
  }
 }
 if(w<1)w=1;if(h<1)h=1;
 if(p->ready&&p->w==w&&p->h==h)return 1;
 p->ready=0;
 int fw=w,fh=h;
 for(int i=0;i<BH_POST_LEVELS;i++){
  fw=fw>1?fw/2:1;fh=fh>1?fh/2:1;
  p->level_w[i]=fw;p->level_h[i]=fh;
 }
 /* Half float first (rgba16f is colour-renderable on every GLES3.1 desktop
  * and on the Mali class); fp32 only where 16F is not renderable. */
 if(!p->hdr_tex)glGenTextures(1,&p->hdr_tex);
 if(!p->hdr_fbo)glGenFramebuffers(1,&p->hdr_fbo);
 glBindTexture(GL_TEXTURE_2D,p->hdr_tex);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_HALF_FLOAT,NULL);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 glBindFramebuffer(GL_FRAMEBUFFER,p->hdr_fbo);
 glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,p->hdr_tex,0);
 int ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
 if(!ok){
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,w,h,0,GL_RGBA,GL_FLOAT,NULL);
  ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
 }
 if(!ok){
  fprintf(stderr,"blackhole: cinematic post float target incomplete; keeping the legacy path\n");
  p->refused=1;glBindFramebuffer(GL_FRAMEBUFFER,0);return 0;
 }
 for(int i=0;i<BH_POST_LEVELS;i++){
  bh_post_target(&p->level_tex[i],&p->level_fbo[i],p->level_w[i],p->level_h[i]);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
   fprintf(stderr,"blackhole: cinematic post bloom level %d incomplete; keeping the legacy path\n",i);
   p->refused=1;glBindFramebuffer(GL_FRAMEBUFFER,0);return 0;
  }
 }
 if(!p->luma_tex)glGenTextures(1,&p->luma_tex);
 glBindTexture(GL_TEXTURE_2D,p->luma_tex);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,BH_POST_AW,BH_POST_AH,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
 if(!p->luma_fbo)glGenFramebuffers(1,&p->luma_fbo);
 glBindFramebuffer(GL_FRAMEBUFFER,p->luma_fbo);
 glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,p->luma_tex,0);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
  fprintf(stderr,"blackhole: cinematic post exposure target incomplete; keeping the legacy path\n");
  p->refused=1;glBindFramebuffer(GL_FRAMEBUFFER,0);return 0;
 }
 if(!p->pbo[0]){
  glGenBuffers(2,p->pbo);
  for(int i=0;i<2;i++){glBindBuffer(GL_PIXEL_PACK_BUFFER,p->pbo[i]);
   glBufferData(GL_PIXEL_PACK_BUFFER,(GLsizeiptr)BH_POST_AW*BH_POST_AH*4,NULL,GL_STREAM_READ);}
  glBindBuffer(GL_PIXEL_PACK_BUFFER,0);p->luma_valid=0;p->pbo_i=0;
 }
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 if(p->exposure<=0.f)p->exposure=1.f;
 p->exposure_at=now();
 p->w=w;p->h=h;p->ready=1;
 return 1;
}
static void bh_post_bloom(State*s){
 BhPost*p=&s->post;
 glUseProgram(p->down);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,p->hdr_tex);
 glUniform1i(glGetUniformLocation(p->down,"source"),0);
 glUniform2f(glGetUniformLocation(p->down,"size"),(float)p->w,(float)p->h);
 glUniform2f(glGetUniformLocation(p->down,"dst_size"),(float)p->level_w[0],(float)p->level_h[0]);
 glUniform1i(glGetUniformLocation(p->down,"karis"),1);
 glBindFramebuffer(GL_FRAMEBUFFER,p->level_fbo[0]);glViewport(0,0,p->level_w[0],p->level_h[0]);
 bh_post_draw(s);
 for(int i=1;i<BH_POST_LEVELS;i++){
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,p->level_tex[i-1]);
  glUniform2f(glGetUniformLocation(p->down,"size"),(float)p->level_w[i-1],(float)p->level_h[i-1]);
  glUniform2f(glGetUniformLocation(p->down,"dst_size"),(float)p->level_w[i],(float)p->level_h[i]);
  glUniform1i(glGetUniformLocation(p->down,"karis"),0);
  glBindFramebuffer(GL_FRAMEBUFFER,p->level_fbo[i]);glViewport(0,0,p->level_w[i],p->level_h[i]);
  bh_post_draw(s);
 }
 /* Add the coarse levels back into the finer ones with a 9-tap tent. */
 glUseProgram(p->up);
 glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);
 for(int i=BH_POST_LEVELS-1;i>0;i--){
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,p->level_tex[i]);
  glUniform1i(glGetUniformLocation(p->up,"source"),0);
  glUniform2f(glGetUniformLocation(p->up,"size"),(float)p->level_w[i-1],(float)p->level_h[i-1]);
  glUniform2f(glGetUniformLocation(p->up,"dst_size"),(float)p->level_w[i-1],(float)p->level_h[i-1]);
  glUniform1f(glGetUniformLocation(p->up,"weight"),1.f);
  glBindFramebuffer(GL_FRAMEBUFFER,p->level_fbo[i-1]);glViewport(0,0,p->level_w[i-1],p->level_h[i-1]);
  bh_post_draw(s);
 }
 glDisable(GL_BLEND);
}
/* Exposure from a 256-bin log-luminance histogram: the median sits at the
 * 0.18 key and the brightest 0.5 percent is held under 4.0, which is what the
 * tone map can still roll off. Smoothed over time unless dt is huge (capture). */
static float bh_post_exposure_from(const int*hist,int n,float prev,double dt){
 long total=0;
 for(int i=0;i<256;i++)total+=hist[i];
 if(n<=0||total<=0)return prev>0.f?prev:1.f;
 long want50=(long)((double)total*.5),want995=(long)((double)total*.995);
 long acc=0;int b50=255,b995=255;
 for(int i=0;i<256;i++){
  acc+=hist[i];
  if(b50==255&&acc>=want50)b50=i;
  if(acc>=want995){b995=i;break;}
 }
 float l50=exp2f(-14.f+20.f*(float)b50/255.f);
 float l995=exp2f(-14.f+20.f*(float)b995/255.f);
 float target=.18f/fmaxf(l50,1e-5f);
 target=fminf(target,4.f/fmaxf(l995,1e-6f));
 target=fmaxf(fminf(target,8.f),.05f);
 if(prev<=0.f||dt<=0.||dt>10.)return target;
 float a=1.f-expf(-(float)dt/.45f);
 if(a>1.f)a=1.f;if(a<.02f)a=.02f;
 return exp2f(log2f(prev)*(1.f-a)+log2f(target)*a);
}
static float bh_post_exposure_cpu(const float*acc,int w,int h,float prev,double dt){
 int hist[256]={0};
 long n=(long)w*h;
 if(!n)return prev>0.f?prev:1.f;
 for(long i=0;i<n;i++){
  float L=.2126f*acc[3*i]+.7152f*acc[3*i+1]+.0722f*acc[3*i+2];
  if(!isfinite(L)||L<0.f)L=0.f;
  float t=(log2f(fmaxf(L,1e-6f))+14.f)/20.f;
  int b=(int)(t*255.f+.5f);
  if(b<0)b=0;if(b>255)b=255;
  hist[b]++;
 }
 return bh_post_exposure_from(hist,(int)n,prev,dt);
}
static void bh_post_ae(State*s,double t){
 BhPost*p=&s->post;
 glBindFramebuffer(GL_FRAMEBUFFER,p->luma_fbo);glViewport(0,0,BH_POST_AW,BH_POST_AH);
 glUseProgram(p->luma_program);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,p->hdr_tex);
 glUniform1i(glGetUniformLocation(p->luma_program,"source"),0);
 glUniform2f(glGetUniformLocation(p->luma_program,"dst_size"),(float)BH_POST_AW,(float)BH_POST_AH);
 bh_post_draw(s);
 int cur=p->pbo_i&1,prev=(p->pbo_i+1)&1;
 glBindBuffer(GL_PIXEL_PACK_BUFFER,p->pbo[cur]);
 glReadPixels(0,0,BH_POST_AW,BH_POST_AH,GL_RGBA,GL_UNSIGNED_BYTE,0);
 glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
 /* The previous frame's bytes: the delay keeps the GPU from stalling on a
  * readback in the frame that wrote them. */
 if(p->luma_valid){
  glBindBuffer(GL_PIXEL_PACK_BUFFER,p->pbo[prev]);
  const unsigned char*px=(const unsigned char*)glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,(GLsizeiptr)BH_POST_AW*BH_POST_AH*4,GL_MAP_READ_BIT);
  if(px){
   int hist[256]={0};
   for(int i=0;i<BH_POST_AW*BH_POST_AH;i++)hist[px[4*i]]++;
   double dt=t-p->exposure_at;
   /* On a resize, exposure_at may be from the wrong clock domain (now() vs
    * simulation time). Reset it to the current t so dt is always sane. */
   if(dt<0.f||dt>10.f)p->exposure_at=t;
   p->exposure=bh_post_exposure_from(hist,BH_POST_AW*BH_POST_AH,p->exposure,t-p->exposure_at);
   glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
  }
  glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
 }
 p->exposure_at=t;p->luma_valid=1;p->pbo_i++;
}
static void bh_post_composite(State*s,GLuint target,int w,int h,float exposure,float fade,unsigned long frame,int dither){
 BhPost*p=&s->post;
 int bloom=p->bloom_on;
 glBindFramebuffer(GL_FRAMEBUFFER,target);glViewport(0,0,w,h);
 glUseProgram(p->program);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,p->hdr_tex);
 glUniform1i(glGetUniformLocation(p->program,"hdr"),0);
 glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,bloom?p->level_tex[0]:p->hdr_tex);
 glUniform1i(glGetUniformLocation(p->program,"bloomTex"),1);
 glUniform2f(glGetUniformLocation(p->program,"size"),(float)w,(float)h);
 glUniform1i(glGetUniformLocation(p->program,"tonemap"),g_b.tm_mode);
 glUniform1f(glGetUniformLocation(p->program,"exposure"),exposure);
 glUniform1f(glGetUniformLocation(p->program,"contrast"),s->v[21]);
 glUniform1f(glGetUniformLocation(p->program,"fade"),fade);
 glUniform1f(glGetUniformLocation(p->program,"grade"),g_b.grade);
 /* The chain already sums six blurred octaves, so the option's 0..3 gain is
  * scaled down to a fraction of the scene radiance: bloom=1 is a soft halo,
  * not a white-out. */
 glUniform1f(glGetUniformLocation(p->program,"bloomAmount"),bloom?g_b.bloom*.09f:0.f);
 glUniform1f(glGetUniformLocation(p->program,"frame"),(float)frame);
 glUniform1f(glGetUniformLocation(p->program,"dither"),dither?1.f:0.f);
 bh_post_draw(s);
 glActiveTexture(GL_TEXTURE0);
}
static void bh_post_frame(State*s,int w,int h,GLuint target,double t){
 BhPost*p=&s->post;
 p->bloom_on=g_b.bloom_mode;
 if(p->bloom_on)bh_post_bloom(s);
 if(g_b.ae_mode)bh_post_ae(s,t);else p->exposure=1.f;
 bh_post_composite(s,target,w,h,p->exposure,s->last_fade,p->frames++,1);
}
/* Capture-quality path: the accumulated linear radiance goes through the same
 * bloom and composite programs, so a capture shows the options as they render
 * live. Returns 0 (caller keeps the C display transform) if the chain cannot
 * run, so capture never breaks on a GPU without float targets. */
static int bh_post_capture(State*s,float*acc,int w,int h,GLuint target,int floats,unsigned long frame){
 if(!bh_post_ready(s,w,h))return 0;
 BhPost*p=&s->post;
 /* 64-row strips, the same bound the capture accumulator uses. */
 float*strip=malloc((size_t)w*64*4*sizeof(float));
 if(!strip)return 0;
 glBindTexture(GL_TEXTURE_2D,p->hdr_tex);
 for(int y=0;y<h;y+=64){
  int rows=h-y<64?h-y:64;
  for(int j=0;j<rows*w;j++){
   size_t k=(size_t)y*w+j;
   strip[4*j]=acc[3*k];strip[4*j+1]=acc[3*k+1];strip[4*j+2]=acc[3*k+2];strip[4*j+3]=1.f;
  }
  glTexSubImage2D(GL_TEXTURE_2D,0,0,y,w,rows,GL_RGBA,GL_FLOAT,strip);
 }
 p->bloom_on=g_b.bloom_mode;
 if(p->bloom_on)bh_post_bloom(s);
 float exposure=g_b.ae_mode?bh_post_exposure_cpu(acc,w,h,1.f,0.):1.f;
 glGetError();                                  /* clear any pre-existing error */
 bh_post_composite(s,target,w,h,exposure,1.f,frame,0);
 glBindFramebuffer(GL_READ_FRAMEBUFFER,target);
 if(glGetError()!=GL_NO_ERROR){free(strip);return 0;}
 for(int y=0;y<h;y+=64){
  int rows=h-y<64?h-y:64;
  if(floats){
   glReadPixels(0,y,w,rows,GL_RGBA,GL_FLOAT,strip);
   for(int j=0;j<rows*w;j++){size_t k=(size_t)y*w+j;for(int c=0;c<3;c++)acc[3*k+c]=strip[4*j+c];}
  }else{
   unsigned char*px=(unsigned char*)strip;
   glReadPixels(0,y,w,rows,GL_RGBA,GL_UNSIGNED_BYTE,px);
   for(int j=0;j<rows*w;j++){size_t k=(size_t)y*w+j;for(int c=0;c<3;c++)acc[3*k+c]=px[4*j+c]/255.f;}
  }
 }
 free(strip);
 return 1;
}

/* The galaxy zoom moves from its first frame, so its clock must not run while
 * the bake cover hides the scene: the dive would be under way, or over, when the
 * picture appears. The frames that watch for moving uniforms keep the clock, and
 * the dive starts over once they are done. The cover has a time limit, and a
 * harness without one never sets spec_cover_t0. */
static int bh_cover_holds_clock(const State*s){
 return g_b.sc.scene==BH_SC_GALAXY&&s->spec_cover_t0>0.&&!s->spec_settled&&(s->spec_known||s->spec_state!=0);
}
/* For a measuring build's on-screen numbers: the moment the last frame shows,
 * in seconds at normal speed. */
static double g_anim_s;
double ncz_bh_anim_seconds(void){return g_anim_s;}
/* Frames reach a display on its refresh, but are started a millisecond or so
 * early or late: motion timed by the start shows that as unsteady steps. With
 * a refresh period from the host, the animation moves a whole number of
 * periods a frame, and follows the clock slowly. */
static double g_refresh_s; /* 0: the clock as it is */
void ncz_bh_refresh_seconds(double period){g_refresh_s=period;}
static double bh_refresh_clock(double t){
 static double shown,last;
 double since=t-last;
 last=t;
 if(!(g_refresh_s>0.)||!(since>0.&&since<.25)||fabs(t-shown)>.25)return shown=t;
 double periods=floor(since/g_refresh_s+.5);
 shown+=(periods<1.?1.:periods)*g_refresh_s;
 shown+=.02*(t-shown);
 return shown;
}
/* The Credits film (bh_traveler.h): the host sets its time before each frame. */
static double g_film_t=-1.;
static BhtSnapshot g_film_old;
static int g_film_keep,g_film_w,g_film_h;
static unsigned char*g_film_kept;
void ncz_bh_film(double t,const BhtSnapshot*old){
 g_film_t=t;g_film_old=old?*old:(BhtSnapshot){0};
 bh_film_whole_star=t>=0.&&bht_cue(bht_cue_at(t))->whole_star;
}
void ncz_bh_film_keep(void){g_film_keep=1;}
unsigned char*ncz_bh_film_take(int*width,int*height){
 unsigned char*p=g_film_kept;g_film_kept=NULL;
 if(p){*width=g_film_w;*height=g_film_h;}
 return p;
}
static void bh_film_pass(int w,int h){
 if(g_film_keep){
  g_film_keep=0;free(g_film_kept);
  g_film_kept=bh_film_grab(w,h);g_film_w=w;g_film_h=h;
 }
 if(g_film_t>=0.)bh_film_draw(g_film_t,w,h,&g_film_old);
}
static void draw_blackhole(ModeInfo*m){
 if(g_dp.on){draw_data_role(m);return;}
 State*s=m->data;
 if(!s)return;
 int w=m->xgwa.width,h=m->xgwa.height;
 if(w<1)w=1;if(h<1)h=1;
 if(s->preparing){
  bh_thermal_poll();
  bh_prepare_poll(s);
  /* A still picture: no more than 30 frames a second of it. */
  if(s->preparing){bh_draw_preparing(s,w,h);bh_sleep_s(1./30.);return;}
 }
 if(!s->program&&!s->voxel_active)return;
 if(bh_capture_still(s))return;
 bh_bench_frame(w,h);
 bh_thermal_poll();
 if(s->voxel_active)g_spec_warming=0;
 /* Keep the voxel camera through the previous frame's native overlay. */
 if(s->voxel_active&&!bh_wants_voxel()&&s->program){s->voxel_active=0;g_bho_valid=0;}
 /* A shader compile under the cover or in the first frame is not a slow frame. */
 if((s->spec_state==2&&s->spec_trial_warm<3)||s->clock_restart)s->prev_t=0.;
 if(!bh_pinned()&&!s->voxel_active&&!bh_wants_voxel()&&g_heat.level<BHT_HOT)bh_pace(s,now());
 else s->prev_t=0.;
 bh_telemetry_tick();
 float lq=0.f,lscale=1.f;
 if(g_b.adaptive)bh_level_split(s->level,&lq,&lscale);
 int rw=w,rh=h;
 /* NCZ_BLACKHOLE_T0 (seconds) starts the animation clock later: a test hook
  * for contact sheets at fixed scene times; not a user option. */
 static double t0=-1;if(t0<0){const char*e=getenv("NCZ_BLACKHOLE_T0");t0=e?atof(e):0;if(t0<0)t0=0;}
 /* The first frame of the zoom shows the same moment as the frame after it. */
 int first=g_b.sc.scene==BH_SC_GALAXY&&!s->warmed&&!s->spec_src&&!s->voxel_active;
 if(bh_cover_holds_clock(s)||s->clock_restart||first||g_bh_rewind)s->started=now();
 g_bh_rewind=0;
#ifdef BH_TOUCH_VIEW
 /* A share code starts the scene as if it had already run to its moment. While
  * held, the same moment is drawn again, and it goes on from there afterwards. */
 int drawn=s->clock_drawn&&!s->clock_restart;
 double held=drawn?s->held_time:-1.;
 if(bh_touch_start_time()>0.&&g_b.speed>0.f&&(!drawn||s->clock_restart||first||bh_cover_holds_clock(s)))
  s->started=now()-bh_touch_start_time()/g_b.speed
   -(g_film_t>=0.?g_film_t-bht_cue_start(bht_cue_at(g_film_t)):0.);
#endif
 s->clock_restart=0;
#ifdef BH_APP_VIEW
 /* The window's pause and speed: the start moves, so the scene clock does not jump. */
 {static double last;const double t=now();g_app_s=s;
  if(last>0.){s->started+=(t-last)*(1.-bh_app_rate());if(s->started>t)s->started=t;}
  last=t;}
#endif
 double bt=(bh_refresh_clock(now())-s->started)*g_b.speed+t0;
#ifdef BH_TOUCH_VIEW
 double hold_at=bh_touch_hold_at();
 if(bh_touch_held()||(hold_at>0.&&bt>=hold_at)){
  if(held<0.)held=hold_at>0.&&bt>=hold_at?hold_at:drawn||bh_touch_start_time()<=0.?bt:t0+bh_touch_start_time();
  bt=held;
  if(g_b.speed>0.f)s->started=now()-(held-t0)/g_b.speed;
 }else held=-1.;
 s->held_time=held;s->clock_drawn=1;
 bh_touch_drew_time(bt);
#endif
 g_anim_s=g_b.speed>0?bt/g_b.speed:bt;
 bh_tour_frame(s,bt);
 if(s->tour_on&&s->tour_objects&&s->tour.rounds>=(s->tour.flying?3:1)&&bh_can_restart()){
  /* one full round seen: a fresh start picks another object (and scene) */
  s->tour_objects=0;
  setenv("NCZ_BLACKHOLE_SCENE_LAST",g_bh_scene_name,1);
  bh_engine_export(now());
  if(!ncz_harness_relaunch()&&getenv("NCZ_FEED_SOCKET"))ncz_harness_die(0);
 }
 if(bh_wants_voxel()){
  if(bh_draw_voxel(s,rw,rh,bt,0.f,0.f)){
   glClearColor(0,0,0,1);
   glClear(GL_COLOR_BUFFER_BIT);
   if(s->voxel.points.failed&&!g_cells_failed){
    bh_cells_failed();
    /* The next frame is ray marched. A start on the cells tried them first
     * (init), so a missing ray marcher here is a failure in mid-run. */
    if(bh_cells_only(g_b.sc.scene)){bh_replace_cells_scene();return;}
    if(!bh_wants_voxel()&&!s->program){ncz_harness_die(1);return;}
   }
  }
  bh_voxel_watch(s,now());
 }else{
  glViewport(0,0,rw,rh);
  glClear(GL_COLOR_BUFFER_BIT);
  int warm=g_heat.level>=BHT_WARM;
  /* Tier-driven step count: see bh_pace; low=80 .. ultra=260. */
  int steps=bh_pinned()?BH_PINNED_STEPS:bh_flight_active()&&g_b.adaptive?260:(g_b.adaptive?80+(int)(180*lq+.5f):ncz_gpu_tier_count(80, 260)); /* flight: harness scales pixels first; keep critical rays */
  bh_tick(s,bt);                       /* ONE geometry draw per frame, pre-pass */
  bh_infall_frame(s,bt);
  GLint target;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);
  int beam=!warm&&bh_beam_begin(s,rw,rh,s->beam_format?s->beam_format:GL_RGBA16F);
  GLuint finished=beam?s->beam_fbo[0]:(GLuint)target;
  int film=!warm&&bh_film_begin(s,rw,rh);GLuint display_target=film?s->film_fbo:finished;
  /* The post chain owns the scene, not the finish: when it is active the
   * scene lands in the float target as linear radiance and the composite
   * writes display space (still before the flight optics, which are a
   * display-space pass). bh_post_ready returns 0 at the defaults, on a GPU
   * without a renderable float target, and when the options were refused. */
  int post=!warm&&bh_post_ready(s,rw,rh);
  int taa=bh_taa_begin(s,rw,rh,post);
  GLuint scene_target=post?s->post.hdr_fbo:display_target;
  if(!taa)glBindFramebuffer(GL_FRAMEBUFFER,scene_target);
  /* Four stratified subpixel positions, deterministic and zero mean. */
  float jx=taa?((s->taa.frame&1)?.25f:-.25f):0.f;
  float jy=taa?((s->taa.frame&2)?.25f:-.25f):0.f;
  g_bh_facts.ray_w=rw;g_bh_facts.ray_h=rh;g_bh_facts.taa=taa;g_bh_facts.post=post;
  bh_draw_pass(s,rw,rh,bt,now()-s->started,steps,jx,jy,post?-1.f:1.f);
  if(taa)bh_taa_end(s,scene_target,bt,jx,jy);
  if(post)bh_post_frame(s,rw,rh,display_target,bt);
  if(film)bh_film_end(s,finished);
  if(beam)bh_beam_end(s,(GLuint)target,rh,bt,0);
 }
 bh_film_pass(rw,rh);
 /* Telemetry overlay: the FINAL pass, over the finished (bloomed and
  * tone-mapped) picture. A no-op when the toggle is off. */
 if(!s->voxel_active&&g_heat.level<BHT_WARM)bh_meter_frame(s,rw,rh,now());
#ifdef BH_TOUCH_VIEW
 if(!s->voxel_active&&g_b.sc.scene==BH_SC_SINGLE){
  float view[BH_TOUCH_FLOATS];bh_touch_view(view);
  if(view[7]>0.f)s->observer_at=0.;
  else if(now()>=s->observer_at){
   bh_observer_probe(s,1.45f); /* the scene camera, even with readouts off */
   s->observer_at=now()+.2;
  }
 }
#endif
 bh_session_publish(s,bt);
 /* A harness that upscales this frame and draws after the upscale announced
  * the drawable size: the overlay waits for ncz_hack_overlay_native_draw so its
  * glyphs land 1:1 on drawable pixels instead of being resampled with the
  * scene. Otherwise it is drawn here, into the scene frame, as always. */
 g_cover_s=s;
 /* No cover to hide behind: build the pipelines with the first frame, and start
  * the clock after it, past the galaxy bake and every first compile. */
 if(g_b.sc.scene==BH_SC_GALAXY&&!s->warmed&&!s->spec_src&&!s->voxel_active){bh_warm_scaled(s);s->clock_restart=1;}
  g_kerr_s=s;
#ifdef BH_TOUCH_VIEW
 /* For the app's own readout; with several holes there is no one width. */
 g_hole_rs_km=s->mass>0&&!s->mass_illustrative&&g_b.sc.scene==BH_SC_SINGLE?bh_mass_rs(s->mass):0.;
 g_unit_rs_km=bh_unit_rs_km(s);
#endif
 if(bhn_scene_done(&g_nat,rw,rh)){
  g_nat_frame.s=s;g_nat_frame.bt=bt;g_nat_frame.elapsed=now()-s->started;
 }else bh_overlay_pass(s,rw,rh,rw,rh,bt,now()-s->started,s->cam_rs);
 if(s->voxel_active)return;
 // Per-vendor frame-time measurement. Logged to stderr at every 30th frame
 // only when NCZ_BLACKHOLE_PERF_LOG is set in the environment (so a real
 // run never pays the fprintf/fflush cost on Intel). Tag the line with
 // [frame_t] for downstream parsing.
 static unsigned long _ft_counter;
 static double _ft_prev;
 static int _ft_enabled=-1;
 if(_ft_enabled<0)_ft_enabled=(getenv("NCZ_BLACKHOLE_PERF_LOG")!=NULL);
 if(_ft_enabled){
  double _t_now=now();
  if((++_ft_counter%30)==0){
   if(_ft_prev>0.){
    double _dt=(_t_now-_ft_prev)/30.;
    fprintf(stderr,"[diag] blackhole frame_t frame=%lu dt_ms=%.3f\n",_ft_counter,_dt*1000.);
    fflush(stderr);
   }
   _ft_prev=now();
  }
 }
 bh_capture(s,w,h);
 /* Uniform-specialization capture hooks (src/bh_capture_gl.c): no-ops unless
  * NCZ_BH_CAPTURE_FRAMES / NCZ_BH_DUMP_SPEC_TABLE are set. Arm once at the
  * first draw, dump once per process. */
 { static int bhcl_armed = 0; if (!bhcl_armed) { bhcl_armed = 1; if (bh_spec_on() || getenv("NCZ_BH_DUMP_SPEC_TABLE")) bh_cap_arm_first_draw(); } bh_cap_dump_once(); }
 /* The build and its trial also run on a warm machine: the generic program
  * costs three to ten times as much and would keep it warm. Only the drift
  * monitor waits, so that shedding effects does not start a rebuild. */
 if(!s->voxel_lensed&&(g_heat.level<BHT_WARM||s->spec_state!=4))bh_spec_tick(s,(double)w*h/1e6);
 g_spec_warming=!s->voxel_lensed&&bh_spec_on()&&s->spec_src&&(s->spec_state==0||(s->spec_first&&s->spec_state<3));
 static int once;
 if(!once&&_ft_enabled){
  unsigned char px[16]={0};
  bh_read_draw_pixels(w/2,h/2,1,1,GL_UNSIGNED_BYTE,px);
  bh_read_draw_pixels(w/8,h/8,1,1,GL_UNSIGNED_BYTE,px+4);
  bh_read_draw_pixels(7*w/8,h/8,1,1,GL_UNSIGNED_BYTE,px+8);
  bh_read_draw_pixels(w/8,7*h/8,1,1,GL_UNSIGNED_BYTE,px+12);
  GLenum e=glGetError();
  fprintf(stderr,"[diag] blackhole first draw gl_error=0x%x samples=%u,%u,%u;%u,%u,%u;%u,%u,%u;%u,%u,%u uniforms=time:%d resolution:%d seed:%d camera:%d palette:%d approach:%d periapsis:%d\n",
   e,px[0],px[1],px[2],px[4],px[5],px[6],px[8],px[9],px[10],px[12],px[13],px[14],
   s->time,s->resolution,s->seed,s->camera_mode,s->palette,s->approach,s->periapsis);
  once=1;
 }
}
/* Native-size overlay hooks, called by the SDL harness (weak there; the Wayland
 * harness leaves the upscale to the compositor and never calls them).
 * ncz_hack_overlay_native_target announces the drawable size before the scene
 * draw; ncz_hack_overlay_native_draw runs after the harness upscaled the scene
 * into the drawable, with the default framebuffer bound, and draws the overlay
 * the scene draw left owed. See blackhole_native_overlay.h. */
void ncz_hack_overlay_native_target(int native_w,int native_h){bhn_announce(&g_nat,native_w,native_h);}
/* The next scene frame carries no text, so a host can read the picture alone. */
void ncz_hack_overlay_native_apart(int on){g_nat.apart=on;}
void ncz_hack_overlay_native_draw(void){
 int w,h,sw,sh;
 if(!bhn_take(&g_nat,&w,&h,&sw,&sh))return;
 State*s=g_nat_frame.s;
 if(!s||(!s->program&&!s->voxel_active))return;
 GLint vp[4];glGetIntegerv(GL_VIEWPORT,vp);
 GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
 glDisable(GL_SCISSOR_TEST);
 glViewport(0,0,w,h);
 bh_overlay_pass(s,w,h,sw,sh,g_nat_frame.bt,g_nat_frame.elapsed,s->cam_rs);
 glViewport(vp[0],vp[1],vp[2],vp[3]);
 if(scissor)glEnable(GL_SCISSOR_TEST);
}
/* Bake cover: while uniform specialization is still settling (watching
 * frames, linking, timing the variant against the generic program), the
 * generic shader can run several times slower than the baked one. The SDL
 * harness calls this after the overlay and before the swap; it draws the
 * splash over the frame until the bake is READY, has FAILED, or
 * BH_SPEC_COVER_MAX_S passed. The scene keeps rendering underneath, so the
 * observation window and the speed gate see real frames. */
#define BH_SPEC_COVER_MAX_S 15.0
int ncz_hack_cover_native_draw(int w,int h){
 State*s=g_cover_s;
 if(!s||!s->program||s->spec_settled)return 0;
 if(!bh_spec_on()||ncz_opts_get(&g_o,"capture")[0]||!s->spec_src){s->spec_settled=1;return 0;}
 if(s->spec_state==3||s->spec_state==4){s->spec_settled=1;return 0;}
 bh_spec_rec_check(s);
 /* The variant's first draw compiles for the GPU, and so does the warm-up
  * after it. Show the picture once both are behind it. */
 if(s->spec_known&&s->spec_state==2&&s->spec_trial_warm>=2){s->spec_settled=1;return 0;}
 double t=now();
 if(s->spec_cover_t0<=0.)s->spec_cover_t0=t;
 double el=t-s->spec_cover_t0;
 if(el>BH_SPEC_COVER_MAX_S){s->spec_settled=1;return 0;}
 if(s->spec_known){
  /* known scene: no splash, a short black start while the link finishes */
  glBindFramebuffer(GL_FRAMEBUFFER,0);glDisable(GL_SCISSOR_TEST);
  glClearColor(0.f,0.f,0.f,1.f);glClear(GL_COLOR_BUFFER_BIT);
  return 1;
 }
 char st[64];
 if(s->spec_state==0)snprintf(st,sizeof st,"WATCHING %d OF %d FRAMES",s->spec_frames,bh_spec_observe_frames());
 else if(s->spec_state==1)snprintf(st,sizeof st,"BUILDING THE BAKED SHADER");
 else snprintf(st,sizeof st,"TIMING THE BAKED SHADER");
 bhs_info in={(const char*)glGetString(GL_RENDERER),(const char*)glGetString(GL_VERSION),0,bh_cpu_threads(),0,st,1};
 GLint vp[4];glGetIntegerv(GL_VIEWPORT,vp);
 bhs_draw(&in,el,w,h);
 glViewport(vp[0],vp[1],vp[2],vp[3]);
 return 1;
}
/* ---- long-run capture (test hook, NCZ_BLACKHOLE_LONGCAP=<dir>; not NCZ_BLACKHOLE_CAPTURE, which is the env name of --capture) -----------
 * For the 30-minute acceptance captures: a half-size thumbnail every 2 s
 * (t_<seconds>.ppm, for the clip and the exposure/choreography analysis) and,
 * every 30 s, three consecutive full-resolution 384x384 center crops
 * (b_<seconds>_<i>.ppm, for frame-to-frame shimmer and noise swimming). The
 * readbacks cost a few ms on the frames they happen; p95 is unaffected. */
static void cap_write(const char*path,const unsigned char*rgba,int w,int h,int step){
#ifdef NCZ_SDL
 FILE*f=ncz_fopen(path,"wb");if(!f)return;
#else
 FILE*f=fopen(path,"wb");if(!f)return;
#endif
 int ow=w/step,oh=h/step;fprintf(f,"P6\n%d %d\n255\n",ow,oh);
 unsigned char*row=malloc((size_t)ow*3);if(!row){fclose(f);return;}
 for(int y=oh-1;y>=0;y--){                               /* GL rows are bottom-up */
  for(int x=0;x<ow;x++){unsigned a[3]={0,0,0};
   for(int j=0;j<step;j++)for(int i=0;i<step;i++){const unsigned char*q=rgba+4*((size_t)(y*step+j)*w+(size_t)(x*step+i));a[0]+=q[0];a[1]+=q[1];a[2]+=q[2];}
   for(int c=0;c<3;c++)row[3*x+c]=(unsigned char)(a[c]/(unsigned)(step*step));}
  fwrite(row,1,(size_t)ow*3,f);}
 free(row);fclose(f);
}
static void bh_capture(State*s,int w,int h){
 static int on=-1;static char dir[400];static double last=-1e9,lastb=-1e9;static int burst=0;
#ifdef NCZ_SDL
 if(on<0){const char*e=ncz_path_env("NCZ_BLACKHOLE_LONGCAP");on=e&&*e;if(on){snprintf(dir,sizeof dir,"%s",e);on=SDL_CreateDirectory(dir);}}
#else
 if(on<0){const char*e=getenv("NCZ_BLACKHOLE_LONGCAP");on=e&&*e;if(on){snprintf(dir,sizeof dir,"%s",e);mkdir(dir,0755);}}
#endif
 if(!on)return;
 double tn=now()-s->started;char path[512];
 if(burst>0||tn-lastb>=30.){
  if(burst==0){burst=3;lastb=tn;}
  int cw=w<384?w:384,ch=h<384?h:384;
  unsigned char*px=malloc((size_t)cw*ch*4);if(!px)return;
  if(bh_read_draw_pixels((w-cw)/2,(h-ch)/2,cw,ch,GL_UNSIGNED_BYTE,px)){
   snprintf(path,sizeof path,"%s/b_%07.1f_%d.ppm",dir,lastb,3-burst);cap_write(path,px,cw,ch,1);
  }
  free(px);burst--;
 }else if(tn-last>=2.){
  last=tn;unsigned char*px=malloc((size_t)w*h*4);if(!px)return;
  if(!bh_read_draw_pixels(0,0,w,h,GL_UNSIGNED_BYTE,px)){free(px);return;}
  snprintf(path,sizeof path,"%s/t_%07.1f.ppm",dir,tn);cap_write(path,px,w,h,2);free(px);
 }
}
/* ---- capture-quality mode (--capture=PATH) -----------------------------
 * Renders exactly what the screensaver renders, better sampled, at fixed scene
 * times: frame i shows scene time capture-at + i / capture-fps (the wall clock
 * plays no part, the adaptive controller is bypassed and the ray-step budget
 * is capture-steps). Each frame averages capture-supersample^2 stratified
 * jittered passes. With a half-float target the passes are averaged in linear
 * radiance and the shader's display transform (tone map, gamma, contrast,
 * black point) is applied afterwards, here; the output dither is off. Frames
 * are written as 16-bit PNG and the process exits after the last one. */
#ifndef NCZ_NO_PNG
static int png16(const char*path,const float*rgb,int W,int H){
#ifdef NCZ_SDL
 FILE*f=ncz_fopen(path,"wb");if(!f)return -1;
#else
 FILE*f=fopen(path,"wb");if(!f)return -1;
#endif
 png_structp png=png_create_write_struct(PNG_LIBPNG_VER_STRING,NULL,NULL,NULL);
 png_infop info=png?png_create_info_struct(png):NULL;
 unsigned char*row=malloc((size_t)W*6);
 if(!png||!info||!row){if(png)png_destroy_write_struct(&png,info?&info:NULL);free(row);fclose(f);return -1;}
 if(setjmp(png_jmpbuf(png))){png_destroy_write_struct(&png,&info);free(row);fclose(f);return -1;}
 png_init_io(png,f);
 png_set_IHDR(png,info,(png_uint_32)W,(png_uint_32)H,16,PNG_COLOR_TYPE_RGB,PNG_INTERLACE_NONE,PNG_COMPRESSION_TYPE_DEFAULT,PNG_FILTER_TYPE_DEFAULT);
 png_set_sRGB_gAMA_and_cHRM(png,info,PNG_sRGB_INTENT_PERCEPTUAL);
 png_write_info(png,info);
 for(int y=0;y<H;y++){
  const float*q=rgb+(size_t)(H-1-y)*W*3;               /* GL rows are bottom-up */
  for(int x=0;x<W*3;x++){float v=q[x];v=v<0?0:v>1?1:v;unsigned u=(unsigned)(v*65535.f+.5f);row[2*x]=(unsigned char)(u>>8);row[2*x+1]=(unsigned char)u;}
  png_write_row(png,row);
 }
 png_write_end(png,NULL);png_destroy_write_struct(&png,&info);free(row);fclose(f);return 0;
}
/* The synchronized draw time is a wall-clock measure. Report GPU timer
 * queries separately when supported and when the driver reports no disjoint. */
static GLuint bh_capture_timer_begin(void){
 if(!bh_timer_ready())return 0;
 GLuint query=0;
 glGenQueries(1,&query);
 if(query)bh_timer_begin(query);
 return query;
}
static double bh_capture_timer_end(GLuint query){
 if(!query)return -1.;
 bh_timer_end();
 int disjoint;
 double ms=bh_timer_ms(query,&disjoint);
 glDeleteQueries(1,&query);
 return disjoint?-1.:ms;
}

/* A render check of the film without a host: NCZ_BH_FILM="start,step" gives
 * frame i the film's second start + i*step, and NCZ_BH_FILM_OLD names the
 * scene before (int32 width, height, then RGBA rows, bottom first). */
static void bh_film_still_env(int frame){
 static int read;static double start,step;static BhtSnapshot old;
 if(!read){
  read=1;
  const char*e=getenv("NCZ_BH_FILM"),*p=getenv("NCZ_BH_FILM_OLD");
  if(!e||sscanf(e,"%lf,%lf",&start,&step)!=2){read=2;return;}
  FILE*f=p?fopen(p,"rb"):NULL;int size[2];
  if(f&&fread(size,sizeof size,1,f)==1&&size[0]>0&&size[1]>0&&size[0]<=8192&&size[1]<=8192){
   unsigned char*px=malloc((size_t)size[0]*size[1]*4);
   if(px&&fread(px,(size_t)size[0]*4,size[1],f)==(size_t)size[1])old=(BhtSnapshot){px,size[0],size[1],1};
   else free(px);
  }
  if(f)fclose(f);
 }
 if(read==1)ncz_bh_film(start+frame*step,&old);
}
/* The same pass over a still's accumulated picture. */
static void bh_film_still(float*rgb,int w,int h,int frame){
 if(g_film_t<0.)return;
 size_t np=(size_t)w*h;unsigned char*px=malloc(np*4);
 if(!px)return;
 for(size_t i=0;i<np;i++){for(int c=0;c<3;c++)px[4*i+c]=(unsigned char)(fminf(fmaxf(rgb[3*i+c],0.f),1.f)*255.f+.5f);px[4*i+3]=255;}
 GLuint tex,fbo;GLint was;
 glGetIntegerv(GL_FRAMEBUFFER_BINDING,&was);
 glGenTextures(1,&tex);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,px);
 glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
 glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
 glBindTexture(GL_TEXTURE_2D,0);
 bh_film_draw(g_film_t,w,h,&g_film_old);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE&&bh_read_pixels(0,0,w,h,GL_UNSIGNED_BYTE,px))
  for(size_t i=0;i<np;i++)for(int c=0;c<3;c++)rgb[3*i+c]=px[4*i+c]/255.f;
 else fprintf(stderr,"[capture] film pass %d failed\n",frame);
 glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)was);
 glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&tex);
 free(px);
}
static int bh_capture_still(State*s){
 static int init=-1;
 if(init<0){
  init=0;
  const char*p=ncz_opts_get(&g_o,"capture");
  if(!p||!*p)return 0;
  if(!bh_capture_pattern_ok(p)){fprintf(stderr,"blackhole: capture path requires at most one %%d or %%0Nd conversion (width <= 9)\n");ncz_harness_die(1);return 1;}
  g_cap.on=1;snprintf(g_cap.pat,sizeof g_cap.pat,"%s",p);
  g_cap.at=ncz_opts_get_float(&g_o,"capture-at");g_cap.fps=ncz_opts_get_float(&g_o,"capture-fps");
  g_cap.n=(int)ncz_opts_get_float(&g_o,"capture-frames");g_cap.ss=(int)ncz_opts_get_float(&g_o,"capture-supersample");
  g_cap.steps=(int)ncz_opts_get_float(&g_o,"capture-steps");
  if(!bh_capture_size(ncz_opts_get(&g_o,"capture-size"),&g_cap.W,&g_cap.H)){fprintf(stderr,"blackhole: invalid capture size\n");ncz_harness_die(1);return 1;}
  if((size_t)g_cap.W>SIZE_MAX/(3*sizeof(float))/(size_t)g_cap.H){
   fprintf(stderr,"blackhole: capture buffer size overflow\n");ncz_harness_die(1);return 1;
  }
  GLint mx=0;glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE,&mx);
  if(mx>0&&(g_cap.W>mx||g_cap.H>mx)){fprintf(stderr,"blackhole: capture size %dx%d exceeds the GPU limit %d\n",g_cap.W,g_cap.H,mx);ncz_harness_die(1);return 1;}
  /* True fp32 linear sample accumulation (32-64 sample artist masters need
   * fp32 to avoid the banding / dark-side precision loss of half-float when
   * summing many HDR radiance samples per pixel). We prefer GL_RGBA32F when
   * the GPU exposes it, fall back to GL_RGBA16F (Mali-G720 / older iGPUs),
   * then GL_RGBA8 as a last resort (no FBO completeness is a hard error).
   * Memory bound: W*H*3*sizeof(float) accumulator + 64-row RGBA strip. */
  glGenTextures(1,&g_cap.tex);glBindTexture(GL_TEXTURE_2D,g_cap.tex);
  glGenFramebuffers(1,&g_cap.fbo);glBindFramebuffer(GL_FRAMEBUFFER,g_cap.fbo);
  g_cap.fl=0;g_cap.fp32=0;g_cap.fp16=0;
  const char *extensions=(const char *)glGetString(GL_EXTENSIONS);
  int blend32=!s->infall_program||(extensions&&strstr(extensions,"GL_EXT_float_blend"));
  if(blend32)glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,g_cap.W,g_cap.H,0,GL_RGBA,GL_FLOAT,NULL);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,g_cap.tex,0);
  if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
   g_cap.fl=1;g_cap.fp32=1;
  }else{
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,g_cap.W,g_cap.H,0,GL_RGBA,GL_HALF_FLOAT,NULL);
   if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){g_cap.fl=1;g_cap.fp16=1;}
   else{
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,g_cap.W,g_cap.H,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){fprintf(stderr,"blackhole: capture framebuffer incomplete\n");ncz_harness_die(1);return 1;}
   }
  }
  glBindFramebuffer(GL_FRAMEBUFFER,0);
  g_cap.acc=calloc((size_t)g_cap.W*g_cap.H*3,sizeof(float));
  g_cap.row=malloc((size_t)g_cap.W*64*4*(g_cap.fl?sizeof(float):1));   /* 64-row strips */
  if(!g_cap.acc||!g_cap.row){fprintf(stderr,"blackhole: capture buffers\n");ncz_harness_die(1);return 1;}
  fprintf(stderr,"[capture] %dx%d, %dx%d samples, %d steps, %s, frames %d from t=%.3f at %.3f fps -> %s\n",
   g_cap.W,g_cap.H,g_cap.ss,g_cap.ss,g_cap.steps,g_cap.fp32?"fp32 linear accumulation":g_cap.fp16?"half-float linear accumulation":"8-bit display accumulation",g_cap.n,g_cap.at,g_cap.fps,g_cap.pat);
 }
 if(!g_cap.on)return 0;
 /* NCZ_BLACKHOLE_CAPTURE_SHADER_TAIL=1: let the shader apply its own display
  * transform (as on screen) instead of the C copy; tools/blackhole-eval/
  * capture_parity.py compares the two to prove they are the same curve. */
 static int shtail=-1;if(shtail<0){const char*e=getenv("NCZ_BLACKHOLE_CAPTURE_SHADER_TAIL");shtail=e&&*e&&*e!='0';}
 int lin=g_cap.fl&&!shtail&&!s->voxel_active;
 double frame_started=now();
 int measure=getenv("NCZ_BLACKHOLE_PERF_LOG")!=NULL;
 clock_t cpu_started=measure?clock():0;
 double bt=g_cap.at+g_cap.i/g_cap.fps,treal=bt/(g_b.speed>0?g_b.speed:1);
 size_t np=(size_t)g_cap.W*g_cap.H;
 memset(g_cap.acc,0,np*3*sizeof(float));
 glBindFramebuffer(GL_FRAMEBUFFER,g_cap.fbo);
 bh_film_still_env(g_cap.i);
 if(!s->voxel_active){
  bh_tick(s,bt);       /* same rule for capture: one draw, then all passes */
  bh_infall_frame(s,bt);
 }
 bh_tour_frame(s,bt);
 int ns=g_cap.ss*g_cap.ss;
 double gpu_ms=0.,timer_ms=0.;
 int timer_valid=measure;
 for(int k=0;k<ns;k++){
  float jx=((k%g_cap.ss)+.5f)/g_cap.ss-.5f,jy=((k/g_cap.ss)+.5f)/g_cap.ss-.5f;
  glViewport(0,0,g_cap.W,g_cap.H);glClear(GL_COLOR_BUFFER_BIT);
  GLuint query=measure?bh_capture_timer_begin():0;
  double draw_t0=now();
  if(s->voxel_active){
   if(bh_draw_voxel(s,g_cap.W,g_cap.H,bt,jx,jy)){bh_capture_timer_end(query);ncz_harness_die(1);return 1;}
  }else bh_draw_pass(s,g_cap.W,g_cap.H,bt,treal,g_cap.steps,jx,jy,lin?-1.f:0.f);
  if(measure){
   glFinish();
   gpu_ms+=(now()-draw_t0)*1000.;
   double elapsed=bh_capture_timer_end(query);
   if(elapsed<0.)timer_valid=0;
   else timer_ms+=elapsed;
  }
  GLenum capture_error=glGetError();
  if(capture_error!=GL_NO_ERROR){fprintf(stderr,"[capture] GL error 0x%x\n",capture_error);ncz_harness_die(1);return 1;}
  for(int y0=0;y0<g_cap.H;y0+=64){                     /* 64-row strips: bounded memory */
   int nr=g_cap.H-y0<64?g_cap.H-y0:64;
   float*a=g_cap.acc+(size_t)y0*g_cap.W*3;size_t n=(size_t)nr*g_cap.W;
   if(!bh_read_pixels(0,y0,g_cap.W,nr,g_cap.fl?GL_FLOAT:GL_UNSIGNED_BYTE,g_cap.row)){
    fprintf(stderr,"blackhole: capture strip read failed\n");ncz_harness_die(1);return 1;
   }
   if(g_cap.fl){
    const float*q=(const float*)g_cap.row;
    for(size_t x=0;x<n;x++){
     if(!isfinite(q[4*x])||!isfinite(q[4*x+1])||!isfinite(q[4*x+2])){fprintf(stderr,"[capture] nonfinite radiance\n");ncz_harness_die(1);return 1;}
     a[3*x]+=q[4*x];a[3*x+1]+=q[4*x+1];a[3*x+2]+=q[4*x+2];}
   }else{
    const unsigned char*q=(const unsigned char*)g_cap.row;
    for(size_t x=0;x<n;x++){a[3*x]+=q[4*x]/255.f;a[3*x+1]+=q[4*x+1]/255.f;a[3*x+2]+=q[4*x+2]/255.f;}
   }
  }
 }
 if(measure)
  fprintf(stderr,"[perf] blackhole capture frame=%d render_read_ms=%.3f gpu_ms=%.3f process_cpu_ms=%.3f gpu_timer_ms=%.3f\n",
          g_cap.i,(now()-frame_started)*1000.,gpu_ms,
          (clock()-cpu_started)*(1000./CLOCKS_PER_SEC),timer_valid?timer_ms:-1.);
 for(size_t i=0;i<np*3;i++)g_cap.acc[i]/=(float)ns;
 if(lin&&g_b.post&&bh_post_capture(s,g_cap.acc,g_cap.W,g_cap.H,g_cap.fbo,g_cap.fl,(unsigned long)g_cap.i)){
  /* The post chain applied the display transform (and bloom, exposure and
   * grade) in the same programs the live path uses. */
 }else if(lin){
  /* The shader's display transform, applied after averaging in linear radiance. */
  float kc=s->v[21]<.85f?.85f:s->v[21]>1.35f?1.35f:s->v[21];
  int classic=g_b.tonemap>.5f;
  for(size_t i=0;i<np;i++){
   float*c=g_cap.acc+3*i;
   if(classic){for(int j=0;j<3;j++)c[j]=c[j]/(1.f+c[j]);}
   else{
    float L=.2126f*c[0]+.7152f*c[1]+.0722f*c[2];
    for(int j=0;j<3;j++)c[j]/=1.f+L;
    float mc=fmaxf(c[0],fmaxf(c[1],c[2]));if(mc>1.f)for(int j=0;j<3;j++)c[j]/=mc;
    float w=sstep(2.5f,14.f,L)*.55f;for(int j=0;j<3;j++)c[j]+=(1.f-c[j])*w;
   }
   for(int j=0;j<3;j++){float v=powf(fmaxf(c[j],0.f),1.f/2.2f);v=(v-.5f)*kc+.5f;v=fmaxf(v-.018f,0.f);c[j]=v*s->last_fade;}
  }
 }
 if(g_cap.fl && bh_film_begin(s,g_cap.W,g_cap.H)){
  float *strip=(float*)g_cap.row;
  glBindTexture(GL_TEXTURE_2D,s->film_tex);
  for(int y=0;y<g_cap.H;y+=64){int rows=g_cap.H-y<64?g_cap.H-y:64;
   for(int j=0;j<rows*g_cap.W;j++){size_t k=(size_t)y*g_cap.W+j;for(int c=0;c<3;c++)strip[4*j+c]=g_cap.acc[3*k+c];strip[4*j+3]=1;}
   glTexSubImage2D(GL_TEXTURE_2D,0,0,y,g_cap.W,rows,GL_RGBA,GL_FLOAT,strip);
  }
  bh_film_end(s,g_cap.fbo);
  for(int y=0;y<g_cap.H;y+=64){int rows=g_cap.H-y<64?g_cap.H-y:64;
   if(!bh_read_pixels(0,y,g_cap.W,rows,GL_FLOAT,strip)){fprintf(stderr,"blackhole: capture strip read failed\n");ncz_harness_die(1);return 1;}
   for(int j=0;j<rows*g_cap.W;j++){size_t k=(size_t)y*g_cap.W+j;for(int c=0;c<3;c++)g_cap.acc[3*k+c]=strip[4*j+c];}
  }
 }
 if(s->beam_uas&&!s->voxel_active){
  int w=g_cap.W,h=g_cap.H;
  if(g_cap.fl&&bh_beam_begin(s,w,h,g_cap.fp32?GL_RGBA32F:GL_RGBA16F)&&s->beam_format!=GL_RGBA8){
   float *strip=(float*)g_cap.row;
   glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,s->beam_tex[0]);
   for(int y=0;y<h;y+=64){
    int rows=h-y<64?h-y:64;
    for(int j=0;j<rows*w;j++){
     size_t k=(size_t)y*w+j;
     for(int c=0;c<3;c++)strip[4*j+c]=g_cap.acc[3*k+c];
     strip[4*j+3]=1.f;
    }
    glTexSubImage2D(GL_TEXTURE_2D,0,0,y,w,rows,GL_RGBA,GL_FLOAT,strip);
   }
   bh_beam_end(s,g_cap.fbo,h,bt,1);
   for(int y=0;y<h;y+=64){
    int rows=h-y<64?h-y:64;
    if(!bh_read_pixels(0,y,w,rows,GL_FLOAT,strip)){fprintf(stderr,"blackhole: capture strip read failed\n");ncz_harness_die(1);return 1;}
    for(int j=0;j<rows*w;j++){
     size_t k=(size_t)y*w+j;
     for(int c=0;c<3;c++)g_cap.acc[3*k+c]=strip[4*j+c];
    }
   }
   GLenum err=glGetError();
   if(err!=GL_NO_ERROR){
    fprintf(stderr,"blackhole: EHT beam capture GL error 0x%x\n",err);ncz_harness_die(1);return 1;
   }
  }else if(!bh_beam_capture_cpu(s,g_cap.acc,w,h)){
   fprintf(stderr,"blackhole: EHT beam capture buffer failed\n");ncz_harness_die(1);return 1;
  }
 }
 double meter_dt;
 if(bh_meter_tick(s,bt,&meter_dt)){
  float sum=0.;
  for(int y=0;y<4;y++)for(int x=0;x<4;x++){
   const float *p=g_cap.acc+3*((size_t)((2*y+1)*g_cap.H/8)*g_cap.W+(2*x+1)*g_cap.W/8);
   sum+=bho_rel_luminance(p[0],p[1],p[2]);
  }
  bh_meter_update(s,sum/16,meter_dt);
 }
 if(g_b.promo||g_b.telemetry||bh_caption_visible(g_b.object,g_b.caption_mode,treal)||g_b.scale_reference){
  GLint draw,read,texture,viewport[4];
  GLfloat clear[4];
  GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
  glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
  glGetIntegerv(GL_VIEWPORT,viewport);
  glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);
  if(glGetError()!=GL_NO_ERROR){
   fprintf(stderr,"blackhole: cannot save capture overlay state\n");ncz_harness_die(1);return 1;
  }

  GLuint displayTex=0,displayFbo=0;
  unsigned char *rgba=malloc(np*4);
  int ok=0;
  if(rgba){
   glGenTextures(1,&displayTex);glBindTexture(GL_TEXTURE_2D,displayTex);
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,g_cap.W,g_cap.H,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
   glGenFramebuffers(1,&displayFbo);glBindFramebuffer(GL_FRAMEBUFFER,displayFbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,displayTex,0);
   if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE&&glGetError()==GL_NO_ERROR){
    glViewport(0,0,g_cap.W,g_cap.H);
    glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
    g_bho_valid=0;
    bh_draw_telemetry(s,g_cap.W,g_cap.H,bt,treal,s->cam_rs,g_cap.acc);
    bh_draw_scale_marker(s,g_cap.W,g_cap.H);
    bh_draw_caption(g_cap.W,g_cap.H,treal);
    if(g_b.promo)bh_draw_promo(g_cap.W,g_cap.H,bt,g_cap.acc);
    bh_draw_tour_caption(s,g_cap.W,g_cap.H,g_bh_caption_top>0.f?g_bh_caption_top:bho_caption_anchor(g_cap.W,g_cap.H,g_b.promo,g_b.facts?1:0));
    /* Telemetry probes can switch targets during the pass. */
    glBindFramebuffer(GL_READ_FRAMEBUFFER,displayFbo);
    ok=bh_read_pixels(0,0,g_cap.W,g_cap.H,GL_UNSIGNED_BYTE,rgba);
   }
  }
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
  glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
  glBindTexture(GL_TEXTURE_2D,texture);
  glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
  glClearColor(clear[0],clear[1],clear[2],clear[3]);
  if(scissor)glEnable(GL_SCISSOR_TEST);
  glDeleteFramebuffers(1,&displayFbo);glDeleteTextures(1,&displayTex);
  if(ok)for(size_t i=0;i<np;i++)for(int j=0;j<3;j++)
   g_cap.acc[3*i+j]=rgba[4*i+j]/255.f+g_cap.acc[3*i+j]*(1.f-rgba[4*i+3]/255.f);
  free(rgba);
  if(!ok){fprintf(stderr,"blackhole: capture overlay failed\n");ncz_harness_die(1);return 1;}
 }
 bh_film_still(g_cap.acc,g_cap.W,g_cap.H,g_cap.i);
 glBindFramebuffer(GL_FRAMEBUFFER,0);
 char path[512];snprintf(path,sizeof path,g_cap.pat,g_cap.i);
 if(png16(path,g_cap.acc,g_cap.W,g_cap.H)){fprintf(stderr,"[capture] cannot write %s\n",path);ncz_harness_die(1);return 1;}
 else fprintf(stderr,"[capture] frame %d t=%.3f seed=%u capture_wall_ms=%.3f -> %s\n",g_cap.i,bt,s->launch_seed,(now()-frame_started)*1000.,path);
 if(++g_cap.i>=g_cap.n){fprintf(stderr,"[capture] done\n");fflush(stderr);ncz_harness_die(0);}
 glBindFramebuffer(GL_FRAMEBUFFER,g_cap.fbo);
 glViewport(0,0,16,16);glClear(GL_COLOR_BUFFER_BIT); /* surfaceless EGL has no default framebuffer */
 return 1;
}
#else
static int bh_capture_still(State*s){
 (void)s;
 static int checked;
 if(!checked){
  checked=1;
  if(ncz_opts_get(&g_o,"capture")[0]){
   fprintf(stderr,"blackhole: --capture requires a build with libpng\n");
   ncz_harness_die(1);
   return 1;
  }
 }
 return 0;
}
#endif
static void free_blackhole(ModeInfo*m){
 State*s=m->data;if(!s)return;
 /* Detach ownership first: a repeated cleanup performs no GL dispatch. */
 m->data=NULL;
 bh_bench_frame(0,0);
 bh_voxel_free(&s->voxel);
 bh_voxel_free(&s->voxel_near);
 bh_cells_free();
 bh_film_free();
 bho_release();
 bh_hud_release();
 bh_sample_release(g_hud_sample_at,BHH_MAX_BLOCKS);
 bh_sample_release(g_corner_sample_at,BHO_QINKS);
 bh_sample_release(g_mark_sample_at,2);
 free(s->cluster);
 free(s->wait_src);
 glDeleteProgram(s->infall_program);glDeleteFramebuffers(1,&s->infall_fbo);
 glDeleteTextures(1,&s->infall_bodies);glDeleteTextures(1,&s->infall_camera);
 glDeleteProgram(s->beam_program);glDeleteFramebuffers(2,s->beam_fbo);glDeleteTextures(2,s->beam_tex);
 glDeleteProgram(s->film_program);glDeleteFramebuffers(1,&s->film_fbo);glDeleteTextures(1,&s->film_tex);
 glDeleteProgram(s->taa.program);
 glDeleteFramebuffers(1,&s->taa.fbo);
 glDeleteTextures(1,&s->taa.current);glDeleteTextures(1,&s->taa.history);glDeleteTextures(1,&s->taa.next);
 glDeleteVertexArrays(1,&s->observer_vao);
 glDeleteFramebuffers(1,&s->observer_fbo);glDeleteTextures(1,&s->observer_tx);
 if(s->kerr.running){
  /* Ask the bake to stop at its next row boundary so dismissal does not
   * block exit for the remaining bake time. Release pairs with the acquire
   * load in bhk_bake; pthread_join then synchronizes with thread exit, so
   * the join cannot return before the worker has observed the flag. */
  atomic_store_explicit(&s->kerr.cancel,1,memory_order_release);
#ifdef NCZ_SDL
  SDL_WaitThread(s->kerr.worker,NULL);
#else
  pthread_join(s->kerr.worker,NULL);
#endif
 }
 free(s->kerr.data);
 glDeleteTextures(1,&s->kerr.texture);
 if(s->kerr.pbo[0])glDeleteBuffers(2,s->kerr.pbo);
 glDeleteTextures(1,&s->delay_tx);
 glDeleteTextures(1,&s->thermal_tx);
 glDeleteFramebuffers(1,&s->meter_fbo);
 glDeleteRenderbuffers(1,&s->meter_rb);
 glDeleteTextures(3,s->trajectory_tx);
 if(s->noise_tx)glDeleteTextures(1,&s->noise_tx);
 if(s->frag_maps_tx)glDeleteTextures(1,&s->frag_maps_tx);
 if(s->body_vol_tx)glDeleteTextures(1,&s->body_vol_tx);
 if(s->bb_noise_tx)glDeleteTextures(1,&s->bb_noise_tx);
 if(s->galaxy_tx)glDeleteTextures(1,&s->galaxy_tx);
 if(s->galaxy_near_tx)glDeleteTextures(1,&s->galaxy_near_tx);
 if(s->galaxy_stars_tx)glDeleteTextures(1,&s->galaxy_stars_tx);
 if(s->bb_lut_tx)glDeleteTextures(1,&s->bb_lut_tx);
 if(s->sky_tx)glDeleteTextures(1,&s->sky_tx);
 if(s->vbo)glDeleteBuffers(1,&s->vbo);
 bhsp_learner_free(&s->spec_learn);
 bhsp_table_free(&s->spec_snap);
 bhsp_table_free(&s->spec_kick_tab);
 if(s->spec_pre_live)bhsp_table_free(&s->spec_pre);
 bhsp_merged_free(s->spec_pre_dyn,s->spec_pre_n);s->spec_pre_dyn=NULL;s->spec_pre_n=0;
 if(s->spec_program)glDeleteProgram(s->spec_program);
 if(s->spec_generic)glDeleteProgram(s->spec_generic);
 if(s->program)glDeleteProgram(s->program);
 free(s->spec_src);s->spec_src=NULL;
 glDeleteFramebuffers(1,&g_cap.fbo);glDeleteTextures(1,&g_cap.tex);
 free(g_cap.acc);free(g_cap.row);memset(&g_cap,0,sizeof g_cap);
 memset(s,0,sizeof *s);free(s);
}
static void reshape_blackhole(ModeInfo*m,int w,int h){(void)m;(void)w;(void)h;}
static Bool blackhole_handle_event(ModeInfo*m,XEvent*e){(void)m;(void)e;return False;}
static void release_blackhole(ModeInfo*m){(void)m;}
static ModeSpecOpt blackhole_opts={0,NULL,0,NULL,NULL};
/* The data role has its own teardown; the scene's free_blackhole stays free of it. */
static void free_blackhole_any(ModeInfo*m){if(g_dp.on){free_data_role(m);return;}free_blackhole(m);}
struct xscreensaver_function_table blackhole_xscreensaver_function_table={.name="blackhole",.class_="BlackHole",.init_cb=init_blackhole,.draw_cb=draw_blackhole,.reshape_cb=reshape_blackhole,.event_cb=blackhole_handle_event,.free_cb=free_blackhole_any,.release_cb=release_blackhole,.opts=&blackhole_opts,.defaults_str=DEFAULTS};
#ifdef BH_APP_VIEW
/* What the interactive window shows on its buttons (bh_app_host.h). */
const char *bh_app_scene(void){return g_bh_scene_name;}
const char *bh_app_object(void){return g_b.object&&g_b.object->preset?g_b.object->preset:"";}
bool bh_app_cells_only(void){return g_app_s&&bh_cells_only(g_b.sc.scene);}
int bh_app_cells(void){return g_app_s&&g_app_s->voxel_active;}
bool bh_app_ray_hidden(void){return bh_ray_hidden()!=0;}
int bh_app_ray_state(void){
 if(!g_app_s||bh_ray_hidden())return 0;
 if(!g_app_s->voxel_active&&g_app_s->program)return 2;
 const char*path=g_app_ray_path[0]?g_app_ray_path:g_ray_path;
 if(!path[0])return 0;
 if(bbg_exists(path))return 2;
 char failed[1120];snprintf(failed,sizeof failed,"%s.failed",path);
 return bbg_exists(failed)?3:1;
}
int bh_app_ray_estimate(void){
 const char*path=g_app_ray_path[0]?g_app_ray_path:g_ray_path;
 return path[0]?(int)ceil(bh_est_read(path)):0;
}
#endif
