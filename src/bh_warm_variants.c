/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_warm_variants.h"

#include <stdio.h>
#include <string.h>

/* Representative primary programs for the warm list:
 *   - BH_LIGHT is only set on multi-hole scenes (bh_build_program: load() sets
 *     BH_LIGHT for binary/merger/three-body only).
 *   - BH_KERR is only set on single-hole views (s->kerr requires scene SINGLE).
 *   - BH_AMBIENT_VOLUMES (s->nucleus) is only set on SINGLE, QUASAR and GALAXY.
 *   - BH_TIDAL is only set on SINGLE (with infall on) and TDE.
 *   - BH_TDE_SOLID is only set on TDE and only above the lite class.
 *   - BH_DISK_STREAKS is 1 exactly when disk-streaks > 0.
 *   - BH_LITE is the weak-GPU quality class.
 *   - BH_INFALL_SPRITE is a separate pass with its own compile; the warm list
 *     covers the saver's primary program only.
 *   - The base warm rows use BH_INFALL_CAMERA 0.
 *   - BH_ZOOM_NO_JET and BH_ZOOM_BAKED_NOISE are independent, presence-only
 *     flags on the galaxy primary pass. Preserve the original row indices. */

static const BhShaderVariant bh_warm_table[] = {
    /* scene             light kerr amb  tidal tde lite streak spr cam nojet baked */
    /* single, rich, no Kerr, no nucleus, no tidal */
    { BH_SC_SINGLE,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* single, rich, with infall tidal debris */
    { BH_SC_SINGLE,     0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 },
    /* single, rich, supermassive nucleus (ambient volumes) */
    { BH_SC_SINGLE,     0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* single, rich, Kerr spin view */
    { BH_SC_SINGLE,     0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* single, lite class */
    { BH_SC_SINGLE,     0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0 },
    /* single, lite class with disk streaks on */
    { BH_SC_SINGLE,     0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0 },
    /* binary (light + rich) */
    { BH_SC_BINARY,     1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { BH_SC_BINARY,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* merger (light + rich) */
    { BH_SC_MERGER,     1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { BH_SC_MERGER,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* tidal disruption: ellipsoid (lite) and solid bodies (full) */
    { BH_SC_TDE,        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 },
    { BH_SC_TDE,        0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0 },
    /* galaxy zoom */
    { BH_SC_GALAXY,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* three-body (light + rich) */
    { BH_SC_THREE,      1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { BH_SC_THREE,      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* quasar */
    { BH_SC_QUASAR,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* black hole birth: stellar collapse, neutron stars */
    { BH_SC_BIRTH,      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { BH_SC_BIRTH_NS,   0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* Remaining galaxy primary programs, in load() define order. */
    { BH_SC_GALAXY,     0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 },
    { BH_SC_GALAXY,     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 },
    { BH_SC_GALAXY,     0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1 },
};

/* BH_LIGHT is only meaningful for the multi-hole scenes; the engine sets it
 * for binary/merger/three-body and leaves it 0 everywhere else. */
int bh_variant_multi_light(int scene, int light)
{
    return (scene == BH_SC_BINARY || scene == BH_SC_MERGER || scene == BH_SC_THREE) ? (light != 0) : 0;
}

/* Solid bodies only appear on the TDE scene and only above the lite class; a
 * quality=low on the full class keeps the ellipsoid path (see load()). */
int bh_variant_tde_solid(int scene, int lite, int quality_low)
{
    return scene == BH_SC_TDE && !lite && !quality_low;
}

const BhShaderVariant *bh_warm_variants(size_t *count)
{
    if (count) *count = sizeof bh_warm_table / sizeof bh_warm_table[0];
    return bh_warm_table;
}

static int app(char *buf, size_t cap, int written, const char *fmt, int v)
{
    int n = snprintf(buf + written, cap - (size_t)written, fmt, v);
    if (n < 0 || (size_t)n >= cap - (size_t)written) return -1;
    return written + n;
}

int bh_variant_defines(const BhShaderVariant *v, char *buf, size_t cap)
{
    if (!v || !buf || cap == 0) return -1;
    if ((v->zoom_no_jet || v->zoom_baked_noise) &&
        (v->scene != BH_SC_GALAXY || v->infall_sprite)) return -1;
    buf[0] = 0;
    int w = 0;
    if ((w = app(buf, cap, w, "#define BH_SCENE %d\n", v->scene)) < 0) return -1;
    if ((w = app(buf, cap, w, "#define BH_LIGHT %d\n", v->light)) < 0) return -1;
    /* BH_THERMAL and BH_NEW_PALETTES are runtime uniform gates now, not
     * variant axes: the shader decides which endpoints need the thermal
     * transport from u_pal_a / u_pal_b at run time, and no macro named
     * BH_NEW_PALETTES exists anywhere. The define block still carries
     * BH_THERMAL 1 so the warm source matches the engine's load() block
     * (which emits the same define, value derived from bh_uses_thermal()). */
    if ((w = app(buf, cap, w, "#define BH_THERMAL %d\n", 1)) < 0) return -1;
    if ((w = app(buf, cap, w, "#define BH_INFALL_CAMERA %d\n", v->infall_camera)) < 0) return -1;
    /* The zoom draws its own galaxy, never a second backdrop host. */
    if (v->scene == BH_SC_GALAXY &&
        (w = app(buf, cap, w, "#define BH_HOST_GALAXY %d\n", 0)) < 0) return -1;
    if (v->ambient_volumes) { const char *s = "#define BH_AMBIENT_VOLUMES 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->infall_sprite) { const char *s = "#define BH_INFALL_SPRITE 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->kerr) { const char *s = "#define BH_KERR 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->tidal) { const char *s = "#define BH_TIDAL 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->lite) { const char *s = "#define BH_LITE 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->tde_solid) { const char *s = "#define BH_TDE_SOLID 1\n"; size_t l = strlen(s);
        if (cap - (size_t)w <= l) return -1; memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->disk_streaks) { const char *s = "#define BH_DISK_STREAKS 1\n"
        "#define BH_STREAK_RADIAL 1.732050808\n#define BH_STREAK_AZIMUTH 0.577350269\n";
        size_t l = strlen(s); if (cap - (size_t)w <= l) return -1;
        memcpy(buf + w, s, l + 1); w += (int)l; }
    if (v->zoom_no_jet &&
        (w = app(buf, cap, w, "#define BH_ZOOM_NO_JET %d\n", 1)) < 0) return -1;
    if (v->zoom_baked_noise &&
        (w = app(buf, cap, w, "#define BH_ZOOM_BAKED_NOISE %d\n", 1)) < 0) return -1;
    return w;
}

int bh_warm_variant_index(int scene, int light, int kerr, int ambient_volumes,
                          int tidal, int tde_solid, int lite, int disk_streaks,
                          int infall_sprite, int infall_camera,
                          int zoom_no_jet, int zoom_baked_noise)
{
    size_t n;
    const BhShaderVariant *t = bh_warm_variants(&n);
    int ml = bh_variant_multi_light(scene, light);
    for (size_t i = 0; i < n; i++) {
        const BhShaderVariant *v = &t[i];
        if (v->scene != scene) continue;
        if (v->light != ml) continue;
        if (v->kerr != (kerr != 0)) continue;
        if (v->ambient_volumes != (ambient_volumes != 0)) continue;
        if (v->tidal != (tidal != 0)) continue;
        if (v->tde_solid != (tde_solid != 0)) continue;
        if (v->lite != (lite != 0)) continue;
        if (v->disk_streaks != (disk_streaks != 0)) continue;
        if (v->infall_sprite != (infall_sprite != 0)) continue;
        if (v->infall_camera != (infall_camera != 0)) continue;
        if (v->zoom_no_jet != (zoom_no_jet != 0)) continue;
        if (v->zoom_baked_noise != (zoom_baked_noise != 0)) continue;
        return (int)i;
    }
    return -1;
}
