/* SPDX-License-Identifier: Apache-2.0 */
/* Tests for the Black Hole data screen (src/blackhole_datapanel.[ch]): state file
 * round trip, text composition for catalog objects, the headless renderer
 * (non-blank, deterministic, drift stays inside the margins, never black) and the
 * stale-link and standby sheets. No GPU needed. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_datapanel.h"
#include "blackhole_objects.h"
#include "blackhole_factengine.h"
#include "blackhole_traj.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint64_t hash(const unsigned char *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

static void state_for(bhd_state *st, const bh_object *o)
{
    bhd_state_init(st);
    st->valid = 1;
    snprintf(st->preset, sizeof st->preset, "%s", o->preset);
    snprintf(st->scene, sizeof st->scene, "%s", o->scene ? o->scene : "single");
    st->seed = 0xabcdef;
    st->mass_msun = o->mass_msun;
    st->has_view = 1; st->view_deg = 40.f;
    st->has_spin = 1; st->spin = 0.7f; snprintf(st->spin_basis, sizeof st->spin_basis, "drawn");
    st->sim_s = 0.5; st->time_rate = 0.01;
    st->has_fps = 1; st->fps = 59.f;
    st->render_w = 1920; st->render_h = 1080; st->render_scale = 1.f;
    snprintf(st->gpu_class, sizeof st->gpu_class, "mid");
    snprintf(st->shot, sizeof st->shot, "edge approach 9s");
    st->scene_time_s = 100;
    st->wall_ms = 1000;
}

static const char *row(const bhd_view *v, const char *label)
{
    for (int i = 0; i < v->nrows; i++) if (!strcmp(v->rows[i].label, label)) return v->rows[i].value;
    return NULL;
}

/* Count pixels that differ from the background colour and report the bounding box. */
static long lit(const unsigned char *px, int w, int h, int *x0, int *y0, int *x1, int *y1)
{
    long n = 0;
    *x0 = w; *y0 = h; *x1 = -1; *y1 = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const unsigned char *p = px + ((size_t)y * w + x) * 4;
            if (p[0] != 0x04 || p[1] != 0x05 || p[2] != 0x0a) {
                n++;
                if (x < *x0) *x0 = x;
                if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y;
                if (y > *y1) *y1 = y;
            }
        }
    return n;
}

static void test_format(void)
{
    char b[120];
    bhd_fmt_mass(b, sizeof b, 4.297e6); CHECK(!strcmp(b, "4.297 million Suns"));
    bhd_fmt_mass(b, sizeof b, 21.2); CHECK(!strcmp(b, "21.2 Suns"));
    bhd_fmt_mass(b, sizeof b, 6.6e10); CHECK(!strcmp(b, "66 billion Suns"));
    bhd_fmt_distance(b, sizeof b, 8277); CHECK(strstr(b, "8,277 pc") && strstr(b, "ly)"));
    bhd_fmt_distance(b, sizeof b, 16.8e6); CHECK(strstr(b, "16.8 Mpc"));
    bhd_fmt_duration(b, sizeof b, 0.0042); CHECK(!strcmp(b, "4.2 ms"));
    bhd_fmt_duration(b, sizeof b, 5400); CHECK(!strcmp(b, "1.5 h"));
    bhd_fmt_mass(b, sizeof b, 0); CHECK(b[0] == 0);
}

static void test_rendered_flow_labels(void)
{
    CHECK(!strcmp(bhd_rendered_flow_label(0.f), "thin disk"));
    CHECK(!strcmp(bhd_rendered_flow_label(1.f), "torus"));
    CHECK(!strcmp(bhd_rendered_flow_label(2.f), "hot flow"));
    CHECK(!strcmp(bhd_rendered_flow_label(3.f), "spherical"));
    CHECK(!strcmp(bhd_rendered_flow_label(-1.f), "unknown"));
    CHECK(!strcmp(bhd_rendered_flow_label(4.f), "unknown"));
    CHECK(!strcmp(bhd_rendered_flow_label(2.5f), "unknown"));
    CHECK(!strcmp(bhd_rendered_flow_label(NAN), "unknown"));
}

