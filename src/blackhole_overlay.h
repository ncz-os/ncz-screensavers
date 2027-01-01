/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_overlay.h - the Black Hole telemetry overlay.
 *
 * Four small monospace readouts in the four corners of the frame, drawn by the
 * engine itself in its own GL context as the FINAL pass after the scene (so
 * bloom and tone mapping never touch the text). This replaces the deprecated
 * separate GTK4 intro card process: a second client fighting the saver for the
 * screen, which usually never showed at all.
 *
 *   TOP-LEFT     encounter  object class, seed (hex), flyby name, palette
 *   TOP-RIGHT    geometry   periapsis (R_s), inclination (deg), spin
 *   BOTTOM-LEFT  render     GPU class + renderer, render size, fps, pace level
 *   BOTTOM-RIGHT clock      scene time mm:ss, time to the next re-roll,
 *                           camera distance (R_s)
 *
 * Rules, all enforced here so they are testable without a GPU:
 *   - Only values the engine actually resolved are shown. An unavailable value
 *     is OMITTED, never printed as "-". Normalised art knobs (the per-launch
 *     radius, temperature and density) are never presented as physical units.
 *   - Text is small monospace, dim amber phosphor at alpha about 0.7, with a
 *     margin of BHO_MARGIN_FRAC of the short side, scaled by the short side
 *     with integer texels; HUD is never smaller than BHO_MIN_PX and classic
 *     never smaller than BHO_CLASSIC_H pixels.
 *   - Lines are truncated to a maximum width, and numeric fields are only
 *     recomposed a few times a second (bho_refresh_slot) so they do not
 *     shimmer.
 *   - A corner never composes more than BHO_MAX_LINES lines. The bound is
 *     enforced on EVERY append (bho_line in blackhole_overlay.c), not on the
 *     last one, so adding a field to a corner drops the overflow instead of
 *     writing past bho_block.lines. Two corners already fill all four lines
 *     (encounter and render), so this is a live constraint, not spare room.
 *
 * The glyphs are a compiled-in bitmap font (bho_glyphs): no run-time font
 * loading, no new dependency.
 *
 * The layout and composition are pure C on floats and strings, so
 * tests/test_blackhole_overlay.c runs them without GL.
 */
#ifndef BLACKHOLE_OVERLAY_H
#define BLACKHOLE_OVERLAY_H

#include <stddef.h>
#include "blackhole_objects.h"

/* Corners. BHO_Q_* index bho_layout.b; BHO_Q_NONE means "no block yet". */
enum { BHO_Q_TL = 0, BHO_Q_TR = 1, BHO_Q_BL = 2, BHO_Q_BR = 3, BHO_QCORNERS = 4, BHO_Q_PROMO = 4, BHO_QINKS = 5, BHO_Q_NONE = -1 };

/* The promo line: a larger bottom-centre readout drawn as its own layout so it
 * stays on whether or not the telemetry corners are. */
#define BHO_PROMO_TEXT "www.ncz-os.com"
#define BHO_PROMO_SCALE 2

/* Margin from the frame edge, as a fraction of the SHORT side (about 3%). */
#define BHO_MARGIN_FRAC 0.03f

/* The least distance, in pixels of the frame the text is drawn on, from the
 * left and right edges and from the top and bottom ones: a screen's notch,
 * rounded corners or a television's overscan. 0 keeps the plain margin. */
void bho_safe_area(float inset_x, float inset_y);
/* The same, one edge at a time: controls that lie over one side of the picture. */
void bho_safe_edges(float left, float top, float right, float bottom);
/* For a host whose edges are in screen pixels while text may be drawn on a
 * smaller surface: the screen's short side, so the edges scale with it. */
void bho_safe_screen(float shortside);
/* The host has its own controls over the picture: where the readouts cannot be
 * laid out clear of the edges above, they are left out rather than drawn under. */
