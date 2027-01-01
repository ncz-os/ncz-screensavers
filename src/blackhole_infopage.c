/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_infopage.c - the Linux data page. See blackhole_infopage.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* strdup, M_PI */
#endif
#include "blackhole_infopage.h"
#include "blackhole_info_gen.h"

#include <cairo.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <strings.h>
#include <unistd.h>

#include <jpeglib.h>

#ifndef BHI_PICTURE_DIR
#define BHI_PICTURE_DIR "/usr/share/ncz-screensavers/blackhole/learn"
#endif

enum { PAGE_TEXT, PAGE_PICTURE, PAGE_DEFINITION };
#define DEFINITIONS ((int)(sizeof bhi_definitions / sizeof bhi_definitions[0]))

typedef struct {
    int kind, hot;
    char head[120];
    char *text;                 /* paragraphs, '\n' separated */
    double seconds;
} page;

typedef struct { double r, g, b; } rgb;
static const rgb INK = {0.93, 0.91, 0.87}, HOT = {1.0, 0.69, 0.25}, BG = {4 / 255.0, 5 / 255.0, 10 / 255.0};

typedef struct { double x, y, w, h; } box;

typedef struct {
    int W, H, overlay, tall;
    double u;                   /* one unit of type: 1 at 1920x1080 */
    int bw, bh, bx, by;         /* buffer size and place on the output */
    box header, reading, figures, picture, now, footer;
    double body_px, head_px;
} geometry;

struct bhi {
    char dir[480], marker[600];
    cairo_surface_t *surface;
    unsigned char *rgba;
    geometry g;
    const bhi_sheet *sheet, *kind;
    page *pages;
    int npages, at, overflows, imperial;
    unsigned char shown[128];   /* definitions already shown this saver session */
    int definition;             /* the one in this pass */
    double since;
    char key[1200];
    cairo_surface_t *picture;
    char picture_name[900];
    char snapshot_base[600];
    bhi_picture snapshot;       /* file: the frame saved by the scene process */
    char snapshot_file[760];
    long long snapshot_time;
};

/* ---- content ----------------------------------------------------------- */

static const char *lookup(const bhi_name *t, size_t n, const char *from)
{
    for (size_t i = 0; i < n; i++)
        if (!strcmp(t[i].from, from)) return t[i].to;
    return NULL;
}
#define LOOKUP(t, s) lookup(t, sizeof t / sizeof t[0], s)

static const bhi_sheet *sheet_id(const char *id)
{
    if (!id || !*id) return NULL;
    for (size_t i = 0; i < sizeof bhi_sheets / sizeof bhi_sheets[0]; i++)
        if (!strcmp(bhi_sheets[i].id, id)) return &bhi_sheets[i];
    return NULL;
}

/* The chosen object's sheet, else the scene's (DataLibrary.sheet on the apps). */
static const bhi_sheet *sheet_for(const char *preset, const char *scene)
{
    const bhi_sheet *s = sheet_id(preset);
    if (!s && *preset) s = sheet_id(LOOKUP(bhi_aliases, preset));
    return s ? s : sheet_id(LOOKUP(bhi_scenes, scene));
}

/* ---- text -------------------------------------------------------------- */

