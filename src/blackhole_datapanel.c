/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_datapanel.c - the Black Hole data screen: state file, text
 * composition and the CPU panel renderer. Pure C, no GL (the presenter is in
 * blackhole_datapanel_gl.c). See blackhole_datapanel.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_flight_plans.h"
#include "blackhole_datapanel.h"
#include "blackhole_traj.h"
#include "blackhole_overlay.h"
#include "blackhole_objects.h"
#include "blackhole_objects_data_gen.h"
#include "bh_compact.h"
#include "blackhole_facts.h"
#include "blackhole_factengine.h"
#include "blackhole_screens_gen.h"
#include "ncz_preset_io.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define bhd_mkdir(p) _mkdir(p)
#define bhd_getpid() ((long)GetCurrentProcessId())
#else
#define bhd_mkdir(p) mkdir((p), 0700)
#define bhd_getpid() ((long)getpid())
#endif

/* ------------------------------------------------------------------ */
/* formatting                                                          */
/* ------------------------------------------------------------------ */

static void fmt_commas(char *out, size_t n, double v)
{
    char raw[40];
    snprintf(raw, sizeof raw, "%.0f", v);
    size_t len = strlen(raw), j = 0;
    for (size_t i = 0; i < len && j + 2 < n; i++) {
        if (i && (len - i) % 3 == 0) out[j++] = ',';
        out[j++] = raw[i];
    }
    out[j] = 0;
}

/* A count with a scale word: 8,277 / 27,000 / 54.8 million / 2.1 billion. */
static void fmt_count(char *out, size_t n, double v)
{
    if (v < 1e4) { fmt_commas(out, n, v); return; }
    if (v < 1e6) {
        double r = v;
        double mag = pow(10.0, floor(log10(v)) - 1.0);   /* two significant figures */
        r = floor(v / mag + 0.5) * mag;
        fmt_commas(out, n, r);
        return;
    }
    if (v < 1e9) { snprintf(out, n, "%.3g million", v / 1e6); return; }
    snprintf(out, n, "%.3g billion", v / 1e9);
}

void bhd_fmt_mass(char *out, size_t n, double m)
{
    if (!(m > 0)) { if (n) out[0] = 0; return; }
    if (m < 1e3) snprintf(out, n, "%.4g Suns", m);
    else if (m < 1e6) snprintf(out, n, "%.4g thousand Suns", m / 1e3);
    else if (m < 1e9) snprintf(out, n, "%.4g million Suns", m / 1e6);
    else snprintf(out, n, "%.4g billion Suns", m / 1e9);
}

void bhd_fmt_distance(char *out, size_t n, double pc)
{
    if (!(pc > 0)) { if (n) out[0] = 0; return; }
    char a[48], b[48];
    if (pc < 1e4) { fmt_commas(a, sizeof a, pc); snprintf(a + strlen(a), sizeof a - strlen(a), " pc"); }
    else if (pc < 1e6) snprintf(a, sizeof a, "%.3g kpc", pc / 1e3);
    else if (pc < 1e9) snprintf(a, sizeof a, "%.3g Mpc", pc / 1e6);
    else snprintf(a, sizeof a, "%.3g Gpc", pc / 1e9);
    fmt_count(b, sizeof b, pc * 3.26156);
    snprintf(out, n, "%s (about %s ly)", a, b);
}

void bhd_fmt_duration(char *out, size_t n, double s)
{
    if (!(s >= 0)) { if (n) out[0] = 0; return; }
    if (s < 1e-6) snprintf(out, n, "%.3g ns", s * 1e9);
    else if (s < 1e-3) snprintf(out, n, "%.3g us", s * 1e6);
    else if (s < 1.0) snprintf(out, n, "%.3g ms", s * 1e3);
    else if (s < 60.0) snprintf(out, n, "%.3g s", s);
    else if (s < 3600.0) snprintf(out, n, "%.3g min", s / 60.0);
    else if (s < 86400.0) snprintf(out, n, "%.3g h", s / 3600.0);
    else snprintf(out, n, "%.3g days", s / 86400.0);
}

static void copy_str(char *dst, size_t n, const char *src)
{
    if (!n) return;
    if (!src) { dst[0] = 0; return; }
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

/* ------------------------------------------------------------------ */
/* state                                                               */
/* ------------------------------------------------------------------ */

const char *bhd_rendered_flow_label(float flow)
{
    static const char *const names[] = {"thin disk", "torus", "hot flow", "spherical"};
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++)
        if (flow == (float)i)
            return names[i];
    return "unknown";
}

void bhd_state_init(bhd_state *st)
{
    memset(st, 0, sizeof *st);
    st->jet = -1;
    st->rendered_jet = -1;
    st->sim_s = -1.0;
}

static void clean_value(char *dst, size_t n, const char *src)
{
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 1 < n; i++) {
        unsigned char c = (unsigned char)src[i];
        dst[j++] = (c < 0x20 || c > 0x7e) ? ' ' : (char)c;
    }
    dst[j] = 0;
}

size_t bhd_state_format(const bhd_state *st, char *out, size_t n)
{
    char pre[48], sc[24], id[24], variant[16], sh[48], en[48], pal[16], gc[16], rd[64], sb[8], ac[8], flow[12];
    clean_value(pre, sizeof pre, st->preset);
    clean_value(sc, sizeof sc, st->scene);
    clean_value(id, sizeof id, st->phase_id);
    clean_value(variant, sizeof variant, st->phase_variant);
    clean_value(sh, sizeof sh, st->shot);
    clean_value(en, sizeof en, st->encounter);
    clean_value(pal, sizeof pal, st->palette);
    clean_value(gc, sizeof gc, st->gpu_class);
    clean_value(rd, sizeof rd, st->renderer);
    clean_value(sb, sizeof sb, st->spin_basis);
    clean_value(ac, sizeof ac, st->accretion);
    clean_value(flow, sizeof flow, st->rendered_flow);
    int k = snprintf(out, n,
        "ncz-bh-state %d\n"
        "preset=%s\nscene=%s\nseed=%lu\nmass=%.9g\nmass_illustrative=%d\n"
        "has_spin=%d\nspin=%.6g\nspin_basis=%s\nhas_view=%d\nview=%.4g\n"
        "accretion=%s\njet=%d\nshot=%s\nencounter=%s\ntraj_e=%.6g\ntraj_rp=%.6g\npalette=%s\n"
        "sim_s=%.9g\ntime_rate=%.9g\nhas_fps=%d\nfps=%.4g\n"
        "render_w=%d\nrender_h=%d\nrender_scale=%.4g\ngpu_class=%s\nrenderer=%s\n"
        "scene_time=%.4f\nwall_ms=%lld\npid=%ld\nrendered_flow=%s\nrendered_jet=%d\nburst=%d\nphase_id=%s\nphase_variant=%s\nphase_value=%.9g\nphase_period=%.9g\nend\n",
        BHD_STATE_VERSION, pre, sc, st->seed, st->mass_msun, st->mass_illustrative,
        st->has_spin, (double)st->spin, sb, st->has_view, (double)st->view_deg,
        ac, st->jet, sh, en, st->traj_e, st->traj_rp_rs, pal, st->sim_s, st->time_rate, st->has_fps, (double)st->fps,
        st->render_w, st->render_h, (double)st->render_scale, gc, rd,
        st->scene_time_s, st->wall_ms, st->writer_pid, flow, st->rendered_jet, st->burst,
        id, variant, st->phase_value, st->phase_period);
    return (k > 0 && (size_t)k < n) ? (size_t)k : 0;
}