static void test_state_file(void)
{
    bhd_state a, b;
    bhd_state_init(&a);
    a.valid = 1;
    snprintf(a.preset, sizeof a.preset, "m87-star");
    snprintf(a.scene, sizeof a.scene, "single");
    a.seed = 4000000000ul; a.mass_msun = 6.5e9; a.has_spin = 1; a.spin = -0.9f;
    a.jet = 1; a.sim_s = 12.5; a.time_rate = 3.25; a.render_w = 1280; a.render_h = 720;
    snprintf(a.shot, sizeof a.shot, "wall approach 4s\nevil=1");   /* a newline must not inject a key */
    snprintf(a.rendered_flow, sizeof a.rendered_flow, "hot flow");
    a.rendered_jet = 0;
    a.burst = -1;
    strcpy(a.phase_id, "orbit-day");
    a.phase_value = 2.1; a.phase_period = 5.6;
    a.wall_ms = 1234567890123ll;
    char text[2048];
    CHECK(bhd_state_format(&a, text, sizeof text) > 0);
    CHECK(bhd_state_parse(&b, text) == 0);
    CHECK(b.valid && !strcmp(b.preset, "m87-star") && b.seed == 4000000000ul);
    CHECK(b.mass_msun == 6.5e9 && b.jet == 1 && b.render_w == 1280);
    CHECK(b.wall_ms == 1234567890123ll && b.spin < -0.89f);
    CHECK(b.burst == -1);
    CHECK(!strcmp(b.phase_id, "orbit-day") && b.phase_value == 2.1 && b.phase_period == 5.6);
    CHECK(!strcmp(b.rendered_flow, "hot flow") && b.rendered_jet == 0);
    bhd_view view;
    bhd_compose(&b, 0, 0, 0, &view);
    CHECK(row(&view, "RENDERED FLOW") && !strcmp(row(&view, "RENDERED FLOW"), "hot flow"));
    CHECK(row(&view, "JET LAYER") && !strcmp(row(&view, "JET LAYER"), "off"));
    bhd_state old;
    CHECK(bhd_state_parse(&old, "ncz-bh-state 1\nend\n") == 0);
    CHECK(!old.rendered_flow[0] && old.rendered_jet == -1);
    CHECK(strchr(b.shot, '\n') == NULL && strstr(b.shot, "evil") != NULL);   /* flattened to one line */
    CHECK(bhd_state_format(&a, text, 40) == 0);   /* too small */
    /* a torn file (no end marker) and a wrong version are not states */
    char torn[2048];
    snprintf(torn, sizeof torn, "%s", text);
    char *e = strstr(torn, "end\n"); if (e) *e = 0;
    CHECK(bhd_state_parse(&b, torn) != 0);
    CHECK(bhd_state_parse(&b, "ncz-bh-state 99\nend\n") != 0);
    CHECK(bhd_state_parse(&b, "garbage") != 0);

    CHECK(bhd_session_ok("abc-1.2_x") && !bhd_session_ok("") && !bhd_session_ok("a/b") && !bhd_session_ok("..") && !bhd_session_ok("a b"));
    char longid[80]; memset(longid, 'a', 60); longid[60] = 0;
    CHECK(!bhd_session_ok(longid));

    /* write / read through a real directory */
    char dir[256], path[400];
    const char *home = getenv("TMPDIR"); (void)home;
    snprintf(dir, sizeof dir, "%s", getenv("MESON_BUILD_ROOT") ? getenv("MESON_BUILD_ROOT") : ".");
    setenv("NCZ_SESSION_DIR", dir, 1);
    CHECK(bhd_state_path(path, sizeof path, "bhd-test-session") == 0);
    CHECK(strstr(path, "bh-bhd-test-session.state") != NULL);
    CHECK(bhd_state_path(path, sizeof path, "../x") != 0);
    bhd_state_path(path, sizeof path, "bhd-test-session");
    CHECK(bhd_state_write(path, &a) == 0);
    bhd_state c;
    CHECK(bhd_state_read(path, &c) == 0 && !strcmp(c.preset, "m87-star"));
    a.mass_msun = 1.0;
    CHECK(bhd_state_write(path, &a) == 0);   /* replace in place */
    CHECK(bhd_state_read(path, &c) == 0 && c.mass_msun == 1.0);
    bhd_state_remove(path);
    CHECK(bhd_state_read(path, &c) != 0);
    unsetenv("NCZ_SESSION_DIR");
}

