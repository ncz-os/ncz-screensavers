/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_overlay.c - the Black Hole telemetry overlay.
 *
 * Four small monospace readouts in the four corners of the frame, replacing
 * the deprecated separate GTK4 intro card process.
 * The engine draws it itself, in its own GL context, as the FINAL pass after
 * bloom and tone mapping, so the text is crisp and the picture is untouched:
 * nothing is drawn at all unless the caller has resolved the `telemetry`
 * toggle on (see src/gles3_blackhole.c).
 *
 * This file has two halves:
 *
 *   1. Layout and composition: pure C over floats and strings, no GL. Given
 *      the resolved fields (bho_fields) it places the corners, picks the glyph
 *      size, omits what the engine did not resolve and truncates long lines.
 *      tests/test_blackhole_overlay.c drives exactly this.
 *
 *   2. bho_draw(): a tiny GLES3 pass that uploads the compiled-in bitmap font
 *      (bho_glyphs.c) as a 1-bit-per-texel texture, builds a quad list in
 *      frame pixels, and blends the text with a single draw. The blend state
 *      it needs is saved and restored, so the rest of the frame is unaffected.
 *
 * Rules (see blackhole_overlay.h):
 *   - only values the engine resolved are shown; an unavailable field is
 *     omitted, never printed as "-";
 *   - margins are BHO_MARGIN_FRAC of the short side, the glyph size is scaled
 *     by the short side and floored at one native cell;
 *   - numeric fields are composed from a quantised clock (BHO_REFRESH_HZ), so
 *     they do not shimmer.
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "blackhole_overlay.h"

#ifdef NCZ_GLES3_BUILD
#include <GLES3/gl32.h>
#endif

/* ---- strings ---------------------------------------------------------- */

/* Append to a bounded buffer (silently drops what does not fit). */
static void app(char *o, size_t n, const char *s) {
    size_t l = strlen(o);
    if (l + 1 >= n || !*s) return;
    snprintf(o + l, n - l, "%s", s);
}

int bho_refresh_slot(double t) {
    if (!(t > 0.0)) return 0; /* also catches NaN */
    return (int)floor(t * (double)BHO_REFRESH_HZ);
}

void bho_format_mmss(char *out, size_t n, double seconds) {
    if (!out || n == 0) return;
    if (!(seconds > 0.0)) seconds = 0.0; /* negative and NaN clamp to 0:00 */
    int s = (int)(seconds + 0.5);
    snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

/* Words a renderer string may drop: vendor decoration and the marketing noise
 * that takes the whole line at small sizes. */
static int bho_word_skip(const char *w) {
    static const char *skip[] = {
        "(R)", "(TM)", "(C)", "Corporation", "Inc.", "Inc", "LLC", "Ltd",
        "Technologies", "Graphics", "Integrated", "Series", "OpenGL", "Engine",
        "Mesa",
    };
    for (size_t i = 0; i < sizeof skip / sizeof skip[0]; i++)
        if (!strcmp(w, skip[i])) return 1;
    return 0;
}

void bho_short_renderer(char *out, size_t n, const char *renderer, int max_chars) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!renderer || !*renderer || max_chars < 3) return;
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s", renderer);
    char words[24][40];
    int nw = 0;
    for (char *t = strtok(tmp, " "); t && nw < 24; t = strtok(NULL, " "))
        if (!bho_word_skip(t)) snprintf(words[nw++], sizeof words[0], "%s", t);
    if (!nw) {
        /* Everything was decoration: fall back to the raw string. */
        snprintf(out, n, "%.*s", max_chars, renderer);
        return;
    }
    /* Keep as many leading words as fit, dropping the tail. */
    char cur[256] = "";
    for (int i = 0; i < nw; i++) {
        char next[256];
        snprintf(next, sizeof next, "%s%s%s", cur, cur[0] ? " " : "", words[i]);
        if ((int)strlen(next) > max_chars) break;
        snprintf(cur, sizeof cur, "%s", next);
    }
    if (!cur[0]) {
        /* Even the first word is too long: cut it. */
        snprintf(cur, sizeof cur, "%s", words[0]);
    }
    snprintf(out, n, "%.*s", max_chars, cur);
}

