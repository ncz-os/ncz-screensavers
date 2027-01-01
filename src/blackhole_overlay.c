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
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blackhole_overlay.h"
#ifdef NCZ_SDL
#include "ncz_compat.h"
#endif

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

/* ANGLE reports "ANGLE (<vendor>, <backend decoration> <device>, <driver>)": the readout wants the device
 * alone. Metal puts it after "Renderer: ", Direct3D before a shader-model suffix and a PCI id, and Vulkan
 * inside "Vulkan x.y.z (...)". Returns 1 and the device name in `out`, or 0 when `in` is not an ANGLE string
 * or holds no device. */
static int bho_angle_device(const char *in, char *out, size_t n) {
    if (strncmp(in, "ANGLE (", 7) != 0) return 0;
    char body[256];
    snprintf(body, sizeof body, "%s", in + 7);
    size_t bl = strlen(body);
    if (bl && body[bl - 1] == ')') body[--bl] = 0;
    /* The second top-level field: vendor, DEVICE, driver. */
    char *field = NULL;
    int depth = 0, idx = 0;
    for (char *c = body; *c; c++) {
        if (*c == '(') depth++;
        else if (*c == ')' && depth > 0) depth--;
        else if (*c == ',' && depth == 0 && c[1] == ' ') {
            if (++idx == 1) field = c + 2;
            else { *c = 0; break; }
        }
    }
    if (!field) return 0;
    char dev[160];
    snprintf(dev, sizeof dev, "%s", field);
    char *p = strstr(dev, "Renderer: ");
    if (p) memmove(dev, p + 10, strlen(p + 10) + 1);
    if (!strncmp(dev, "Vulkan ", 7)) {
        char *open = strchr(dev, '(');
        if (open) {
            memmove(dev, open + 1, strlen(open + 1) + 1);
            size_t dl = strlen(dev);
            if (dl && dev[dl - 1] == ')') dev[dl - 1] = 0;
        }
    }
    p = strstr(dev, " Direct3D");
    if (p) *p = 0;
    for (;;) {                                  /* drop every "(0x....)" PCI id */
        char *q = strstr(dev, "(0x");
        if (!q) break;
        char *e = strchr(q, ')');
        if (!e) { *q = 0; break; }
        memmove(q, e + 1, strlen(e + 1) + 1);
    }
    size_t dl = strlen(dev);
    while (dl && dev[dl - 1] == ' ') dev[--dl] = 0;
    char *lead = dev;
    while (*lead == ' ') lead++;
    if (!*lead) return 0;
    snprintf(out, n, "%s", lead);
    return 1;
}

/* A layered driver names the device inside its brackets: "zink Vulkan 1.4(AMD
 * Radeon 780M (RADV PHOENIX) (MESA_RADV))", "virgl (...)", "D3D12 (...)". Every
 * other driver puts its own details there: "AMD Radeon 780M (radeonsi, phoenix,
 * ACO, DRM 3.64, 7.3.10)". Keep the device, drop all brackets and the
 * "/PCIe/SSE2" tail, in place. */
static void bho_strip_details(char *s) {
    char *open = strchr(s, '(');
    if (open && (!strncmp(s, "zink ", 5) || !strncmp(s, "virgl ", 6) || !strncmp(s, "D3D12 ", 6)) &&
        open[1] && open[1] != ')')
        memmove(s, open + 1, strlen(open + 1) + 1);
    char *tail = strstr(s, "/PCIe");
    if (!tail) tail = strstr(s, "/AGP");
    if (tail) *tail = 0;
    char *o = s;
    int depth = 0;
    for (const char *c = s; *c; c++) {
        if (*c == '(') depth++;
        else if (*c == ')') { if (depth > 0) depth--; }
        else if (!depth) *o++ = *c;
    }
    *o = 0;
}

static int bho_is_vendor(const char *w) {
    return !strcmp(w, "AMD") || !strcmp(w, "ATI") || !strcmp(w, "NVIDIA") || !strcmp(w, "Intel");
}

void bho_short_renderer(char *out, size_t n, const char *renderer, int max_chars) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!renderer || !*renderer || max_chars < 3) return;
    char tmp[256];
    if (!bho_angle_device(renderer, tmp, sizeof tmp)) snprintf(tmp, sizeof tmp, "%s", renderer);
    bho_strip_details(tmp);
    char words[24][40];
    int nw = 0;
    /* Split on spaces without the C library tokeniser: strtok keeps hidden
     * global state and is not thread-safe, and a renderer string is exactly
     * the kind of input two threads could format at once. Walk the buffer
     * with an explicit cursor; runs of spaces collapse to one separator, as
     * the tokeniser did. */
    char *cursor = tmp;
    while (*cursor && nw < 24) {
        while (*cursor == ' ') cursor++;      /* skip separators */
        if (!*cursor) break;
        char *word = cursor;
        while (*cursor && *cursor != ' ') cursor++;
        size_t len = (size_t)(cursor - word);
        if (len >= sizeof words[0]) len = sizeof words[0] - 1;
        memcpy(words[nw], word, len);
        words[nw][len] = 0;
        if (!bho_word_skip(words[nw])) nw++;
    }
    if (!nw) {
        /* Everything was decoration: fall back to the raw string. */
        snprintf(out, n, "%.*s", max_chars, renderer);
        return;
    }
    /* A name that only just does not fit gives up its vendor, not its model:
     * "Radeon RX 7900 XTX" rather than "AMD Radeon RX 7900". */
    int first = 0, total = nw - 1;
    for (int i = 0; i < nw; i++) total += (int)strlen(words[i]);
    if (total > max_chars && nw > 2 && bho_is_vendor(words[0]) &&
        total - (int)strlen(words[0]) - 1 <= max_chars)
        first = 1;
    /* Keep as many leading words as fit, dropping the tail. */
    char cur[256] = "";
    for (int i = first; i < nw; i++) {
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
    /* A numeric field must fit with its unit. */
    if ((int)strlen(text) > b->max_chars && strpbrk(text, "0123456789")) return 0;
    snprintf(b->lines[b->line_count++], (size_t)b->max_chars + 1, "%s", text);
    return 1;
}

/* Plain-language units for the physical readouts. */
static void bho_fmt_count(char *out, size_t n, double v, const char *unit) {
    if (v >= 1e12) snprintf(out, n, "%.3g trillion %s", v / 1e12, unit);
    else if (v >= 1e9) snprintf(out, n, "%.3g billion %s", v / 1e9, unit);
    else if (v >= 1e6) snprintf(out, n, "%.3g million %s", v / 1e6, unit);
    else if (v >= 1e3) snprintf(out, n, "%.3gK %s", v / 1e3, unit);
    else snprintf(out, n, "%.3g %s", v, unit);
}
static void bho_fmt_km(char *out, size_t n, double km) {
    /* Through the count formatter: 1,303 AU reads "1.3K AU", not "1.3e+03 AU". */
    if (km >= 1.496e8) bho_fmt_count(out, n, km / 1.496e8, "AU");
    else bho_fmt_count(out, n, km, "km");
}
static void bho_fmt_secs(char *out, size_t n, double s) {
    if (s < 1e-3) snprintf(out, n, "%.3g us", s * 1e6);
    else if (s < 1.0) snprintf(out, n, "%.3g ms", s * 1e3);
    else if (s < 120.0) snprintf(out, n, "%.3g s", s);
    else if (s < 7200.0) snprintf(out, n, "%.3g min", s / 60.0);
    else if (s < 172800.0) snprintf(out, n, "%.3g hr", s / 3600.0);
    else if (s < 3.15576e7) snprintf(out, n, "%.3g days", s / 86400.0);
    else bho_fmt_count(out, n, s / 3.15576e7, "yr");
}

