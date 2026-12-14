/* SPDX-License-Identifier: Apache-2.0 */
/* bh_datapanel_cli: render the Black Hole data screen headless to a PNG (or the
 * composed text with --text). Used by the tests, the docs samples and anyone
 * checking the panel without a GPU.
 *
 *   bh_datapanel_cli --object=m87-star --size=1920x1080 --t=12 --out=panel.png
 *   bh_datapanel_cli --state=FILE ...      read a scene process state file instead
 *   bh_datapanel_cli --standby ...         the panel before any state exists
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_datapanel.h"
#include "blackhole_factengine.h"
#include "blackhole_objects.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t crc_table[256];
static void crc_init(void)
{
    for (uint32_t n = 0; n < 256; n++) {
        uint32_t c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}
static uint32_t crc_upd(uint32_t crc, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) crc = crc_table[(crc ^ b[i]) & 255] ^ (crc >> 8);
    return crc;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *data, size_t n)
{
    uint8_t h[8];
    put32(h, (uint32_t)n);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    uint32_t crc = crc_upd(0xffffffffu, (const uint8_t *)type, 4);
    if (n) { fwrite(data, 1, n, f); crc = crc_upd(crc, data, n); }
    uint8_t t[4];
    put32(t, ~crc);
    fwrite(t, 1, 4, f);
}

/* PNG with stored (uncompressed) deflate blocks: no zlib dependency. */
static int write_png(const char *path, const uint8_t *rgba, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    crc_init();
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    uint8_t ih[13];
    put32(ih, (uint32_t)w); put32(ih + 4, (uint32_t)h);
    ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;   /* 8-bit RGB */
    chunk(f, "IHDR", ih, 13);
    size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h;
    uint8_t *buf = malloc(raw);
    if (!buf) { fclose(f); return -1; }
    for (int y = 0; y < h; y++) {
        buf[(size_t)y * row] = 0;
        for (int x = 0; x < w; x++) memcpy(buf + (size_t)y * row + 1 + (size_t)x * 3, rgba + ((size_t)y * w + x) * 4, 3);
    }
    size_t nblk = (raw + 65534) / 65535;
    size_t zlen = 2 + raw + nblk * 5 + 4;
    uint8_t *z = malloc(zlen);
    if (!z) { free(buf); fclose(f); return -1; }
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t pos = 0; pos < raw;) {
        size_t n = raw - pos > 65535 ? 65535 : raw - pos;
        z[o++] = (pos + n == raw);
        z[o++] = n & 255; z[o++] = n >> 8; z[o++] = ~n & 255; z[o++] = (~n >> 8) & 255;
        memcpy(z + o, buf + pos, n);
        for (size_t i = 0; i < n; i++) { a = (a + buf[pos + i]) % 65521; b = (b + a) % 65521; }
        o += n; pos += n;
    }
    put32(z + o, (b << 16) | a); o += 4;
    chunk(f, "IDAT", z, o);
    chunk(f, "IEND", NULL, 0);
    free(z); free(buf);
    return fclose(f);
}

/* A representative live state for a catalog object, the way the engine would
 * publish it. */
static void sample_state(bhd_state *st, const bh_object *o, double t)
{
    bhd_state_init(st);
    st->valid = 1;
    snprintf(st->preset, sizeof st->preset, "%s", o->preset);
    snprintf(st->scene, sizeof st->scene, "%s", o->scene ? o->scene : "single");
    st->seed = 0x5eed1234ul;
    st->mass_msun = o->mass_msun;
    st->has_spin = 1;
    st->spin = o->spin_max > 0 ? (float)(0.5 * (o->spin_min + o->spin_max)) : 0.6f;
    snprintf(st->spin_basis, sizeof st->spin_basis, "%s", o->spin_max > 0 ? "est" : "drawn");
    st->has_view = 1;
    st->view_deg = o->view_elevation_deg >= 0 ? (float)o->view_elevation_deg : 28.f;
    snprintf(st->accretion, sizeof st->accretion, "%s", o->accretion ? o->accretion : "disk");
    st->jet = o->jet;
    snprintf(st->shot, sizeof st->shot, "reveal approach 18s");
    snprintf(st->palette, sizeof st->palette, "kipthorne");
    st->sim_s = 0.0042 + t * 0.0009;
    st->time_rate = 0.0009;
    st->has_fps = 1; st->fps = 58.f;
    st->render_w = 2560; st->render_h = 1440; st->render_scale = 0.67f;
    snprintf(st->gpu_class, sizeof st->gpu_class, "strong");
    snprintf(st->renderer, sizeof st->renderer, "Sample GPU");
    st->scene_time_s = t;
    st->wall_ms = 0;
}

int main(int argc, char **argv)
{
    const char *obj = "sagittarius-a-star", *out = NULL, *statef = NULL, *shot = NULL;
    int w = 1920, h = 1080, standby = 0, text = 0;
    double t = 0, age = 0;
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "--object=", 9)) obj = argv[i] + 9;
        else if (!strncmp(argv[i], "--size=", 7)) { if (sscanf(argv[i] + 7, "%dx%d", &w, &h) != 2) return 2; }
        else if (!strncmp(argv[i], "--t=", 4)) t = atof(argv[i] + 4);
        else if (!strncmp(argv[i], "--age=", 6)) age = atof(argv[i] + 6);
        else if (!strncmp(argv[i], "--out=", 6)) out = argv[i] + 6;
        else if (!strncmp(argv[i], "--state=", 8)) statef = argv[i] + 8;
        else if (!strncmp(argv[i], "--shot=", 7)) shot = argv[i] + 7;
        else if (!strcmp(argv[i], "--standby")) standby = 1;
        else if (!strcmp(argv[i], "--text")) text = 1;
        else { fprintf(stderr, "unknown argument %s\n", argv[i]); return 2; }
    }
    bhd_state st;
    bhd_state_init(&st);
    if (statef) {
        if (bhd_state_read(statef, &st)) { fprintf(stderr, "cannot read state %s\n", statef); return 1; }
    } else if (!standby) {
        const bh_object *o = bh_object_find(obj);
        if (!o) { fprintf(stderr, "unknown object %s\n", obj); return 1; }
        sample_state(&st, o, t);
        if (shot) snprintf(st.shot, sizeof st.shot, "%s", shot);
    }
    bhd_view v;
    bhd_compose_ex(&st, age, 3725.0 + t, t, bhf_aspect_of(w, h), &v);
    if (text) {
        printf("%s | %s | %s | %s | %s\n", v.title, v.type, v.host, v.badge, v.link);
        for (int i = 0; i < v.nrows; i++) printf("%-14s %s\n", v.rows[i].label, v.rows[i].value);
        for (int i = 0; i < v.nblocks; i++) printf("[%s] %s\n", v.blocks[i].head, v.blocks[i].text);
        printf("marquee: %.80s\n", v.marquee ? v.marquee : "");
    }
    if (out) {
        uint8_t *px = malloc((size_t)w * h * 4);
        if (!px || bhd_render(&v, w, h, t, px)) { fprintf(stderr, "render failed\n"); return 1; }
        int rc = write_png(out, px, w, h);
        free(px);
        if (rc) { fprintf(stderr, "cannot write %s\n", out); return 1; }
    }
    return 0;
}