/* ---- composition ------------------------------------------------------ */

/* Every line the composer emitted is already cut to the block's width. */

/* Append one composed line to a block. The single place a line is written:
 * the bound is enforced here, so no block can overrun `lines` no matter how
 * many fields a corner gains. Returns 1 when the line was kept, 0 when the
 * corner is already full (the caller's remaining lines are then dropped).
 *
 * Guarding only the LAST write of a block -- which is what this used to do --
 * is safe only while the field count happens to be BHO_MAX_LINES: adding one
 * more field to a corner would walk b->line_count past the array and write
 * through it. The check belongs on every line, not on the last one. */
static int bho_line(bho_block *b, const char *text) {
    if (!text || !text[0] || b->line_count >= BHO_MAX_LINES) return 0;
    /* Telemetry is a single human-readable label, never source text. This is
     * defense in depth; scene lookup bounds are checked at the producer. */
    if (strpbrk(text, "#{};\n\r") || strstr(text, "uniform ") || strstr(text, "void main")) return 0;
    snprintf(b->lines[b->line_count++], BHO_MAX_CHARS + 1, "%s", text);
    return 1;
}

/* TOP-LEFT: encounter. class, seed (hex), flyby, palette. */
static void bho_block_tl(bho_block *b, const bho_fields *f) {
    char line[64];
    if (f->obj_class[0]) {
        snprintf(line, sizeof line, "%s", f->obj_class);
        bho_line(b, line);
    }
    if (f->seed_set) {
        /* Lower-case hex with the 0x prefix, leading zeros dropped: "0x2a". */
        snprintf(line, sizeof line, "seed 0x%lx", (unsigned long)f->seed);
        bho_line(b, line);
    }
    if(f->encounter[0]) { bho_line(b,f->encounter); bho_line(b,f->phase); }
    else if (f->flyby[0]) {
        snprintf(line, sizeof line, "fly %s", f->flyby);
        bho_line(b, line);
    }
    if (f->palette[0]) {
        snprintf(line, sizeof line, "pal %s", f->palette);
        bho_line(b, line);
    }
}

/* TOP-RIGHT: geometry. periapsis (R_s), inclination (deg), spin (a/M). */
static void bho_block_tr(bho_block *b, const bho_fields *f) {
    char line[64];
    if(f->mass>0.) {
        snprintf(line,sizeof line,"M %.3g Msun",f->mass);bho_line(b,line);
        snprintf(line,sizeof line,"rs %.3g km",f->rs_km);bho_line(b,line);
        if(f->shadow_deg>0){snprintf(line,sizeof line,"shadow %.1f deg",f->shadow_deg);bho_line(b,line);}
        snprintf(line,sizeof line,"lens %.2f art",(double)f->lens_boost);bho_line(b,line);
        return;
    }
    if (f->has_observer) {
        snprintf(line,sizeof line,"z %.4f",(double)f->redshift);bho_line(b,line);
        snprintf(line,sizeof line,"dTau/dt %.4f",(double)f->lapse);bho_line(b,line);
        snprintf(line,sizeof line,"hor geo %.1f px",(double)f->horizon_px);bho_line(b,line);
        snprintf(line,sizeof line,"shadow %.1f px",(double)f->shadow_px);bho_line(b,line);
        return;
    }
    if (f->has_periapsis) {
        snprintf(line, sizeof line, "r_p %.2f R_s", (double)f->periapsis_rs);
        bho_line(b, line);
    }
    if (f->has_inclination) {
        snprintf(line, sizeof line, "inc %.1f deg", (double)f->inclination_deg);
        bho_line(b, line);
    }
    if (f->has_spin) {
        snprintf(line, sizeof line, "a/M %.3f", (double)f->spin);
        bho_line(b, line);
    }
}

