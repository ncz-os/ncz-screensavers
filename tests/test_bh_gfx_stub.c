#include "bh_gfx.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* Stub backend: counters only, no GL/Metal. Implements every bh_gfx_* in
 * bh_gfx.h so linking fails if any stub is missing.
 * Choices vs design: section 3.1 names desc/caps types without defining
 * them, so minimal structs are defined in the header; the caps type is a
 * struct tag only because bh_gfx_caps is also the accessor function name.
 * Section 3.1's bh_gfx_draw_instanced reuses "instances" for both buffer
 * and count (invalid C); types/order kept, names differ. Section 1.1
 * shows cube/3D/array textures, instanced draws, quad strips,
 * blit-to-drawable and read-draw readback, all already in 3.1; no timer
 * queries exist in 1.1, so none are declared. */

struct bh_gfx {
    struct bh_gfx_caps caps;
    bh_gfx_target *draw_target;
};
struct bh_gfx_texture { bh_gfx *g; bh_gfx_tex_desc d; };
struct bh_gfx_target { bh_gfx *g; bh_gfx_target_desc d; bh_gfx_texture *tex; };
struct bh_gfx_program { bh_gfx *g; };
struct bh_gfx_buffer { bh_gfx *g; size_t size; };
struct bh_gfx_swapchain { bh_gfx *g; };

static struct {
    int n_create, n_destroy, n_tex_create, n_tex_destroy, n_tex_upload, n_mipmaps;
    int n_target_create, n_target_destroy, n_target_attach, n_program_create, n_program_destroy;
    int n_buffer_create, n_buffer_destroy, n_buffer_upload, n_begin, n_end, n_clear;
    int n_use, n_uniform, n_sampler, n_blend, n_scissor, n_color_mask;
    int n_draw_tri, n_draw_instanced, n_draw_quad, n_swap_create, n_swap_destroy;
    int n_blit, n_read_target, n_read_draw, n_ready, n_binary, n_load_binary;
    int n_clear_color;
} C;

bh_gfx *bh_gfx_create(const bh_gfx_desc *desc) {
    (void)desc;
    bh_gfx *g = calloc(1, sizeof *g);
    if (g) { g->caps.renderer = "stub"; g->caps.version = "0"; g->caps.max_target_size = 8192; C.n_create++; }
    return g;
}
void bh_gfx_destroy(bh_gfx *g) { if (g) { C.n_destroy++; free(g); } }
const struct bh_gfx_caps *bh_gfx_caps(const bh_gfx *g) { return g ? &g->caps : NULL; }

static bh_gfx_texture *mk_tex(bh_gfx *g, const bh_gfx_tex_desc *d) {
    if (!g) return NULL;
    bh_gfx_texture *t = calloc(1, sizeof *t);
    if (t) { t->g = g; if (d) t->d = *d; C.n_tex_create++; }
    return t;
}
bh_gfx_texture *bh_gfx_texture_2d(bh_gfx *g, const bh_gfx_tex_desc *d) { return mk_tex(g, d); }
bh_gfx_texture *bh_gfx_texture_2d_array(bh_gfx *g, const bh_gfx_tex_desc *d) { return mk_tex(g, d); }
bh_gfx_texture *bh_gfx_texture_3d(bh_gfx *g, const bh_gfx_tex_desc *d) { return mk_tex(g, d); }
bh_gfx_texture *bh_gfx_texture_cube(bh_gfx *g, const bh_gfx_tex_desc *d) { return mk_tex(g, d); }
void bh_gfx_texture_upload(bh_gfx *g, bh_gfx_texture *t, int layer, int mip, int x, int y, int z, int w, int h, int d, const void *pixels) {
    (void)layer; (void)mip; (void)x; (void)y; (void)z; (void)w; (void)h; (void)d; (void)pixels;
    if (g && t) C.n_tex_upload++;
}
void bh_gfx_texture_mipmaps(bh_gfx *g, bh_gfx_texture *t) { if (g && t) C.n_mipmaps++; }
void bh_gfx_texture_destroy(bh_gfx *g, bh_gfx_texture *t) { if (g && t) { C.n_tex_destroy++; free(t); } }