int bhd_state_parse(bhd_state *st, const char *text)
{
    int ver = 0, ended = 0;
    if (!text || sscanf(text, "ncz-bh-state %d", &ver) != 1 || ver != BHD_STATE_VERSION) return -1;
    bhd_state s;
    bhd_state_init(&s);
    const char *p = strchr(text, '\n');
    while (p && *p) {
        p++;
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[256];
        if (len == 0 && !eol) break;
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        p = eol;
        if (!strcmp(line, "end")) { ended = 1; break; }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "preset")) copy_str(s.preset, sizeof s.preset, v);
        else if (!strcmp(k, "scene")) copy_str(s.scene, sizeof s.scene, v);
        else if (!strcmp(k, "seed")) s.seed = strtoul(v, NULL, 10);
        else if (!strcmp(k, "mass")) s.mass_msun = atof(v);
        else if (!strcmp(k, "mass_illustrative")) s.mass_illustrative = atoi(v);
        else if (!strcmp(k, "has_spin")) s.has_spin = atoi(v);
        else if (!strcmp(k, "spin")) s.spin = (float)atof(v);
        else if (!strcmp(k, "spin_basis")) copy_str(s.spin_basis, sizeof s.spin_basis, v);
        else if (!strcmp(k, "has_view")) s.has_view = atoi(v);
        else if (!strcmp(k, "view")) s.view_deg = (float)atof(v);
        else if (!strcmp(k, "accretion")) copy_str(s.accretion, sizeof s.accretion, v);
        else if (!strcmp(k, "jet")) s.jet = atoi(v);
        else if (!strcmp(k, "rendered_flow")) copy_str(s.rendered_flow, sizeof s.rendered_flow, v);
        else if (!strcmp(k, "rendered_jet") && (!strcmp(v, "0") || !strcmp(v, "1"))) s.rendered_jet = v[0] - '0';
        else if (!strcmp(k, "burst")) s.burst = atoi(v);
        else if (!strcmp(k, "phase_id")) copy_str(s.phase_id, sizeof s.phase_id, v);
        else if (!strcmp(k, "phase_variant")) copy_str(s.phase_variant, sizeof s.phase_variant, v);
        else if (!strcmp(k, "phase_value")) s.phase_value = atof(v);
        else if (!strcmp(k, "phase_period")) s.phase_period = atof(v);
        else if (!strcmp(k, "shot")) copy_str(s.shot, sizeof s.shot, v);
        else if (!strcmp(k, "encounter")) copy_str(s.encounter, sizeof s.encounter, v);
        else if (!strcmp(k, "traj_e")) s.traj_e = atof(v);
        else if (!strcmp(k, "traj_rp")) s.traj_rp_rs = atof(v);
        else if (!strcmp(k, "palette")) copy_str(s.palette, sizeof s.palette, v);
        else if (!strcmp(k, "sim_s")) s.sim_s = atof(v);
        else if (!strcmp(k, "time_rate")) s.time_rate = atof(v);
        else if (!strcmp(k, "has_fps")) s.has_fps = atoi(v);
        else if (!strcmp(k, "fps")) s.fps = (float)atof(v);
        else if (!strcmp(k, "render_w")) s.render_w = atoi(v);
        else if (!strcmp(k, "render_h")) s.render_h = atoi(v);
        else if (!strcmp(k, "render_scale")) s.render_scale = (float)atof(v);
        else if (!strcmp(k, "gpu_class")) copy_str(s.gpu_class, sizeof s.gpu_class, v);
        else if (!strcmp(k, "renderer")) copy_str(s.renderer, sizeof s.renderer, v);
        else if (!strcmp(k, "scene_time")) s.scene_time_s = atof(v);
        else if (!strcmp(k, "wall_ms")) s.wall_ms = atoll(v);
        else if (!strcmp(k, "pid")) s.writer_pid = atol(v);
    }
    if (!ended) return -1;   /* a torn or partial file is not a state */
    s.valid = 1;
    *st = s;
    return 0;
}

int bhd_session_ok(const char *id)
{
    if (!id) return 0;
    size_t l = strlen(id);
    if (l < 1 || l > 48) return 0;
    for (size_t i = 0; i < l; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-'))
            return 0;
    }
    return strcmp(id, ".") && strcmp(id, "..");
}

static int dir_for_session(char *dir, size_t n)
{
    const char *e = ncz_path_env("NCZ_SESSION_DIR");
    if (e && *e) { copy_str(dir, n, e); return 0; }
    e = ncz_path_env("XDG_RUNTIME_DIR");
    if (e && *e) { snprintf(dir, n, "%s/ncz-saver", e); return 0; }
#ifdef _WIN32
    e = ncz_path_env("TEMP");
#else
    e = ncz_path_env("TMPDIR");
#endif
    if (e && *e) { snprintf(dir, n, "%s/ncz-saver", e); return 0; }
    e = ncz_path_env("HOME");
    if (!e || !*e) e = ncz_path_env("USERPROFILE");
    if (e && *e) { snprintf(dir, n, "%s/.cache/ncz-screensavers", e); return 0; }
    return -1;
}

int bhd_state_path(char *out, size_t n, const char *session)
{
    char dir[400];
    if (!bhd_session_ok(session) || dir_for_session(dir, sizeof dir)) return -1;
    int k = snprintf(out, n, "%s/bh-%s.state", dir, session);
    return (k > 0 && (size_t)k < n) ? 0 : -1;
}

static void mkdir_parent(const char *path)
{
    char tmp[512];
    copy_str(tmp, sizeof tmp, path);
    char *sl = strrchr(tmp, '/');
    if (!sl) return;
    *sl = 0;
    char *sl2 = strrchr(tmp, '/');
    if (sl2 && sl2 != tmp) { *sl2 = 0; bhd_mkdir(tmp); *sl2 = '/'; }
    bhd_mkdir(tmp);
}

static int replace_file(const char *from, const char *to)
{
#if defined(_WIN32)
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
#else
    return rename(from, to);
#endif
}