/* BOTTOM-LEFT: render. renderer (shortened), size, fps, pace. */
static void bho_block_bl(bho_block *b, const bho_fields *f, int max_chars) {
    char line[64], shortn[128];
    if (f->renderer[0]) {
        bho_short_renderer(shortn, sizeof shortn, f->renderer, max_chars);
        bho_line(b, shortn);
    }
    if (f->render_w > 0 && f->render_h > 0) {
        snprintf(line, sizeof line, "%dx%d", f->render_w, f->render_h);
        bho_line(b, line);
    }
    if (f->has_fps) {
        snprintf(line, sizeof line, "%.0f fps", (double)f->fps);
        bho_line(b, line);
    }
    if (f->gpu_class[0]) {
        snprintf(line, sizeof line, "%s %.2f", f->gpu_class, (double)f->pace_level);
    } else {
        snprintf(line, sizeof line, "pace %.2f", (double)f->pace_level);
    }
    bho_line(b, line);
}

/* BOTTOM-RIGHT: clock. scene time mm:ss, time to the next re-roll, camera. */
static void bho_block_br(bho_block *b, const bho_fields *f) {
    char line[64], t[32];
    bho_format_mmss(t, sizeof t, (double)f->scene_time_s);
    snprintf(line, sizeof line, "t %s", t);
    bho_line(b, line);
    if(f->mass>0.) {
        snprintf(line,sizeof line,"tg %.3g s",f->tg);bho_line(b,line);
        snprintf(line,sizeof line,"ISCO %.3g s",92.34358777*f->tg);bho_line(b,line);
        snprintf(line,sizeof line,"rs/c %.3g s",2.*f->tg);bho_line(b,line);
        return;
    }
    if (f->reroll_s >= 0.f) {
        bho_format_mmss(t, sizeof t, (double)f->reroll_s);
        snprintf(line, sizeof line, "next %s", t);
        bho_line(b, line);
    }
    if (f->has_camera) {
        snprintf(line, sizeof line, "cam %.1f R_s", (double)f->camera_rs);
        bho_line(b, line);
    }
}

/* Integer nearest sampling: HUD 1x at 720/1080, 2x at 1440, 3x at 2160.
 * Use short side so a portrait screen has the same apparent size. */
static int bho_scale(int px, int font) { int s = px / bho_font_height(font); return s > 0 ? s : 1; }
static int bho_advance(int px, int font) { return (bho_font_width(font) + (font == BHO_FONT_CLASSIC ? 1 : 2)) * bho_scale(px, font); }