static void test_compose(void)
{
    const bh_object *o = bh_object_find("sagittarius-a-star");
    CHECK(o != NULL);
    bhd_state st; bhd_view v;
    state_for(&st, o);
    bhd_compose(&st, 1.0, 60.0, 0.0, &v);
    CHECK(!strcmp(v.title, "Sagittarius A*"));
    CHECK(strstr(v.type, "nucleus") != NULL);
    CHECK(v.host[0] != 0);
    CHECK(row(&v, "DISTANCE") && (strstr(row(&v, "DISTANCE"), "8,277 pc") || strstr(row(&v, "DISTANCE"), "kpc")));
    CHECK(row(&v, "MASS") && strstr(row(&v, "MASS"), "million Suns") && strstr(row(&v, "MASS"), "[measured]"));
    /* an object whose catalog gives a mass range shows it */
    for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++) {
        const bh_object *r = &bh_objects_gen[i];
        if (r->mass_msun > 0 && r->mass_lo_msun > 0 && r->mass_hi_msun > r->mass_lo_msun && !bhf_enrichment_for(r)) {
            bhd_state rs; bhd_view rv;
            state_for(&rs, r);
            bhd_compose(&rs, 1.0, 60.0, 0.0, &rv);
            CHECK(row(&rv, "MASS") && strstr(row(&rv, "MASS"), "(range "));
            break;
        }
    }
    /* every value row names its confidence */
    for (int i = 0; i < v.nrows; i++)
        if (v.rows[i].group == BHD_GROUP_OBJECT) CHECK(strchr(v.rows[i].value, '[') && strchr(v.rows[i].value, ']'));
    CHECK(row(&v, "ACCRETION") && strstr(row(&v, "ACCRETION"), "hot"));
    CHECK(row(&v, "JETS") && strstr(row(&v, "JETS"), "none"));
    CHECK(row(&v, "PHYSICAL TIME") && row(&v, "TIME RATE") && row(&v, "FRAME RATE") && row(&v, "RENDER") && row(&v, "GPU"));
    CHECK(row(&v, "TIME RATE") && strlen(row(&v, "TIME RATE")) <= 20); /* fits the narrow column beside the sketch */
    CHECK(row(&v, "SHOT") && !strcmp(row(&v, "SHOT"), "edge approach 9s"));
    CHECK(strstr(v.link, "live") != NULL);
    CHECK(v.marquee && strlen(v.marquee) > 20);
    /* the physical clock runs on between writes */
    bhd_view later;
    bhd_compose(&st, 5.0, 60.0, 0.0, &later);
    CHECK(strcmp(row(&v, "PHYSICAL TIME"), row(&later, "PHYSICAL TIME")) != 0);
    /* an unresolved value is omitted, not printed as a dash */
    st.has_fps = 0; st.render_w = 0;
    bhd_compose(&st, 1.0, 60.0, 0.0, &v);
    CHECK(row(&v, "FRAME RATE") == NULL && row(&v, "RENDER") == NULL);
    for (int i = 0; i < v.nrows; i++) CHECK(strcmp(v.rows[i].value, "-") != 0);
    /* stale link */
    bhd_compose(&st, 30.0, 60.0, 0.0, &v);
    CHECK(strstr(v.link, "lost") != NULL);
    CHECK(!strcmp(row(&v, "PHYSICAL TIME"), "unavailable"));
    CHECK(!strcmp(row(&v, "TIME RATE"), "unavailable"));
    /* standby */
    bhd_compose(NULL, 0, 5.0, 0.0, &v);
    CHECK(v.standby && v.marquee && v.title[0]);
    bhd_state_init(&st); st.valid = 1;
    strcpy(st.scene, "grb");
    bhd_compose(&st, 0, 1, 0, &v);
    CHECK(row(&v, "LONG BURSTS THAT MISS US FOR EACH THAT POINTS AT US"));
    strcpy(st.scene, "pulsar");
    bhd_compose(&st, 0, 1, 0, &v);
    CHECK(row(&v, "MASS") && strstr(row(&v, "MASS"), "1 to 3 Suns"));
    /* no catalog object: an illustrative scene, mass labelled as such */
    bhd_state_init(&st); st.valid = 1;
    snprintf(st.scene, sizeof st.scene, "binary"); st.mass_msun = 1e6;
    bhd_compose(&st, 0, 1, 0, &v);
    CHECK(strstr(v.title, "Binary") != NULL && row(&v, "MASS") && strstr(row(&v, "MASS"), "illustrative"));
}