int bhd_state_write(const char *path, const bhd_state *st)
{
    char buf[2048], tmp[560];
    if (!bhd_state_format(st, buf, sizeof buf)) return -1;
    if (snprintf(tmp, sizeof tmp, "%s.%ld.tmp", path, bhd_getpid()) >= (int)sizeof tmp) return -1;
    mkdir_parent(path);
    FILE *f = ncz_fopen(tmp, "wb");
    if (!f) return -1;
    size_t len = strlen(buf);
    int ok = fwrite(buf, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    if (!ok || replace_file(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}

int bhd_state_read(const char *path, bhd_state *st)
{
    FILE *f = ncz_fopen(path, "rb");
    if (!f) return -1;
    char buf[2048];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return bhd_state_parse(st, buf);
}

void bhd_state_remove(const char *path) { remove(path); }

long long bhd_wall_ms(void)
{
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC) return 0;
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* ------------------------------------------------------------------ */
/* composition                                                         */
/* ------------------------------------------------------------------ */

static const bh_object_data *data_for(const bh_object *o)
{
    if (!o || !o->catalog_id) return NULL;
    for (size_t i = 0; i < BH_OBJECT_DATA_COUNT; i++)
        if (!strcmp(bh_object_datas[i].id, o->catalog_id)) return &bh_object_datas[i];
    return NULL;
}

static void add_row(bhd_view *v, int group, const char *label, const char *value)
{
    if (!value || !*value || v->nrows >= BHD_MAX_ROWS) return;
    bhd_row *r = &v->rows[v->nrows++];
    r->group = group;
    copy_str(r->label, sizeof r->label, label);
    copy_str(r->value, sizeof r->value, value);
}

/* "7,200 years", "16.8 million years": whole numbers with separators below a million. */
static void fmt_years(char *out, size_t n, double y)
{
    if (y < 1.0) { snprintf(out, n, "under a year"); return; }
    if (y >= 1e9) { snprintf(out, n, "%.3g billion years", y / 1e9); return; }
    if (y >= 1e6) { snprintf(out, n, "%.3g million years", y / 1e6); return; }
    long long w = (long long)(y + 0.5);
    if (w >= 1000) snprintf(out, n, "%lld,%03lld years", w / 1000, w % 1000);
    else snprintf(out, n, "%lld years", w);
}

/* Orbital period in hours -> "5.6 days (134 hours)", "6.2 hours". */
static void fmt_period(char *out, size_t n, double h)
{
    if (h < 48.0) snprintf(out, n, "%.3g hours", h);
    else if (h < 24.0 * 365.0) snprintf(out, n, "%.3g days (%.0f hours)", h / 24.0, h);
    else snprintf(out, n, "%.3g years", h / (24.0 * 365.25));
}

/* The system rows of a catalog object: what kind of system it is, the companion, the orbit, where it is and how long
 * its light takes to reach Earth. Nothing is invented: a column the catalog leaves empty adds no row. */
static void add_system_rows(bhd_view *v, const bh_object *o, const bh_object_data *d)
{
    char b[200], t[96];
    if (d && d->system_class[0]) { char sb[200]; snprintf(sb, sizeof sb, "%s [catalog]", d->system_class); add_row(v, BHD_GROUP_OBJECT, "SYSTEM", sb); }
    const char *cc = (d && d->companion_class[0]) ? d->companion_class : (o->companion ? o->companion : "");
    if (cc[0] && !strcmp(cc, "none")) {
        add_row(v, BHD_GROUP_OBJECT, "COMPANION", "none known [catalog]");
    } else if (cc[0] || (d && d->companion_type[0])) {
        const char *ct = d ? d->companion_type : "";
        if (cc[0] && ct[0]) snprintf(b, sizeof b, "%s: %s", cc, ct);
        else snprintf(b, sizeof b, "%s", cc[0] ? cc : ct);
        {
            size_t k = strlen(b);
            snprintf(b + k, sizeof b - k, " [%s]", (d && d->companion_basis[0]) ? d->companion_basis : "catalog");
        }
        add_row(v, BHD_GROUP_OBJECT, "COMPANION", b);
    }
    if (d && d->orbital_period_h > 0) {
        fmt_period(b, sizeof b, d->orbital_period_h);
        strncat(b, " [catalog]", sizeof b - strlen(b) - 1);
        add_row(v, BHD_GROUP_OBJECT, "ORBIT", b);
    }
    if (d && (d->constellation[0] || d->host[0])) {
        if (d->constellation[0] && d->host[0] && !strstr(d->host, d->constellation))
            snprintf(b, sizeof b, "%s; %s", d->constellation, d->host);
        else snprintf(b, sizeof b, "%s", d->host[0] ? d->host : d->constellation);
        strncat(b, " [catalog]", sizeof b - strlen(b) - 1);
        add_row(v, BHD_GROUP_OBJECT, "LOCATION", b);
    }
    if (bh_object_local_distance(o)) {
        double ly = o->distance_pc * 3.26156;
        fmt_years(t, sizeof t, ly);
        /* The distance is a length conversion (light travel time in the local
         * universe), not a cosmological travel time. */
        if (ly >= 1e6) snprintf(b, sizeof b, "%.3g million light-years; light took about %s to arrive [derived]", ly / 1e6, t);
        else {
            char n[32];
            long long w = (long long)(ly + 0.5);
            if (w >= 1000) snprintf(n, sizeof n, "%lld,%03lld", w / 1000, w % 1000);
            else snprintf(n, sizeof n, "%lld", w);
            snprintf(b, sizeof b, "%s light-years; light took about %s to arrive [derived]", n, t);
        }
        add_row(v, BHD_GROUP_OBJECT, "LIGHT TRAVEL", b);
    }
}

static const char *scene_words(const char *scene)
{
    if (!strcmp(scene, "single")) return "single black hole";
    if (!strcmp(scene, "binary")) return "binary black holes";
    if (!strcmp(scene, "merger")) return "black hole merger";
    if (!strcmp(scene, "tidal-disruption")) return "tidal disruption of a star";
    if (!strcmp(scene, "galaxy-zoom")) return "galaxy zoom";
    if (!strcmp(scene, "three-body")) return "three black holes";
    if (!strcmp(scene, "quasar")) return "quasar";
    if (!strcmp(scene, "pulsar")) return "pulsar and its wind nebula";
    if (!strcmp(scene, "magnetar")) return "magnetar giant flare";
    if (!strcmp(scene, "xray-binary")) return "X-ray binary";
    if (!strcmp(scene, "precessing-jets")) return "precessing jets";
    if (!strcmp(scene, "colliding-winds")) return "colliding stellar winds";
    if (!strcmp(scene, "birth-collapse")) return "Black Hole Birth: Collapse";
    if (!strcmp(scene, "birth-neutron")) return "Black Hole Birth: Neutron Star Merger";
    if (!strcmp(scene, "supernova-remnant")) return "supernova remnant";
    if (!strcmp(scene, "type-ia")) return "Type Ia supernova";
    if (!strcmp(scene, "wormhole")) return "hypothetical wormhole";
    if (!strcmp(scene, "core-collapse")) return "core collapse supernova";
    if (!strcmp(scene, "grb")) return "gamma-ray burst";
    if (!strcmp(scene, "grb-far")) return "Burst from Afar";
    return scene;
}

static const char *accretion_words(const char *a)
{
    if (!strcmp(a, "disk")) return "luminous thin disk";
    if (!strcmp(a, "riaf")) return "hot, thick, dim flow (quiescent nucleus)";
    if (!strcmp(a, "none")) return "no luminous disk";
    return "";
}

/* The fact pool and scheduler of the object on screen; rebuilt when the object or the
 * launch seed changes. */
static struct { bhf_pool pool; bhf_sched sched; char preset[48]; unsigned long seed; int valid; } g_fe;

static int fe_ready(const bhd_state *st, const bh_object *o)
{
    (void)o;
    return g_fe.valid && g_fe.seed == st->seed && !strcmp(g_fe.preset, st->preset);
}

static void fe_reset(const bhd_state *st, const bh_object *o)
{
    bhf_pool_build(&g_fe.pool, o);
    bhf_sched_init(&g_fe.sched, (uint32_t)st->seed);
    copy_str(g_fe.preset, sizeof g_fe.preset, st->preset);
    g_fe.seed = st->seed;
    g_fe.valid = 1;
}

void bhd_reset_facts(void) { g_fe.valid = 0; }

void bhd_compose(const bhd_state *st, double age_s, double uptime_s, double t, bhd_view *v)
{
    bhd_compose_ex(st, age_s, uptime_s, t, BHF_WIDE, v);
}

/* Seconds one page of a sheet stays before the next. */
#define BHD_PAGE_S 24.0

/* The long text of the panel comes from the generated sheets (the same data the
 * apps show): one section at a time under its own heading, one item to a line.
 * It takes the place of the running note. */
static void add_sheet_page(bhd_view *v, const bh_screen_sheet *sh, double t)
{
    if (!sh || sh->npages <= 0) return;
    const bh_screen_page *p = &sh->pages[(long)(fmax(t, 0.0) / BHD_PAGE_S) % sh->npages];
    int i = 0;
    while (i < v->nblocks && strcmp(v->blocks[i].head, "SCIENCE NOTE")) i++;
    if (i == v->nblocks) {
        if (v->nblocks >= BHD_MAX_BLOCKS) return;
        /* second place, where the note sits: the layout gives it the most lines */
        i = v->nblocks > 0 ? 1 : 0;
        memmove(&v->blocks[i + 1], &v->blocks[i], (size_t)(v->nblocks - i) * sizeof v->blocks[0]);
        v->nblocks++;
    }
    copy_str(v->blocks[i].head, sizeof v->blocks[0].head, p->head);
    copy_str(v->blocks[i].text, sizeof v->blocks[0].text, p->text);
}

void bhd_compose_ex(const bhd_state *st, double age_s, double uptime_s, double t, int aspect, bhd_view *v)
{
    memset(v, 0, sizeof *v);
    v->jet = -1;
    if (age_s < 0) age_s = 0;
    char b1[240], b2[400];

    if (!st || !st->valid) {
        v->standby = 1;
        copy_str(v->title, sizeof v->title, "Black hole data");
        copy_str(v->type, sizeof v->type, "Waiting for the scene screen");
        copy_str(v->badge, sizeof v->badge, "STANDBY");
        copy_str(v->link, sizeof v->link, "scene link: waiting");
        long slot = (long)(t / 40.0);
        if (slot < 0) slot = 0;
        v->marquee = bh_facts[(size_t)slot % BH_FACT_COUNT].text;
        bhd_fmt_duration(b1, sizeof b1, uptime_s);
        add_row(v, BHD_GROUP_OBJECT, "UPTIME", b1);
        return;
    }

    const bh_object *o = st->preset[0] ? bh_object_find(st->preset) : NULL;
    if (!o && st->preset[0]) { /* the neutron stars keep their records with their scenes */
        for (int i = 0; i < 2; i++)
            if (!strcmp(BHC_OBJECTS[i].preset, st->preset)) o = &BHC_OBJECTS[i];
    }
    const bh_object_data *d = data_for(o);

    if (o) {
        copy_str(v->title, sizeof v->title, o->name);
        copy_str(v->type, sizeof v->type, o->type);
        if (d) copy_str(v->host, sizeof v->host, d->host);
        copy_str(v->badge, sizeof v->badge, o->confidence ? o->confidence : "catalog");
    } else {
        copy_str(v->title, sizeof v->title, scene_words(st->scene));
        v->title[0] = (char)(v->title[0] >= 'a' && v->title[0] <= 'z' ? v->title[0] - 32 : v->title[0]);
        copy_str(v->type, sizeof v->type, "Illustrative scene, not a catalog object");
        copy_str(v->badge, sizeof v->badge, "ILLUSTRATIVE");
    }

    double age = age_s;
    if (age < BHD_STALE_S) copy_str(v->link, sizeof v->link, "scene link: live");
    else snprintf(v->link, sizeof v->link, "scene link: lost %.0f s ago", age);

    if (o) add_system_rows(v, o, d);

    /* object facts: tagged rows from the fact engine */
    {
        bhf_scene_info si;
        memset(&si, 0, sizeof si);
        si.mass_msun = st->mass_msun; si.mass_illustrative = st->mass_illustrative;
        si.has_spin = st->has_spin; si.spin = st->spin; si.spin_basis = st->spin_basis;
        si.has_view = st->has_view; si.view_deg = st->view_deg;
        si.accretion = st->accretion; si.jet = st->jet;
        bhf_budget bud = bhf_budget_for(BHF_DUAL_DATA, aspect);
        if (!fe_ready(st, o)) fe_reset(st, o);
        bhf_row rows[BHF_MAX_ROWS];
        int nr = bhf_rows(&g_fe.pool, &si, bud.method_chars, rows, BHF_MAX_ROWS);
        for (int i = 0; i < nr; i++) {
            char txt[BHF_VALUE_MAX + 32];
            snprintf(txt, sizeof txt, "%s [%s]", rows[i].value, rows[i].tag);
            add_row(v, BHD_GROUP_OBJECT, rows[i].label, txt);
            if (v->nrows > 0 && !strcmp(v->rows[v->nrows - 1].label, rows[i].label))
                copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail, rows[i].method);
        }
        if (st->has_view) { v->has_view = 1; v->view_deg = st->view_deg; }
        const char *acc0 = o && o->accretion ? o->accretion : st->accretion;
        if (!bh_object_no_hole(o) && acc0 && *acc0 && accretion_words(acc0)[0]) copy_str(v->accretion, sizeof v->accretion, acc0);
        int jet0 = o ? o->jet : st->jet;
        if (jet0 >= 0 && !bh_object_no_hole(o)) v->jet = jet0;
        bhf_block blk[4];
        int nb = bhf_data_blocks(&g_fe.sched, &g_fe.pool, aspect, bhf_phase_of(st->shot), t, blk, 4);
        for (int i = 0; i < nb && v->nblocks < BHD_MAX_BLOCKS; i++) {
            /* The title and the rows above already name the object and its class. */
            if (!strncmp(blk[i].text, "You are looking at ", 19)) continue;
            copy_str(v->blocks[v->nblocks].head, sizeof v->blocks[0].head, blk[i].head);
            copy_str(v->blocks[v->nblocks].text, sizeof v->blocks[0].text, blk[i].text);
            v->nblocks++;
        }
    }

    {
        const char *preset = st->preset;
        if (st->burst && !strcmp(st->scene, "grb") && (!*preset || !strcmp(preset, "grb")))
            preset = st->burst < 0 ? "grb-short" : "grb-long";
        const bh_screen_sheet *sh = bh_screen_find(preset, st->scene);
        /* The scenes that stand for no one system show an object's figures only
         * (as the HUD does): a generic merger is not the event its sheet cites. */
        const int generic = !st->preset[0] && (!strcmp(st->scene, "binary") || !strcmp(st->scene, "merger") ||
                                               !strcmp(st->scene, "three") || !strcmp(st->scene, "galaxy"));
        if (sh) {
            for (int i = 0; !generic && i < sh->nfigures; i++) {
                int known = 0;   /* the fact engine's row of the same name stands */
                for (int j = 0; j < v->nrows; j++)
                    if (!strcmp(v->rows[j].label, sh->figures[i].label)) known = 1;
                if (!known) add_row(v, BHD_GROUP_OBJECT, sh->figures[i].label, sh->figures[i].value);
            }
            add_sheet_page(v, sh, t);
        }
    }

    /* live telemetry */
    add_row(v, BHD_GROUP_LIVE, "SCENE", scene_words(st->scene));
    if (st->rendered_flow[0]) add_row(v, BHD_GROUP_LIVE, "RENDERED FLOW", st->rendered_flow);
    if (st->rendered_jet >= 0)
        add_row(v, BHD_GROUP_LIVE, "JET LAYER", st->rendered_jet ? "on, length not to scale" : "off");
    if (st->shot[0]) add_row(v, BHD_GROUP_LIVE, "SHOT", st->shot);
    else if (st->encounter[0] && st->traj_e <= 1.0) add_row(v, BHD_GROUP_LIVE, "SHOT", st->encounter);
    bhkep_orbit kp;
    if (st->encounter[0] && bhkep_hyperbola(st->traj_e, st->traj_rp_rs, &kp) == 0) {
        /* The Newtonian guide conic, as numbers. The powered camera steers toward it and lags it, so
         * these are not the camera's measured path or speed. The plan name only borrows the shape of
         * a real flyby. */
        snprintf(b1, sizeof b1, "%s flyby profile", st->encounter);
        add_row(v, BHD_GROUP_LIVE, "GUIDE PLAN", b1);
        const BhFlightPlan *plan = bhf_plan_named(st->encounter);
        if (plan && v->nrows > 0) copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail, plan->desc);
        snprintf(b2, sizeof b2, "Kepler hyperbola, e %.2f, r_p %.2f R_s", kp.e, kp.rp_rs);
        add_row(v, BHD_GROUP_LIVE, "GUIDE PATH", b2);
        if (v->nrows > 0) copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail,
                                   "Newtonian guide; the powered camera lags it");
        snprintf(b1, sizeof b1, "%.2f c at r_p, %.2f c far away", kp.vperi_c, kp.vinf_c);
        add_row(v, BHD_GROUP_LIVE, "GUIDE SPEED", b1);
        if (v->nrows > 0) copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail,
                                   "Newtonian estimate, not relativistic");
        snprintf(b2, sizeof b2, "%.0f deg (2 asin 1/e)", kp.turn_deg);
        add_row(v, BHD_GROUP_LIVE, "GUIDE BEND", b2);
        if (st->mass_msun > 0 && st->mass_msun < 1e13) {
            char km[40];
            double rs_km = 2.9532500765 * st->mass_msun;   /* 2 G Msun / c^2 = 2.95325 km */
            double rp_km = kp.rp_rs * rs_km;
            if (rp_km >= 1e9) snprintf(km, sizeof km, "%.3g billion km", rp_km / 1e9);
            else if (rp_km >= 1e6) snprintf(km, sizeof km, "%.3g million km", rp_km / 1e6);
            else snprintf(km, sizeof km, "%.0f km", rp_km);
            snprintf(b1, sizeof b1, "%s from the center", km);
            add_row(v, BHD_GROUP_LIVE, "GUIDE CLOSEST", b1);
            if (v->nrows > 0) copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail,
                                       "Newtonian guide radius, not the camera's closest approach");
        }
    }
    if (age >= BHD_STALE_S && st->sim_s >= 0 && st->time_rate > 0) {
        add_row(v, BHD_GROUP_LIVE, "PHYSICAL TIME", "unavailable");
        add_row(v, BHD_GROUP_LIVE, "TIME RATE", "unavailable");
    } else if (st->sim_s >= 0 && st->time_rate > 0) {
        bhd_fmt_duration(b1, sizeof b1, st->sim_s + age * st->time_rate);
        add_row(v, BHD_GROUP_LIVE, "PHYSICAL TIME", b1);
        if (v->nrows && !strcmp(v->rows[v->nrows - 1].label, "PHYSICAL TIME"))
            copy_str(v->rows[v->nrows - 1].detail, sizeof v->rows[0].detail,
                     "disk-equivalent coordinate time; other clocks may differ");
        snprintf(b2, sizeof b2, "%.3g x real time", st->time_rate);
        add_row(v, BHD_GROUP_LIVE, "TIME RATE", b2);
    }
    if (st->has_fps) { snprintf(b1, sizeof b1, "%.0f fps", (double)st->fps); add_row(v, BHD_GROUP_LIVE, "FRAME RATE", b1); }
    if (st->render_w > 0 && st->render_h > 0) {
        if (st->render_scale > 0.001f && st->render_scale < 0.999f)
            snprintf(b1, sizeof b1, "%dx%d at %.0f%% scale", st->render_w, st->render_h, (double)st->render_scale * 100.0);
        else snprintf(b1, sizeof b1, "%dx%d", st->render_w, st->render_h);
        add_row(v, BHD_GROUP_LIVE, "RENDER", b1);
    }
    if (st->gpu_class[0] || st->renderer[0]) {
        /* "AMD Radeon 780M Graphics (radeonsi, ...)" -> the marketing name only */
        char rn[sizeof st->renderer];
        copy_str(rn, sizeof rn, st->renderer);
        char *paren = strstr(rn, " (");
        if (paren && paren != rn) *paren = 0;
        snprintf(b1, sizeof b1, "%s%s%s", st->gpu_class, (st->gpu_class[0] && rn[0]) ? ", " : "", rn);
        add_row(v, BHD_GROUP_LIVE, "GPU", b1);
    }
    snprintf(b1, sizeof b1, "%lx", st->seed);
    add_row(v, BHD_GROUP_LIVE, "SEED", b1);

    /* The ticker carries a general fact. The object's own text is in the rows,
     * the blocks and on the scene screen, so the ticker does not say it again. */
    unsigned long slot = (unsigned long)(t / 40.0) + st->seed;
    for (size_t i = 0; i < BH_FACT_COUNT; i++) {
        size_t k = (slot + i) % BH_FACT_COUNT;
        int said = !strncmp(bh_facts[k].id, "o-", 2);
        for (int j = 0; j < v->nblocks && !said; j++)
            said = !strcmp(v->blocks[j].text, bh_facts[k].text);
        if (said) continue;
        v->marquee = bh_facts[k].text;
        break;
    }
}