static PangoLayout *layout_of(cairo_t *cr, const char *text, double px, int bold, double width)
{
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_from_string("Sans");
    pango_font_description_set_weight(f, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_absolute_size(f, px * PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_font_description_free(f);
    pango_layout_set_width(l, (int)(width * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_spacing(l, (int)(px * 0.18 * PANGO_SCALE));
    pango_layout_set_text(l, text, -1);
    return l;
}
static void size_of(PangoLayout *l, double *w, double *h)
{
    int pw, ph;
    pango_layout_get_pixel_size(l, &pw, &ph);
    if (w) *w = pw;
    if (h) *h = ph;
}
static double height_of(cairo_t *cr, const char *text, double px, int bold, double width)
{
    double h;
    PangoLayout *l = layout_of(cr, text, px, bold, width);
    size_of(l, NULL, &h);
    g_object_unref(l);
    return h;
}
static void show(cairo_t *cr, PangoLayout *l, double x, double y, rgb c, double a)
{
    cairo_set_source_rgba(cr, c.r, c.g, c.b, a);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, l);
}
/* Draws text in at most max_h, shrinking from px; returns the height used. */
static double fit(bhi *p, cairo_t *cr, const char *text, double x, double y, double w, double max_h,
                  double px, int bold, rgb c, double a)
{
    if (!text || !*text) return 0;
    double h = 0, least = px * 0.55;
    PangoLayout *l = NULL;
    for (;;) {
        if (l) g_object_unref(l);
        l = layout_of(cr, text, px, bold, w);
        size_of(l, NULL, &h);
        if (h <= max_h + 0.5 || px <= least) break;
        px *= 0.94;
    }
    if (h > max_h + 0.5) {
        p->overflows++;
        if (getenv("NCZ_BHI_DEBUG")) fprintf(stderr, "[diag] data page: %.0f > %.0f at %.0f,%.0f: %.60s\n", h, max_h, x, y, text);
    }
    show(cr, l, x, y, c, a);
    g_object_unref(l);
    return h;
}

/* ---- pages ------------------------------------------------------------- */

typedef struct { char *s; size_t n, cap; } str;
static void str_add(str *s, const char *t, size_t n)
{
    if (s->n + n + 1 > s->cap) {
        size_t cap = (s->n + n + 1) * 2;
        char *m = realloc(s->s, cap);
        if (!m) return;
        s->s = m;
        s->cap = cap;
    }
    memcpy(s->s + s->n, t, n);
    s->n += n;
    s->s[s->n] = 0;
}

static void add_page(bhi *p, int kind, const char *head, const char *text, int hot)
{
    page *m = realloc(p->pages, (size_t)(p->npages + 1) * sizeof *m);
    if (!m) return;
    p->pages = m;
    page *g = &p->pages[p->npages++];
    memset(g, 0, sizeof *g);
    g->kind = kind;
    g->hot = hot;
    snprintf(g->head, sizeof g->head, "%s", head);
    g->text = strdup(text ? text : "");
    /* A page stays up for as long as it takes to read. */
    g->seconds = fmax(kind == PAGE_PICTURE ? 14.0 : 10.0, (g->text ? strlen(g->text) : 0) / 16.0);
}

/* Fill pages with whole lines; a line too long for one page breaks at a
 * sentence, else at a word, so that every character lands on some page. */
static void add_lines(bhi *p, cairo_t *cr, int kind, const char *head, const char *const *items, int n)
{
    const geometry *g = &p->g;
    double width = g->reading.w, room = g->reading.h - height_of(cr, "Ag", g->head_px, 1, width) - g->head_px * 0.5;
    str cur = {0};
    int count = 0;
    for (int i = 0; i < n; i++) {
        const char *rest = items[i];
        while (rest && *rest) {
            str tried = {0};
            if (cur.n) {
                str_add(&tried, cur.s, cur.n);
                str_add(&tried, "\n", 1);
            }
            str_add(&tried, rest, strlen(rest));
            if (tried.s && count < 4 && height_of(cr, tried.s, g->body_px, 0, width) <= room) {
                free(cur.s);
                cur = tried;
                count++;
                break;
            }
            free(tried.s);
            if (cur.n) {                        /* the page is full: start the next */
                add_page(p, kind, head, cur.s, 0);
                cur.n = 0;
                count = 0;
                continue;
            }
            /* one line longer than a page: the longest head that fits */
            size_t len = strlen(rest), cut = 0, word = 0;
            char *probe = malloc(len + 1);
            if (!probe) break;
            for (size_t k = 1; k < len; k++) {
                if (rest[k] != ' ') continue;
                memcpy(probe, rest, k);
                probe[k] = 0;
                if (height_of(cr, probe, g->body_px, 0, width) > room) break;
                word = k;
                if (strchr(".;:?!", rest[k - 1])) cut = k;
            }
            free(probe);
            if (cut < word / 2) cut = word;     /* a sentence end far back wastes the page */
            if (!cut) {                         /* no space at all: shrink to fit at draw time */
                str_add(&cur, rest, len);
                count = 1;
                break;
            }
            str_add(&cur, rest, cut);
            add_page(p, kind, head, cur.s, 0);
            cur.n = 0;
            count = 0;
            rest += cut;
            while (*rest == ' ') rest++;
        }
    }
    if (cur.n) add_page(p, kind, head, cur.s, 0);
    free(cur.s);
}

/* One definition a pass: the next one not yet shown, preferring those written
 * for the drawn scene, then the general ones. */
static int next_definition(bhi *p, const char *scene)
{
    for (;;) {
        for (int want = 0; want < 3; want++)
            for (int i = 0; i < DEFINITIONS; i++) {
                if (p->shown[i]) continue;
                const char *m = bhi_definitions[i].match;
                int matches = 0;
                size_t len = strlen(scene);
                while (*m) {
                    size_t n = strcspn(m, "|");
                    if (n == len && !strncmp(m, scene, n)) matches = 1;
                    m += n + (m[n] == '|');
                }
                if (want == 2 || (want == 0 ? matches : !*bhi_definitions[i].match)) return i;
            }
        memset(p->shown, 0, sizeof p->shown);   /* all shown: round again */
        if (p->marker[0]) remove(p->marker);
    }
}

static void set_definition(bhi *p, page *g, const char *scene)
{
    p->definition = next_definition(p, scene);
    const bhi_definition *d = &bhi_definitions[p->definition];
    const char *text = p->imperial && d->imperial ? d->imperial : d->text;
    free(g->text);
    g->text = strdup(text);
    snprintf(g->head, sizeof g->head, "%s", d->term);
    g->seconds = fmax(12.0, strlen(text) / 16.0);
}

static void definition_shown(bhi *p)
{
    p->shown[p->definition] = 1;
    if (!p->marker[0]) return;
    FILE *f = fopen(p->marker, "a");
    if (!f) return;
    fprintf(f, "%s\n", bhi_definitions[p->definition].id);
    fclose(f);
}

static void read_shown(bhi *p)
{
    FILE *f = p->marker[0] ? fopen(p->marker, "r") : NULL;
    if (!f) return;
    char line[80];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        for (int i = 0; i < DEFINITIONS; i++)
            if (!strcmp(bhi_definitions[i].id, line)) p->shown[i] = 1;
    }
    fclose(f);
}

static void snapshot_name(char *out, size_t n, const char *base, const char *scene, const char *preset)
{
    snprintf(out, n, "%s.%.40s.%.60s.jpg", base, scene, preset);
    for (char *c = out + strlen(base) + 1; *c; c++)     /* names, never a path */
        if (*c == '/') *c = '_';
}

/* The frame saved from the running scene, else the shipped picture. */
static const bhi_picture *picture_for(bhi *p, const bhd_state *st)
{
    const bhi_sheet *sh = p->sheet;
    if (p->snapshot_base[0]) {
        struct stat sb;
        snapshot_name(p->snapshot_file, sizeof p->snapshot_file, p->snapshot_base, st->scene, st->preset);
        if (!stat(p->snapshot_file, &sb) && sb.st_size > 0) {
            p->snapshot_time = (long long)sb.st_mtim.tv_sec * 1000 + sb.st_mtim.tv_nsec / 1000000;
            p->snapshot = (bhi_picture){st->scene, "", p->snapshot_file, "The black hole on screen in this run."};
            return &p->snapshot;
        }
    }
    p->snapshot_time = 0;
    const char *scene = sh->picture ? sh->picture : st->scene;
    const bhi_picture *first = NULL;
    for (size_t i = 0; *scene && i < sizeof bhi_pictures / sizeof bhi_pictures[0]; i++) {
        const bhi_picture *c = &bhi_pictures[i];
        if (strcmp(c->scene, scene)) continue;
        if (!first) first = c;
        for (const char *m = c->match; *m;) {
            size_t n = strcspn(m, "|");
            for (const char *s = st->shot; *s; s++)
                if (n && !strncasecmp(s, m, n)) return c;
            m += n + (m[n] == '|');
        }
    }
    return first;
}

static void clear_pages(bhi *p)
{
    for (int i = 0; i < p->npages; i++) free(p->pages[i].text);
    free(p->pages);
    p->pages = NULL;
    p->npages = p->at = 0;
}

static void build_pages(bhi *p, cairo_t *cr, const bhd_state *st)
{
    const bhi_sheet *sh = p->sheet;
    clear_pages(p);
    const char *about[2] = {sh->summary, sh->look_back};
    add_lines(p, cr, PAGE_TEXT, "About", about, sh->look_back ? 2 : 1);
    if (p->g.overlay && picture_for(p, st)) add_page(p, PAGE_PICTURE, "Picture", "", 0);
    add_page(p, PAGE_DEFINITION, "Definitions", "", 0);
    if (p->npages && p->pages[p->npages - 1].kind == PAGE_DEFINITION)
        set_definition(p, &p->pages[p->npages - 1], st->scene);
    for (int i = 0; i < sh->ngroups; i++)
        add_lines(p, cr, PAGE_TEXT, sh->groups[i].head, sh->groups[i].items, sh->groups[i].nitems);
    /* What the kind of thing is, apart from the object named above. */
    if (p->kind) {
        char head[120];
        snprintf(head, sizeof head, "About: %s", p->kind->title);
        add_lines(p, cr, PAGE_TEXT, head, &p->kind->summary, 1);
        for (int i = 0; i < p->kind->ngroups; i++) {
            add_lines(p, cr, PAGE_TEXT, p->kind->groups[i].head, p->kind->groups[i].items, p->kind->groups[i].nitems);
        }
    }
}

/* ---- pictures ---------------------------------------------------------- */

typedef struct { struct jpeg_error_mgr base; jmp_buf out; } jerr;
static void jpeg_fail(j_common_ptr c) { longjmp(((jerr *)c->err)->out, 1); }

static cairo_surface_t *load_jpeg(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    struct jpeg_decompress_struct c;
    jerr e;
    cairo_surface_t *volatile s = NULL;
    unsigned char *volatile row = NULL;
    c.err = jpeg_std_error(&e.base);
    e.base.error_exit = jpeg_fail;
    if (setjmp(e.out)) {
        if (s) cairo_surface_destroy(s);
        s = NULL;
        goto done;
    }
    jpeg_create_decompress(&c);
    jpeg_stdio_src(&c, f);
    jpeg_read_header(&c, TRUE);
    c.out_color_space = JCS_RGB;
    jpeg_start_decompress(&c);
    if (c.output_width > 8192 || c.output_height > 8192) longjmp(e.out, 1);
    s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)c.output_width, (int)c.output_height);
    row = malloc((size_t)c.output_width * 3);
    if (!row || cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) longjmp(e.out, 1);
    unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    while (c.output_scanline < c.output_height) {
        uint32_t *to = (uint32_t *)(data + (size_t)c.output_scanline * (size_t)stride);
        unsigned char *rows[1] = {row};
        jpeg_read_scanlines(&c, rows, 1);
        for (unsigned x = 0; x < c.output_width; x++)
            to[x] = (uint32_t)row[3 * x] << 16 | (uint32_t)row[3 * x + 1] << 8 | row[3 * x + 2];
    }
    cairo_surface_mark_dirty(s);
    jpeg_finish_decompress(&c);
done:
    jpeg_destroy_decompress(&c);
    free(row);
    fclose(f);
    return s;
}

