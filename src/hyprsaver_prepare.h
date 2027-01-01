/* SPDX-License-Identifier: Apache-2.0 */
/* What gles3_hyprsaver.c does to a vendored .frag before compiling it, kept
 * apart so the shader test compiles exactly what the savers compile. */
#ifndef HYPRSAVER_PREPARE_H
#define HYPRSAVER_PREPARE_H
#include <stdlib.h>
#include <string.h>

/* Trivial pass-through vertex shader that emits a fullscreen quad. */
static const char *vert_src =
    "#version 320 es\n"
    "precision highp float;\n"
    "layout(location = 0) in vec2 a_pos;\n"
    "void main() {\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "}\n";

/* Append a C string to a heap-allocated, growing buffer. The buffer
 * starts NULL; on first call we malloc a reasonable initial size and
 * grow on demand. Returns 0 on success, -1 on OOM (and leaves *buf
 * unchanged). The caller's ownership of *buf is preserved on success
 * (it may be reallocated; the pointer is updated). */
static int
strbuf_append(char **buf, size_t *len, size_t *cap, const char *s) {
    if (!s) return 0;
    size_t add = strlen(s);
    size_t need = *len + add + 1;
    if (need > *cap) {
        size_t new_cap = (*cap == 0) ? 1024 : *cap;
        while (new_cap < need) new_cap *= 2;
        char *nb = (char *)realloc(*buf, new_cap);
        if (!nb) return -1;
        *buf = nb;
        *cap = new_cap;
    }
    memcpy(*buf + *len, s, add);
    *len += add;
    (*buf)[*len] = '\0';
    return 0;
}

/* A copy of src with every comment blanked. */
static char *
strip_comments(const char *src) {
    size_t n = strlen(src);
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, src, n + 1);
    for (size_t i = 0; i < n; i++) {
        if (out[i] != '/') continue;
        if (out[i + 1] == '/') {
            while (i < n && out[i] != '\n') out[i++] = ' ';
        } else if (out[i + 1] == '*') {
            out[i] = out[i + 1] = ' ';
            for (i += 2; i < n && !(out[i] == '*' && out[i + 1] == '/'); i++)
                if (out[i] != '\n') out[i] = ' ';
            if (i < n) { out[i] = ' '; out[i + 1] = ' '; i++; }
        }
    }
    return out;
}

