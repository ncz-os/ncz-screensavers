/* SPDX-License-Identifier: Apache-2.0 */
/* Overlay parts of the burst scenes and the wormhole for gles3_blackhole.c:
 * the scale marker and the telemetry fields that mean something without a
 * black hole. Included once, after the plate and text helpers. */
#ifndef BH_EXOTIC_BURSTS_OVERLAY_H
#define BH_EXOTIC_BURSTS_OVERLAY_H

/* The marker of these scenes. Returns 1 when the scene is one of them, so the
 * marker of the black hole is not drawn. */
static int bhb_draw_mark(const State *s, int w, int h) {
    BhbMark m;
    if (!bhb_scene(g_b.sc.scene)) return 0;
    if (!g_b.scale_reference || w < 64 || h < 64 || s->sf.fade < .5f ||
        !bhb_mark(&g_b.sc, s->sf.gw2[0], (long)s->sf.scn[0], s->v[1], &m)) return 1;
    static const float amber[3] = {1.f, .78f, .36f}, ice[3] = {.72f, .95f, 1.f}, black[3] = {0.f, 0.f, 0.f};
    int font = !strcmp(ncz_opts_get(&g_o, "telemetry-font"), "classic") ? BHO_FONT_CLASSIC : BHO_FONT_HUD;
    int lo = w < h ? w : h, fh = bho_font_height(font), fw = bho_font_width(font);
    int sc = bho_glyph_scale(lo, fh, font == BHO_FONT_HUD);
    /* The camera of these scenes spans the shorter side of the screen. */
    float unit = .5f * (float)lo;
    float px = (float)sc, ring = unit * m.radius, x = .5f * (float)w + unit * m.x,
          y = .5f * (float)h - unit * m.y;
    bho_layout l;
    memset(&l, 0, sizeof l);
    l.font = font; l.n = 1;
    bho_block *b = &l.b[0];
    b->q = BHO_Q_TL; b->px = fh * sc; b->max_chars = BHO_MAX_CHARS; b->line_count = m.count;
    int longest = 0;
    for (int i = 0; i < m.count; i++) {
        snprintf(b->lines[i], sizeof b->lines[i], "%s", m.lines[i]);
        int n = (int)strlen(b->lines[i]);
        if (n > longest) longest = n;
    }
    b->w = (float)((longest - 1) * (fw + (font == BHO_FONT_CLASSIC ? 1 : 2)) * sc + fw * sc);
    b->h = (float)((m.count - 1) * (fh + BHO_LINE_GAP) * sc + fh * sc);
    b->x = bho_margin_edge(lo, BHO_LEFT); b->y = roundf(.27f * (float)h);
    if (!bh_hud_clear_label(b, h)) return 1;
    if (m.bare) { /* words only */
        bh_draw_outlined(&l, w, h, NULL);
        return 1;
    }
    float box = ring < 8.f * px ? ring * 1.35f + 4.f * px : ring + 3.f * px, end = b->x + b->w + 3.f * px, turn = b->y + .5f * (float)(fh * sc);
    if (x < end + box + 6.f * px) x = end + box + 6.f * px; /* keep clear of the label */
    if (x > (float)w - box || y < box || y > (float)h - box) return 1;
    if (fabsf(turn - y) < box) turn = y;
    for (int k = 0; k < 2; k++) { /* dark casing, then the line */
        float t = k ? px : 3.f * px, a = k ? .9f : .55f, to = turn == y ? x - box : x + .5f * t;
        const float *c = k ? amber : black;
        bh_draw_plate(end, turn - .5f * t, to - end, t, w, h, c, a);
        if (turn < y) bh_draw_plate(x - .5f * t, turn, t, y - box - turn, w, h, c, a);
        else if (turn > y) bh_draw_plate(x - .5f * t, y + box, t, turn - y - box, w, h, c, a);
    }
    float half = ring + 2.f * px, thick = fmaxf(px, .05f * ring);
    g_plate_shape[0] = half; g_plate_shape[1] = fmaxf(ring, .6f);
    g_plate_shape[2] = m.orbit ? fmaxf(ring - thick, -1.f) : -1.f;
    bh_draw_plate(x - half, y - half, 2.f * half, 2.f * half, w, h, ice, m.orbit ? 1.f : .85f);
    g_plate_shape[0] = 0.f;
    if (ring < 8.f * px) { /* corner ticks lead the eye to a speck */
        float arm = .45f * box;
        for (int i = 0; i < 4; i++) {
            float sx = i & 1 ? 1.f : -1.f, sy = i & 2 ? 1.f : -1.f, cx = x + sx * box, cy = y + sy * box;
            bh_draw_plate(sx < 0 ? cx : cx - arm, cy - .5f * px, arm, px, w, h, amber, .8f);
            bh_draw_plate(cx - .5f * px, sy < 0 ? cy : cy - arm, px, arm, w, h, amber, .8f);
        }
    }
    bh_draw_outlined(&l, w, h, NULL);
    return 1;
}

