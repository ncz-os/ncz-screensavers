#!/usr/bin/env python3
"""Apply the per-cycle entropy patch to the 0.8.18 engine.

What it changes and why
  init_blackhole() draws the whole per-launch set (inclination, disk axis,
  eccentricity, approach, path harmonics) ONCE per process. Black Hole lives for
  hours, so --duration restarted the flyby with a new phase but the SAME
  inclination, SAME disk axis, SAME approach: the same shot rewound every five
  minutes. This teaches the engine to re-draw the viewing geometry at each
  duration boundary, inside the 1.2 s fade it already renders there.

  A pinned flight plan defines CHARACTER (which encounter), not a fixed shot, so
  a new plan-jitter option jitters inclination and the distance band per cycle
  around the plan's values. plan-jitter=0 pins exact reproduction for tests.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent
C = ROOT / "src/gles3_blackhole.c"
H = ROOT / "src/blackhole_opts.h"
s = C.read_text()
h = H.read_text()
changed = []


def sub(old, new, what, count=1):
    global s
    if new and new in s:
        print(f"  skip (already applied): {what}")
        return
    if old not in s:
        sys.exit(f"FAILED: anchor not found for {what}\n---\n{old[:300]}\n---")
    s = s.replace(old, new, count)
    changed.append(what)


# ---------------------------------------------------------------- State fields
sub(" uint32_t launch_seed;\n float last_fade;",
    " uint32_t launch_seed;\n"
    " /* ENTROPY (2026-10-29): index of the --duration cycle the geometry was\n"
    "  * last drawn for, plus the seed that draw used, so a new cycle re-draws the\n"
    "  * viewing geometry while a palette change does not. -1 = not drawn yet. */\n"
    " long cycle_k;\n"
    " float last_fade;",
    "State: cycle_k")

# --------------------------------------------------------------- apply_overrides
# Move the option overrides out of init so the re-draw path can reuse them
# verbatim (a re-draw must not lose --disk-brightness and friends).
OVR_OLD = """ /* ---- option overrides of the per-launch draws (defaults change nothing) */
 s->v[3]*=(float)ncz_opts_get_float(&g_o,"disk-brightness");
 s->v[7]*=(float)ncz_opts_get_float(&g_o,"jet");
 s->v[8]*=(float)ncz_opts_get_float(&g_o,"star-density")*((!strcmp(ncz_gpu_class_current(),"weak")&&!ncz_opts_is_set(&g_o,"star-density"))?0.5f:1.f);
 s->v[2]*=(float)ncz_opts_get_float(&g_o,"temperature");
 s->v[4]*=(float)ncz_opts_get_float(&g_o,"rotation-speed")*(1.f+1.5f*g_b.spin);
 s->v[42]*=(float)ncz_opts_get_float(&g_o,"precession");
 if(g_b.incl>=0)s->v[5]=g_b.incl*0.01745329f;
 if(g_b.flyby==0&&g_b.dmin>0)s->v[12]=fmaxf((float)g_b.dmin,5.4f);
 s->v[1]*=BH_SC_ZOOM[g_b.sc.scene];
 {double lens=ncz_opts_get_float(&g_o,"lens");if(lens>0)s->v[1]=(float)lens;}
"""
OVR_NEW = """ /* ---- option overrides of the per-launch draws (defaults change nothing) */
 bh_apply_overrides(s);