void bho_host_cover(int on);
int bho_host_covered(void);
enum { BHO_LEFT, BHO_TOP, BHO_RIGHT, BHO_BOTTOM };
float bho_margin_edge(int shortside, int edge);
float bho_margin_x(int shortside);
float bho_margin_y(int shortside);
/* Smallest HUD cell height in pixels. Classic retains its native 8px floor. */
#define BHO_MIN_PX BHO_CELL_H
/* Glyph box: the default atlas cell is 7 x 11 texels and the cell is drawn as an
 * integer multiple of the texture texel, so the size below is exact. */
#define BHO_CELL_W 7
#define BHO_CELL_H 11
#define BHO_CLASSIC_W 5
#define BHO_CLASSIC_H 8
enum { BHO_FONT_HUD = 0, BHO_FONT_CLASSIC = 1 };
int bho_font_width(int font);
int bho_font_height(int font);
const unsigned int *bho_font_atlas(int font);
int bho_font_texel(int font, int g, int col, int row);
/* Line pitch and line length limits. */
#define BHO_LINE_GAP 1
#define BHO_MAX_LINES 4
/* Storage per block: the caption block may wrap a long name plus the description. */
#define BHO_BLOCK_LINES 8
#define BHO_MAX_CHARS 26
/* Numeric fields are recomposed at most this many times a second. */
#define BHO_REFRESH_HZ 4

/* Atlas metrics (bho_glyphs.c). Rows are 32-bit big-endian packed, one per
 * glyph row; bit (28 - column) is set where a texel is lit. */
#define BHO_NGLYPHS 96
#define BHO_GLYPH_W BHO_CELL_W
#define BHO_GLYPH_H BHO_CELL_H

/* Phosphor: a dim amber at alpha 0.7, premultiplied. */
#define BHO_COLOR_R 1.0f
#define BHO_COLOR_G 0.69f
#define BHO_COLOR_B 0.25f
#define BHO_COLOR_A 0.7f

/* Contrast ink: a near-black in the same hue family, for bright backgrounds.
 * The text colour is chosen per corner (see bho_contrast below); the dark
 * ink carries the same alpha so the blend behaviour never changes. */
#define BHO_DARK_R 0.10f
#define BHO_DARK_G 0.07f
#define BHO_DARK_B 0.03f

/* Automatic ink selection (bho_contrast_*). The overlay samples the mean
 * relative luminance (0..1) behind each corner and picks whichever ink
 * reaches the WCAG target contrast first:
 *
 *   BHO_CONTRAST_TARGET = 4.5  WCAG AA contrast ratio for the chosen ink
 *                              against the measured background. When neither
 *                              ink reaches it, the higher of the two wins.
 *   BHO_CONTRAST_HYST   = 1.6  hysteresis: a switch needs the other ink to
 *                              beat the current one by this factor, so a
 *                              background hovering at the threshold cannot
 *                              make the text flicker between colours.
 *   BHO_CONTRAST_TAU    = 1.0s time constant of the exponential moving
 *                              average over the measured luminance. The
 *                              caller feeds one sample about every
 *                              BHO_CONTRAST_DT seconds; a single bright
 *                              frame moves the average only a little, so a
 *                              flash cannot flip the ink for one frame.
 *   BHO_CONTRAST_DT     = 0.5s nominal cadence of the background samples.
 *                              The GL side re-reads about twice a second
 *                              (not every frame: no per-frame readback
 *                              stall); matching the smoother to the sampler
 *                              keeps the time constant honest.
 */
#define BHO_CONTRAST_TARGET 4.5f
#define BHO_CONTRAST_HYST 1.6f
#define BHO_CONTRAST_TAU 1.0f
#define BHO_CONTRAST_DT 0.5f

/* One corner's ink state. A corner decides independently of the others:
 * avg is that corner's smoothed background luminance, dark is nonzero when
 * the dark ink is in use. */
typedef struct {
    float avg;  /* smoothed mean background luminance, 0..1 */
    int dark;   /* 0 = amber ink, 1 = dark ink */
    int valid;  /* nonzero once a sample has been fed */
} bho_ink;

/* Relative luminance (0..1) of an sRGB triple in 0..1. The overlay measures
 * display-referred pixels, so the sRGB transfer applies. */
float bho_rel_luminance(float r, float g, float b);