/* Time compression: "x 27K" when the scene runs faster than physical time,
 * "1/24K slow" when slower. */
static void bho_fmt_rate(char *out, size_t n, double r) {
    char v[24];
    if (r >= 1.0) { bho_fmt_count(v, sizeof v, r, ""); snprintf(out, n, "speed x%s", v); }
    else if (r > 0) { bho_fmt_count(v, sizeof v, 1.0 / r, ""); snprintf(out, n, "slow-mo 1/%s", v); }
    else out[0] = 0;
    size_t l = strlen(out);
    while (l && out[l - 1] == ' ') out[--l] = 0;
}

/* Prefer the full precision. Split the readout when the corner is narrow. */
static void bho_spin_edge(bho_block *b, const bho_fields *f) {
    char spin[48], edge[48], both[96];
    int limit = b->max_chars;
    int cutoff = f->edge_only || f->disk_edge_rs != f->isco_rs;
    snprintf(edge, sizeof edge, "%sedge %.4g Rs", cutoff ? "drawn " : "", (double)f->disk_edge_rs);
    if ((int)strlen(edge) > limit)
        snprintf(edge, sizeof edge, "%s%.4g Rs", limit >= 14 ? "edge " : "", (double)f->disk_edge_rs);
    const char *basis = f->spin_basis;
    snprintf(spin, sizeof spin, "spin %.3f%s%s", fabs((double)f->spin), *basis ? " " : "", basis);
    if (cutoff) {
        spin[0] = 0;
        if (f->spin < 0.f) snprintf(spin, sizeof spin, "%s", limit >= 15 ? "disk retrograde" : "retro");
    } else if (f->spin < 0.f) {
        snprintf(spin, sizeof spin, "spin %.3f retro", fabs((double)f->spin));
        if ((int)strlen(spin) > limit)
            snprintf(spin, sizeof spin, "retro %.3f", fabs((double)f->spin));
    } else if ((int)strlen(spin) > limit)
        snprintf(spin, sizeof spin, "spin %.3f", fabs((double)f->spin));
    if (!cutoff && (int)strlen(spin) > limit)
        snprintf(spin, sizeof spin, "a %.3f", fabs((double)f->spin));
    snprintf(both, sizeof both, "%s %s", spin, edge);
    if (*spin && (int)strlen(both) <= limit) { bho_line(b, both); return; }
    int direction = f->spin < 0.f && !strstr(spin, "retro");
    int needed = (spin[0] != 0) + 1 + direction;
    while (b->line_count + needed > BHO_MAX_LINES) {
        /* Give up the scene stopwatch before a disk measurement. */
        memmove(b->lines, b->lines + 1, (size_t)(--b->line_count) * sizeof b->lines[0]);
    }
    if (direction) bho_line(b, "retro");
    bho_line(b, spin);
    if ((int)strlen(edge) <= limit) bho_line(b, edge);
}

/* TOP-LEFT: encounter. With a catalog object: name, class, distance, flight.
 * Without one: class, seed (hex), flyby, palette. */
static void bho_block_tl(bho_block *b, const bho_fields *f) {
    char line[64];
    bho_line(b, f->render_style);
    bho_line(b, f->heat);
    /* The object's name, distance and data are on the marquee line. */
    if (f->obj_class[0]) {
        snprintf(line, sizeof line, "%s", f->obj_class);
        bho_line(b, line);
    }
    int traj = f->encounter[0] && f->traj_e > 1.f && f->has_periapsis;
    if (f->seed_set && !traj) {
        /* Lower-case hex with the 0x prefix, leading zeros dropped: "0x2a". The seed is on the data screen. */
        snprintf(line, sizeof line, "seed 0x%lx", (unsigned long)f->seed);
        bho_line(b, line);
    }
    if(f->encounter[0]) {
        /* The plan name is only the style of the pass: label it as the guide and give its elements. */
        snprintf(line, sizeof line, "guide %s", f->encounter);
        bho_line(b, line);
        if (traj) {
            snprintf(line, sizeof line, "e %.2f r_p %.1f R_s", (double)f->traj_e, (double)f->periapsis_rs);
            bho_line(b, line);
        }
        bho_line(b,f->phase);
    }
    else if (f->phase[0]) {
        bho_line(b, f->phase);
    }
    else if (f->flyby[0]) {
        snprintf(line, sizeof line, "fly %s", f->flyby);
        bho_line(b, line);
    }
    if (f->palette[0]) {
        if (f->beam_uas > 0)
            snprintf(line, sizeof line, "pal %.7s %.0f uas", f->palette, (double)f->beam_uas);
        else if (f->infall_cap > 0)
            snprintf(line, sizeof line, "pal %.10s n%d", f->palette, f->infall_cap);
        else
            snprintf(line, sizeof line, "pal %s", f->palette);
        bho_line(b, line);
    }
}

/* TOP-RIGHT: geometry. periapsis (R_s), inclination (deg), spin (a/M). */
static void bho_notes(bho_block *b, const char *const lines[4]) {
    for (int i = 0; i < 4 && lines[i]; i++) bho_line(b, lines[i]);
}