/* The picture and its caption inside b; returns the height used. */
static double draw_picture(bhi *p, cairo_t *cr, const bhi_picture *pic, box b)
{
    char name[900];
    snprintf(name, sizeof name, "%s@%lld", pic->file, p->snapshot_time);
    if (strcmp(p->picture_name, name)) {
        if (p->picture) cairo_surface_destroy(p->picture);
        snprintf(p->picture_name, sizeof p->picture_name, "%s", name);
        char path[900];
        const char *base = strrchr(pic->file, '/');
        if (pic->file[0] == '/') snprintf(path, sizeof path, "%s", pic->file);
        else snprintf(path, sizeof path, "%s/%s", p->dir, base ? base + 1 : pic->file);
        p->picture = load_jpeg(path);
        if (!p->picture) fprintf(stderr, "[diag] blackhole data page: picture %s not readable\n", path);
    }
    if (!p->picture) return 0;
    double u = p->g.u, cap_px = (p->g.overlay ? 21 : 26) * u, gap = 12 * u;
    double cap_h = fmin(height_of(cr, pic->caption, cap_px, 0, b.w), b.h * 0.3);
    double iw = cairo_image_surface_get_width(p->picture), ih = cairo_image_surface_get_height(p->picture);
    double k = fmin(b.w / iw, (b.h - cap_h - gap) / ih);
    if (k <= 0) return 0;
    double w = iw * k, h = ih * k, x = b.x + (b.w - w) / 2, r = 16 * u;
    cairo_save(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, b.y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, b.y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, b.y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, b.y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
    cairo_clip(cr);
    cairo_translate(cr, x, b.y);
    cairo_scale(cr, k, k);
    cairo_set_source_surface(cr, p->picture, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    return h + gap + fit(p, cr, pic->caption, b.x, b.y + h + gap, b.w, cap_h, cap_px, 0, INK, 0.75);
}

void bhi_set_snapshot(bhi *p, const char *state_path)
{
    if (p) snprintf(p->snapshot_base, sizeof p->snapshot_base, "%s", state_path ? state_path : "");
}

int bhi_snapshot_write(const char *state_path, const char *scene, const char *preset,
                       const unsigned char *rgba, int w, int h)
{
    if (!state_path || !*state_path || !rgba || w < 16 || h < 16) return -1;
    /* A frame still fading in, or between shots, is nearly all black. */
    size_t lit = 0, seen = 0;
    for (size_t i = 0; i < (size_t)w * (size_t)h; i += 7, seen++)
        if (rgba[4 * i] + rgba[4 * i + 1] + rgba[4 * i + 2] > 120) lit++;
    if (lit * 200 < seen) return 1;             /* under 0.5 % lit */
    int step = (w + 1279) / 1280, ow = w / step, oh = h / step;
    char path[760], tmp[800];
    snapshot_name(path, sizeof path, state_path, scene, preset);
    snprintf(tmp, sizeof tmp, "%s.%ld", path, (long)getpid());
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    unsigned char *row = malloc((size_t)ow * 3);
    if (!row) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    struct jpeg_compress_struct c;
    jerr e;
    c.err = jpeg_std_error(&e.base);
    e.base.error_exit = jpeg_fail;
    int failed = 0;
    if (setjmp(e.out)) failed = 1;
    else {
        jpeg_create_compress(&c);
        jpeg_stdio_dest(&c, f);
        c.image_width = (JDIMENSION)ow;
        c.image_height = (JDIMENSION)oh;
        c.input_components = 3;
        c.in_color_space = JCS_RGB;
        jpeg_set_defaults(&c);
        jpeg_set_quality(&c, 90, TRUE);
        jpeg_start_compress(&c, TRUE);
        while (c.next_scanline < c.image_height) {
            const unsigned char *from = rgba + (size_t)(h - 1 - (int)c.next_scanline * step) * (size_t)w * 4;
            for (int x = 0; x < ow; x++) memcpy(row + 3 * x, from + 4 * (size_t)x * (size_t)step, 3);
            JSAMPROW rows[1] = {row};
            jpeg_write_scanlines(&c, rows, 1);
        }
        jpeg_finish_compress(&c);
    }
    jpeg_destroy_compress(&c);
    free(row);
    if (fclose(f) || failed || rename(tmp, path)) {
        remove(tmp);
        return -1;
    }
    return 0;
}

/* ---- live values ------------------------------------------------------- */

typedef struct { char label[40], value[96]; } live_row;

static void seconds_words(char *out, size_t n, double s)
{
    const char *unit = "second";
    if (s >= 172800) { s /= 86400; unit = "day"; }
    else if (s >= 7200) { s /= 3600; unit = "hour"; }
    else if (s >= 120) { s /= 60; unit = "minute"; }
    const char *big = s >= 1e9 ? " billion" : s >= 1e6 ? " million" : "";
    double v = s >= 1e9 ? s / 1e9 : s >= 1e6 ? s / 1e6 : s;
    char num[40];
    snprintf(num, sizeof num, "%.4g", v);
    snprintf(out, n, "%s%s %s%s", num, big, unit, !strcmp(num, "1") && !*big ? "" : "s");
}

/* The rows under "Now" (DataSheet.currentValues and DataScreen.now). */
static int live_rows(const bhi_sheet *sh, const bhd_state *st, double age, live_row *out, int max)
{
    int n = 0, has_mass = 0, has_spin = 0, has_sim = 0, has_rate = 0;
    for (int i = 0; i < sh->nlive; i++) {
        has_mass |= !strcmp(sh->live[i].source, "mass_msun");
        has_spin |= !strcmp(sh->live[i].source, "spin");
        has_sim |= !strcmp(sh->live[i].source, "sim_s");
        has_rate |= !strcmp(sh->live[i].source, "time_rate");
    }
#define ROW(l, ...) do { if (n < max) { snprintf(out[n].label, sizeof out[n].label, "%s", l); \
        snprintf(out[n].value, sizeof out[n].value, __VA_ARGS__); n++; } } while (0)
    int same_mass = 0;
    for (int i = 0; i < sh->nfigures; i++)
        if (sh->figures[i].mass && fabs(sh->figures[i].number - st->mass_msun) <= 1e-6 * st->mass_msun) same_mass = 1;
    if (st->mass_illustrative && (st->mass_msun > 0 || st->has_spin)) ROW("Illustrative mass", "Illustrative");
    else if (st->mass_msun > 0 && !same_mass) ROW("Mass in this scene", "%.4g solar masses", st->mass_msun);
    for (int i = 0; i < sh->nlive; i++) {
        const char *s = sh->live[i].source;
        if (!strcmp(s, "view_deg") && st->has_view) ROW(sh->live[i].label, "%.0f degrees", (double)st->view_deg);
        else if (!strcmp(s, "shot") && st->shot[0]) ROW(sh->live[i].label, "%s", st->shot);
        else if (!strcmp(s, "sim_s") && st->sim_s >= 0 && st->time_rate > 0) {
            char v[64];
            seconds_words(v, sizeof v, st->sim_s + age * st->time_rate);
            ROW(sh->live[i].label, "%s", v);
        } else if (!strcmp(s, "time_rate") && st->time_rate > 0) ROW(sh->live[i].label, st->time_rate >= 100 ? "%.0f times" : "%.3g times", st->time_rate);
    }
    if (st->has_spin)
        ROW(!strcmp(st->spin_basis, "set") ? "User-set spin" : !strcmp(st->spin_basis, "est") ? "Catalog spin estimate"
            : !strcmp(st->spin_basis, "drawn") ? "Randomly drawn spin" : "Simulated spin", "%.3g", (double)st->spin);
    if (!has_sim && st->sim_s >= 0 && st->time_rate > 0) {
        char v[64];
        seconds_words(v, sizeof v, st->sim_s + age * st->time_rate);
        ROW("Time covered", "%s", v);
    }
    if (!has_rate && st->time_rate > 0) {
        char v[64];
        seconds_words(v, sizeof v, st->time_rate);
        ROW("Each second shows", "%s", v);
    }
#undef ROW
    (void)has_mass; (void)has_spin;
    return n;
}