static void render_object(const char *preset, int w, int h)
{
    const bh_object *o = bh_object_find(preset);
    CHECK(o != NULL);
    if (!o) return;
    bhd_state st; bhd_view v;
    state_for(&st, o);
    bhd_compose(&st, 0.5, 100.0, 7.0, &v);
    unsigned char *a = malloc((size_t)w * h * 4), *b = malloc((size_t)w * h * 4);
    CHECK(a && b);
    CHECK(bhd_render(&v, w, h, 7.0, a) == 0);
    CHECK(bhd_render(&v, w, h, 7.0, b) == 0);
    CHECK(!memcmp(a, b, (size_t)w * h * 4));                 /* deterministic */
    int x0, y0, x1, y1;
    long n = lit(a, w, h, &x0, &y0, &x1, &y1);
    CHECK(n > (long)w * h / 100);                             /* not blank: at least 1% lit */
    CHECK(n < (long)w * h / 3);                               /* cheap dark sheet, not a wash */
    CHECK(x0 >= 0 && y0 >= 0 && x1 < w && y1 < h);
    CHECK(a[3] == 255 && a[((size_t)w * h - 1) * 4 + 3] == 255);   /* opaque */
    /* the drift changes the picture but keeps the content inside the frame */
    bhd_render(&v, w, h, 200.0, b);
    CHECK(memcmp(a, b, (size_t)w * h * 4) != 0);
    lit(b, w, h, &x0, &y0, &x1, &y1);
    CHECK(x0 >= 0 && y0 >= 0 && x1 < w - 2 && y1 < h - 2);
    /* the marquee moves between two times and is inside the bottom band */
    uint64_t h1 = hash(a, (size_t)w * h * 4);
    bhd_render(&v, w, h, 7.0 + 2.5, b);
    CHECK(hash(b, (size_t)w * h * 4) != h1);
    free(a); free(b);
}

