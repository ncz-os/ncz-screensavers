/* SPDX-License-Identifier: Apache-2.0 */
/* The "grb-far" scene: a gamma-ray burst as observers see it, a short flash of
 * gamma rays in a distant galaxy and a glow that fades. Included by
 * bh_exotic_collapse.h; the gas is drawn by bh_voxel_collapse.h.
 *
 * The timeline, ages, colors and supernova of the burst are those of the "grb"
 * scene (same sources), started BHCL_FAR_OUT seconds into the cycle.
 * OBSERVED: long bursts sit in small, irregular star-forming galaxies, on
 *   their brightest regions (Fruchter et al. 2006, doi:10.1038/nature04787);
 *   short ones are often well away from the middle of their galaxy (Fong and
 *   Berger 2013, doi:10.1088/0004-637X/776/1/18). GRB 221009A and GRB 170817A
 *   as in bh_exotic_collapse.h.
 * ARTISTIC: the galaxies are model galaxies, not pictures of the real hosts.
 *   The jets are drawn far too large and from the side: we could only see the
 *   gamma rays from nearly down a jet, and telescopes see a point. The flash
 *   is one smooth pulse, and the fading is drawn much slower than real. */
#ifndef BH_GRB_FAR_H
#define BH_GRB_FAR_H

/* The same burst as the close scene, on this scene's clock. */
static inline void bhcl_far_burst(const BhSceneCfg *c, double t, long k, BhcBurst *s, double *after) {
    BhSceneCfg close_up = *c;
    close_up.scene = BH_SC_GRB;
    close_up.grb_view = BHCL_AIMED;
    double out = bhcl_kind(c) == BHCL_SHORT ? BHCL_SHORT_OUT : BHCL_LONG_OUT;
    bhcl_burst(&close_up, t + out - BHCL_FAR_OUT, k, s);
    *after = t - BHCL_FAR_OUT;
}

/* The gamma-ray flash at the source, 0..1: one rise and one fall. A short
 * burst is fainter; flashing reduced makes it a slow, low swell. */
static inline double bhcl_far_flash(const BhSceneCfg *c, double after) {
    double faint = bhcl_kind(c) != BHCL_SHORT ? 1. : c->grb_event == BHCL_EVENT_170817A ? .25 : .5;
    if (c->grb_burst == BH_BIRTH_FLASH_OFF) return .15 * faint * bhcl_pulse(after, 2.5, 3.);
    return bhb_flash_gain(c->grb_burst) * faint * bhcl_pulse(after, .25, 1.8);
}

/* The light of what is left at the source, 0..1: it only fades, but for the
 * supernova of a long burst. Its pace is drawn for viewing. */
static inline double bhcl_far_glow(const BhSceneCfg *c, const BhcBurst *s, double after) {
    if (after <= 0.) return 0.;
    double fade = pow(1. + after / 7., -.9) * bhcl_step(0., 1.5, after);
    return fade + (bhcl_kind(c) == BHCL_SHORT ? 0. : .45 * s->nova);
}

static inline void bhcl_far_camera(const BhSceneCfg *c, double t, BhbCamera *cam) {
    double z = t / BHCL_FAR_CYCLE, d = 5.4 - 1.2 * bhcl_step(0., 1., z), polar = 1.05;
    float az = .30f + .0035f * (float)t + .5f * (bhs_u(c->seed, 0, 715) - .5f);
    /* The view is centered a little toward the middle of the galaxy. */
    float at[3] = {-.20f, -.12f, 0.f};
    cam->pos[0] = (float)(d * sin(polar)) * cosf(az); cam->pos[1] = (float)(d * sin(polar)) * sinf(az);
    cam->pos[2] = (float)(d * cos(polar));
    bhb_look(cam, at);
}

static inline const char *bhcl_far_status(const BhSceneCfg *c, double t, long k, char *out, size_t n, double *value) {
    BhcBurst s;
    double after;
    bhcl_far_burst(c, t, k, &s, &after);
    int brief = bhcl_kind(c) == BHCL_SHORT;
    double days = s.age_s / 86400.;
    if (after < 0.) { snprintf(out, n, "a galaxy far away"); return "far-galaxy"; }
    if (after < 5.) {
        snprintf(out, n, "%s", c->grb_event == BHCL_EVENT_170817A ? "faint gamma rays reach us" : "a gamma-ray flash");
        return "far-gamma";
    }
    *value = s.age_s;
    if (brief && days > .5 && days < 12.) { bhcl_age(out, n, "kilonova", s.age_s); return "far-kilonova"; }
    if (!brief && s.nova > .6) { bhcl_age(out, n, "supernova", s.age_s); return "far-supernova"; }
    if (c->grb_event == BHCL_EVENT_170817A) { bhcl_age(out, n, "late afterglow", s.age_s); return "far-late"; }
    bhcl_age(out, n, s.band < .5 ? "X-ray glow" : s.band < 1.5 ? "visible glow" : "radio glow", s.age_s);
    return s.band < .5 ? "far-xray" : s.band < 1.5 ? "far-visible" : "far-radio";
}

static inline int bhcl_far_mark(const BhSceneCfg *c, double t, long k, BhbMark *m) {
    BhcBurst s;
    double after;
    bhcl_far_burst(c, t, k, &s, &after);
    int brief = bhcl_kind(c) == BHCL_SHORT;
#define BHCL_LINE(...) snprintf(m->lines[m->count], sizeof m->lines[0], __VA_ARGS__), m->count++
    m->bare = 1;
    if (after < 3. || after > 45.) {
        if (c->grb_event == BHCL_EVENT_221009A) { BHCL_LINE("GRB 221009A"); BHCL_LINE("light took 1.9 billion yr"); }
        else if (c->grb_event == BHCL_EVENT_170817A) { BHCL_LINE("GRB 170817A"); BHCL_LINE("130 million light-years"); }
        else { BHCL_LINE("SEEN FROM FAR AWAY"); BHCL_LINE("a model burst"); }
        BHCL_LINE("galaxy drawn as a model");
    } else if (after < 24.) {
        BHCL_LINE("JETS: ILLUSTRATION");
        BHCL_LINE("drawn far too large");
        BHCL_LINE("telescopes see a point");
    } else {
        BHCL_LINE("A JET AIMED NEAR US");
        BHCL_LINE("most bursts miss us");
        BHCL_LINE("%s", brief ? "1 short in 25 to 180 hits" : "1 long in 75 to 500 hits");
    }
#undef BHCL_LINE
    return 1;
}
#endif
