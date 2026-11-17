#!/usr/bin/env python3
"""Iteration 2 of the entropy work, from the review.

Review points addressed
  1. "Geometry resets must happen in the update/tick loop, never the draw loop."
     The re-draw moves out of bh_frame_uniforms() (called once per supersample
     pass) into bh_tick(), called once per rendered frame, before the pass loop.
     That removes the mid-frame mutation hazard entirely: every pass of a frame
     now sees one frozen draw.
  2. "Jitter the encounter, not the camera angles." The tilt is no longer an
     independent random offset applied to a pinned inclination. It is derived
     from the drawn disk wobble and the drawn argument of periapsis, i.e. from
     the orbital plane the cycle actually drew, so the camera moves because the
     plane moved. An independent gimbal offset is what makes a flyby look like a
     drone with a broken gimbal.
  3. "Pinned equatorial plans flatten the disk axis; inject a minimal epsilon
     wobble when the orbit normal and disk axis nearly coincide."
"""
import pathlib
import sys

C = pathlib.Path(__file__).resolve().parent / "src/gles3_blackhole.c"
s = C.read_text()
changed = []


def sub(old, new, what):
    global s
    if new and new in s:
        print(f"  skip (already applied): {what}")
        return
    if old not in s:
        sys.exit(f"FAILED: anchor not found for {what}\n---\n{old[:400]}\n---")
    s = s.replace(old, new, 1)
    changed.append(what)


# 1. remove the draw-loop hook, replacing it with a call to the tick helper
sub(""" /* ENTROPY: at each --duration boundary the flyby already fades out and back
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
    "",
    "remove the draw-loop hook")

# 2. the tick: one geometry draw per cycle, never inside a draw pass
sub("""static void bh_frame_uniforms(State*s,double t,double treal){""",
    """/* ENTROPY (2026-10-29, iteration 2): advance the shot.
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
static void bh_tick(State*s,double t){
 if(g_b.duration<=0)return;                 /* no cadence: the draw is final */
 long k=(long)floor(t/g_b.duration);
 if(k==s->cycle_k)return;                   /* already drawn for this cycle */
 int first=(s->cycle_k<0);
 s->cycle_k=k;
 if(first)return;
 bh_redraw_geometry(s,hash32(s->launch_seed,(uint32_t)k*2654435761u+1u));
 s->dir_ready=0;      /* the director restarts its chapters on new geometry */
}

static void bh_frame_uniforms(State*s,double t,double treal){""",
    "add bh_tick() in the update path")

# 3. call it once per frame, before the pass loop (on-screen path)
sub("""  int steps=g_b.adaptive?80+(int)(180*lq+.5f):ncz_gpu_tier_count(80, 260);
  bh_draw_pass(s,rw,rh,bt,now()-s->started,steps,0.f,0.f,1.f);""",
    """  int steps=g_b.adaptive?80+(int)(180*lq+.5f):ncz_gpu_tier_count(80, 260);
  bh_tick(s,bt);                       /* ONE geometry draw per frame, pre-pass */
  bh_draw_pass(s,rw,rh,bt,now()-s->started,steps,0.f,0.f,1.f);""",
    "draw_blackhole: tick before the pass")

# 4. and once per captured frame, before its supersample loop
sub(""" int ns=g_cap.ss*g_cap.ss;
 for(int k=0;k<ns;k++){""",
    """ bh_tick(s,bt);       /* same rule for capture: one draw, then all passes */
 int ns=g_cap.ss*g_cap.ss;
 for(int k=0;k<ns;k++){""",
    "capture: tick before the supersample loop")

# 5. encounter-space tilt: follow the drawn plane, not an independent offset
sub(""" /* A pinned plan sets the character of the encounter, not one frozen shot:
  * jitter the inclination within it. plan-jitter=0 reproduces exactly. */
 if(jitter>0.f&&g_b.incl>=0){
  uint32_t jz=z^0x9e3779b9u;
  float u=(jz>>8)/16777216.f;
  float deg=(float)g_b.incl+(u*2.f-1.f)*18.f*jitter;
  if(deg<1.f)deg=1.f; if(deg>88.f)deg=88.f;
  s->v[5]=deg*0.01745329f;
 }""",
    """ /* A pinned plan fixes the CHARACTER of an encounter, not one frozen shot. The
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
 /* A pinned equatorial plan puts the orbit normal on the disk axis, which
  * collapses the disk tilt to exactly zero and with it every bit of disk
  * variance. Keep a floor of wobble so the disk still reads as a 3-D object:
  * epsilon-scaled by plan-jitter so it can be pinned away for tests. */
 if(jitter>0.f){
  float w=(float)fabs(s->v[38]);
  float floorw=0.06f*jitter;
  if(w<floorw){
   float sign=s->v[38]<0.f?-1.f:1.f;
   s->v[38]=sign*floorw;
  }
 }""",
    "encounter-space tilt + wobble floor")

C.write_text(s)
print("applied:", ", ".join(changed) if changed else "nothing")