static void bho_block_tr(bho_block *b, const bho_fields *f) {
    char line[64];
    if (f->notes) { bho_notes(b, f->notes[0]); return; }
    if(f->mass>0.) {
        {char v[48];
         const char *unit=f->holes>1?(f->mass_is_remnant?"Suns remnant":"Suns total"):"Suns";
         bho_fmt_count(v,sizeof v,f->mass,unit);
         if((int)strlen(v)>b->max_chars)snprintf(v,sizeof v,"%.3g %s",f->mass,unit);
         bho_line(b,v);
         if(f->mass_basis[0]){snprintf(line,sizeof line,"mass %s",f->mass_basis);bho_line(b,line);}
         char d[48];if(f->rs_km>0){bho_fmt_km(d,sizeof d,f->rs_km);
         /* With several holes the radius is one hole's, never the total's. */
         const char *which=f->holes<2?"":f->holes_equal?" each":" largest";
         snprintf(line,sizeof line,"R_s %s%s",d,which);
         if((int)strlen(line)>b->max_chars)snprintf(line,sizeof line,"Rs %.3g km%s",f->rs_km,which);
         bho_line(b,line);}}
        if(f->shadow_deg>0){snprintf(line,sizeof line,"shadow diam %.1f deg",f->shadow_deg);bho_line(b,line);}
        snprintf(line,sizeof line,"lens %.2f art",(double)f->lens_boost);bho_line(b,line);
        bho_line(b,!strcmp(f->palette,"radio")?"radio model":
                   !strncmp(f->palette,"thermal",7)?"thermal model":"color art");
        return;
    }
    if (f->mass_note[0]) bho_line(b, f->mass_note);
    if (f->mass_estimate[0]) bho_line(b, f->mass_estimate);
    if (f->has_observer) {
        snprintf(line,sizeof line,"z %.4f",(double)f->redshift);bho_line(b,line);
        snprintf(line,sizeof line,"dTau/dt %.4f",(double)f->lapse);bho_line(b,line);
        if(f->horizon_px>0.){snprintf(line,sizeof line,"hor geo %.1f px",(double)f->horizon_px);bho_line(b,line);}
        if(f->shadow_height_px>0.)
            snprintf(line,sizeof line,"Kerr %.1f x %.1f px",f->shadow_px,f->shadow_height_px);
        else
            snprintf(line,sizeof line,"shadow r %.1f px",(double)f->shadow_px);
        bho_line(b,line);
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
        snprintf(line, sizeof line, "|a/M| %.3f%s", fabs((double)f->spin), f->spin < 0.f ? " retro disk" : "");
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
    if (f->pace_level >= 0.f) {
        if (f->gpu_class[0]) {
            snprintf(line, sizeof line, "%s %.2f", f->gpu_class, (double)f->pace_level);
        } else {
            snprintf(line, sizeof line, "pace %.2f", (double)f->pace_level);
        }
        bho_line(b, line);
    }
}

/* BOTTOM-RIGHT: clock. scene time mm:ss, time to the next re-roll, camera. */
static void bho_block_br(bho_block *b, const bho_fields *f) {
    char line[64], t[32];
    bho_format_mmss(t, sizeof t, (double)f->scene_time_s);
    snprintf(line, sizeof line, "t %s", t);
    bho_line(b, line);
    if (f->notes) { bho_notes(b, f->notes[1]); return; }
    if(f->mass>0.) {
        {char v[32];
         if(f->sim_s>=0&&f->time_rate>0){
          /* Time compression: physical time the disk motion has covered,
           * and how much faster (or slower) than real time it runs. */
          bho_fmt_secs(v,sizeof v,f->sim_s);snprintf(line,sizeof line,"sim %s",v);
          if((int)strlen(line)>b->max_chars)snprintf(line,sizeof line,"sim %.3g s",f->sim_s);
          bho_line(b,line);
          bho_fmt_rate(line,sizeof line,f->time_rate);
          if((int)strlen(line)>b->max_chars)snprintf(line,sizeof line,"x%.3g",f->time_rate);
          if((int)strlen(line)<=b->max_chars)bho_line(b,line);
         }else if(f->tg>0){
          bho_fmt_secs(v,sizeof v,f->tg);snprintf(line,sizeof line,"1 tg (ref) = %s",v);bho_line(b,line);
         }
         if(f->disk_edge_rs>0.f)bho_spin_edge(b,f);
         if(f->sim_s<0&&f->tg>0){bho_fmt_secs(v,sizeof v,2.*f->tg);snprintf(line,sizeof line,"R_s/c (ref) = %s",v);bho_line(b,line);}}
        return;
    }
    if (f->reroll_s >= 0.f) {
        bho_format_mmss(t, sizeof t, (double)f->reroll_s);
        snprintf(line, sizeof line, "next %s", t);
        bho_line(b, line);
    }
    if (f->has_camera) {
        snprintf(line, sizeof line, "%.1f R_s from center", (double)f->camera_rs);
        if ((int)strlen(line) > b->max_chars) snprintf(line, sizeof line, "%.1f Rs", (double)f->camera_rs);
        bho_line(b, line);
    }
}

/* Integer nearest sampling: HUD 1x at 720/1080, 2x at 1440, 3x at 2160.
 * Use short side so a portrait screen has the same apparent size. */
static int bho_scale(int px, int font) { int s = px / bho_font_height(font); return s > 0 ? s : 1; }
static int bho_advance(int px, int font) { return (bho_font_width(font) + (font == BHO_FONT_CLASSIC ? 1 : 2)) * bho_scale(px, font); }

/* Integer glyph scale for a surface whose short side is shortside: the cell
 * height is 16/1080 of it, rounded to a whole number of font cells (HUD rounds
 * to nearest, classic rounds down). It depends on the surface the text is drawn
 * on and never on the size the scene was rendered at, so lowering the render
 * resolution does not enlarge the text. */
int bho_glyph_scale(int shortside, int gh, int round_nearest) {
    int target = (int)(shortside * 16.f / 1080.f + .5f);
    int scale = (target + (round_nearest ? gh / 2 : 0)) / gh;
    return scale < 1 ? 1 : scale;
}

static float bho_inset[4]; /* left, top, right, bottom */
static float bho_screen; /* short side the insets were measured on; 0: the drawing surface */

void bho_safe_screen(float shortside) { bho_screen = shortside > 0.f ? shortside : 0.f; }

void bho_safe_edges(float left, float top, float right, float bottom) {
    bho_inset[0] = left > 0.f ? left : 0.f;
    bho_inset[1] = top > 0.f ? top : 0.f;
    bho_inset[2] = right > 0.f ? right : 0.f;
    bho_inset[3] = bottom > 0.f ? bottom : 0.f;
}

static int bho_cover;
void bho_host_cover(int on) { bho_cover = on; }
int bho_host_covered(void) { return bho_cover; }

void bho_safe_area(float inset_x, float inset_y) { bho_safe_edges(inset_x, inset_y, inset_x, inset_y); }

float bho_margin_edge(int shortside, int edge) {
    float k = bho_screen > 0.f ? (float)shortside / bho_screen : 1.f;
    return fmaxf(roundf((float)shortside * BHO_MARGIN_FRAC), roundf(k * bho_inset[edge & 3]));
}
float bho_margin_x(int shortside) { return fmaxf(bho_margin_edge(shortside, BHO_LEFT), bho_margin_edge(shortside, BHO_RIGHT)); }
float bho_margin_y(int shortside) { return fmaxf(bho_margin_edge(shortside, BHO_TOP), bho_margin_edge(shortside, BHO_BOTTOM)); }

static float bho_foot_up;
void bho_foot_reserve(float pixels) { bho_foot_up = pixels > 0.f ? pixels : 0.f; }

int bho_layout_build(bho_layout *l, const bho_fields *f, int w, int h) {
    if (!l) return -1;
    l->n = 0;
    if (!f || w < 64 || h < 64) return -1; /* nothing legible fits */

    int shortside = w < h ? w : h;
    int font = f->font == BHO_FONT_CLASSIC ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
    l->font = font;
    int gh = bho_font_height(font), gw = bho_font_width(font);
    int scale = bho_glyph_scale(shortside, gh, font == BHO_FONT_HUD);
    int px = gh * scale;
    float left = bho_margin_edge(shortside, BHO_LEFT), right_m = bho_margin_edge(shortside, BHO_RIGHT);
    float head = bho_margin_edge(shortside, BHO_TOP), foot = bho_margin_edge(shortside, BHO_BOTTOM);
    float margin = fmaxf(left, right_m), edge = fmaxf(head, foot);
    int adv = bho_advance(px, font), pitch = (gh + BHO_LINE_GAP) * scale;
    /* The widest line a corner may hold: a quarter of the frame, leaving room
     * between quadrants, and never more than BHO_MAX_CHARS. */
    int max_chars = (int)(((float)w * 0.5f - 2.f * margin) / (float)adv);
    if (max_chars > BHO_MAX_CHARS) max_chars = BHO_MAX_CHARS;
    if (max_chars < 8 || 2 * (BHO_MAX_LINES * pitch) + 2 * edge > h) return -1;
    /* The bottom corners share the bottom edge with the centred promo line. On
     * a portrait frame the promo is a third of the width, so a corner that may
     * use half the frame would run into it: cap their lines at the promo's left
     * edge, with one margin of air. (The renderer name shortens to fit.) */
    int max_chars_bottom = max_chars;
    if (f->promo_visible) {
        bho_layout pl;
        if (bho_promo_build(&pl, w, h) == 0 && pl.n > 0) {
            int room = (int)((pl.b[0].x - 2.f * margin) / (float)adv);
            if (room >= 8 && room < max_chars_bottom) max_chars_bottom = room;
        }
    }

    for (int q = 0; q < BHO_QCORNERS; q++) {
        /* Compose into a local block, then append it: a corner that resolves
         * nothing is omitted, so the k-th emitted block is not the k-th
         * quadrant and cannot be composed in place. */
        bho_block blk, *b = &blk;
        memset(b, 0, sizeof *b);
        b->q = q;
        b->px = px;
        int mc = (q == BHO_Q_BL || q == BHO_Q_BR) ? max_chars_bottom : max_chars;
        b->max_chars = mc;
        switch (q) {
        case BHO_Q_TL: bho_block_tl(b, f); break;
        case BHO_Q_TR: bho_block_tr(b, f); break;
        case BHO_Q_BL: bho_block_bl(b, f, mc); break;
        case BHO_Q_BR: bho_block_br(b, f); break;
        }
        if (b->line_count == 0) continue; /* nothing resolved: omit the corner */

        int longest = 0;
        for (int i = 0; i < b->line_count; i++) {
            int len = (int)strlen(b->lines[i]);
            if (len > longest) longest = len;
        }
        /* The last glyph's cell ends one cell-height below its line's top and
         * BHO_GLYPH_W - 1 pixels right of its pen: the block rectangle has to
         * contain every lit texel, because the render gate asserts that nothing
         * is drawn outside it. */
        float bw = (float)((longest - 1) * adv + gw * scale);
        float bh = (float)((b->line_count - 1) * pitch + gh * scale);
        int right = (q == BHO_Q_TR || q == BHO_Q_BR);
        int bottom = (q == BHO_Q_BL || q == BHO_Q_BR);
        b->w = bw;
        b->h = bh;
        b->x = right ? (float)w - right_m - bw : left;
        b->y = bottom ? (float)h - foot - bho_foot_up - bh : head;
        if (b->x < 0.f) b->x = 0.f;
        if (b->y < 0.f) b->y = 0.f;
        l->b[l->n++] = blk;
    }
    return l->n ? 0 : -1;
}


int bho_promo_build(bho_layout *l, int w, int h) {
    return bho_promo_build_lift(l, w, h, 0.f);
}

int bho_mark_place(bho_layout *l, int w, int h, float lift, int mode, int beside) {
    if (bho_promo_build_lift(l, w, h, lift) != 0 || l->n < 1) return -1;
    if (mode == 2 && h > w) l->b[0].y = roundf(.85f * (float)h - .5f * l->b[0].h);
    if (beside && h > w) l->b[0].x = roundf((float)w - l->b[0].w - .04f * (float)w);
    return 0;
}

float bho_mark_reserve(int w, int h, float lift, int mode) {
    bho_layout l;
    memset(&l, 0, sizeof l);
    if (w < 1 || h < 1 || bho_mark_place(&l, w, h, lift, mode, 0) != 0) return 0.f;
    int shortside = w < h ? w : h;
    /* and a little air, more than the readouts drift against burn-in */
    float above = (float)h - l.b[0].y - bho_margin_edge(shortside, BHO_BOTTOM) + roundf(.012f * (float)shortside);
    return above > 0.f ? above : 0.f;
}

int bho_promo_build_lift(bho_layout *l, int w, int h, float lift) {
    if (!l) return -1;
    l->n = 0;
    if (w < 64 || h < 64) return -1;
    int shortside = w < h ? w : h;
    int font = BHO_FONT_HUD;
    l->font = font;
    int gh = bho_font_height(font), gw = bho_font_width(font);
    int scale = bho_glyph_scale(shortside, gh, 1);
    scale *= BHO_PROMO_SCALE;
    int px = gh * scale;
#ifdef _WIN32
    /* It sits at the bottom, so only what covers the bottom lifts it. */
    float margin = bho_margin_x(shortside), edge = bho_margin_edge(shortside, BHO_BOTTOM);
#else
    float margin = bho_margin_x(shortside), edge = bho_margin_y(shortside);
#endif
    int adv = bho_advance(px, font);
    int len = (int)strlen(BHO_PROMO_TEXT);
    float bw = (float)((len - 1) * adv + gw * scale);
    float bh = (float)(gh * scale);
    if (bw + 2.f * margin > (float)w || bh + lift + 2.f * edge > (float)h) return -1;
    bho_block *b = &l->b[0];
    memset(b, 0, sizeof *b);
    b->q = BHO_Q_PROMO;
    b->px = px;
    b->max_chars = len;
    b->line_count = 1;
    memcpy(b->lines[0], BHO_PROMO_TEXT, (size_t)len + 1);
    b->w = bw;
    b->h = bh;
    b->x = roundf(((float)w - bw) * 0.5f);
    b->y = (float)h - edge - bh - lift;
    l->n = 1;
    return 0;
}

/* Columns the text draws are limited to (bho_clip). */
static int bho_clip_on;
static float bho_clip_x0, bho_clip_x1;

void bho_clip(float x0, float x1) {
    bho_clip_on = 1;
    bho_clip_x0 = x0 > 0.f ? x0 : 0.f;
    bho_clip_x1 = x1 > bho_clip_x0 ? x1 : bho_clip_x0;
}

void bho_clip_none(void) { bho_clip_on = 0; }

static int bho_fact_scale(int w, int h) {
    int shortside = w < h ? w : h;
    return bho_glyph_scale(shortside, bho_font_height(BHO_FONT_HUD), 1);
}

static float bho_fact_pitch(int scale) {
    return (float)((bho_font_height(BHO_FONT_HUD) + BHO_LINE_GAP + 3) * scale);
}

float bho_fact_lift(int w, int h) {
    if (w < 64 || h < 64) return 0.f;
    int scale = bho_fact_scale(w, h);
    return 2.f * bho_fact_pitch(scale) + (float)(bho_font_height(BHO_FONT_HUD) * scale);
}

float bho_bottom_band(const bho_layout *corners, int w, int h) {
    if (!corners || w < 64 || h < 64) return 0.f;
    float ext = 0.f;
    for (int i = 0; i < corners->n; i++) {
        const bho_block *b = &corners->b[i];
        float e = b->q == BHO_Q_BL ? b->x + b->w : b->q == BHO_Q_BR ? (float)w - b->x : 0.f;
        if (e > ext) ext = e;
    }
    if (ext <= 0.f) return 0.f;
    int px = bho_font_height(BHO_FONT_HUD) * bho_fact_scale(w, h);
    return (float)w - 2.f * (ext + (float)(BHO_BAND_GAP * bho_advance(px, BHO_FONT_HUD)));
}

int bho_fact_layout(bho_layout *l, const char *text, int w, int h, float avail_w) {
    if (!l) return -1;
    l->n = 0;
    if (!text || !*text || w < 64 || h < 64) return -1;
    int shortside = w < h ? w : h;
    int scale = bho_fact_scale(w, h);
    int gh = bho_font_height(BHO_FONT_HUD), gw = bho_font_width(BHO_FONT_HUD);
    int px = gh * scale;
    int adv = bho_advance(px, BHO_FONT_HUD);
    float margin = bho_margin_x(shortside);
    float room = avail_w > 0.f && avail_w < (float)w - 2.f * margin ? avail_w : (float)w - 2.f * margin;
    int maxc = (int)(room / (float)adv);
    if (maxc > BH_CAPTION_MAX) maxc = BH_CAPTION_MAX;
    if (maxc < 12) return -1;
    char lines[2][BH_CAPTION_MAX + 1];
    int len_of[2] = {0, 0};
    const char *p = text;
    int n = 0;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (n >= 2) return -1;
        int len = (int)strlen(p), take = len;
        if (len > maxc) {
            take = maxc;
            while (take > 0 && p[take] != ' ') take--;
            if (take == 0) return -1;
        }
        int e = take;
        while (e > 0 && p[e - 1] == ' ') e--;
        memcpy(lines[n], p, (size_t)e);
        lines[n][e] = 0;
        len_of[n] = e;
        n++;
        p += take;
    }
    if (n == 0) return -1;
    float pitch = bho_fact_pitch(scale);
    float y0 = (float)h - bho_margin_edge(shortside, BHO_BOTTOM) - 2.f * pitch;
    l->font = BHO_FONT_HUD;
    for (int k = 0; k < n; k++) {
        bho_block *b = &l->b[k];
        memset(b, 0, sizeof *b);
        b->q = BHO_Q_PROMO;
        b->px = px;
        b->max_chars = maxc;
        b->line_count = 1;
        memcpy(b->lines[0], lines[k], (size_t)len_of[k] + 1);
        b->w = (float)((len_of[k] - 1) * adv + gw * scale);
        b->h = (float)(gh * scale);
        b->x = roundf(((float)w - b->w) * 0.5f);
        b->y = y0 + (float)k * pitch;
    }
    l->n = n;
    return 0;
}