/* WCAG contrast ratio of two relative luminances (order-independent). */
float bho_contrast_ratio(float l1, float l2);

/* Amber (0) or dark (1): which ink the luminance alone would pick. Pure
 * function of the background: the contrast target with a best-of-two
 * fallback, no state. */
int bho_pick_ink(float bg);

/* Feed one background sample for a corner. Clamps the measurement to 0..1,
 * advances the exponential moving average (dt <= 0 uses BHO_CONTRAST_DT),
 * then switches the ink only when the other ink beats the current one by
 * BHO_CONTRAST_HYST. Returns the ink after the update (0 amber, 1 dark).
 * The first sample seeds the average and picks the ink outright. */
int bho_contrast_feed(bho_ink *ink, float measured, float dt);

/* Opacity (0..0.6) of a backing plate for text drawn in this corner's ink: 0 when
 * the ink reaches the contrast target with margin, rising smoothly as it falls
 * short, so mid-tone backgrounds get a dark (or, for dark ink, light) plate. */
float bho_plate_alpha(const bho_ink *ink);

/* Reset a corner to the power-on state: amber ink, no samples yet. */
void bho_contrast_reset(bho_ink *ink);

/* Reset all four corners. */
void bho_contrast_reset_all(bho_ink inks[BHO_QINKS]);

/* Mean luminance at the centres of up to 8 by 8 equal cells. */
float bho_grid_luminance(const unsigned char *rgba,int w,int h);

/* Mean luminance of the brightest quarter of the same cells: what the worst
 * part of a text run sits on. */
float bho_grid_peak(const unsigned char *rgba,int w,int h);

/* Sample cadence gate: nonzero when a background sample is due at scene
 * time bt, 0 when the caller should keep the current ink. Owns the
 * last-sample state (*init nonzero once a sample time is on record, *last
 * the scene time of the last sample): on due it advances *last to bt and
 * writes the clamped feed interval to *dt_out (BHO_CONTRAST_DT for the
 * first sample and after a backward scene-time jump, otherwise bt - *last
 * capped at 4 * BHO_CONTRAST_DT so a tabbed-away gap cannot jump the
 * average). A backward jump (loop, reset, capture: bt < *last) resyncs
 * instead of stalling until bt catches up. Pure C, no GL. */
int bho_contrast_tick(int *init, double *last, double bt, float *dt_out);

/* Everything the overlay may say, already resolved by the engine. A field
 * with has_* = 0 (or an empty string) is omitted. Normalised art knobs are
 * deliberately absent: the engine cannot state them in physical units. */
typedef struct {
    int font;                 /* BHO_FONT_*, zero selects HUD */
    double mass, rs_km, tg;
    int no_horizon; /* nothing on screen has a horizon to give a width for */
    /* Several holes on screen (0 or 1 = one): mass is their total, rs_km and
     * tg belong to the heaviest; holes_equal when the two heaviest match. */
    int holes, holes_equal;
    int mass_is_remnant;      /* 1: the mass is a merger remnant, not a pair total */
    float shadow_deg, lens_boost;
    char mass_note[48];       /* set when mass is 0: a published range, or that none exists */
    char mass_estimate[48];   /* then: the newest published estimate, with its kind and year */
    char obj_class[16];        /* "single", "binary", ... (empty = unknown) */
    char obj_name[48];         /* catalog object shown (empty = none) */
    int edge_only;             /* the renderer draws a disk edge but no spin */
    char mass_basis[16];       /* catalog confidence of the mass, or "illustrative" */
    char spin_basis[8];        /* "set", "est" (catalog) or "drawn" (seeded), "model" (fallback) */
    double obj_distance_pc;    /* 0 = unknown */
    double obj_redshift;       /* used when the distance is unknown; 0 = unknown */
    double sim_s;              /* physical time the disk motion has covered; < 0 = not shown */
    double time_rate;          /* physical seconds per real second */
    unsigned long seed;
    int seed_set;
    char encounter[48],phase[48];
    const char *phase_id;
    double phase_value, phase_period;
    char flyby[16];            /* resolved camera path name */
    int infall_cap;
    float beam_uas;
    char palette[16];          /* resolved palette name */
    int has_periapsis;
    float periapsis_rs;
    float traj_e;              /* flight camera path eccentricity (Kepler hyperbola), 0 = none */
    int has_inclination;
    float inclination_deg;
    int has_observer;
    float isco_rs, disk_edge_rs;
    int flow_on, has_disk;
    float lapse, redshift, horizon_px, shadow_px, shadow_height_px;
    int has_spin;
    float spin;                /* dimensionless a/M */
    /* When set, up to four lines each for the top right and bottom right
     * corners, in place of the black hole figures. */
    const char *const (*notes)[4];
    char heat[24], render_style[24];
    char gpu_class[16];        /* "weak", "mid", "strong" */
    char renderer[96];         /* GL_RENDERER, shortened on display */
    int render_w, render_h;
    int has_fps;
    float fps;                 /* measured over the last second */
    float pace_level;          /* 0..1 adaptive ray-step level */
    int promo_visible;
    float scene_time_s;        /* mm:ss, from the scene clock */
    float reroll_s;            /* seconds to the next re-roll; < 0 = none */
    int has_camera;
    float camera_rs;
} bho_fields;