int bho_layout_build(bho_layout *l, const bho_fields *f, int w, int h) {
    if (!l) return -1;
    l->n = 0;
    if (!f || w < 64 || h < 64) return -1; /* nothing legible fits */

    int shortside = w < h ? w : h;
    int font = f->font == BHO_FONT_CLASSIC ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
    l->font = font;
    int gh = bho_font_height(font), gw = bho_font_width(font);
    int target = (int)(shortside * 16.f / 1080.f + .5f);
    int scale = (target + (font == BHO_FONT_HUD ? gh / 2 : 0)) / gh;
    if (scale < 1) scale = 1;
    int px = gh * scale;
    float margin = roundf((float)shortside * BHO_MARGIN_FRAC);
    int adv = bho_advance(px, font), pitch = (gh + BHO_LINE_GAP) * scale;
    /* The widest line a corner may hold: a quarter of the frame, leaving room
     * between quadrants, and never more than BHO_MAX_CHARS. */
    int max_chars = (int)(((float)w * 0.5f - 2.f * margin) / (float)adv);
    if (max_chars > BHO_MAX_CHARS) max_chars = BHO_MAX_CHARS;
    if (max_chars < 8 || 2 * (BHO_MAX_LINES * pitch) + 2 * margin > h) return -1;

    for (int q = 0; q < BHO_QCORNERS; q++) {
        /* Compose into a local block, then append it: a corner that resolves
         * nothing is omitted, so the k-th emitted block is not the k-th
         * quadrant and cannot be composed in place. */
        bho_block blk, *b = &blk;
        memset(b, 0, sizeof *b);
        b->q = q;
        b->px = px;
        b->max_chars = max_chars;
        switch (q) {
        case BHO_Q_TL: bho_block_tl(b, f); break;
        case BHO_Q_TR: bho_block_tr(b, f); break;
        case BHO_Q_BL: bho_block_bl(b, f, max_chars); break;
        case BHO_Q_BR: bho_block_br(b, f); break;
        }
        if (b->line_count == 0) continue; /* nothing resolved: omit the corner */

        int longest = 0;
        for (int i = 0; i < b->line_count; i++) {
            b->lines[i][max_chars] = 0;
            int len = (int)strlen(b->lines[i]);
            if (len > longest) longest = len;
        }
        /* The last glyph's cell ends one cell-height below its line's top and
         * BHO_GLYPH_W - 1 pixels right of its pen: the block rectangle has to
         * contain every lit texel, because the render check asserts that nothing
         * is drawn outside it. */
        float bw = (float)((longest - 1) * adv + gw * scale);
        float bh = (float)((b->line_count - 1) * pitch + gh * scale);
        int right = (q == BHO_Q_TR || q == BHO_Q_BR);
        int bottom = (q == BHO_Q_BL || q == BHO_Q_BR);
        b->w = bw;
        b->h = bh;
        b->x = right ? (float)w - margin - bw : margin;
        b->y = bottom ? (float)h - margin - bh : margin;
        if (b->x < 0.f) b->x = 0.f;
        if (b->y < 0.f) b->y = 0.f;
        l->b[l->n++] = blk;
    }
    return l->n ? 0 : -1;
}

/* ---- drawing ----------------------------------------------------------
 * One draw call for the whole overlay: a unit quad (8 vertices, two
 * triangles, non-indexed) instanced once per lit glyph cell. The per-instance
 * attributes are the cell's pixel origin and the glyph index; the vertex
 * shader maps the frame pixels to clip space and the fragment shader samples
 * the glyph's texel out of the compiled-in atlas.
 *
 * Everything the pass changes (program, VAO, array buffer, texture unit 0
 * binding, blend enable and factors, depth test) is saved and restored, and
 * nothing is written outside the quad the cells occupy. The overlay is drawn
 * after the scene's lighting pass, when the depth test is already off (see
 * bh_draw_pass), so it never needs a depth buffer. */
#ifdef NCZ_GLES3_BUILD
#include <stdlib.h>

#define BHO_ATLAS_COLS 16
/* Atlas cell pitch: one texel of padding keeps linear filtering inside a cell. */
#define BHO_ATLAS_PAD 1
#define BHO_ATLAS_W (BHO_ATLAS_COLS * (BHO_GLYPH_W + BHO_ATLAS_PAD))
#define BHO_ATLAS_H (((BHO_NGLYPHS + BHO_ATLAS_COLS - 1) / BHO_ATLAS_COLS) * (BHO_GLYPH_H + BHO_ATLAS_PAD))

static const char *BHO_VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 corner;\n"
    "layout(location=1) in vec2 cell;\n"
    "layout(location=2) in float glyph;\n"
    "uniform vec2 size;\n"
    "uniform vec2 cell_size;\n"
    "uniform float glyph_scale;\n"
    "uniform vec3 cell_pitch;\n" /* atlas cell pitch, atlas columns, atlas row pitch */
    "out vec2 uv;\n"
    "void main(){\n"
    "  vec2 px = cell + corner * cell_size * glyph_scale;\n"
    "  gl_Position = vec4(px.x / size.x * 2.0 - 1.0, 1.0 - px.y / size.y * 2.0, 0.0, 1.0);\n"
    "  float col = mod(glyph, cell_pitch.y);\n"
    "  float row = floor(glyph / cell_pitch.y);\n"
    "  vec2 origin = vec2(col * cell_pitch.x, row * cell_pitch.z);\n"
    "  uv = (origin + corner * cell_size) /\n"
    "       vec2(cell_pitch.x * cell_pitch.y, cell_pitch.z * ceil(96.0 / cell_pitch.y));\n"
    "}\n";