/* ------------------------------------------------------------------ */
/* rendering                                                           */
/* ------------------------------------------------------------------ */

typedef struct { int w, h; uint8_t *px; } canvas;

#define COL_BG 0x04050aU
#define COL_AMBER 0xffb040U
#define COL_DIM 0xb07830U
#define COL_BRIGHT 0xffeccaU
#define COL_FAINT 0x4a3412U
#define COL_WARN 0xff6040U

static void put_px(canvas *c, int x, int y, uint32_t rgb)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    uint8_t *p = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4;
    p[0] = (uint8_t)(rgb >> 16); p[1] = (uint8_t)(rgb >> 8); p[2] = (uint8_t)rgb; p[3] = 255;
}

static void fill_rect(canvas *c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) put_px(c, x, y, rgb);
}

#define ADV(k) (8 * (k))        /* glyph advance: 7 texel cell + 1 gap */
#define LINE_H(k) (13 * (k))    /* 11 texel cell + 2 gap */

/* One line of text at pixel scale k; clipped to [cx0, cx1). Returns the x after it. */
static int draw_text(canvas *c, int x, int y, int k, uint32_t rgb, const char *s, int cx0, int cx1)
{
    for (; *s; s++) {
        int g = (unsigned char)*s - 0x20;
        if (g < 0 || g >= BHO_NGLYPHS) g = '?' - 0x20;
        if (x + 7 * k > cx0 && x < cx1) {
            for (int row = 0; row < BHO_CELL_H; row++)
                for (int col = 0; col < BHO_CELL_W; col++) {
                    if (!bho_font_texel(BHO_FONT_HUD, g, col, row)) continue;
                    int px = x + col * k;
                    for (int dy = 0; dy < k; dy++)
                        for (int dx = 0; dx < k; dx++)
                            if (px + dx >= cx0 && px + dx < cx1) put_px(c, px + dx, y + row * k + dy, rgb);
                }
        }
        x += ADV(k);
        if (x >= cx1 && x >= c->w) break;
    }
    return x;
}