/* One corner's composed block. x, y, w, h are in frame pixels with y measured
 * DOWN from the top-left corner of the frame (the draw flips for GL). */
typedef struct {
    int q;
    float x, y, w, h;
    int px;                    /* cell height in pixels, a multiple of native height */
    int line_count;
    char lines[BHO_BLOCK_LINES][BH_CAPTION_MAX + 1];
    int max_chars;             /* the truncation width this block was given */
    int pitch;                 /* line pitch in pixels; 0 = (cell height + BHO_LINE_GAP) * scale */
} bho_block;

typedef struct {
    int n;
    int font;
    bho_block b[BHO_QINKS];
} bho_layout;

/* Compose and place the corners for a render of w x h pixels. Returns 0 on
 * success, -1 (and a layout with n = 0) for a frame that cannot hold text. */
int bho_layout_build(bho_layout *l, const bho_fields *f, int w, int h);
/* Caption with no promo/fact stack to clear (anchor at the bottom margin). */
void bho_caption_layout(bho_layout *layout, const bho_layout *corners,
                        const bh_object *object, int w, int h);
/* Lay the object caption out horizontally centred and bottom-anchored one line
 * pitch above anchor_top, the top y of the lowest block already drawn above the
 * bottom margin (promo, or the facts block when no promo). anchor_top <= 0
 * means nothing is drawn there and the bottom margin is the anchor. The corner
 * blocks are an extra bound. layout->n == 0 when the caption does not fit.
 * accuracy_tag (optional, NULL or "") is appended to the caption text when
 * non-empty, e.g. " [ray-traced Kerr]". NULL leaves non-Kerr metrics
 * (including Schwarzschild) unqualified. */
void bho_caption_layout_above(bho_layout *layout, const bho_layout *corners,
                              float anchor_top, const bh_object *object, int w, int h,
                              const char *accuracy_tag);
/* Top y of the stack of promo/fact blocks that bh_draw_promo draws for this
 * frame (0 when neither is drawn), computed from the same layout calls. */
float bho_caption_anchor(int w, int h, int promo, int facts);

/* Compose the promo line alone, centred above the bottom margin at
 * BHO_PROMO_SCALE times the telemetry cell size. Returns 0 on success, -1 (n = 0)
 * for a frame too small to hold it. Pure C, no GL. */
int bho_promo_build(bho_layout *l, int w, int h);

/* The same, raised by lift pixels so a fact block can sit beneath it. */
int bho_promo_build_lift(bho_layout *l, int w, int h, float lift);
/* Where the website line stands in this frame. mode 2: a picture saved on an
 * upright phone, the line above the lock screen's buttons; beside: the styled
 * readouts are on, and an upright frame keeps the line to the right. */