/* The gas cannot be drawn: become the single black hole before its shader is
 * loaded. */
static void bhb_fall_back(State *s) {
    g_b.sc.scene = BH_SC_SINGLE;
    g_b.object = NULL;
    if (!ncz_opts_is_set(&g_o, "disk-emission")) g_b.disk_emission = 1.f;
    snprintf(g_bh_scene_name, sizeof g_bh_scene_name, "single");
    s->sf = (BhSceneFrame){0};
    g_engine.mode = BHE_RAYMARCH;
    g_engine.voxel = 0;
    g_engine.scene = BH_SC_SINGLE;
}

/* auto becomes a kind of star and of burst here, once per launch. */
static void bhcl_settle(uint32_t seed) {
    BhSceneCfg *c = &g_b.sc;
    if (!bhcl_scene(c->scene)) return;
    const char *type = ncz_opts_get(&g_o, "supernova-type"), *kind = ncz_opts_get(&g_o, "grb-kind");
    const char *id = g_b.object && g_b.object->catalog_id ? g_b.object->catalog_id : "";
    c->seed = seed;
    c->sn_type = bhcl_pick_type(!strcmp(type, "ii") ? BHCL_II : !strcmp(type, "ib") ? BHCL_IB : !strcmp(type, "ic") ? BHCL_IC : BHCL_AUTO, seed);
    c->grb_kind = bhcl_pick_kind(!strcmp(kind, "long") ? BHCL_LONG : !strcmp(kind, "short") ? BHCL_SHORT : BHCL_AUTO, seed);
    c->grb_view = !strcmp(ncz_opts_get(&g_o, "grb-view"), "aimed-at-us") ? BHCL_AIMED : BHCL_RANDOM_VIEW;
    /* A real burst brings its own kind and direction. */
    c->grb_event = !strcmp(id, "grb-221009a") ? BHCL_EVENT_221009A : !strcmp(id, "grb-170817a") ? BHCL_EVENT_170817A : BHCL_EVENT_NONE;
    if (c->grb_event == BHCL_EVENT_221009A) { c->grb_kind = BHCL_LONG; c->grb_view = BHCL_AIMED; }
    if (c->grb_event == BHCL_EVENT_170817A) { c->grb_kind = BHCL_SHORT; c->grb_view = BHCL_RANDOM_VIEW; }
}

/* No hole here: drop what only a hole has, and say what the picture shows. */
static void bhb_fields(bho_fields *f, const State *s) {
    if (!bhb_scene(g_b.sc.scene)) return;
    f->mass = 0.; f->holes = 0; f->shadow_deg = 0.f; f->has_periapsis = f->has_inclination = f->has_observer = 0;
    f->has_spin = f->has_camera = 0; f->encounter[0] = f->flyby[0] = f->palette[0] = 0;
    f->beam_uas = 0.f; f->infall_cap = 0; f->sim_s = -1.; f->time_rate = 0.; f->reroll_s = -1.f;
    f->phase_id = bhb_status(&g_b.sc, s->sf.gw2[0], (long)s->sf.scn[0], f->phase, sizeof f->phase, &f->phase_value);
}
#endif