static int text_w(const char *s, int k) { return (int)strlen(s) * ADV(k); }

/* Wrap text into at most maxlines lines of max_chars; the last is cut with "..." if it overflows.
 * Returns the line count. */
static int wrap_text(const char *text, int max_chars, char lines[][240], int maxlines)
{
    int nl = 0;
    const char *p = text;
    if (max_chars < 4) max_chars = 4;
    if (max_chars > 230) max_chars = 230;
    while (*p && nl < maxlines) {
        while (*p == ' ') p++;
        if (!*p) break;
        size_t rem = strlen(p);
        size_t take = rem;
        if (rem > (size_t)max_chars) {
            take = (size_t)max_chars;
            size_t sp = take;
            while (sp > 0 && p[sp] != ' ') sp--;
            if (sp) take = sp;           /* split a word only when it alone overflows */
        }
        if (nl == maxlines - 1 && take < rem) {
            /* make room for "..." without splitting a word */
            if (take > (size_t)max_chars - 3) {
                size_t sp = (size_t)max_chars - 3;
                while (sp > 0 && p[sp] != ' ') sp--;
                take = sp ? sp : (size_t)max_chars - 3;
            }
            while (take && (p[take - 1] == ' ' || p[take - 1] == ',' || p[take - 1] == ';')) take--;
            memcpy(lines[nl], p, take);
            memcpy(lines[nl] + take, "...", 4);
            nl++;
            break;
        }
        memcpy(lines[nl], p, take);
        lines[nl][take] = 0;
        size_t l = strlen(lines[nl]);
        while (l && lines[nl][l - 1] == ' ') lines[nl][--l] = 0;
        nl++;
        p += take;
    }
    return nl;
}