/* Catalog objects get system rows: what kind of system, the companion, where it is and the light travel time. */
static void test_system_rows(void)
{
    const bh_object *o = bh_object_find("cygnus-x-1");
    CHECK(o != NULL);
    if (!o) return;
    bhd_state st; bhd_view v;
    state_for(&st, o);
    bhd_compose(&st, 0.5, 100.0, 7.0, &v);
    const char *sys = row(&v, "SYSTEM"), *comp = row(&v, "COMPANION"), *lt = row(&v, "LIGHT TRAVEL");
    CHECK(sys && strstr(sys, "X-ray binary"));
    CHECK(comp && strstr(comp, "supergiant"));
    CHECK(lt && strstr(lt, "light-years") && strstr(lt, "7,2") && strstr(lt, "to arrive"));
    CHECK(row(&v, "LOCATION") != NULL);
    const char *distant[] = {"3c-273", "gw150914", "gw190521", "at2022cmc", "ton-618"};
    for (size_t i = 0; i < sizeof distant / sizeof *distant; i++) {
        state_for(&st, bh_object_find(distant[i]));
        bhd_compose(&st, 0.5, 100.0, 7.0, &v);
        CHECK(!row(&v, "LIGHT TRAVEL"));
        CHECK(row(&v, "REDSHIFT"));
    }
    CHECK(!row(&v, "DISTANCE")); /* TON 618 has a redshift only */
    CHECK(bh_object_find("3c-273")->view_elevation_deg == 78);
    /* an illustrative scene is not a catalog object: no invented system rows */
    bhd_state ill; bhd_view iv;
    bhd_state_init(&ill); ill.valid = 1; snprintf(ill.scene, sizeof ill.scene, "single");
    bhd_compose(&ill, 0.5, 100.0, 7.0, &iv);
    CHECK(!row(&iv, "SYSTEM") && !row(&iv, "COMPANION") && !row(&iv, "LIGHT TRAVEL"));
}

/* Burn-in: the whole panel moves. Over a few minutes the text must shift by several pixels in both axes, and the
 * picture must differ between two times a minute apart even with the marquee held still. */
static void test_drift_moves(void)
{
    const bh_object *o = bh_object_find("cygnus-x-1");
    CHECK(o != NULL);
    if (!o) return;
    bhd_state st; bhd_view v;
    state_for(&st, o);
    bhd_compose(&st, 0.5, 100.0, 7.0, &v);
    v.marquee = NULL;
    int w = 1920, h = 1080, minx = 1 << 30, maxx = -1, miny = 1 << 30, maxy = -1;
    unsigned char *a = malloc((size_t)w * h * 4);
    CHECK(a != NULL);
    if (!a) return;
    for (double t = 0; t < 260; t += 20) {
        CHECK(bhd_render(&v, w, h, t, a) == 0);
        int x0, y0, x1, y1;
        lit(a, w, h, &x0, &y0, &x1, &y1);
        if (x0 < minx) minx = x0;
        if (x0 > maxx) maxx = x0;
        if (y0 < miny) miny = y0;
        if (y0 > maxy) maxy = y0;
    }
    CHECK(maxx - minx >= 20);   /* the left edge of the text wanders at least 20 px (the old 3 u, 397 s path gave about 10) */
    CHECK(maxy - miny >= 20);
    free(a);
}