static const char *BHO_FS =
    "#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;\n"
    "uniform sampler2D atlas;\n"
    "uniform vec4 color;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  float a = texture(atlas, uv).r;\n"
    "  o = vec4(color.rgb * a * color.a, a * color.a);\n"
    "}\n";

static GLuint bho_tex[2], bho_prog, bho_vbo, bho_instances, bho_vao;
static GLint bho_u_size, bho_u_xf, bho_u_tex, bho_u_color, bho_u_scale, bho_u_cell;
static int bho_state; /* 0 unknown, 1 ready, -1 failed */

typedef struct { float cell[2]; float glyph; } bho_inst;

static GLuint bho_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static int bho_init(void) {
    if (bho_state) return bho_state > 0;
    bho_state = -1;
    static const float quad[16] = {0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1};
    GLuint vs = bho_shader(GL_VERTEX_SHADER, BHO_VS), fs = bho_shader(GL_FRAGMENT_SHADER, BHO_FS);
    if (!vs || !fs) goto fail;
    bho_prog = glCreateProgram();
    if (!bho_prog) goto fail;
    glAttachShader(bho_prog, vs);
    glAttachShader(bho_prog, fs);
    glLinkProgram(bho_prog);
    {
        GLint ok = 0;
        glGetProgramiv(bho_prog, GL_LINK_STATUS, &ok);
        if (!ok) goto fail;
    }
    bho_u_cell = glGetUniformLocation(bho_prog, "cell_size");
    bho_u_size = glGetUniformLocation(bho_prog, "size");
    bho_u_scale = glGetUniformLocation(bho_prog, "glyph_scale");
    bho_u_xf = glGetUniformLocation(bho_prog, "cell_pitch");
    bho_u_tex = glGetUniformLocation(bho_prog, "atlas");
    bho_u_color = glGetUniformLocation(bho_prog, "color");

    /* The compiled-in font, one byte per texel. */
    for (int font = 0; font < 2; font++) {
        unsigned char *tex = calloc((size_t)BHO_ATLAS_W * BHO_ATLAS_H, 1);
        if (!tex) goto fail;
        for (int g = 0; g < BHO_NGLYPHS; g++) {
            int cx = (g % BHO_ATLAS_COLS) * (BHO_GLYPH_W + BHO_ATLAS_PAD);
            int cy = (g / BHO_ATLAS_COLS) * (BHO_GLYPH_H + BHO_ATLAS_PAD);
            for (int row = 0; row < BHO_GLYPH_H; row++)
                for (int col = 0; col < BHO_GLYPH_W; col++)
                    if (bho_font_texel(font, g, col, row))
                        tex[(size_t)(cy + row) * BHO_ATLAS_W + (cx + col)] = 255;
        }
        glGenTextures(1, &bho_tex[font]);
        glBindTexture(GL_TEXTURE_2D, bho_tex[font]);
        GLint unpack;glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, BHO_ATLAS_W, BHO_ATLAS_H, 0, GL_RED, GL_UNSIGNED_BYTE, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpack);
        free(tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    glGenVertexArrays(1, &bho_vao);
    glBindVertexArray(bho_vao);
    glGenBuffers(1, &bho_instances);
    glGenBuffers(1, &bho_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, bho_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    bho_state = 1;
fail:
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return bho_state > 0;
}

void bho_release(void) {
    if (bho_vbo) glDeleteBuffers(1, &bho_vbo);
    if (bho_instances) glDeleteBuffers(1, &bho_instances);
    if (bho_vao) glDeleteVertexArrays(1, &bho_vao);
    if (bho_prog) glDeleteProgram(bho_prog);
    glDeleteTextures(2, bho_tex);
    bho_tex[0] = bho_tex[1] = 0;
    bho_instances = bho_vbo = bho_vao = bho_prog = 0;
    bho_state = 0;
}

void bho_draw(const bho_layout *l, int w, int h) {
    if (!l || l->n == 0 || w <= 0 || h <= 0) return;

    int font = l->font == BHO_FONT_CLASSIC ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
    size_t cap = 0;
    for (int i = 0; i < l->n; i++) {
        const bho_block *b = &l->b[i];
        for (int line = 0; line < b->line_count; line++)
            for (const char *c = b->lines[line]; *c; c++)
                if (*c > ' ') cap++;
    }
    if (!cap) return;
    bho_inst *inst = malloc(cap * sizeof *inst);
    if (!inst) return;
    size_t n = 0;
    for (int i = 0; i < l->n; i++) {
        const bho_block *b = &l->b[i];
        int adv = bho_advance(b->px, font), pitch = (bho_font_height(font) + BHO_LINE_GAP) * bho_scale(b->px, font);
        for (int line = 0; line < b->line_count; line++) {
            const char *s = b->lines[line];
            for (int k = 0; s[k]; k++) {
                if (s[k] <= ' ') continue;
                inst[n].cell[0] = b->x + (float)(k * adv);
                inst[n].cell[1] = b->y + (float)(line * pitch);
                inst[n].glyph = (float)((unsigned char)s[k] - 0x20);
                n++;
            }
        }
    }


    /* Save what the pass touches. */
    GLint prev_active=0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    GLint prev_prog = 0, prev_vao = 0, prev_bo = 0, prev_tex = 0;
    GLint prev_src = 0, prev_dst = 0, prev_eq = GL_FUNC_ADD;
    GLint prev_src_a = 0, prev_dst_a = 0, prev_eq_a = GL_FUNC_ADD;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_bo);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    /* Preserve separate RGB and alpha blend state. */
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_eq_a);
    GLboolean prev_blend = glIsEnabled(GL_BLEND);
    GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);

    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);

    if (!bho_init()) goto restore;

    glUseProgram(bho_prog);
    glBindVertexArray(bho_vao);
    glBindBuffer(GL_ARRAY_BUFFER, bho_instances);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof *inst), inst, GL_STREAM_DRAW);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(bho_inst), (const void *)0);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(bho_inst), (const void *)(2 * sizeof(float)));
    glVertexAttribDivisor(1, 1);
    glVertexAttribDivisor(2, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, bho_tex[font]);
    glUniform1i(bho_u_tex, 0);
    glUniform2f(bho_u_cell, bho_font_width(font), bho_font_height(font));
    glUniform2f(bho_u_size, (float)w, (float)h);
    glUniform1f(bho_u_scale, (float)bho_scale(l->b[0].px, font));
    glUniform3f(bho_u_xf, (float)(BHO_GLYPH_W + BHO_ATLAS_PAD),
                (float)BHO_ATLAS_COLS, (float)(BHO_GLYPH_H + BHO_ATLAS_PAD));
    glUniform4f(bho_u_color, BHO_COLOR_R, BHO_COLOR_G, BHO_COLOR_B, BHO_COLOR_A);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)n);

    /* Restore. */
    glVertexAttribDivisor(1, 0);
    glVertexAttribDivisor(2, 0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
restore:
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_bo);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);
    glUseProgram((GLuint)prev_prog);
    glBlendEquationSeparate((GLenum)prev_eq, (GLenum)prev_eq_a);
    glBlendFuncSeparate((GLenum)prev_src, (GLenum)prev_dst, (GLenum)prev_src_a, (GLenum)prev_dst_a);
    if (!prev_blend) glDisable(GL_BLEND);
    if (prev_depth) glEnable(GL_DEPTH_TEST);
    free(inst);
}
#else
void bho_release(void) {}
/* Built without a GL context (the CPU-only layout test): nothing to draw. */
void bho_draw(const bho_layout *l, int w, int h) {
    (void)l;
    (void)w;
    (void)h;
}
#endif