static int
is_ident(char c) {
    return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

/* Does comment-free code hold a "<qualifier> ... name ...;" declaration? */
static int
declares(const char *code, const char *qualifier, const char *name) {
    size_t qlen = strlen(qualifier), nlen = strlen(name);
    for (const char *p = strstr(code, qualifier); p; p = strstr(p + 1, qualifier)) {
        if ((p != code && is_ident(p[-1])) || is_ident(p[qlen])) continue;
        for (const char *q = p + qlen; *q && *q != ';' && *q != '{' && *q != ')';) {
            if (!is_ident(*q)) { q++; continue; }
            const char *end = q;
            while (is_ident(*end)) end++;
            if ((size_t)(end - q) == nlen && !memcmp(q, name, nlen)) return 1;
            q = end;
        }
    }
    return 0;
}

/* prepare_shader() — Round 15 preamble injection.
 *
 * Mirrors upstream `maravexa/hyprsaver` `src/shaders.rs::prepare_shader()`
 * verbatim. The vendored .frag is treated as an unprocessed source
 * body; we prepend a generated preamble before compile.
 *
 * Algorithm (from the maintainer's brief):
 *   1. Split raw source into header (leading #version / precision
 *      lines, including the blank line that usually follows) and body
 *      (the rest). If no #version header, default to
 *      `#version 320 es\nprecision highp float;\n`.
 *   2. Output starts with the header.
 *   3. For each uniform or output, append its declaration unless the
 *      shader declares it itself. Comments and mere uses do not count.
 *   4. If the shader defines no "vec3 palette(", append the upstream
 *      palette helper (LUT-sampling version).
 *   5. Shadertoy: skip — none of our 35 use it. (Quick check:
 *      grep -l 'void mainImage' vendor/hyprsaver/shaders/ -r.)
 *   6. Append the body.
 *   7. Wrap main: in the body, rename `void main()` →
 *      `void _hyprsaver_main()`; then append
 *          void main() { _hyprsaver_main(); fragColor *= u_alpha; }
 *
 * Returns a freshly-malloc'd C string the caller must free(), or
 * NULL on allocation failure. */
static char *
prepare_shader(const char *raw) {
    if (!raw) return NULL;

    /* --- step 1: split header vs body. ---
     *
     * "Leading #version / precision lines" means: starting at byte 0,
     * consume any lines whose first non-whitespace token is `#version`
     * or `precision` (the C preprocessor form `precision highp float;`).
     * Stop at the first line that isn't either of those. The header
     * INCLUDES the trailing blank line that almost always follows
     * (the vendored files all have `#version 320 es\nprecision highp
     * float;\n\n`). If no leading `#version` exists, fall back to the
     * canonical GLES 3.2 preamble. */
    const char *p = raw;
    int has_version_header = 0;
    while (1) {
        /* Skip leading whitespace on this line. */
        while (*p == ' ' || *p == '\t') p++;
        const char *line_start = p;
        /* Find end of this line. */
        while (*p && *p != '\n') p++;
        size_t line_len = (size_t)(p - line_start);
        int is_version_or_precision = 0;
        if (line_len >= 8 && memcmp(line_start, "#version", 8) == 0) {
            is_version_or_precision = 1;
            has_version_header = 1;
        } else if (line_len >= 9 && memcmp(line_start, "precision", 9) == 0) {
            is_version_or_precision = 1;
        }
        if (!is_version_or_precision) {
            /* Roll p back to the start of this line — it's body. */
            p = line_start;
            break;
        }
        /* Consume the newline (if present) and keep scanning. */
        if (*p == '\n') p++;
    }
    const char *header_end = p;
    const char *body_start = p;

    /* Also consume ONE trailing blank line from the header (vendored
     * files all have `#version 320 es\nprecision highp float;\n\n`
     * with a blank line between header and body). This keeps the
     * GLSL line numbers stable so glGetShaderInfoLog output is
     * meaningful. */
    if (*body_start == '\n') {
        header_end = body_start + 1;
        body_start = body_start + 1;
    } else {
        header_end = body_start;
    }

    size_t header_len = (size_t)(header_end - raw);
    size_t body_len   = strlen(body_start);

    /* --- step 7 (split out): build the wrapped body by renaming
     * `void main()` → `void _hyprsaver_main()`. This is done on a
     * copy of the body so we can do exact-substring replacement
     * safely. The replacement target is the literal `void main()`
     * with no leading/trailing whitespace — the vendored shaders
     * all have `void main() {` at column 0 of the main function. */
    char *body_wrapped = (char *)malloc(body_len + 64);
    if (!body_wrapped) return NULL;
    /* Worst-case body_wrapped is body_len + strlen("void main()")
     * → "void _hyprsaver_main()" expansion, which is +14 chars. */
    {
        const char *needle_body = "void main()";
        size_t needle_len = strlen(needle_body);
        const char *repl_body  = "void _hyprsaver_main()";
        size_t repl_len   = strlen(repl_body);

        size_t wi = 0;
        size_t ri = 0;
        while (ri < body_len) {
            if (ri + needle_len <= body_len &&
                memcmp(body_start + ri, needle_body, needle_len) == 0) {
                memcpy(body_wrapped + wi, repl_body, repl_len);
                wi += repl_len;
                ri += needle_len;
            } else {
                body_wrapped[wi++] = body_start[ri++];
            }
        }
        body_wrapped[wi] = '\0';
    }

    /* --- steps 2..6: build the output string. --- */
    char  *out = NULL, *code = NULL;
    size_t out_len = 0;
    size_t out_cap = 0;

    /* 2. Header. */
    if (has_version_header) {
        if (strbuf_append(&out, &out_len, &out_cap, raw) != 0) goto oom;
        /* Truncate to header_len only. */
        out_len = header_len;
        out[out_len] = '\0';
    } else {
        const char *dflt = "#version 320 es\nprecision highp float;\n\n";
        if (strbuf_append(&out, &out_len, &out_cap, dflt) != 0) goto oom;
    }

    /* 3. Uniform decls, in upstream order, each unless the shader's own
     *    code declares it. */
    code = strip_comments(raw);
    if (!code) goto oom;
    struct name_decl { const char *qualifier, *name, *decl; };
    static const struct name_decl pairs[] = {
        { "uniform", "u_time",            "uniform float u_time;\n"         },
        { "uniform", "u_resolution",      "uniform vec2 u_resolution;\n"    },
        { "uniform", "u_mouse",           "uniform vec2 u_mouse;\n"         },
        { "uniform", "u_frame",           "uniform int u_frame;\n"          },
        { "out",     "fragColor",         "out vec4 fragColor;\n"           },
        { "uniform", "u_alpha",           "uniform float u_alpha;\n"        },
        { "uniform", "u_speed_scale",     "uniform float u_speed_scale;\n"  },
        { "uniform", "u_zoom_scale",      "uniform float u_zoom_scale;\n"   },
        { "uniform", "u_prev_frame",      "uniform sampler2D u_prev_frame;\n"},
        /* Shared audio/beat bus (docs/AUDIO-REACTIVITY.md). Declared for the
         * audio hacks only; ncz_audio_uniforms_upload() sets them right after
         * glUseProgram and skips any name the shader did not keep. The audio
         * hacks guard every use on u_ncz_audio_on, so they must declare it
         * unconditionally: a 1.0 that folds away would leave -1 locations. */
        { "uniform", "u_ncz_audio_on",    "uniform int u_ncz_audio_on;\n"  },
        { "uniform", "u_ncz_audio",       "uniform vec4 u_ncz_audio;\n"    },
        { "uniform", "u_ncz_beat",        "uniform vec2 u_ncz_beat;\n"     },
        { "uniform", "u_ncz_wave",        "uniform float u_ncz_wave[64];\n"},
        /* The integrated audio phase (ncz_audio_layer.h): a speed mapping
         * adds it to u_time instead of rescaling u_time. */
        { "uniform", "u_ncz_audio_phase", "uniform vec4 u_ncz_audio_phase;\n"},
    };
    for (size_t i = 0; i < sizeof(pairs)/sizeof(pairs[0]); i++) {
        if (!declares(code, pairs[i].qualifier, pairs[i].name)) {
            if (strbuf_append(&out, &out_len, &out_cap, pairs[i].decl) != 0)
                goto oom;
        }
    }

    /* 4. Palette helper — only inject if the raw source doesn't
     *    already define its own `vec3 palette(...)`. Our 35 vendored
     *    shaders all CALL palette() but NONE of them define it (it's
     *    upstream-runtime-injected), so this fires for every one. */
    if (!strstr(code, "vec3 palette(")) {
        const char *palette_block =
            "uniform sampler2D u_lut_a;\n"
            "uniform sampler2D u_lut_b;\n"
            "uniform float u_palette_blend;\n"
            "vec3 palette(float t) {\n"
            "    float tc = clamp(t, 0.0, 1.0);\n"
            "    vec3 col_a = texture(u_lut_a, vec2(tc, 0.5)).rgb;\n"
            "    vec3 col_b = texture(u_lut_b, vec2(tc, 0.5)).rgb;\n"
            "    return mix(col_a, col_b, u_palette_blend);\n"
            "}\n";
        if (strbuf_append(&out, &out_len, &out_cap, palette_block) != 0)
            goto oom;
    }

    /* 5. Shadertoy compat — none of our 35 use `void mainImage`,
     *    skipped by design. If a future vendored shader does, the
     *    upstream branch (no main() wrap, add a `void mainImage(out
     *    vec4 fragColor, in vec2 fragCoord)` pass-through) would go
     *    here. */

    /* 6. Append the (renamed) body. */
    if (strbuf_append(&out, &out_len, &out_cap, body_wrapped) != 0) goto oom;

    /* 7. Wrap main(). The body has been renamed so its main is now
     *    `_hyprsaver_main`; append the real main() that calls it and
     *    applies u_alpha. */
    {
        const char *wrap =
            "void main() {\n"
            "    _hyprsaver_main();\n"
            "    fragColor *= u_alpha;\n"
            "}\n";
        if (strbuf_append(&out, &out_len, &out_cap, wrap) != 0) goto oom;
    }

    free(code);
    free(body_wrapped);
    return out;

oom:
    free(code);
    free(body_wrapped);
    free(out);
    return NULL;
}

#endif