void bh_gfx_target_create(bh_gfx *g, const bh_gfx_target_desc *d, bh_gfx_target **out) {
    if (!g || !out) return;
    bh_gfx_target *t = calloc(1, sizeof *t);
    if (t) { t->g = g; if (d) t->d = *d; C.n_target_create++; }
    *out = t;
}
void bh_gfx_target_attach(bh_gfx *g, bh_gfx_target *t, int attachment, bh_gfx_texture *tex, int level) {
    (void)attachment; (void)level;
    if (g && t) { t->tex = tex; C.n_target_attach++; }
}
void bh_gfx_target_destroy(bh_gfx *g, bh_gfx_target *t) { if (g && t) { C.n_target_destroy++; free(t); } }
bh_gfx_texture *bh_gfx_target_texture(bh_gfx *g, bh_gfx_target *t, int attachment) {
    (void)g; (void)attachment; return t ? t->tex : NULL;
}

bh_gfx_program *bh_gfx_program_create(bh_gfx *g, const bh_gfx_prog_desc *d) {
    (void)d; if (!g) return NULL;
    bh_gfx_program *p = calloc(1, sizeof *p);
    if (p) { p->g = g; C.n_program_create++; }
    return p;
}
void bh_gfx_program_destroy(bh_gfx *g, bh_gfx_program *p) { if (g && p) { C.n_program_destroy++; free(p); } }
int bh_gfx_program_ready(bh_gfx *g, bh_gfx_program *p) { if (g && p) C.n_ready++; return 1; }
void bh_gfx_program_binary(bh_gfx *g, bh_gfx_program *p, void **blob, size_t *len) {
    if (g && p) C.n_binary++;
    if (blob) *blob = NULL;
    if (len) *len = 0;
}
int bh_gfx_program_load_binary(bh_gfx *g, const void *blob, size_t len, bh_gfx_program **out) {
    (void)blob; (void)len; if (!g || !out) return 1;
    C.n_load_binary++; *out = bh_gfx_program_create(g, NULL); return *out ? 0 : 1;
}

void bh_gfx_buffer_create(bh_gfx *g, const bh_gfx_buf_desc *d, bh_gfx_buffer **out) {
    if (!g || !out) return;
    bh_gfx_buffer *b = calloc(1, sizeof *b);
    if (b) { b->g = g; if (d) b->size = d->size; C.n_buffer_create++; }
    *out = b;
}
void bh_gfx_buffer_upload(bh_gfx *g, bh_gfx_buffer *b, const void *data, size_t len) {
    (void)data; (void)len; if (g && b) C.n_buffer_upload++;
}
void bh_gfx_buffer_destroy(bh_gfx *g, bh_gfx_buffer *b) { if (g && b) { C.n_buffer_destroy++; free(b); } }

int bh_gfx_begin_frame(bh_gfx *g, bh_gfx_target *target, int w, int h) {
    (void)w; (void)h; if (!g) return 1;
    g->draw_target = target; C.n_begin++; return 0;
}
void bh_gfx_set_clear_color(bh_gfx *g, float r, float g_, float b, float a) {
    (void)r; (void)g_; (void)b; (void)a; if (g) C.n_clear_color++;
}
void bh_gfx_clear(bh_gfx *g, unsigned mask) { (void)mask; if (g) C.n_clear++; }
void bh_gfx_use(bh_gfx *g, bh_gfx_program *p) { (void)p; if (g) C.n_use++; }
void bh_gfx_set_uniform(bh_gfx *g, bh_gfx_program *p, const char *name, const void *value, int kind, int count) {
    (void)p; (void)name; (void)value; (void)kind; (void)count; if (g) C.n_uniform++;
}
void bh_gfx_set_sampler(bh_gfx *g, bh_gfx_program *p, const char *name, int unit, bh_gfx_texture *t) {
    (void)p; (void)name; (void)unit; (void)t; if (g) C.n_sampler++;
}
void bh_gfx_set_blend(bh_gfx *g, int mode) { (void)mode; if (g) C.n_blend++; }
void bh_gfx_set_scissor(bh_gfx *g, int x, int y, int w, int h, int enabled) {
    (void)x; (void)y; (void)w; (void)h; (void)enabled; if (g) C.n_scissor++;
}
void bh_gfx_set_color_mask(bh_gfx *g, int r, int g_, int b, int a) {
    (void)r; (void)g_; (void)b; (void)a; if (g) C.n_color_mask++;
}
void bh_gfx_draw_tri(bh_gfx *g) { if (g) C.n_draw_tri++; }
void bh_gfx_draw_instanced(bh_gfx *g, bh_gfx_buffer *inst_buf, int stride, int count, int mode) {
    (void)inst_buf; (void)stride; (void)count; (void)mode; if (g) C.n_draw_instanced++;
}
void bh_gfx_draw_quad(bh_gfx *g, bh_gfx_buffer *verts) { (void)verts; if (g) C.n_draw_quad++; }
void bh_gfx_swapchain_create(bh_gfx *g, const bh_gfx_swapchain_desc *d, bh_gfx_swapchain **out) {
    (void)d; if (!g || !out) return;
    bh_gfx_swapchain *s = calloc(1, sizeof *s);
    if (s) { s->g = g; C.n_swap_create++; }
    *out = s;
}
void bh_gfx_swapchain_destroy(bh_gfx *g, bh_gfx_swapchain *s) { if (g && s) { C.n_swap_destroy++; free(s); } }
void bh_gfx_blit(bh_gfx *g, bh_gfx_target *src, bh_gfx_swapchain *dst, int filter) {
    (void)src; (void)dst; (void)filter; if (g) C.n_blit++;
}
void bh_gfx_end_frame(bh_gfx *g, bh_gfx_swapchain *swap) {
    (void)swap; if (g) { C.n_end++; g->draw_target = NULL; }
}