/* wrap_text for a text of several lines: every "\n" starts a new one. */
static int wrap_lines(const char *text, int max_chars, char lines[][240], int maxlines)
{
    int nl = 0;
    while (*text && nl < maxlines) {
        const char *end = strchr(text, '\n');
        char part[640];
        size_t len = end ? (size_t)(end - text) : strlen(text);
        if (len >= sizeof part) len = sizeof part - 1;
        memcpy(part, text, len);
        part[len] = 0;
        nl += wrap_text(part, max_chars, lines + nl, maxlines - nl);
        if (!end) break;
        text = end + 1;
    }
    return nl;
}

/* The disk-orientation sketch: ring for the disk (flattened by the view angle),
 * a dark hole, and the jet axis. cx,cy centre; r radius. */
static void draw_schematic(canvas *c, int cx, int cy, int r, const bhd_view *v, int k)
{
    double e = v->has_view ? v->view_deg : 60.0;
    if (e < 3.0) e = 3.0;
    if (e > 90.0) e = 90.0;
    double ratio = sin(e * M_PI / 180.0);
    int th = k > 1 ? k : 1;
    int steps = 720;
    double a = 0.86 * r, b = a * ratio;
    int haslow = v->accretion[0] && strcmp(v->accretion, "none");
    /* frame ticks */
    fill_rect(c, cx - r, cy - r, cx - r + 4 * k, cy - r + th, COL_FAINT);
    fill_rect(c, cx - r, cy - r, cx - r + th, cy - r + 4 * k, COL_FAINT);
    fill_rect(c, cx + r - 4 * k, cy + r - th, cx + r, cy + r, COL_FAINT);
    fill_rect(c, cx + r - th, cy + r - 4 * k, cx + r, cy + r, COL_FAINT);
    if (v->jet == 1) {
        double jl = fmax(0.2 * r, r * cos(e * M_PI / 180.0));
        int j0 = (int)(0.16 * r), j1 = (int)jl;
        if (j1 > j0) {
            fill_rect(c, cx - th, cy - j1, cx + th, cy - j0, COL_BRIGHT);
            fill_rect(c, cx - th, cy + j0, cx + th, cy + j1, COL_BRIGHT);
        }
    }
    if (haslow) {
        for (int i = 0; i < steps; i++) {
            double ang = 2.0 * M_PI * i / steps;
            int x = cx + (int)lround(a * cos(ang)), y = cy + (int)lround(b * sin(ang));
            fill_rect(c, x - th / 2, y - th / 2, x - th / 2 + th, y - th / 2 + th, COL_AMBER);
            double a2 = a * 0.62, b2 = b * 0.62;
            int x2 = cx + (int)lround(a2 * cos(ang)), y2 = cy + (int)lround(b2 * sin(ang));
            fill_rect(c, x2 - th / 2, y2 - th / 2, x2 - th / 2 + th, y2 - th / 2 + th, COL_DIM);
        }
    }
    /* the hole: filled disc with a bright rim */
    int hr = (int)(0.22 * r);
    for (int y = -hr; y <= hr; y++)
        for (int x = -hr; x <= hr; x++) {
            int d2 = x * x + y * y;
            if (d2 <= hr * hr) {
                int rim = d2 > (hr - th) * (hr - th);
                put_px(c, cx + x, cy + y, rim ? COL_DIM : 0x000000);
            }
        }
}

int bhd_logical_scale(int w, int h)
{
    int k = 1;
    while ((w + k - 1) / k > 1920 || (h + k - 1) / k > 1920) k++;
    return k;
}

typedef struct { const bhd_view *v; int w, h, u, b, bb, nshow, det; int ox, oy; double t; } ctx;

