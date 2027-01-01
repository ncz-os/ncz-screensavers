/* SPDX-License-Identifier: Apache-2.0 */
/* test_hive_capture.c - a headless frame capture of the hive data screen.
 *
 * No GL: the same layout and the same compiled-in font the saver draws with
 * (src/hive_hud.c, src/blackhole_overlay.c, src/bho_glyphs.c) are rasterized
 * into an RGBA buffer on the CPU, using fixture data, and written as a PNG.
 * That makes the capture runnable on a build host with no GPU, and it proves
 * the picture is what the layout says it is: every glyph comes from the
 * shared font atlas.
 *
 * usage: test_hive_capture OUT.png [W H] [PALETTE] [SECONDS]
 *   default 1920x1080, color, 6 seconds into the scene. Exits 0 and prints the path and the ink
 *   stats.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "hive_hud.h"
#include "blackhole_overlay.h"

/* ---- a minimal PNG writer (RGBA8, no compression beyond stored deflate) --- */

static unsigned long crc32_tbl(unsigned long crc, const unsigned char *buf, size_t len);

static unsigned long crc32_of(const unsigned char *b, size_t n) {
    return crc32_tbl(0xffffffffu, b, n) ^ 0xffffffffu;
}

static unsigned long crc_table[256];
static int crc_ready;
static void crc_init(void) {
    if (crc_ready) return;
    for (int n = 0; n < 256; n++) {
        unsigned long c = (unsigned long)n;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (0xedb88320UL ^ (c >> 1)) : (c >> 1);
        crc_table[n] = c;
    }
    crc_ready = 1;
}
static unsigned long crc32_tbl(unsigned long crc, const unsigned char *buf, size_t len) {
    crc_init();
    for (size_t i = 0; i < len; i++)
        crc = crc_table[(crc ^ buf[i]) & 0xff] ^ (crc >> 8);
    return crc;
}

static void be32(unsigned char *p, unsigned long v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

static int write_chunk(FILE *f, const char *type, const unsigned char *data, size_t len) {
    unsigned char hdr[8];
    be32(hdr, (unsigned long)len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return -1;
    if (len && fwrite(data, 1, len, f) != len) return -1;
    unsigned char *all = malloc(len + 4);
    if (!all) return -1;
    memcpy(all, type, 4);
    if (len) memcpy(all + 4, data, len);
    unsigned char crc[4];
    be32(crc, crc32_of(all, len + 4));
    free(all);
    return fwrite(crc, 1, 4, f) == 4 ? 0 : -1;
}

/* Stored (uncompressed) deflate blocks: a valid zlib stream, no dependency. */
static int write_png(const char *path, int w, int h, const unsigned char *rgba) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    unsigned char ihdr[13];
    be32(ihdr, (unsigned long)w);
    be32(ihdr + 4, (unsigned long)h);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    if (write_chunk(f, "IHDR", ihdr, 13) != 0) { fclose(f); return -1; }

    /* Raw scanlines: filter byte 0 + RGBA per pixel. */
    size_t stride = (size_t)w * 4;
    size_t raw_len = (size_t)h * (stride + 1);
    unsigned char *raw = malloc(raw_len);
    if (!raw) { fclose(f); return -1; }
    for (int y = 0; y < h; y++) {
        raw[y * (stride + 1)] = 0;
        memcpy(raw + (size_t)y * (stride + 1) + 1, rgba + (size_t)y * stride, stride);
    }
    /* zlib header + stored blocks (max 65535 each) + adler32 */
    size_t nblocks = (raw_len + 65534) / 65535;
    size_t zlen = 2 + nblocks * 5 + raw_len + 4;
    unsigned char *z = malloc(zlen);
    if (!z) { free(raw); fclose(f); return -1; }
    size_t zo = 0;
    z[zo++] = 0x78; z[zo++] = 0x01;
    size_t off = 0;
    for (size_t b = 0; b < nblocks; b++) {
        size_t take = raw_len - off < 65535 ? raw_len - off : 65535;
        int last = (b == nblocks - 1);
        z[zo++] = (unsigned char)(last ? 1 : 0);
        z[zo++] = (unsigned char)(take & 0xff);
        z[zo++] = (unsigned char)((take >> 8) & 0xff);
        z[zo++] = (unsigned char)((~take) & 0xff);
        z[zo++] = (unsigned char)(((~take) >> 8) & 0xff);
        memcpy(z + zo, raw + off, take);
        zo += take;
        off += take;
    }
    free(raw);
    /* adler32 over the raw scanlines, recomputed from the RGBA rows. */
    {
        unsigned long s1 = 1, s2 = 0;
        for (int y = 0; y < h; y++) {
            s1 = (s1 + 0) % 65521; s2 = (s2 + s1) % 65521;
            const unsigned char *row = rgba + (size_t)y * stride;
            for (size_t x = 0; x < stride; x++) {
                s1 = (s1 + row[x]) % 65521;
                s2 = (s2 + s1) % 65521;
            }
        }
        be32(z + zo, (s2 << 16) | s1);
        zo += 4;
    }
    if (write_chunk(f, "IDAT", z, zo) != 0) { free(z); fclose(f); return -1; }
    free(z);
    if (write_chunk(f, "IEND", NULL, 0) != 0) { fclose(f); return -1; }
    fclose(f);
    return 0;
}

/* ---- the CPU rasterizer ------------------------------------------------- */

/* Blend one pixel with the given ink at an alpha (the same premultiplied
 * "one, one-minus-src-alpha" rule the GL pass uses). */
static void blend_px(unsigned char *rgba, int w, int h, int x, int y,
                     const float rgb[3], float a) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    if (a <= 0.f) return;
    unsigned char *p = rgba + ((size_t)y * w + x) * 4;
    for (int c = 0; c < 3; c++) {
        float src = rgb[c] * 255.f;
        float v = src * a + (float)p[c] * (1.f - a);
        if (v < 0.f) v = 0.f;
        if (v > 255.f) v = 255.f;
        p[c] = (unsigned char)(v + 0.5f);
    }
    p[3] = 255;
}