int bh_gfx_read_target(bh_gfx *g, bh_gfx_target *t, int x, int y, int w, int h, int type, void *dst) {
    (void)x; (void)y; (void)type;
    if (!g || !t || !dst || w <= 0 || h <= 0) return 1;
    C.n_read_target++; memset(dst, 0xAB, (size_t)w * (size_t)h * 4); return 0;
}
const char *bh_gfx_renderer_string(bh_gfx *g) { return g ? g->caps.renderer : NULL; }
const char *bh_gfx_version_string(bh_gfx *g) { return g ? g->caps.version : NULL; }
bh_gfx_target *bh_gfx_target_draw(bh_gfx *g) { return g ? g->draw_target : NULL; }
int bh_gfx_read_draw(bh_gfx *g, int x, int y, int w, int h, int type, void *dst) {
    if (!g || !g->draw_target) return 1;
    C.n_read_draw++; return bh_gfx_read_target(g, g->draw_target, x, y, w, h, type, dst);
}
int bh_gfx_max_target_size(bh_gfx *g) { return g ? g->caps.max_target_size : 0; }

int main(void) {
    bh_gfx_desc desc = {0};
    bh_gfx *g = bh_gfx_create(&desc);
    assert(g);
    assert(bh_gfx_caps(g) && bh_gfx_caps(g)->max_target_size == 8192);
    assert(bh_gfx_max_target_size(g) == 8192);
    assert(strcmp(bh_gfx_renderer_string(g), "stub") == 0);
    assert(strcmp(bh_gfx_version_string(g), "0") == 0);
    assert(bh_gfx_target_draw(g) == NULL);

    bh_gfx_tex_desc td = {0}; td.width = 4; td.height = 4;
    bh_gfx_texture *tex = bh_gfx_texture_2d(g, &td);
    assert(tex);
    unsigned char px[64] = {0};
    bh_gfx_texture_upload(g, tex, 0, 0, 0, 0, 0, 4, 4, 1, px);
    bh_gfx_texture_mipmaps(g, tex);

    bh_gfx_prog_desc pd = {0};
    bh_gfx_program *prog = bh_gfx_program_create(g, &pd);
    assert(prog);
    assert(bh_gfx_program_ready(g, prog) == 1);
    void *blob = NULL; size_t blen = 0;
    bh_gfx_program_binary(g, prog, &blob, &blen);
    assert(blob == NULL && blen == 0);

    bh_gfx_target_desc tgd = {0}; tgd.width = 4; tgd.height = 4;
    bh_gfx_target *target = NULL;
    bh_gfx_target_create(g, &tgd, &target);
    assert(target);
    bh_gfx_target_attach(g, target, 0, tex, 0);
    assert(bh_gfx_target_texture(g, target, 0) == tex);

    assert(bh_gfx_begin_frame(g, target, 4, 4) == 0);
    assert(bh_gfx_target_draw(g) == target);
    bh_gfx_set_clear_color(g, 0, 0, 0, 1);
    bh_gfx_clear(g, BH_GFX_CLEAR_COLOR);
    bh_gfx_use(g, prog);
    float v = 1.0f;
    bh_gfx_set_uniform(g, prog, "u_x", &v, 0, 1);
    bh_gfx_set_sampler(g, prog, "u_t", 0, tex);
    bh_gfx_set_blend(g, BH_GFX_BLEND_OFF);
    bh_gfx_set_scissor(g, 0, 0, 4, 4, 0);
    bh_gfx_set_color_mask(g, 1, 1, 1, 1);
    bh_gfx_draw_tri(g);

    unsigned char out[64] = {0};
    assert(bh_gfx_read_target(g, target, 0, 0, 4, 4, BH_GFX_TYPE_U8, out) == 0);
    assert(out[0] == 0xAB);
    assert(bh_gfx_read_draw(g, 0, 0, 4, 4, BH_GFX_TYPE_U8, out) == 0);
    assert(bh_gfx_read_target(g, NULL, 0, 0, 4, 4, BH_GFX_TYPE_U8, out) != 0);
    bh_gfx_end_frame(g, NULL);
    assert(bh_gfx_target_draw(g) == NULL);

    bh_gfx_texture *arr = bh_gfx_texture_2d_array(g, &td);
    bh_gfx_texture *tex3d = bh_gfx_texture_3d(g, &td);
    bh_gfx_texture *cube = bh_gfx_texture_cube(g, &td);
    bh_gfx_buffer *buf = NULL;
    bh_gfx_buf_desc bd = {0}; bd.size = 16;
    bh_gfx_buffer_create(g, &bd, &buf);
    assert(buf);
    bh_gfx_buffer_upload(g, buf, px, sizeof px);
    bh_gfx_draw_instanced(g, buf, 16, 1, 0);
    bh_gfx_draw_quad(g, buf);
    bh_gfx_swapchain *swap = NULL;
    bh_gfx_swapchain_desc sd = {0};
    bh_gfx_swapchain_create(g, &sd, &swap);
    assert(swap);
    bh_gfx_blit(g, target, swap, 0);
    bh_gfx_program *loaded = NULL;
    assert(bh_gfx_program_load_binary(g, px, 1, &loaded) == 0 && loaded);

    assert(C.n_create == 1 && C.n_tex_create == 4 && C.n_tex_upload == 1 && C.n_mipmaps == 1);
    assert(C.n_target_create == 1 && C.n_target_attach == 1 && C.n_program_create == 2);
    assert(C.n_buffer_create == 1 && C.n_buffer_upload == 1 && C.n_begin == 1 && C.n_end == 1);
    assert(C.n_clear == 1 && C.n_clear_color == 1 && C.n_use == 1 && C.n_uniform == 1 && C.n_sampler == 1);
    assert(C.n_blend == 1 && C.n_scissor == 1 && C.n_color_mask == 1);
    assert(C.n_draw_tri == 1 && C.n_draw_instanced == 1 && C.n_draw_quad == 1);
    assert(C.n_swap_create == 1 && C.n_blit == 1 && C.n_read_target == 2 && C.n_read_draw == 1);
    assert(C.n_ready == 1 && C.n_binary == 1 && C.n_load_binary == 1);

    bh_gfx_swapchain_destroy(g, swap);
    bh_gfx_buffer_destroy(g, buf);
    bh_gfx_program_destroy(g, loaded);
    bh_gfx_program_destroy(g, prog);
    bh_gfx_target_destroy(g, target);
    bh_gfx_texture_destroy(g, tex);
    bh_gfx_texture_destroy(g, arr);
    bh_gfx_texture_destroy(g, tex3d);
    bh_gfx_texture_destroy(g, cube);
    assert(C.n_swap_destroy == 1 && C.n_buffer_destroy == 1 && C.n_program_destroy == 2);
    assert(C.n_target_destroy == 1 && C.n_tex_destroy == 4);
    bh_gfx_destroy(g);
    assert(C.n_destroy == 1);
    return 0;
}