/* Pixels the classic bottom corners stand above the bottom margin. */
void bho_foot_reserve(float pixels);
int bho_mark_place(bho_layout *l, int w, int h, float lift, int mode, int beside);
/* Pixels the readouts leave free above the bottom margin, so that none of them
 * stands where the website line does. 0 with no line. */
float bho_mark_reserve(int w, int h, float lift, int mode);

/* Pixels the promo line is raised to leave room for a two-line fact block. */
float bho_fact_lift(int w, int h);

/* Blank characters between a bottom corner block and the fact lines. */
#define BHO_BAND_GAP 2
/* Width in pixels, centred, that is free for the fact lines between the bottom
 * corner blocks, with BHO_BAND_GAP characters of air on each side at the glyph
 * scale of this frame. <= 0 when nothing is free or there is no bottom block. */
float bho_bottom_band(const bho_layout *corners, int w, int h);

/* Wrap one fact into at most two centred lines at the bottom margin. Returns
 * 0 on success, -1 (n = 0) when the text does not fit two lines of avail_w
 * pixels (avail_w <= 0 means the full frame width less the margins). */
int bho_fact_layout(bho_layout *l, const char *text, int w, int h, float avail_w);

/* The object marquee on the lower fact line: b[0] is `label` (the object's
 * name, fixed at the left of the band), b[1] is `text` scrolling right to
 * left in the rest of the band. scroll_chars is how far the text has moved,
 * in characters (fractional); it enters from the right and starts again after
 * its last character leaves. *clip_x0 and *clip_x1 receive the scrolling
 * part (frame pixels, x); the caller clips b[1] to it. Returns 0 on success,
 * -1 when the frame is too small. */
int bho_marquee_layout(bho_layout *l, const char *label, const char *text, int w, int h,
                       float avail_w, double scroll_chars, float *clip_x0, float *clip_x1,
                       long *cycle_chars);

/* The quantised value-update slot of a scene time: numeric fields refresh
 * once per slot (BHO_REFRESH_HZ per second), so within a slot the composed
 * text is stable. */
int bho_refresh_slot(double t);

/* Whole-number glyph scale of the readouts for a frame whose short side is this. */
int bho_glyph_scale(int shortside, int gh, int round_nearest);

/* "m:ss" of a non-negative number of seconds (mm:ss beyond an hour, minutes
 * are not wrapped); a negative value clamps to 0:00. */
void bho_format_mmss(char *out, size_t n, double seconds);

/* Shorten "Mesa Intel(R) UHD Graphics 630 (CFL GT2)" to the name of the GPU,
 * without driver details, and to something that fits a corner line. Pure
 * string work, exposed for the layout test. */
void bho_short_renderer(char *out, size_t n, const char *renderer, int max_chars);

/* Draw a laid-out overlay into the CURRENT framebuffer, at frame size
 * w x h. Draws only when the caller has resolved the `telemetry` toggle on,
 * and bho_draw() is a no-op for an empty layout. The alpha is blended over
 * the picture; the blend state is saved and restored, and nothing outside the
 * corner rectangles is written. */
void bho_draw(const bho_layout *l, int w, int h);

/* Draw with a per-corner ink: dark[q] nonzero draws corner q in the dark
 * ink, zero draws it in amber. NULL is the same as all-amber (bho_draw).
 * The alpha and the blend-state save/restore are unchanged. */
void bho_draw_ink(const bho_layout *l, int w, int h, const int dark[BHO_QINKS]);

/* Limit the following draws to the columns x0 to x1 (frame pixels) until
 * bho_clip_none(). The draw calls ignore a scissor box left by the caller, so
 * this is the only way to clip text. */
void bho_clip(float x0, float x1);
void bho_clip_none(void);

/* Release the GL objects bho_draw created (safe to call at any time). */
void bho_release(void);

/* The compiled-in bitmap font (bho_glyphs.c): BHO_NGLYPHS cells of
 * BHO_GLYPH_W x BHO_GLYPH_H, rows packed as described above, covering ASCII
 * 0x20..0x7f. */
const unsigned int *bho_glyph_atlas(void);
/* Lit texel (col, row) of glyph set index g, 0 or 1. */
int bho_glyph_texel(int g, int col, int row);

#endif