int bho_marquee_layout(bho_layout *l, const char *label, const char *text, int w, int h,
                       float avail_w, double scroll_chars, float *clip_x0, float *clip_x1,
                       long *cycle_chars) {
    if (!l) return -1;
    l->n = 0;
    if (!label) label = "";
    if (!text || !*text || w < 64 || h < 64) return -1;
    int shortside = w < h ? w : h;
    int scale = bho_fact_scale(w, h);
    int gh = bho_font_height(BHO_FONT_HUD), gw = bho_font_width(BHO_FONT_HUD);
    int px = gh * scale;
    int adv = bho_advance(px, BHO_FONT_HUD);
    float margin = bho_margin_x(shortside);
    float room = avail_w > 0.f && avail_w < (float)w - 2.f * margin ? avail_w : (float)w - 2.f * margin;
    int maxc = (int)(room / (float)adv);
    if (maxc > BH_CAPTION_MAX - 2) maxc = BH_CAPTION_MAX - 2;
    if (maxc < 12) return -1;
    maxc -= 2;  /* one blank cell on each side, clear of the corner blocks */
    room = (float)(maxc * adv);
    float left = roundf(((float)w - room) * 0.5f);
    float pitch = bho_fact_pitch(scale);
    float y = (float)h - bho_margin_edge(shortside, BHO_BOTTOM) - pitch;
    l->font = BHO_FONT_HUD;
    /* Fixed label: "NAME:" and a space, at most half the band. */
    int lc = 0;
    bho_block *lb = &l->b[0];
    memset(lb, 0, sizeof *lb);
    if (*label) {
        int cap = maxc / 2;
        lc = snprintf(lb->lines[0], BH_CAPTION_MAX + 1, "%.*s:", cap - 1, label);
        if (lc > cap) lc = cap;
        lb->q = BHO_Q_PROMO;
        lb->px = px;
        lb->max_chars = lc;
        lb->line_count = 1;
        lb->w = (float)((lc - 1) * adv + gw * scale);
        lb->h = (float)(gh * scale);
        lb->x = left;
        lb->y = y;
        lc++;  /* the space after the colon */
    }
    left += (float)(lc * adv);
    maxc -= lc;
    room = (float)(maxc * adv);
    /* The cycle is a full band of blanks followed by the text, so the text
     * enters from the right edge and the band is empty between loops. */
    long len = (long)strlen(text), cycle = maxc + len;
    if (cycle_chars) *cycle_chars = cycle;
    double pos = fmod(scroll_chars, (double)cycle);
    if (pos < 0) pos += (double)cycle;
    long i0 = (long)floor(pos);
    float frac = (float)(pos - (double)i0);
    bho_block *b = &l->b[1];
    memset(b, 0, sizeof *b);
    int k = 0;
    for (; k < maxc + 2; k++) {
        long c = (i0 + k) % cycle;  /* 0 <= c < maxc + len, so text[c - maxc] is in bounds */
        b->lines[0][k] = c < maxc ? ' ' : text[c - maxc];
    }
    b->lines[0][k] = 0;
    b->q = BHO_Q_PROMO;
    b->px = px;
    b->max_chars = maxc + 2;
    b->line_count = 1;
    b->w = (float)((k - 1) * adv + gw * scale);
    b->h = (float)(gh * scale);
    b->x = left - frac * (float)adv;
    b->y = y;
    if (!*label) l->b[0] = *b;
    l->n = *label ? 2 : 1;
    if (clip_x0) *clip_x0 = left;
    if (clip_x1) *clip_x1 = left + room;
    return 0;
}