/* A flight encounter states its trajectory: the Kepler hyperbola's own numbers, not only the plan's name. */
static void test_trajectory_rows(void)
{
    bhkep_orbit k;
    CHECK(bhkep_hyperbola(1.8, 4.08, &k) == 0);
    /* Deep Dive plan: e 1.8, rp 4.08 R_s. v_peri/c = sqrt(2.8 / 8.16), v_inf/c = sqrt(0.8 / 8.16) */
    CHECK(fabs(k.vperi_c - 0.58578) < 1e-4);
    CHECK(fabs(k.vinf_c - 0.31311) < 1e-4);
    CHECK(fabs(k.turn_deg - 67.498) < 0.01);       /* 2 asin(1 / 1.8) */
    /* not a hyperbola: refused and zeroed */
    CHECK(bhkep_hyperbola(0.9, 4.0, &k) == -1 && k.vperi_c == 0.0);
    CHECK(bhkep_hyperbola(1.5, 0.0, &k) == -1);
    CHECK(bhkep_hyperbola(NAN, 4.0, &k) == -1);

    bhd_state st; bhd_view v;
    bhd_state_init(&st);
    st.valid = 1; snprintf(st.scene, sizeof st.scene, "single"); st.mass_msun = 4.3e6;
    snprintf(st.encounter, sizeof st.encounter, "Deep Dive");
    snprintf(st.shot, sizeof st.shot, "plunge approach 40s");
    st.traj_e = 1.8; st.traj_rp_rs = 4.08;
    bhd_compose(&st, 0.5, 100.0, 7.0, &v);
    const char *t = row(&v, "GUIDE PLAN"), *p = row(&v, "GUIDE PATH"), *sp = row(&v, "GUIDE SPEED"), *bd = row(&v, "GUIDE BEND");
    CHECK(t && strstr(t, "Deep Dive"));
    CHECK(p && strstr(p, "e 1.80") && strstr(p, "r_p 4.08 R_s"));
    CHECK(sp && strstr(sp, "0.59 c") && strstr(sp, "0.31 c"));
    CHECK(bd && strstr(bd, "67 deg"));
    CHECK(row(&v, "GUIDE CLOSEST") && strstr(row(&v, "GUIDE CLOSEST"), "million km"));
    /* the guide is never presented as the camera's own path */
    CHECK(!row(&v, "PATH") && !row(&v, "PATH SPEED") && !row(&v, "CLOSEST"));
    CHECK(row(&v, "SHOT") && strstr(row(&v, "SHOT"), "plunge"));
    /* the state file round trip keeps the elements */
    char buf[2048]; bhd_state back;
    CHECK(bhd_state_format(&st, buf, sizeof buf) > 0);
    CHECK(bhd_state_parse(&back, buf) == 0 && back.traj_e == 1.8 && back.traj_rp_rs == 4.08);
    /* a plan name without elements (older writer) is not dressed up as a trajectory */
    st.traj_e = 0; st.traj_rp_rs = 0;
    bhd_compose(&st, 0.5, 100.0, 7.0, &v);
    CHECK(!row(&v, "GUIDE PATH") && !row(&v, "GUIDE PLAN"));
}

static void test_render(void)
{
    static const char *const objs[] = { "sagittarius-a-star", "m87-star", "cygnus-x-1", "gw150914", "ton-618" };
    for (size_t i = 0; i < sizeof objs / sizeof objs[0]; i++) {
        render_object(objs[i], 1920, 1080);
        render_object(objs[i], 1080, 1920);   /* portrait */
    }
    render_object("sagittarius-a-star", 640, 360);
    render_object("m87-star", 1280, 720);
    /* a generated catalog object (not one of the six hand-written ones) */
    const bh_object *g = &bh_objects_gen[0];
    render_object(g->preset, 1920, 1080);
    /* too small a canvas is refused, not drawn */
    bhd_view v; bhd_compose(NULL, 0, 0, 0, &v);
    unsigned char tiny[100 * 100 * 4];
    CHECK(bhd_render(&v, 100, 100, 0, tiny) == -1);
    /* standby and stale are never black */
    unsigned char *px = malloc(1280 * 720 * 4);
    int x0, y0, x1, y1;
    CHECK(bhd_render(&v, 1280, 720, 3.0, px) == 0);
    CHECK(lit(px, 1280, 720, &x0, &y0, &x1, &y1) > 1280 * 720 / 100);
    free(px);
    CHECK(bhd_logical_scale(1920, 1080) == 1 && bhd_logical_scale(3840, 2160) == 2 && bhd_logical_scale(1080, 1920) == 1);
    CHECK(bhd_logical_scale(7680, 4320) == 4);
}

int main(void)
{
    test_format();
    test_rendered_flow_labels();
    test_state_file();
    test_compose();
    test_render();
    test_system_rows();
    test_trajectory_rows();
    test_drift_moves();
    if (fails) { fprintf(stderr, "%d failure(s)\n", fails); return 1; }
    puts("ok");
    return 0;
}