/* ---- geometry ---------------------------------------------------------- */

static geometry geometry_of(int W, int H, int overlay)
{
    geometry g = {0};
    g.W = W; g.H = H; g.overlay = overlay; g.tall = H > W;
    double u = g.u = g.tall ? fmin(W / 1080.0, H / 1920.0) : fmin(W / 1920.0, H / 1080.0);
    if (overlay) {
        double m = 24 * u;
        g.bw = (int)(g.tall ? W - 2 * m : W * 0.40);
        g.bh = (int)(g.tall ? H * 0.52 : H - 2 * m);
        g.bx = (int)(W - m - g.bw);
        g.by = (int)(H - m - g.bh);
        double pad = 32 * u, w = g.bw - 2 * pad, h = g.bh;
        g.header = (box){pad, pad, w, 250 * u};
        g.footer = (box){pad, h - pad - 26 * u, w, 26 * u};
        g.now = (box){pad, g.footer.y - 176 * u, w, 164 * u};
        g.figures = (box){pad, g.now.y - 236 * u, w, 224 * u};
        g.reading = (box){pad, g.header.y + g.header.h + 8 * u, w, g.figures.y - g.header.y - g.header.h - 24 * u};
        g.picture = g.reading;
        g.body_px = 29 * u;
        g.head_px = 33 * u;
        return g;
    }
    g.bw = W; g.bh = H;
    double m = 56 * u, w = W - 2 * m;
    g.header = (box){m, m, w, (g.tall ? 320 : 240) * u};
    g.footer = (box){m, H - m - 30 * u, w, 30 * u};
    double top = g.header.y + g.header.h + 16 * u, bottom = g.footer.y - 20 * u;
    if (g.tall) {
        g.picture = (box){m, top, w, H * 0.28};
        g.now = (box){m, bottom - 260 * u, w, 260 * u};
        g.figures = (box){m, g.now.y - 330 * u, w, 310 * u};
        double ry = g.picture.y + g.picture.h + 16 * u;
        g.reading = (box){m, ry, w, g.figures.y - ry - 24 * u};
        g.body_px = 36 * u;
        g.head_px = 44 * u;
    } else {
        double rw = w * 0.40, gap = 64 * u, lw = w - rw - gap;
        g.figures = (box){m, bottom - 196 * u, lw, 196 * u};
        g.reading = (box){m, top, lw, g.figures.y - top - 24 * u};
        double ph = (bottom - top) * 0.60;
        g.picture = (box){m + lw + gap, top, rw, ph};
        g.now = (box){g.picture.x, top + ph + 16 * u, rw, bottom - top - ph - 16 * u};
        g.body_px = 38 * u;
        g.head_px = 46 * u;
    }
    return g;
}