"""

NEW_FUNCS = r"""
/* ===========================================================================
 * ENTROPY: re-draw the viewing geometry at every --duration boundary.
 *
 * init_blackhole() draws the per-launch set once, when the process starts. A
 * screensaver process lives for hours, so --duration restarted the flyby with a
 * new phase but kept the SAME inclination, disk spin axis, eccentricity and
 * approach: every five minutes the same shot came back. (Operator, 2026-10-29:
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
static void bh_apply_overrides(State*s){
 s->v[3]*=(float)ncz_opts_get_float(&g_o,"disk-brightness");
 s->v[7]*=(float)ncz_opts_get_float(&g_o,"jet");
 s->v[8]*=(float)ncz_opts_get_float(&g_o,"star-density")*((!strcmp(ncz_gpu_class_current(),"weak")&&!ncz_opts_is_set(&g_o,"star-density"))?0.5f:1.f);
 s->v[2]*=(float)ncz_opts_get_float(&g_o,"temperature");
 s->v[4]*=(float)ncz_opts_get_float(&g_o,"rotation-speed")*(1.f+1.5f*g_b.spin);
 s->v[42]*=(float)ncz_opts_get_float(&g_o,"precession");
 if(g_b.incl>=0)s->v[5]=g_b.incl*0.01745329f;
 if(g_b.flyby==0&&g_b.dmin>0)s->v[12]=fmaxf((float)g_b.dmin,5.4f);
 s->v[1]*=BH_SC_ZOOM[g_b.sc.scene];
 {double lens=ncz_opts_get_float(&g_o,"lens");if(lens>0)s->v[1]=(float)lens;}
}

static void bh_redraw_geometry(State*s,uint32_t z){
 float jitter=(float)ncz_opts_get_float(&g_o,"plan-jitter");
 /* --- the draw, in init_blackhole()'s order and ranges ------------------- */
 s->v[1]=rnd(&z,.82,1.15);
 s->v[2]=rnd(&z,.45,1);
 s->v[3]=rnd(&z,.72,1.3);
 s->v[4]=(rnd(&z,0,1)<.5?-1:1)*rnd(&z,.65,1.35);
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
 s->v[31]=(rnd(&z,0,1)<.5)?-1.f:1.f;
 s->v[32]=rnd(&z,0.32,0.92);
 s->v[33]=rnd(&z,0.65,1.35);
 s->v[34]=rnd(&z,0,6.2831853);
 { /* disk spin axis (uniform on the sphere), wobble, precession axis + rate */
  float u1=rnd(&z,0,1),u2=rnd(&z,0,1);
  float cz=1.f-2.f*u1;
  float sn=sqrtf(fmaxf(0.f,1.f-cz*cz));
  float th=6.2831853f*u2,ct=cosf(th),st=sinf(th);
  s->v[35]=ct*sn; s->v[36]=st*sn; s->v[37]=cz;
  s->v[38]=(rnd(&z,0,1)<.5?-1.f:1.f)*rnd(&z,0,1);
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
 /* A pinned plan sets the character of the encounter, not one frozen shot:
  * jitter the inclination within it. plan-jitter=0 reproduces exactly. */
 if(jitter>0.f&&g_b.incl>=0){
  uint32_t jz=z^0x9e3779b9u;
  float u=(jz>>8)/16777216.f;
  float deg=(float)g_b.incl+(u*2.f-1.f)*18.f*jitter;
  if(deg<1.f)deg=1.f; if(deg>88.f)deg=88.f;
  s->v[5]=deg*0.01745329f;
 }
 fprintf(stderr,"[diag] blackhole launch seed=%u cycle=%ld re-roll=1 inclination=%.2f "
                "palette=%d flyby=%d periapsis=%.3f disk_axis=(%.3f,%.3f,%.3f,wobble=%.3f) "
                "orbit_e=%.3f orbit_omega=%.3f path_e_swing=%.3f\n",
         s->launch_seed,s->cycle_k,s->v[5],(int)s->v[10],(int)s->v[9],s->v[12],
         s->v[35],s->v[36],s->v[37],s->v[38],s->v[45],s->v[46],s->v[32]);
}
"""

sub(OVR_OLD, OVR_NEW, "init: overrides -> bh_apply_overrides()")
sub("static void bh_frame_uniforms(State*s,double t,double treal){",
    NEW_FUNCS + "\nstatic void bh_frame_uniforms(State*s,double t,double treal){",
    "add bh_apply_overrides + bh_redraw_geometry")

# ------------------------------------------------------------- the cycle hook
sub(""" float aexp,ajet;
 bh_audio_factors(&aexp,&ajet);""",
    """ float aexp,ajet;
 bh_audio_factors(&aexp,&ajet);
 /* ENTROPY: at each --duration boundary the flyby already fades out and back
  * in; draw a NEW viewing geometry inside that fade so the next five minutes
  * are a different shot rather than the same one rewound. The first frame only
  * records the cycle index: the init draw is already this cycle's geometry. */
 if(b->duration>0){
  long k=(long)floor(t/b->duration);
  if(k!=s->cycle_k){
   int first=(s->cycle_k<0);
   s->cycle_k=k;
   if(!first){
    bh_redraw_geometry(s,hash32(s->launch_seed,(uint32_t)k*2654435761u+1u));
    s->dir_ready=0;      /* the director restarts its chapters on new geometry */
   }
  }
 }""",
    "frame_uniforms: per-cycle re-draw")

# ------------------------------------------------- distance jitter within plan
sub("""  if(dmin<3.2)dmin=3.2;if(dmax<dmin+1.)dmax=dmin+1.;""",
    """  if(dmin<3.2)dmin=3.2;if(dmax<dmin+1.)dmax=dmin+1.;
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
   }}""",
    "flyby: per-cycle distance jitter")

# ------------------------------------- automatic inclination follows the draw
sub(""" glUniform1f(s->incl,b->incl>=0?b->incl*0.01745329f:BH_SC_INCL[b->sc.scene]);""",
    """ /* Automatic geometry follows the DRAWN inclination for the single hole, so a
  * per-cycle re-draw actually tilts the view; scenes keep their tuned default
  * because their geometry tables assume it. */
 glUniform1f(s->incl,b->incl>=0?b->incl*0.01745329f
                            :(b->sc.scene?BH_SC_INCL[b->sc.scene]:s->v[5]));""",
    "automatic inclination follows the draw")

# ------------------------------------------------------------- init: cycle_k
sub(" s->launch_seed=z;\n",
    " s->launch_seed=z;\n s->cycle_k=-1;\n",
    "init: cycle_k=-1")

C.write_text(s)

# ------------------------------------------------------------- the option entry
if '"plan-jitter"' not in h:
    anchor = """ {"disk-inclination", NCZ_OPT_FLOAT, "-1", -1, 90, "", "", NULL,"""
    entry = """ {"plan-jitter", NCZ_OPT_FLOAT, "0.30", 0, 1, "", "", NULL,
  "Plan jitter", "How far each five-minute re-roll may wander from a pinned flight plan: the camera inclination moves by up to 18x this many degrees and the distance band by up to 60 percent. Keeps an encounter's character while making every pass a different shot. 0 reproduces a plan exactly (use it for tests and stills).", "Camera"},
"""
    if anchor not in h:
        sys.exit("FAILED: opts anchor not found")
    h = h.replace(anchor, entry + anchor, 1)
    H.write_text(h)
    changed.append("opt: plan-jitter")
else:
    print("  skip (already applied): opt: plan-jitter")

print("applied:", ", ".join(changed) if changed else "nothing (already patched)")