float bho_caption_anchor(int w, int h, int promo, int facts) {
    if (w < 1 || h < 1) return 0.f;
    float lift = facts ? bho_fact_lift(w, h) : 0.f;
    if (promo) {
        bho_layout p;
        memset(&p, 0, sizeof p);
        /* promo 2: the line a saved picture carries higher up (bho_mark_place) */
        if (bho_mark_place(&p, w, h, lift, promo, 0) == 0) return p.b[0].y;
    }
    if (facts && w >= 64 && h >= 64) {
        int shortside = w < h ? w : h;
        return (float)h - bho_margin_edge(shortside, BHO_BOTTOM) - 2.f * bho_fact_pitch(bho_fact_scale(w, h));
    }
    return 0.f;
}

void bho_caption_layout(bho_layout *layout, const bho_layout *corners,
                        const bh_object *object, int w, int h)
{
    bho_caption_layout_above(layout, corners, 0.f, object, w, h, NULL);
}

void bho_caption_layout_above(bho_layout *layout, const bho_layout *corners,
                              float anchor_top, const bh_object *object, int w, int h,
                              const char *accuracy_tag)
{
    /* Clear the block storage immediately: the caption block lives at
     * layout->b[0], and on every early return below layout->n is 0 while
     * layout->b[0] must not keep the lines of a previous successful layout. */
    memset(&layout->b[0], 0, sizeof layout->b[0]);
    layout->n = 0;
    layout->font = corners->font;
    int fgh = bho_font_height(layout->font);
    /* Same cell scale as the telemetry corners, so a 4K frame does not get a
     * 1x caption beside 3x corners. */
    int shortside = w < h ? w : h;
    int scale = bho_glyph_scale(shortside, fgh, layout->font == BHO_FONT_HUD);
    int gh = fgh * scale;                       /* glyph height in pixels */
    int adv = bho_advance(gh, layout->font);
    /* The outline pass redraws every glyph one scale step out in 8 directions,
     * so adjacent lines need 2 * scale beyond the plain pitch or their outlines
     * merge: glyph + gap + outline clearance on both sides. */
    int pitch = (fgh + BHO_LINE_GAP + 2) * scale;
    int margin = (int)bho_margin_x(w < h ? w : h);
    int columns = (w - 2 * margin) / adv;
    if (columns > BH_CAPTION_MAX) columns = BH_CAPTION_MAX;
    if (columns < 1) return;

    int longest = 0;
    bho_block b;
    memset(&b, 0, sizeof b);
    b.q = BHO_Q_NONE;
    b.px = gh;
    b.pitch = pitch;
    b.max_chars = columns;
    /* The line buffers are char[BH_CAPTION_MAX + 1]; enforce that at compile
     * time so the NUL write b.lines[i][length] (length <= BH_CAPTION_MAX) can
     * never land one byte past the end. */
    assert(BH_CAPTION_MAX < (int)sizeof(b.lines[0]));
    /* Build the caption text with optional accuracy tag appended. The buffer must
     * accommodate the original caption (up to BH_CAPTION_MAX) plus the tag
     * (" [" + tag + "]") plus a NUL terminator. We use BH_CAPTION_MAX + 64 to
     * leave ample room for any reasonable tag length without truncation. */
    char caption_with_tag[BH_CAPTION_MAX + 64];
    if (accuracy_tag && *accuracy_tag) {
        snprintf(caption_with_tag, sizeof caption_with_tag, "%s [%s]", object->caption, accuracy_tag);
    } else {
        snprintf(caption_with_tag, sizeof caption_with_tag, "%s", object->caption);
    }
    /* The name is wrapped like the description, so a name longer than the
     * frame is shown whole on several lines instead of dropping the caption.
     * `src` always points at the start of the next word. Every copied fragment
     * satisfies 1 <= length <= columns <= BH_CAPTION_MAX, so the NUL write
     * lands inside the buffer. A word longer than the line is truncated and
     * its remainder skipped. `length` is always >= 1 and `src` advances by at
     * least one character per iteration, so the loop terminates. Every early
     * return leaves layout->n == 0 and layout->b[0] cleared. */
    const char *parts[2] = {object->name, caption_with_tag};
    const char *src = parts[0];
    for (int part = 0; part < 2; part++) {
        src = parts[part];
        while (*src && b.line_count < 6) {
            int length = (int)strlen(src);
            if (length > columns) {
                length = columns;
                while (length > 0 && src[length] != ' ') length--;
            }
            if (length <= 0) length = columns;
            memcpy(b.lines[b.line_count], src, (size_t)length);
            b.lines[b.line_count][length] = 0;
            b.line_count++;
            if (length > longest) longest = length;
            const char *next = src + length;
            while (*next && *next != ' ') next++;
            if (*next == ' ') next++;
            src = next;
        }
        if (*src) return; /* did not fit in six lines */
    }
    if (b.line_count < 1) return;

    float top = bho_margin_edge(w < h ? w : h, BHO_TOP);
    float bottom = (float)h - bho_margin_edge(w < h ? w : h, BHO_BOTTOM);
    /* Bottom-anchor one line pitch above the promo/fact stack. */
    if (anchor_top > 0.f && anchor_top - pitch < bottom) bottom = anchor_top - pitch;
    for (int i = 0; i < corners->n; i++) {
        const bho_block *corner = &corners->b[i];
        if (corner->q == BHO_Q_TL || corner->q == BHO_Q_TR)
            top = fmaxf(top, corner->y + corner->h + pitch);
        else if (corner->q == BHO_Q_BL || corner->q == BHO_Q_BR)
            bottom = fminf(bottom, corner->y - pitch);
        /* BHO_Q_NONE or an unknown quadrant is never a frame corner: skip it. */
    }
    b.h = (b.line_count - 1) * pitch + gh;
    if (bottom - top < b.h) {
        /* Do not leave a previous layout's block in layout->b[0]: clear the
         * block storage together with layout->n so an empty result never
         * exposes stale lines from an earlier call. */
        memset(&layout->b[0], 0, sizeof layout->b[0]);
        return;
    }
    b.w = (longest - 1) * adv + bho_font_width(layout->font) * scale;
    b.x = floorf((w - b.w) / 2);
    b.y = floorf(bottom - b.h);
    layout->b[0] = b;
    layout->n = 1;
}

