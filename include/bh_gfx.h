#ifndef BH_GFX_H
#define BH_GFX_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque handles (section 3.1). */
typedef struct bh_gfx bh_gfx;
typedef struct bh_gfx_target bh_gfx_target;
typedef struct bh_gfx_texture bh_gfx_texture;
typedef struct bh_gfx_program bh_gfx_program;
typedef struct bh_gfx_buffer bh_gfx_buffer;
typedef struct bh_gfx_swapchain bh_gfx_swapchain;

/* Descriptors/caps referenced by section 3.1 signatures but not spelled
 * out there; minimal fields covering section 1.1 inventory.
 * Note: the caps type is a struct tag only (no typedef) because section
 * 3.1 also names the accessor function bh_gfx_caps; a typedef of the
 * same name would collide with the function in C. */
typedef struct bh_gfx_desc {
    void *window;
    void *layer;
    int width;
    int height;
} bh_gfx_desc;

struct bh_gfx_caps {
    const char *renderer;
    const char *version;
    int max_target_size;
    int max_texture_size;
};

typedef struct bh_gfx_tex_desc {
    int format;
    int width;
    int height;
    int depth;
    int layers;
    int mips;
    int type;
} bh_gfx_tex_desc;

typedef struct bh_gfx_target_desc {
    int format;
    int width;
    int height;
    int type;
} bh_gfx_target_desc;

typedef struct bh_gfx_prog_desc {
    const char *vertex_source;
    const char *fragment_source;
    const void *binary;
    size_t binary_len;
} bh_gfx_prog_desc;

typedef struct bh_gfx_buf_desc {
    size_t size;
    int usage;
} bh_gfx_buf_desc;

typedef struct bh_gfx_swapchain_desc {
    int width;
    int height;
    int format;
} bh_gfx_swapchain_desc;

/* Readback pixel types (section 3.1 readback note). */
enum { BH_GFX_TYPE_U8 = 0, BH_GFX_TYPE_F32 = 1 };
/* Blend modes for bh_gfx_set_blend. */
enum { BH_GFX_BLEND_OFF = 0, BH_GFX_BLEND_ALPHA = 1, BH_GFX_BLEND_ADDITIVE = 2 };
/* Clear mask bits for bh_gfx_clear. */
enum { BH_GFX_CLEAR_COLOR = 1, BH_GFX_CLEAR_DEPTH = 2, BH_GFX_CLEAR_STENCIL = 4 };

/* Lifecycle */
bh_gfx *bh_gfx_create(const bh_gfx_desc *desc);
void    bh_gfx_destroy(bh_gfx *g);
const struct bh_gfx_caps *bh_gfx_caps(const bh_gfx *g);

/* Resources */
bh_gfx_texture *bh_gfx_texture_2d(bh_gfx *g, const bh_gfx_tex_desc *d);
bh_gfx_texture *bh_gfx_texture_2d_array(bh_gfx *g, const bh_gfx_tex_desc *d);
bh_gfx_texture *bh_gfx_texture_3d(bh_gfx *g, const bh_gfx_tex_desc *d);
bh_gfx_texture *bh_gfx_texture_cube(bh_gfx *g, const bh_gfx_tex_desc *d);
void bh_gfx_texture_upload(bh_gfx *g, bh_gfx_texture *t, int layer, int mip, int x, int y, int z, int w, int h, int d, const void *pixels);
void bh_gfx_texture_mipmaps(bh_gfx *g, bh_gfx_texture *t);
void bh_gfx_texture_destroy(bh_gfx *g, bh_gfx_texture *t);
void bh_gfx_target_create(bh_gfx *g, const bh_gfx_target_desc *d, bh_gfx_target **out);
void bh_gfx_target_attach(bh_gfx *g, bh_gfx_target *t, int attachment, bh_gfx_texture *tex, int level);
void bh_gfx_target_destroy(bh_gfx *g, bh_gfx_target *t);
bh_gfx_texture *bh_gfx_target_texture(bh_gfx *g, bh_gfx_target *t, int attachment);
bh_gfx_program *bh_gfx_program_create(bh_gfx *g, const bh_gfx_prog_desc *d);
void bh_gfx_program_destroy(bh_gfx *g, bh_gfx_program *p);
int  bh_gfx_program_ready(bh_gfx *g, bh_gfx_program *p);
void bh_gfx_program_binary(bh_gfx *g, bh_gfx_program *p, void **blob, size_t *len);
int  bh_gfx_program_load_binary(bh_gfx *g, const void *blob, size_t len, bh_gfx_program **out);
void bh_gfx_buffer_create(bh_gfx *g, const bh_gfx_buf_desc *d, bh_gfx_buffer **out);
void bh_gfx_buffer_upload(bh_gfx *g, bh_gfx_buffer *b, const void *data, size_t len);
void bh_gfx_buffer_destroy(bh_gfx *g, bh_gfx_buffer *b);

/* Per-frame state */
int  bh_gfx_begin_frame(bh_gfx *g, bh_gfx_target *target, int w, int h);
void bh_gfx_set_clear_color(bh_gfx *g, float r, float g_, float b, float a);
void bh_gfx_clear(bh_gfx *g, unsigned mask);
void bh_gfx_use(bh_gfx *g, bh_gfx_program *p);
void bh_gfx_set_uniform(bh_gfx *g, bh_gfx_program *p, const char *name, const void *value, int kind, int count);
void bh_gfx_set_sampler(bh_gfx *g, bh_gfx_program *p, const char *name, int unit, bh_gfx_texture *t);
void bh_gfx_set_blend(bh_gfx *g, int mode);
void bh_gfx_set_scissor(bh_gfx *g, int x, int y, int w, int h, int enabled);
void bh_gfx_set_color_mask(bh_gfx *g, int r, int g_, int b, int a);
void bh_gfx_draw_tri(bh_gfx *g);
void bh_gfx_draw_instanced(bh_gfx *g, bh_gfx_buffer *inst_buf, int stride, int count, int mode);
void bh_gfx_draw_quad(bh_gfx *g, bh_gfx_buffer *verts);
void bh_gfx_swapchain_create(bh_gfx *g, const bh_gfx_swapchain_desc *d, bh_gfx_swapchain **out);
void bh_gfx_swapchain_destroy(bh_gfx *g, bh_gfx_swapchain *s);
void bh_gfx_blit(bh_gfx *g, bh_gfx_target *src, bh_gfx_swapchain *dst, int filter);
void bh_gfx_end_frame(bh_gfx *g, bh_gfx_swapchain *swap);

/* Readback: tightly packed, bottom-up; NULL target is an error, not a crash. */
int  bh_gfx_read_target(bh_gfx *g, bh_gfx_target *t, int x, int y, int w, int h, int type, void *dst);

/* Queries (no timer/fence/sync per section 1.1). */
const char *bh_gfx_renderer_string(bh_gfx *g);
const char *bh_gfx_version_string(bh_gfx *g);
bh_gfx_target *bh_gfx_target_draw(bh_gfx *g);
int  bh_gfx_read_draw(bh_gfx *g, int x, int y, int w, int h, int type, void *dst);
int  bh_gfx_max_target_size(bh_gfx *g);

#ifdef __cplusplus
}
#endif

#endif