/* Draw rows of one group in a column; returns the y after the last row. dry: only measure. */
static int draw_rows(canvas *c, const ctx *x, int group, int x0, int colw, int y, int bs, int dry, int maxlines)
{
    int label_chars = 14;
    for (int i = 0; i < x->v->nrows; i++) {   /* a long label must not run into its value */
        int n = (int)strlen(x->v->rows[i].label) + 1;
        if (x->v->rows[i].group == group && n > label_chars) label_chars = n;
    }
    int limit = colw / ADV(bs) * 2 / 5;
    if (limit >= 5 && label_chars > limit) label_chars = limit;
    int lab_w = label_chars * ADV(bs);
    int val_chars = (colw - lab_w) / ADV(bs);
    if (val_chars < 8) val_chars = 8;
    for (int i = 0; i < x->v->nrows; i++) {
        const bhd_row *r = &x->v->rows[i];
        if (r->group != group) continue;
        char lines[6][240], labels[16][240];
        int count = wrap_text(r->label, label_chars - 1, labels, 16);
        char full[420];
        if (r->detail[0] && x->det) snprintf(full, sizeof full, "%s - %s", r->value, r->detail);
        else copy_str(full, sizeof full, r->value);
        int nl = wrap_text(full, val_chars, lines, maxlines < 6 ? maxlines : 6);
        if (nl < 1) continue;
        if (!dry) {
            for (int l = 0; l < count; l++)
                draw_text(c, x0, y + l * LINE_H(bs), bs, COL_DIM, labels[l], 0, c->w);
            for (int l = 0; l < nl; l++)
                draw_text(c, x0 + lab_w, y + l * LINE_H(bs), bs, COL_BRIGHT, lines[l], 0, c->w);
        }
        y += (nl > count ? nl : count) * LINE_H(bs) + bs * 3;
    }
    return y;
}

/* Height of one text block at scale bb in a column of the given width, and (unless dry) draw it. */
static int one_block(canvas *c, const ctx *x, int idx, int left, int width, int y, int dry)
{
    const bhd_block *b = &x->v->blocks[idx];
    int bb = x->bb;
    char lines[10][240];
    int nl = wrap_lines(b->text, width / ADV(bb), lines, idx == 1 ? 10 : 4);
    if (nl < 1) return 0;
    int y0 = y;
    if (!dry) draw_text(c, left, y, bb, COL_DIM, b->head, 0, c->w);
    y += LINE_H(bb);
    for (int l = 0; l < nl; l++) {
        if (!dry) draw_text(c, left, y, bb, COL_BRIGHT, lines[l], 0, c->w);
        y += LINE_H(bb);
    }
    return y - y0 + bb * 3;
}

/* Place the blocks in one column (portrait) or two (landscape: each block goes to the
 * shorter column, biggest first; reading order is kept inside a column). ya and yb are the
 * y where each column's rows end; colw is the column width (the full width when !two).
 * Returns the lowest y used. */
static int place_blocks(canvas *c, const ctx *x, int left, int colw, int gap, int two, int ya, int yb, int dry)
{
    int n = x->nshow, side[BHD_MAX_BLOCKS], hgt[BHD_MAX_BLOCKS], order[BHD_MAX_BLOCKS];
    for (int i = 0; i < n; i++) { hgt[i] = one_block(NULL, x, i, 0, colw, 0, 1); side[i] = 0; order[i] = i; }
    if (two) {
        for (int i = 0; i < n; i++)   /* biggest first */
            for (int j = i + 1; j < n; j++)
                if (hgt[order[j]] > hgt[order[i]]) { int t = order[i]; order[i] = order[j]; order[j] = t; }
        int ha = ya, hb = yb;
        for (int k = 0; k < n; k++) {
            int i = order[k];
            if (ha <= hb) { side[i] = 0; ha += hgt[i]; } else { side[i] = 1; hb += hgt[i]; }
        }
    }
    int yy[2] = { ya, two ? yb : ya };
    for (int i = 0; i < n; i++) {
        if (!hgt[i]) continue;
        int s = side[i];
        if (!dry) one_block(c, x, i, s ? left + colw + gap : left, colw, yy[s], 0);
        yy[s] += hgt[i];
    }
    return yy[0] > yy[1] ? yy[0] : yy[1];
}

