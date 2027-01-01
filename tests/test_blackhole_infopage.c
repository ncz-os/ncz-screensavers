/* SPDX-License-Identifier: Apache-2.0 */
/* The data page: every object and scene at several screen sizes, full screen and
 * over the picture, turns every page with nothing left over; sources stay off the
 * page; each pass has a new definition; pictures follow the sheet.
 * With NCZ_BHI_STILLS=<dir>, writes a few pages as PNG. */
#include "../src/blackhole_infopage.h"
#include "../src/blackhole_info_gen.h"

#include <cairo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); printf("\n"); } } while (0)

static void state_for(bhd_state *st, const char *preset, const char *scene)
{
    bhd_state_init(st);
    st->valid = 1;
    snprintf(st->preset, sizeof st->preset, "%s", preset);
    snprintf(st->scene, sizeof st->scene, "%s", scene);
    st->mass_msun = 21.2;
    st->has_spin = 1;
    st->spin = 0.9f;
    snprintf(st->spin_basis, sizeof st->spin_basis, "est");
    st->has_view = 1;
    st->view_deg = 27;
    snprintf(st->shot, sizeof st->shot, "flyby");
    st->sim_s = 90000;
    st->time_rate = 3600;
}

static void write_png(const char *path, const bhi_image *im)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, im->w, im->h);
    unsigned char *d = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    for (int y = 0; y < im->h; y++) {
        uint32_t *to = (uint32_t *)(d + y * stride);
        const unsigned char *f = im->rgba + (size_t)y * (size_t)im->w * 4;
        for (int x = 0; x < im->w; x++)
            to[x] = (uint32_t)f[4 * x + 3] << 24 | (uint32_t)f[4 * x] << 16 | (uint32_t)f[4 * x + 1] << 8 | f[4 * x + 2];
    }
    cairo_surface_mark_dirty(s);
    cairo_surface_write_to_png(s, path);
    cairo_surface_destroy(s);
}

/* Every page of one state; returns the page count, counts pages with heading h. */
static int walk(const bhd_state *st, int w, int h, int overlay, const char *count_head, int *counted)
{
    bhi *p = bhi_new(NULL, NULL);
    bhi_image im;
    double t = 1;
    int rc = bhi_frame(p, st, 0, t, w, h, overlay, &im);
    CHECK(rc == 0, "no page for %s/%s", st->preset, st->scene);
    int n = rc ? 0 : bhi_page_count(p);
    for (int i = 0; i < n; i++) {
        bhi_goto(p, i, t);
        CHECK(bhi_frame(p, st, 0, t, w, h, overlay, &im) == 0, "page %d", i);
        CHECK(!bhi_overflows(p), "%s/%s %dx%d overlay=%d page %d (%s): %d blocks do not fit", st->preset,
              st->scene, w, h, overlay, i + 1, bhi_page_heading(p), bhi_overflows(p));
        CHECK(strcmp(bhi_page_heading(p), "Sources") && strcmp(bhi_page_heading(p), "Articles"), "%s on the page",
              bhi_page_heading(p));
        CHECK(im.x + im.w <= w + 16 && im.y + im.h <= h + 16, "image leaves the screen");
        if (count_head && !strcmp(bhi_page_heading(p), count_head)) (*counted)++;
    }
    bhi_free(p);
    return n;
}