/* ---- automatic ink selection ------------------------------------------
 * The text sits on whatever the scene rendered behind each corner, so the
 * ink is chosen per corner from the measured background luminance. Two
 * inks: the dim amber for dark backgrounds, a near-black in the same hue
 * family for bright ones. The choice is the WCAG relative-luminance
 * contrast ratio with a target of BHO_CONTRAST_TARGET, hysteresis of
 * BHO_CONTRAST_HYST and an exponential moving average with time constant
 * BHO_CONTRAST_TAU, so the text never flickers between colours. */

float bho_rel_luminance(float r, float g, float b) {
    /* Linearise each channel, then weight. Inputs are display-referred
     * sRGB in 0..1; out-of-range samples are clamped by the caller. */
    float lin[3];
    const float c[3] = {r, g, b};
    for (int i = 0; i < 3; i++) {
        float v = c[i] < 0.f ? 0.f : (c[i] > 1.f ? 1.f : c[i]);
        lin[i] = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    }
    return 0.2126f * lin[0] + 0.7152f * lin[1] + 0.0722f * lin[2];
}

float bho_contrast_ratio(float l1, float l2) {
    float hi = l1 > l2 ? l1 : l2, lo = l1 < l2 ? l1 : l2;
    return (hi + 0.05f) / (lo + 0.05f);
}