static int layout_pass(canvas *c, const ctx *x, int dry, int *need_h)
{
    const bhd_view *v = x->v;
    int W = x->w, H = x->h, u = x->u, bs = x->b;
    int m = 6 * u + 4;                         /* margin (leaves room for the drift) */
    int left = m + x->ox, top = m + x->oy;
    int right = W - m + x->ox;
    int y = top;
    int landscape = W * 10 >= H * 13;
    int schem = (landscape ? H * 26 / 100 : W * 30 / 100);
    if (schem > 12 * 8 * u) schem = 12 * 8 * u;
    int title_right = right - ((v->has_view || v->accretion[0]) ? schem + 4 * u : 0);

    /* header: the long title, then the short one, then a smaller scale, until both ends fit */
    int hs = u;
    const char *htext = "NCZ BLACK HOLE   DATA SCREEN";
    for (;;) {
        if (text_w(htext, hs) + text_w(v->link, hs) + 2 * ADV(hs) <= right - left) break;
        if (htext[3] == ' ' && htext[4] == 'B' && strlen(htext) > 14) { htext = "NCZ BLACK HOLE"; continue; }
        if (hs > 1) { hs--; htext = "NCZ BLACK HOLE   DATA SCREEN"; continue; }
        break;
    }
    if (!dry) {
        draw_text(c, left, y, hs, COL_DIM, htext, 0, c->w);
        int lw = text_w(v->link, hs);
        draw_text(c, right - lw, y, hs, v->standby || strstr(v->link, "lost") ? COL_WARN : COL_DIM, v->link, 0, c->w);
    }
    y += LINE_H(u) + 3 * u;
    if (!dry) fill_rect(c, left, y, right, y + (u > 1 ? u / 2 : 1), COL_FAINT);
    y += 4 * u;
    int body_top = y;

    /* title: biggest scale that fits */
    int ts = 2 * u + (u > 2 ? u / 2 : 0);
    if (ts < bs + 2) ts = bs + 2;
    int availw = title_right - left;
    while (ts > bs && text_w(v->title, ts) > availw) ts--;
    if (!dry) draw_text(c, left, y, ts, COL_AMBER, v->title, 0, c->w);
    y += LINE_H(ts) + 2 * u;
    {   /* type, host, badge */
        int sub = bs + (bs > 2 ? 1 : 0);
        int chars = availw / ADV(sub);
        char lines[3][240];
        int nl = wrap_text(v->type, chars, lines, 2);
        for (int l = 0; l < nl; l++) {
            if (!dry) draw_text(c, left, y, sub, COL_BRIGHT, lines[l], 0, c->w);
            y += LINE_H(sub);
        }
        if (v->host[0]) {
            nl = wrap_text(v->host, chars, lines, 1);
            if (nl) {
                if (!dry) draw_text(c, left, y, sub, COL_DIM, lines[0], 0, c->w);
                y += LINE_H(sub);
            }
        }
        if (v->badge[0]) {
            char bd[80];
            snprintf(bd, sizeof bd, "[%s]", v->badge);
            for (char *q = bd; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
            if (!dry) draw_text(c, left, y, bs, COL_DIM, bd, 0, c->w);
            y += LINE_H(bs);
        }
    }
    int schem_cy = body_top + schem / 2;
    if (!dry && (v->has_view || v->accretion[0]))
        draw_schematic(c, right - schem / 2, schem_cy, schem / 2, v, u > 1 ? u / 2 : 1);
    int y_sub = y;
    int y_after_title = y;
    if (y_after_title < body_top + schem + 2 * u && (v->has_view || v->accretion[0])) y_after_title = body_top + schem + 2 * u;
    y = y_after_title + 3 * u;

    /* marquee band at the bottom */
    int ms = u + (u > 2 ? 1 : 0);
    int band_h = LINE_H(ms) + 4 * u;
    int band_y = H - m - band_h + x->oy;
    int content_bottom = band_y - 3 * u;

    int ybot;
    if (landscape) {
        int colw = (right - left - 6 * u) / 2;
        if (dry && bs > 1 && (colw - 14 * ADV(bs)) / ADV(bs) < 16) { if (need_h) *need_h = 1 << 20; return 0; }
        /* the object rows start under the subtitle; the live rows wait for the schematic */
        int ya0 = y_sub + 3 * u;
        int xr = left + colw + 6 * u;
        int colr = colw;
        if ((v->has_view || v->accretion[0]) && ya0 < body_top + schem + 2 * u) {
            colr = right - schem - 4 * u - xr;   /* the live rows stop short of the schematic */
            if (colr < 20 * ADV(bs)) colr = colw;
        }
        int y1 = draw_rows(c, x, BHD_GROUP_OBJECT, left, colw, ya0, bs, dry, 3);
        int y2 = draw_rows(c, x, BHD_GROUP_LIVE, xr, colr, ya0, bs, dry, 2);
        ybot = place_blocks(c, x, left, colw, 6 * u, 1, y1, y2, dry);
        if (x->v->nblocks && !dry) { /* hairline above the blocks */ }
    } else {
        int colw = right - left;
        if (dry && bs > 1 && (colw - 14 * ADV(bs)) / ADV(bs) < 16) { if (need_h) *need_h = 1 << 20; return 0; }
        int y1 = draw_rows(c, x, BHD_GROUP_OBJECT, left, colw, y, bs, dry, 3);
        if (!dry) fill_rect(c, left, y1, right, y1 + (u > 1 ? u / 2 : 1), COL_FAINT);
        int y2 = draw_rows(c, x, BHD_GROUP_LIVE, left, colw, y1 + 3 * u, bs, dry, 2);
        ybot = place_blocks(c, x, left, colw, 0, 0, y2 + 3 * u, y2 + 3 * u, dry);
    }
    if (need_h) *need_h = ybot - (content_bottom);   /* > 0 = overflow */

    if (!dry) {
        fill_rect(c, left, band_y - 2 * u, right, band_y - 2 * u + (u > 1 ? u / 2 : 1), COL_FAINT);
        if (v->marquee) {
            /* continuous right-to-left scroll, 9 characters a second, re-entering after the gap */
            const char *txt = v->marquee;
            int tw = text_w(txt, ms);
            int cyc = tw + (right - left);
            double speed = 9.0 * ADV(ms);
            long off = (long)fmod(x->t * speed, (double)cyc);
            int tx = right - (int)off;
            draw_text(c, tx, band_y + 2 * u, ms, COL_AMBER, txt, left, right);
        }
    }
    return 0;
}

int bhd_render(const bhd_view *v, int w, int h, double t, unsigned char *rgba)
{
    if (w < 160 || h < 120 || !rgba || !v) return -1;
    canvas c = { w, h, rgba };
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
        rgba[i * 4] = COL_BG >> 16; rgba[i * 4 + 1] = (COL_BG >> 8) & 255; rgba[i * 4 + 2] = COL_BG & 255; rgba[i * 4 + 3] = 255;
    }
    int u = (int)(fmin(w, h) / 270);
    if (u < 1) u = 1;
    if (u > 8) u = 8;
    /* burn-in drift: a slow Lissajous path, up to 4 u pixels from centre (the margin is 6 u + 4), a full lap in
     * about 90 s horizontally and 130 s vertically, so text edges cross every pixel column within a few minutes. */
    ctx x = { v, w, h, u, u + 2, u + 2, v->nblocks, 1, 0, 0, t };
    x.ox = (int)lround(4.0 * u * sin(2.0 * M_PI * t / 89.0));
    x.oy = (int)lround(4.0 * u * sin(2.0 * M_PI * t / 127.0 + 1.1));
    /* Fit the essentials first when the canvas cannot hold every row. */
    static const char *const droppable[] = {
        "LIGHT TRAVEL", "LOCATION", "ORBIT", "EMISSION EPOCH", "OBSERVED EMISSION",
        "SYSTEM", "COMPANION", "JET LAYER", "RENDERED FLOW"
    };
    bhd_view lv = *v;
    x.v = &lv;
    int best_bs, best_bb, best_n, best_det, best_score;
    for (size_t drop = 0;; drop++) {
        best_bs = 1; best_bb = 1; best_n = 0; best_det = 0; best_score = -1;
        for (int bs = u + 2; bs >= 1; bs--)
            for (int bb = bs; bb >= 1; bb--)
                for (int ns = lv.nblocks; ns >= 0; ns--)
                    for (int det = 1; det >= 0; det--) {
                        int need = 0;
                        x.b = bs; x.bb = bb; x.nshow = ns; x.det = det;
                        layout_pass(&c, &x, 1, &need);
                        if (need > 0) continue;
                        int mn = bs < bb ? bs : bb;
                        int score = mn * 1000 + ns * 100 + det * 50 + bb * 10 + bs;
                        if (score > best_score) { best_score = score; best_bs = bs; best_bb = bb; best_n = ns; best_det = det; }
                    }
        if (best_score >= 0 || drop >= sizeof droppable / sizeof droppable[0]) break;
        for (int i = 0; i < lv.nrows; i++)
            if (!strcmp(lv.rows[i].label, droppable[drop])) {
                memmove(&lv.rows[i], &lv.rows[i + 1], (size_t)(lv.nrows - i - 1) * sizeof lv.rows[0]);
                lv.nrows--;
                break;
            }
    }
    x.b = best_bs; x.bb = best_bb; x.nshow = best_n; x.det = best_det;
    layout_pass(&c, &x, 0, NULL);
    return 0;
}

int bhd_figure(const char *preset, const char *scene, int i, char *label, size_t ln,
               char *value, size_t vn, char *confidence, size_t cn)
{
    const bh_screen_sheet *s = bh_screen_find(preset, scene);
    if (!s || i < 0 || i >= s->nfigures) return 0;
    const char *v = s->figures[i].value, *tag = strstr(v, " [");
    int n = tag ? (int)(tag - v) : (int)strlen(v);
    snprintf(label, ln, "%s", s->figures[i].label);
    snprintf(value, vn, "%.*s", n, v);
    confidence[0] = 0;
    if (tag) snprintf(confidence, cn, "%.*s", (int)strcspn(tag + 2, "]"), tag + 2);
    return 1;
}