int main(void)
{
    static const int size[][2] = {{1920, 1080}, {3840, 2160}, {1280, 720}, {1080, 1920}, {960, 540}};
    int sheets = 0, pages = 0, most = 0;
    for (size_t i = 0; i < sizeof bhi_sheets / sizeof bhi_sheets[0]; i++) {
        bhd_state st;
        const char *scene = "single";
        for (size_t k = 0; k < sizeof bhi_scenes / sizeof bhi_scenes[0]; k++)
            if (!strcmp(bhi_scenes[k].to, bhi_sheets[i].id)) scene = bhi_scenes[k].from;
        state_for(&st, bhi_sheets[i].id, scene);
        for (int overlay = 0; overlay < 2; overlay++) {
            /* every sheet at 1080p; a spread of them at the other sizes */
            for (size_t s = 0; s < sizeof size / sizeof size[0]; s++) {
                if (s && i % 17) continue;
                int n = walk(&st, size[s][0], size[s][1], overlay, NULL, NULL);
                pages += n;
                if (n > most) most = n;
            }
        }
        sheets++;
    }
    printf("sheets %d, pages %d, longest %d pages\n", sheets, pages, most);
    CHECK(most > 3, "no page cap expected");

    /* Definitions: one page a pass, a new term each time, also after a restart */
    const char *tmp = getenv("TMPDIR");
    char path[512];
    snprintf(path, sizeof path, "%s/bhi-definitions.list", tmp && *tmp ? tmp : ".");
    remove(path);
    char seen[12][64];
    int terms = 0;
    for (int run = 0; run < 2; run++) {          /* second run: a restarted process */
        bhi *p = bhi_new(NULL, path);
        bhd_state st;
        state_for(&st, "cygnus-x-1", "binary");
        bhi_image im;
        double t = 1;
        int was = 0, got = 0;
        while (got < 4 && t < 100000) {
            if (bhi_frame(p, &st, 0, t, 960, 540, 0, &im)) break;
            int is = !strcmp(bhi_page_heading(p), "Definitions");
            if (is && !was) {
                for (int i = 0; i < terms; i++) CHECK(strcmp(seen[i], bhi_page_term(p)), "%s repeated", seen[i]);
                snprintf(seen[terms++], sizeof seen[0], "%s", bhi_page_term(p));
                got++;
            }
            was = is;
            t += 5;
        }
        /* leave the last one, so it counts as shown */
        while (!strcmp(bhi_page_heading(p), "Definitions") && t < 100000) bhi_frame(p, &st, 0, t += 5, 960, 540, 0, &im);
        bhi_free(p);
    }
    CHECK(terms == 8, "8 terms in two runs, got %d", terms);
    CHECK(terms && !strncmp(seen[0], "RS", 2), "first term %s", terms ? seen[0] : "-");
    remove(path);

    /* every definition fits one page, full screen and over the picture */
    for (size_t i = 0; i < sizeof bhi_definitions / sizeof bhi_definitions[0]; i++) {
        char one[512];
        snprintf(one, sizeof one, "%s.one", path);
        FILE *f = fopen(one, "w");
        for (size_t k = 0; f && k < sizeof bhi_definitions / sizeof bhi_definitions[0]; k++)
            if (k != i) fprintf(f, "%s\n", bhi_definitions[k].id);
        if (f) fclose(f);
        for (int overlay = 0; overlay < 2; overlay++) {
            bhd_state st;
            state_for(&st, "cygnus-x-1", "binary");
            bhi *p = bhi_new(NULL, one);
            bhi_set_imperial(p, overlay);
            bhi_image im;
            bhi_frame(p, &st, 0, 1, 1280, 720, overlay, &im);
            for (int n = 0; n < bhi_page_count(p); n++) {
                bhi_goto(p, n, 1);
                if (strcmp(bhi_page_heading(p), "Definitions")) continue;
                bhi_frame(p, &st, 0, 1, 1280, 720, overlay, &im);
                CHECK(!bhi_overflows(p), "definition %s overlay=%d does not fit", bhi_definitions[i].id, overlay);
            }
            bhi_free(p);
        }
        remove(one);
    }

    /* Cygnus X-1 never shows the picture of two black holes */
    for (size_t i = 0; i < sizeof bhi_sheets / sizeof bhi_sheets[0]; i++)
        if (!strcmp(bhi_sheets[i].id, "cygnus-x-1"))
            CHECK(bhi_sheets[i].picture && !strcmp(bhi_sheets[i].picture, "xray-binary"), "Cygnus X-1 picture");

    /* the saved frame replaces the shipped picture; a black one is not kept */
    {
        char base[512], made[700];
        snprintf(base, sizeof base, "%.480s.state", path);
        static unsigned char px[64 * 48 * 4];
        CHECK(bhi_snapshot_write(base, "binary", "cygnus-x-1", px, 64, 48) == 1, "a black frame was kept");
        for (size_t i = 0; i < sizeof px; i += 4) px[i] = 200;
        CHECK(bhi_snapshot_write(base, "binary", "cygnus-x-1", px, 64, 48) == 0, "frame not written");
        snprintf(made, sizeof made, "%s.binary.cygnus-x-1.jpg", base);
        FILE *f = fopen(made, "rb");
        CHECK(f, "no %s", made);
        if (f) fclose(f);
        remove(made);
    }

    const char *stills = getenv("NCZ_BHI_STILLS");
    if (stills) {
        static const struct { const char *preset, *scene; int overlay, page; } want[] = {
            {"cygnus-x-1", "binary", 0, 0}, {"cygnus-x-1", "binary", 0, 3}, {"cygnus-x-1", "binary", 0, 6},
            {"", "tidal-disruption", 0, 1}, {"cygnus-x-1", "binary", 1, 1},
        };
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
            bhd_state st;
            state_for(&st, want[i].preset, want[i].scene);
            bhi *p = bhi_new(NULL, NULL);
            bhi_image im;
            bhi_frame(p, &st, 0, 0, 1920, 1080, want[i].overlay, &im);
            bhi_goto(p, want[i].page, 0);
            if (!bhi_frame(p, &st, 0, 0, 1920, 1080, want[i].overlay, &im)) {
                char out[600];
                snprintf(out, sizeof out, "%s/page-%zu.png", stills, i + 1);
                write_png(out, &im);
                printf("%s: page %d of %d %s\n", out, bhi_page_index(p) + 1, bhi_page_count(p), bhi_page_heading(p));
            }
            bhi_free(p);
        }
    }
    printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