/* Relative luminances of the two inks, computed from the #defines so the
 * choice can never drift from the drawn colour. */
static float bho_amber_lum(void) {
    return bho_rel_luminance(BHO_COLOR_R, BHO_COLOR_G, BHO_COLOR_B);
}

static float bho_dark_lum(void) {
    return bho_rel_luminance(BHO_DARK_R, BHO_DARK_G, BHO_DARK_B);
}

int bho_pick_ink(float bg) {
    float c_amber = bho_contrast_ratio(bg, bho_amber_lum());
    float c_dark = bho_contrast_ratio(bg, bho_dark_lum());
    int amber_ok = c_amber >= BHO_CONTRAST_TARGET;
    int dark_ok = c_dark >= BHO_CONTRAST_TARGET;
    if (amber_ok != dark_ok) return dark_ok ? 1 : 0;
    /* Both reach the target (a mid grey) or neither does (the target is
     * unreachable from both sides): take the higher ratio either way. */
    return c_dark > c_amber ? 1 : 0;
}

void bho_contrast_reset(bho_ink *ink) {
    if (!ink) return;
    ink->avg = 0.f;
    ink->dark = 0;
    ink->valid = 0;
}

void bho_contrast_reset_all(bho_ink inks[BHO_QINKS]) {
    if (!inks) return;
    for (int q = 0; q < BHO_QINKS; q++) bho_contrast_reset(&inks[q]);
}

float bho_grid_luminance(const unsigned char *rgba,int w,int h) {
    if(!rgba||w<=0||h<=0)return -1.f;
    int nx=w<8?w:8, ny=h<8?h:8;
    double sum=0;
    for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
        size_t x=(size_t)(2*i+1)*w/(2*nx), y=(size_t)(2*j+1)*h/(2*ny);
        const unsigned char *p=rgba+4*(y*w+x);
        sum+=bho_rel_luminance(p[0]/255.f,p[1]/255.f,p[2]/255.f);
    }
    return (float)(sum/(nx*ny));
}

float bho_grid_peak(const unsigned char *rgba,int w,int h) {
    if(!rgba||w<=0||h<=0)return -1.f;
    int nx=w<8?w:8, ny=h<8?h:8, n=nx*ny;
    float v[64];
    int k=0;
    for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
        size_t x=(size_t)(2*i+1)*w/(2*nx), y=(size_t)(2*j+1)*h/(2*ny);
        const unsigned char *p=rgba+4*(y*w+x);
        v[k++]=bho_rel_luminance(p[0]/255.f,p[1]/255.f,p[2]/255.f);
    }
    for(int a=1;a<n;a++){float t=v[a];int b=a-1;while(b>=0&&v[b]<t){v[b+1]=v[b];b--;}v[b+1]=t;}
    int top=n/4>0?n/4:1;
    double sum=0;
    for(int a=0;a<top;a++)sum+=v[a];
    return (float)(sum/top);
}

int bho_contrast_tick(int *init, double *last, double bt, float *dt_out) {
    if (!init || !last) return 0;
    if (!(bt >= 0.0) || !isfinite(bt)) return 0; /* NaN / negative: no sample */
    if (!*init || bt < *last) {
        /* First sample, or the scene time jumped backward (loop, reset,
         * capture): resync and feed the nominal cadence, never stall. */
        *init = 1;
        *last = bt;
        if (dt_out) *dt_out = BHO_CONTRAST_DT;
        return 1;
    }
    if (bt - *last < BHO_CONTRAST_DT) return 0;
    float dt = (float)fmin(bt - *last, 4.0 * BHO_CONTRAST_DT);
    *last = bt;
    if (dt_out) *dt_out = dt;
    return 1;
}

float bho_plate_alpha(const bho_ink *ink) {
    if (!ink || !ink->valid) return 0.f;
    float c = bho_contrast_ratio(ink->avg, ink->dark ? bho_dark_lum() : bho_amber_lum());
    float a = (BHO_CONTRAST_TARGET + 1.0f - c) / 3.0f;
    if (!(a > 0.f)) return 0.f;
    if (a > 1.f) a = 1.f;
    return a * 0.6f;
}