/* ---- drawing ----------------------------------------------------------- */

static void rounded(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

static void draw_header(bhi *p, cairo_t *cr)
{
    const geometry *g = &p->g;
    const bhi_sheet *sh = p->sheet;
    double u = g->u, x = g->header.x, y = g->header.y, w = g->header.w;
    double title_px = (g->overlay ? 52 : 82) * u, sub_px = (g->overlay ? 23 : 31) * u;
    y += fit(p, cr, sh->title, x, y, w, g->overlay ? 92 * u : 136 * u, title_px, 1, INK, 1) + 4 * u;
    char conf[80] = "";
    if (sh->confidence[0]) snprintf(conf, sizeof conf, "Overall confidence: %s", sh->confidence);
    double left = g->header.y + g->header.h - y - sub_px * 1.6;
    y += fit(p, cr, sh->under, x, y, w, left, sub_px, 0, INK, 0.8) + 4 * u;
    fit(p, cr, conf, x, y, w, sub_px * 1.5, sub_px * 0.85, 1, HOT, 1);
}

static void draw_figures(bhi *p, cairo_t *cr, int turn)
{
    const geometry *g = &p->g;
    const bhi_sheet *sh = p->sheet;
    if (!sh->nfigures) return;
    double u = g->u;
    int groups = (sh->nfigures + 3) / 4, first = (turn % groups) * 4;
    int n = sh->nfigures - first;
    if (n > 4) n = 4;
    int cols = g->overlay || g->tall ? 2 : 4, rows = cols == 4 ? 1 : 2;
    double gap = 16 * u, cw = (g->figures.w - gap * (cols - 1)) / cols, ch = (g->figures.h - gap * (rows - 1)) / rows;
    for (int i = 0; i < n; i++) {
        const bhi_figure *f = &sh->figures[first + i];
        double x = g->figures.x + (i % cols) * (cw + gap), y = g->figures.y + (i / cols) * (ch + gap);
        rounded(cr, x, y, cw, ch, 14 * u);
        cairo_set_source_rgba(cr, INK.r, INK.g, INK.b, 0.07);
        cairo_fill(cr);
        double pad = 12 * u, tw = cw - 2 * pad, yy = y + 8 * u;
        double small = (g->overlay ? 15 : 19) * u, big = (g->overlay ? 27 : 40) * u;
        yy += fit(p, cr, f->label, x + pad, yy, tw, small * 3.0, small, 1, INK, 0.65) + 2 * u;
        double room = y + ch - yy - 4 * u, sroom = room * 0.36;
        yy += fit(p, cr, f->value, x + pad, yy, tw, room - sroom, big, 1, INK, 1) + 2 * u;
        char more[160];
        snprintf(more, sizeof more, "%s%s%s", f->spread, f->spread[0] && f->confidence[0] ? "  " : "", f->confidence);
        fit(p, cr, more, x + pad, yy, tw, y + ch - yy - 4 * u, small, 0, f->confidence[0] ? HOT : INK,
            f->confidence[0] ? 1 : 0.65);
    }
}

static void draw_now(bhi *p, cairo_t *cr, const live_row *rows, int n)
{
    const geometry *g = &p->g;
    if (!n) return;
    double u = g->u, px = (g->overlay ? 21 : 28) * u, line = px * 1.42;
    double x = g->now.x, w = g->now.w, y = g->now.y;
    y += fit(p, cr, "Now", x, y, w, line, px * 0.9, 1, HOT, 1) + 2 * u;
    int fits = (int)((g->now.y + g->now.h - y) / line);
    /* more rows than room: two to a line */
    int cols = n > fits ? 2 : 1;
    double cw = (w - (cols - 1) * 32 * u) / cols;
    int per = (n + cols - 1) / cols;
    double lh = fmin(line, (g->now.y + g->now.h - y) / (per ? per : 1));
    double s = fmin(px, lh * 0.72), label_room = cw * 0.50, value_room = cw * 0.46;
    for (; s > px * 0.45; s *= 0.94) {          /* one type size for every row */
        int i = 0;
        for (; i < n; i++) {
            double a, b;
            PangoLayout *l = layout_of(cr, rows[i].label, s, 0, -1.0 / PANGO_SCALE);
            size_of(l, &a, NULL);
            g_object_unref(l);
            l = layout_of(cr, rows[i].value, s, 0, -1.0 / PANGO_SCALE);
            size_of(l, &b, NULL);
            g_object_unref(l);
            if (a > label_room || b > value_room) break;
        }
        if (i == n) break;
    }
    for (int i = 0; i < n; i++) {
        double xx = x + (i / per) * (cw + 32 * u), yy = y + (i % per) * lh, vw;
        fit(p, cr, rows[i].label, xx, yy, label_room + 2, lh, s, 0, INK, 0.7);
        PangoLayout *l = layout_of(cr, rows[i].value, s, 0, -1.0 / PANGO_SCALE);
        size_of(l, &vw, NULL);
        if (vw > value_room + 1) {
            p->overflows++;
            if (getenv("NCZ_BHI_DEBUG")) fprintf(stderr, "[diag] data page: row %s: %s too wide\n", rows[i].label, rows[i].value);
        }
        show(cr, l, xx + cw - vw, yy, INK, 1);
        g_object_unref(l);
    }
}

static void paint(bhi *p, cairo_t *cr, const bhd_state *st, const live_row *rows, int nrows)
{
    const geometry *g = &p->g;
    const page *pg = &p->pages[p->at];
    double u = g->u;
    p->overflows = 0;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    if (g->overlay) {
        rounded(cr, 0, 0, g->bw, g->bh, 24 * u);
        cairo_set_source_rgba(cr, BG.r, BG.g, BG.b, 0.80);
        cairo_fill(cr);
    } else {
        cairo_set_source_rgb(cr, BG.r, BG.g, BG.b);
        cairo_paint(cr);
    }
    cairo_restore(cr);

    draw_header(p, cr);
    const bhi_picture *pic = picture_for(p, st);
    if (pg->kind == PAGE_PICTURE) {
        if (pic) draw_picture(p, cr, pic, g->picture);
    } else {
        double y = g->reading.y;
        if (pg->kind == PAGE_DEFINITION)
            y += fit(p, cr, "Definitions", g->reading.x, y, g->reading.w, g->head_px * 1.2, g->head_px * 0.66, 1, HOT, 1)
                 + 4 * u;
        y += fit(p, cr, pg->head, g->reading.x, y, g->reading.w, g->head_px * 2.8, g->head_px, 1,
                 pg->hot ? HOT : INK, 1) + g->head_px * 0.5;
        fit(p, cr, pg->text, g->reading.x, y, g->reading.w, g->reading.y + g->reading.h - y, g->body_px, 0, INK, 1);
        if (!g->overlay && pic) draw_picture(p, cr, pic, g->picture);
    }
    draw_figures(p, cr, p->at);
    draw_now(p, cr, rows, nrows);
    char foot[64];
    snprintf(foot, sizeof foot, "%d of %d", p->at + 1, p->npages);
    double px = 20 * u, fw;
    PangoLayout *l = layout_of(cr, foot, px, 0, g->footer.w);
    size_of(l, &fw, NULL);
    show(cr, l, g->footer.x + g->footer.w - fw, g->footer.y, INK, 0.6);
    g_object_unref(l);
    fit(p, cr, "NCZ Black Hole", g->footer.x, g->footer.y, g->footer.w - fw - 16 * u, g->footer.h, px, 0, INK, 0.45);
}

/* ---- public ------------------------------------------------------------ */

bhi *bhi_new(const char *picture_dir, const char *shown_file)
{
    bhi *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    const char *d = picture_dir && *picture_dir ? picture_dir : getenv("NCZ_BLACKHOLE_LEARN_DIR");
    snprintf(p->dir, sizeof p->dir, "%s", d && *d ? d : BHI_PICTURE_DIR);
    snprintf(p->marker, sizeof p->marker, "%s", shown_file ? shown_file : "");
    read_shown(p);
    return p;
}

void bhi_free(bhi *p)
{
    if (!p) return;
    clear_pages(p);
    if (p->surface) cairo_surface_destroy(p->surface);
    if (p->picture) cairo_surface_destroy(p->picture);
    free(p->rgba);
    free(p);
}

int bhi_page_count(const bhi *p) { return p->npages; }
int bhi_page_index(const bhi *p) { return p->at; }
const char *bhi_page_heading(const bhi *p)
{
    if (!p->npages) return "";
    return p->pages[p->at].kind == PAGE_DEFINITION ? "Definitions" : p->pages[p->at].head;
}
const char *bhi_page_term(const bhi *p)
{
    return p->npages && p->pages[p->at].kind == PAGE_DEFINITION ? p->pages[p->at].head : "";
}
void bhi_set_imperial(bhi *p, int imperial) { if (p) p->imperial = imperial; }
int bhi_overflows(const bhi *p) { return p->overflows; }
void bhi_goto(bhi *p, int n, double t)
{
    if (p->npages) p->at = ((n % p->npages) + p->npages) % p->npages;
    p->since = t;
}

static void turn(bhi *p, const char *scene, double t)
{
    if (p->npages < 2 || t - p->since < p->pages[p->at].seconds) return;
    if (p->pages[p->at].kind == PAGE_DEFINITION) definition_shown(p);
    p->at = (p->at + 1) % p->npages;
    p->since = t;
    if (p->at) return;
    for (int i = 0; i < p->npages; i++)         /* a new pass, a new term */
        if (p->pages[i].kind == PAGE_DEFINITION && p->shown[p->definition]) set_definition(p, &p->pages[i], scene);
}

int bhi_frame(bhi *p, const bhd_state *st, double age_s, double t, int W, int H, int overlay, bhi_image *out)
{
    memset(out, 0, sizeof *out);
    if (!p || !st || !st->valid || W < 320 || H < 240) return -1;
    const bhi_sheet *sh = sheet_for(st->preset, st->scene);
    if (!sh) return -1;
    const bhi_sheet *kind = sheet_id(LOOKUP(bhi_scenes, st->scene));
    /* The default winds sheet is a different star system. */
    if (kind == sh || !strcmp(st->scene, "colliding-winds") || (kind && !strcmp(kind->title, sh->title))) kind = NULL;
    geometry g = geometry_of(W, H, overlay);
    int resize = !p->surface || g.bw != p->g.bw || g.bh != p->g.bh;
    if (resize) {
        if (p->surface) cairo_surface_destroy(p->surface);
        free(p->rgba);
        p->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, g.bw, g.bh);
        p->rgba = malloc((size_t)g.bw * (size_t)g.bh * 4);
        if (!p->rgba || cairo_surface_status(p->surface) != CAIRO_STATUS_SUCCESS) {
            cairo_surface_destroy(p->surface);
            p->surface = NULL;
            return -1;
        }
    }
    cairo_t *cr = cairo_create(p->surface);
    int rebuild = resize || sh != p->sheet || kind != p->kind || g.overlay != p->g.overlay || !p->npages;
    p->g = g;
    if (rebuild) {
        p->sheet = sh;
        p->kind = kind;
        build_pages(p, cr, st);
        p->since = t;
        p->key[0] = 0;
    } else turn(p, st->scene, t);
    if (!p->npages) {
        cairo_destroy(cr);
        return -1;
    }
    if (age_s < 0) age_s = 0;
    live_row rows[12];
    int n = live_rows(sh, st, age_s, rows, 12);
    char key[sizeof p->key];
    const bhi_picture *pic = picture_for(p, st);
    int k = snprintf(key, sizeof key, "%d/%d %s %s %lld %s", p->at, p->npages, sh->id, pic ? pic->file : "",
                     p->snapshot_time, bhi_page_term(p));
    for (int i = 0; i < n && k < (int)sizeof key; i++) k += snprintf(key + k, sizeof key - (size_t)k, "|%s", rows[i].value);
    if (strcmp(key, p->key)) {
        memcpy(p->key, key, sizeof key);
        paint(p, cr, st, rows, n);
        cairo_surface_flush(p->surface);
        const unsigned char *src = cairo_image_surface_get_data(p->surface);
        int stride = cairo_image_surface_get_stride(p->surface);
        for (int y = 0; y < g.bh; y++) {
            const uint32_t *from = (const uint32_t *)(src + (size_t)y * (size_t)stride);
            unsigned char *to = p->rgba + (size_t)y * (size_t)g.bw * 4;
            for (int x = 0; x < g.bw; x++) {
                uint32_t v = from[x];
                to[4 * x] = (unsigned char)(v >> 16);
                to[4 * x + 1] = (unsigned char)(v >> 8);
                to[4 * x + 2] = (unsigned char)v;
                to[4 * x + 3] = (unsigned char)(v >> 24);
            }
        }
        out->changed = 1;
    }
    cairo_destroy(cr);
    /* Burn-in drift: the same slow path as the apps' data screen. */
    double a = 14 * g.u;
    out->rgba = p->rgba;
    out->w = g.bw;
    out->h = g.bh;
    out->x = g.bx + (int)lround(a * sin(t * 2 * M_PI / 90));
    out->y = g.by + (int)lround(a * sin(t * 2 * M_PI / 130));
    return 0;
}