/* Draw one glyph cell of the shared HUD font at (x, y), scaled, in the given
 * ink at alpha. Coordinates are frame pixels with y down. Returns 1 when at
 * least one texel was lit. */
static int draw_glyph(unsigned char *rgba, int w, int h, int gx, int gy, int scale,
                      int ch, const float ink[3], float alpha) {
    if (ch < ' ' || ch > '~') return 0;
    int glyph = ch - ' ';
    int drawn = 0;
    int gw = bho_font_width(BHO_FONT_HUD), gh = bho_font_height(BHO_FONT_HUD);
    for (int row = 0; row < gh; row++) {
        for (int col = 0; col < gw; col++) {
            if (!bho_font_texel(BHO_FONT_HUD, glyph, col, row)) continue;
            for (int dy = 0; dy < scale; dy++)
                for (int dx = 0; dx < scale; dx++)
                    blend_px(rgba, w, h, gx + col * scale + dx, gy + row * scale + dy,
                             ink, alpha);
            drawn = 1;
        }
    }
    return drawn;
}

/* Rasterize a hh_layout into an RGBA buffer: the palette's
 * background, the ink per cell, the glow pass (the
 * same glyphs one pixel right and down at low alpha) and scanlines. */
static int rasterize(const hh_layout *l, int w, int h, unsigned char *rgba) {
    int gh = bho_font_height(BHO_FONT_HUD);
    memset(rgba, 0, (size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            unsigned char *p = rgba + ((size_t)y * w + x) * 4;
            p[0] = (unsigned char)(l->bg[0] * 255.f + 0.5f);
            p[1] = (unsigned char)(l->bg[1] * 255.f + 0.5f);
            p[2] = (unsigned char)(l->bg[2] * 255.f + 0.5f);
            p[3] = 255;
        }
    int cells = 0;
    for (int i = 0; i < l->n; i++) {
        const hh_block *b = &l->b[i];
        int scale = gh > 0 ? b->px / gh : 1;
        if (scale < 1) scale = 1;
        int adv = HH_ADVANCE * scale;
        for (int line = 0; line < b->line_count; line++) {
            const char *t = b->lines[line];
            float alpha = b->line_alpha[line];
            if (alpha <= 0.f) continue;
            int gy = (int)b->line_y[line];
            for (int k = 0; k < b->line_chars[line]; k++) {
                if (t[k] <= ' ' || t[k] > '~') continue;
                const float *ink = l->ink[hh_cell_ink(b, line, k)];
                int x = (int)b->x + k * adv;
                /* The glow first (below), then the body on top. */
                if (l->glow > 0.f)
                    draw_glyph(rgba, w, h, x + HH_GLOW_DX, gy + HH_GLOW_DY,
                               scale, (unsigned char)t[k], ink, l->glow * alpha);
                if (draw_glyph(rgba, w, h, x, gy, scale, (unsigned char)t[k],
                               ink, alpha)) cells++;
            }
        }
    }
    /* Faint scanlines: every second pixel row darkened at the strength. */
    if (l->scanline > 0.f) {
        for (int y = 0; y < h; y += HH_SCANLINE_STEP) {
            for (int x = 0; x < w; x++) {
                unsigned char *p = rgba + ((size_t)y * w + x) * 4;
                for (int c = 0; c < 3; c++) {
                    float v = (float)p[c] * (1.f - l->scanline);
                    p[c] = (unsigned char)(v + 0.5f);
                }
            }
        }
    }
    return cells;
}

static void fixture_hive(hh_fields *f) {
    memset(f, 0, sizeof *f);
    snprintf(f->host, sizeof f->host, "%s", "workshop-a");
    f->worker_active = 1;
    f->slots = 22;
    f->drain = 2;
    f->build_gate = 0;
    f->hosts_online = 7;
    f->queued = 13;
    f->completed = 41;
    f->claimed = 11;
    static const struct { const char *status, *host, *repo, *branch, *model; long s; } rows[] = {
        {"claimed", "workshop-a", "ncz-screensavers", "hv/bh-flightcam-disk-frame-20261218", "qwen38", 74},
        {"claimed", "workshop-a", "mnemos", "hv/catalog-schema-20261218-r2", "deepseek-flash", 1392},
        {"claimed", "lab", "ncz-screensavers", "hv/bh-explain-levels-20261221-r6", "qwen38", 73},
        {"claimed", "lab", "fleet-ops", "hv/worker-policy-fix-r3-20261221-r4", "qwen38", 345},
        {"claimed", "big-builder", "etlantis", "hv/data-apps-08-et-io-atomic-write-lift", "m3.1-flash", 1041},
        {"claimed", "annex", "riskyeats", "hv/apps-p1-tokens-rn-20261218-r8", "qwen38", 2095},
        {"claimed", "annex", "ncz-screensavers", "hv/bh-kit-tour-clock-enrichment", "qwen38", 3746},
        {"claimed", "attic", "ncz-screensavers", "hv/bh-review-triage-20261221-r4", "qwen38", 4531},
        {"claimed", "attic", "riskyeats", "hv/stale-branch-triage-20261122", "qwen38", 6437},
        {"running", "cellar", "graeae-hive", "hv/invariants-test-db-20261216", "nemotron-3-ultra", 1535},
        {"claimed", "cellar", "cix-installer", "main", "m3", 21},
        {"failed", "big-builder", "mnemos", "hv/catalog-sweep", "qwen38", 8},
        {"cancelled", "", "cix-installer", "hv/layer-dup-check", "qwen38", 104},
        {"failed", "big-builder", "cix-installer", "hv/layer-dup-check-20261218-r1", "qwen38", 228},
        {"done", "lab", "fleet-ops", "hv/scratch-reaper-report", "nvidia/nemotron-3-ultra-550b", 336},
        {"done", "workshop-a", "ncz-screensavers", "hv/bh-tour-text", "basement-reviewer", 340},
        {"done", "cellar", "ncz-screensavers", "hv/bh-tde-gpu-review", "basement-reviewer", 562},
        {"done", "lab", "riskyeats", "hv/share-card", "qwen38", 1144},
        {"done", "attic", "mnemos", "hv/pool-timeouts", "grok-4.7-build", 1931},
        {"failed", "annex", "ncz-screensavers", "hv/scene-rotation-20261217", "qwen38", 2479},
        {"done", "annex", "etlantis", "main", "deepseek-flash", 7533},
    };
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) {
        int running = i < 11;
        hh_job *j = !running ? &f->done[f->ndone++] : i < 2 ? &f->jobs[f->njobs++]
                                                            : &f->others[f->nothers++];
        snprintf(j->short_id, sizeof j->short_id, "%08x", 0x01a29e30 + (unsigned)i);
        snprintf(j->status, sizeof j->status, "%s",
                 rows[i].status[0] == 'c' && !running ? "canceled" : rows[i].status);
        snprintf(j->host, sizeof j->host, "%s", rows[i].host);
        snprintf(j->repo, sizeof j->repo, "%s", rows[i].repo);
        snprintf(j->branch, sizeof j->branch, "%s", rows[i].branch);
        snprintf(j->model, sizeof j->model, "%s", rows[i].model);
        j->elapsed_s = j->ended_ago_s = rows[i].s;
        j->local = !strcmp(rows[i].host, f->host);
    }
    {
        const char *wk[] = {"workers 20 online, 3 on a job","model slots 1 of 16  verify 0 of 4","models qwen38","gate idle","shared storage ok","power medium  perf score 8.64","heartbeat 4s ago  0.9.2"};
        const char *mc[] = {"NCZ-OS 26.10 Cygnus Desktop","kernel 7.4.0-t2-ncz x86_64","Intel(R) Core(TM) i7-10750H CPU @ 2.60GHz x12","load 1.09 0.98  cpu 0%","ram 8 of 39 GB  20%","gpu RTX 2060 0% 2/6144 MB 39C","temp cpu 39C nvme 38C  ok","fans 2400 2700 rpm","disk /  919 GB free  3% used","disk /srv/ncz-offload  561 GB free  40% used","up 0d 15h 30m"};
        f->nwork = 7;
        f->nmach = 11;
        for (int i = 0; i < f->nwork; i++) snprintf(f->work[i], sizeof f->work[i], "%s", wk[i]);
        for (int i = 0; i < f->nmach; i++) snprintf(f->mach[i], sizeof f->mach[i], "%s", mc[i]);
    }
    static const hh_seat seats[] = {
        {"freebuff", "annex", "01a29e41", "deepseek-flash", "", HH_SEAT_IN_USE, 1},
        {"codex", "lab", "", "gpt-6-luna, gpt-6.2-sol", "", HH_SEAT_IDLE, 0},
        {"agy", "lab", "", "", "", HH_SEAT_IDLE, 0},
        {"grok", "attic", "01a29e43", "grok-4.7-build", "", HH_SEAT_IN_USE, 2},
        {"muse-code", "cellar", "", "", "cooling", HH_SEAT_HELD, 0},
        {"hanzo", "", "", "", "", HH_SEAT_OFFLINE, 0},
    };
    f->nseats = 6;
    memcpy(f->seats, seats, sizeof seats);
    strcpy(f->clock, "2026-12-22 14:15:16");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s OUT.png [W H] [PALETTE] [SECONDS]\n", argv[0]);
        return 2;
    }
    int w = argc > 3 ? atoi(argv[2]) : 1920;
    int h = argc > 3 ? atoi(argv[3]) : 1080;
    if (w < 64 || h < 64) { fprintf(stderr, "bad size\n"); return 2; }
    const char *palname = argc > 4 ? argv[4] : "color";
    int known = 0;
    int pal = hh_palette_parse(palname, &known);
    if (!known) {
        fprintf(stderr, "unknown palette: %s (phosphor, amber, mono, color)\n", palname);
        return 2;
    }

    hh_fields f;
    hh_layout l;
    fixture_hive(&f);
    hh_palette_fill(&f, pal);
    f.t = argc > 5 ? atof(argv[5]) : 6;
    if (hh_layout_build(&l, &f, w, h)) {
        fprintf(stderr, "layout did not build at %dx%d\n", w, h);
        return 1;
    }
    unsigned char *rgba = malloc((size_t)w * h * 4);
    if (!rgba) return 1;
    int cells = rasterize(&l, w, h, rgba);

    /* Count all nonblack pixels in the capture. */
    long lit = 0;
    for (size_t i = 0; i < (size_t)w * h; i++)
        if (rgba[i * 4] || rgba[i * 4 + 1] || rgba[i * 4 + 2]) lit++;
    if (write_png(argv[1], w, h, rgba) != 0) { free(rgba); return 1; }
    free(rgba);
    printf("captured %s %dx%d palette=%s glyphs=%d lit_pixels=%ld\n",
           argv[1], w, h, hh_palette_name(pal), cells, lit);
    if (cells == 0 || lit == 0) {
        fprintf(stderr, "capture is blank\n");
        return 1;
    }
    return 0;
}