int bho_contrast_feed(bho_ink *ink, float measured, float dt) {
    if (!ink) return 0;
    if (!(measured >= 0.f)) measured = 0.f; /* NaN clamps to black */
    if (measured > 1.f) measured = 1.f;
    if (dt <= 0.f || !isfinite(dt)) dt = BHO_CONTRAST_DT;
    if (!ink->valid) {
        ink->avg = measured;
        ink->valid = 1;
        ink->dark = bho_pick_ink(measured);
        return ink->dark;
    }
    /* Exponential moving average: alpha = 1 - exp(-dt/tau). A 1 s time
     * constant at the 0.5 s sampling cadence moves the average about 40%
     * of the way to each sample, so one bright frame cannot flip the ink. */
    float alpha = 1.f - expf(-dt / BHO_CONTRAST_TAU);
    if (alpha < 0.f) alpha = 0.f;
    if (alpha > 1.f) alpha = 1.f;
    ink->avg += alpha * (measured - ink->avg);
    if (ink->avg < 0.f) ink->avg = 0.f;
    if (ink->avg > 1.f) ink->avg = 1.f;
    /* Hysteresis: switch only when the other ink beats the current one by
     * BHO_CONTRAST_HYST, so a background hovering at the threshold holds
     * its ink instead of toggling every sample. */
    float c_cur = bho_contrast_ratio(ink->avg, ink->dark ? bho_dark_lum() : bho_amber_lum());
    float c_other = bho_contrast_ratio(ink->avg, ink->dark ? bho_amber_lum() : bho_dark_lum());
    if (c_other >= BHO_CONTRAST_TARGET && c_other >= c_cur * BHO_CONTRAST_HYST)
        ink->dark = !ink->dark;
    else if (c_cur < BHO_CONTRAST_TARGET && c_other > c_cur * BHO_CONTRAST_HYST)
        ink->dark = !ink->dark;
    return ink->dark;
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
    "uniform vec4 cell_pitch;\n" /* atlas cell pitch, atlas columns, atlas row pitch, glyph count */
    "out vec2 uv;\n"
    "void main(){\n"
    "  vec2 px = cell + corner * cell_size * glyph_scale;\n"
    "  gl_Position = vec4(px.x / size.x * 2.0 - 1.0, 1.0 - px.y / size.y * 2.0, 0.0, 1.0);\n"
    "  float col = mod(glyph, cell_pitch.y);\n"
    "  float row = floor(glyph / cell_pitch.y);\n"
    "  vec2 origin = vec2(col * cell_pitch.x, row * cell_pitch.z);\n"
    /* ceil(glyph_count / columns): the atlas row count, taken from the
     * uniform (BHO_NGLYPHS) instead of a hardcoded 96 so a font with a
     * different glyph count cannot sample past the atlas. */
    "  uv = (origin + corner * cell_size) /\n"
    "       vec2(cell_pitch.x * cell_pitch.y, cell_pitch.z * ceil(cell_pitch.w / cell_pitch.y));\n"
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

/* One instanced pass with the given ink colour. The caller holds the saved
 * GL state and the bound VAO/program; this only uploads and draws. */
static void bho_draw_pass(bho_inst *inst, size_t n, int h, float cr, float cg, float cb) {
    if (!n) return;
    glBindBuffer(GL_ARRAY_BUFFER, bho_instances);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof *inst), inst, GL_STREAM_DRAW);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(bho_inst), (const void *)0);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(bho_inst), (const void *)(2 * sizeof(float)));
    glVertexAttribDivisor(1, 1);
    glVertexAttribDivisor(2, 1);
    glUniform4f(bho_u_color, cr, cg, cb, BHO_COLOR_A);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_DEPTH_TEST);
    if (bho_clip_on) {
        int x0 = (int)ceilf(bho_clip_x0), x1 = (int)floorf(bho_clip_x1);
        glEnable(GL_SCISSOR_TEST);
        glScissor(x0, 0, x1 > x0 ? x1 - x0 : 0, h);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)n);
    glVertexAttribDivisor(1, 0);
    glVertexAttribDivisor(2, 0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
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
    /* A -1 here means the uniform was renamed, removed from the shader, or
     * optimized away; the draw would then silently use the default value.
     * The overlay has no fallback visual, so treat it as a failed init and
     * let the caller skip the pass instead of drawing wrong glyphs. */
    if (bho_u_cell < 0 || bho_u_size < 0 || bho_u_scale < 0 ||
        bho_u_xf < 0 || bho_u_tex < 0 || bho_u_color < 0) {
        goto fail;
    }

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
#endif /* NCZ_GLES3_BUILD GL helpers */

void bho_release(void) {
#ifdef NCZ_GLES3_BUILD
    if (bho_vbo) glDeleteBuffers(1, &bho_vbo);
    if (bho_instances) glDeleteBuffers(1, &bho_instances);
    if (bho_vao) glDeleteVertexArrays(1, &bho_vao);
    if (bho_prog) glDeleteProgram(bho_prog);
    glDeleteTextures(2, bho_tex);
    bho_tex[0] = bho_tex[1] = 0;
    bho_instances = bho_vbo = bho_vao = bho_prog = 0;
    bho_state = 0;
#else
    /* Built without a GL context: nothing to release. */
    (void)0;
#endif
}

void bho_draw(const bho_layout *l, int w, int h) {
    bho_draw_ink(l, w, h, NULL);
}

void bho_draw_ink(const bho_layout *l, int w, int h, const int dark[BHO_QINKS]) {
#ifdef NCZ_GLES3_BUILD
    if (!l || l->n == 0 || w <= 0 || h <= 0) return;

    int font = l->font == BHO_FONT_CLASSIC ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
    /* Group the cells by ink so each ink is one instanced pass with its own
     * uniform colour. The corner of a cell comes from its block's quadrant;
     * a NULL table (bho_draw) is all amber. */
    size_t counts[2] = {0, 0};
    for (int i = 0; i < l->n; i++) {
        const bho_block *b = &l->b[i];
        int is_dark = (dark && b->q >= 0 && b->q < BHO_QINKS) ? !!dark[b->q] : 0;
        for (int line = 0; line < b->line_count; line++)
            for (const char *c = b->lines[line]; *c; c++)
                if (*c > ' ') counts[is_dark]++;
    }
    size_t cap = counts[0] + counts[1];
    if (!cap) return;
    bho_inst *inst = malloc(cap * sizeof *inst);
    if (!inst) return;
    size_t off_dark = counts[0];
    size_t fill[2] = {0, off_dark};
    for (int i = 0; i < l->n; i++) {
        const bho_block *b = &l->b[i];
        int is_dark = (dark && b->q >= 0 && b->q < BHO_QINKS) ? !!dark[b->q] : 0;
        int adv = bho_advance(b->px, font), pitch = b->pitch > 0 ? b->pitch : (bho_font_height(font) + BHO_LINE_GAP) * bho_scale(b->px, font);
        for (int line = 0; line < b->line_count; line++) {
            const char *t = b->lines[line];
            for (int k = 0; t[k]; k++) {
                if (t[k] <= ' ') continue;
                bho_inst *d = &inst[fill[is_dark]++];
                d->cell[0] = b->x + (float)(k * adv);
                d->cell[1] = b->y + (float)(line * pitch);
                d->glyph = (float)((unsigned char)t[k] - 0x20);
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

    GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint prev_box[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_SCISSOR_BOX, prev_box);

    if (!bho_init()) goto restore;

    if (prev_cull) glDisable(GL_CULL_FACE);
    glUseProgram(bho_prog);
    glBindVertexArray(bho_vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, bho_tex[font]);
    glUniform1i(bho_u_tex, 0);
    glUniform2f(bho_u_cell, bho_font_width(font), bho_font_height(font));
    glUniform2f(bho_u_size, (float)w, (float)h);
    glUniform1f(bho_u_scale, (float)bho_scale(l->b[0].px, font));
    glUniform4f(bho_u_xf, (float)(BHO_GLYPH_W + BHO_ATLAS_PAD),
                (float)BHO_ATLAS_COLS, (float)(BHO_GLYPH_H + BHO_ATLAS_PAD),
                (float)BHO_NGLYPHS);
    bho_draw_pass(inst, counts[0], h, BHO_COLOR_R, BHO_COLOR_G, BHO_COLOR_B);
    bho_draw_pass(inst + off_dark, counts[1], h, BHO_DARK_R, BHO_DARK_G, BHO_DARK_B);

    /* Restore. */
restore:
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_bo);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active);
    if (prev_cull) glEnable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);
    glScissor(prev_box[0], prev_box[1], prev_box[2], prev_box[3]);
    glUseProgram((GLuint)prev_prog);
    glBlendEquationSeparate((GLenum)prev_eq, (GLenum)prev_eq_a);
    glBlendFuncSeparate((GLenum)prev_src, (GLenum)prev_dst, (GLenum)prev_src_a, (GLenum)prev_dst_a);
    if (!prev_blend) glDisable(GL_BLEND);
    if (prev_depth) glEnable(GL_DEPTH_TEST);
    free(inst);
#else
    /* Built without a GL context (the CPU-only layout test): nothing to draw. */
    (void)l;
    (void)w;
    (void)h;
    (void)dark;
#endif
}
