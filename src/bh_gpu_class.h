/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_GPU_CLASS_H
#define BH_GPU_CLASS_H
/* What Black Hole knows about a GPU from its GL_RENDERER name, before it
 * builds any shader:
 *
 *   bh_gpu_is_lite        the weak class, for the picture quality
 *   bh_gpu_is_weak_igpu   weak graphics built into a processor, software and
 *                         virtual GPUs: the engine setting auto draws the
 *                         cells there and never builds the ray marcher
 *
 * The name comes from the context that draws, so on a computer with two GPUs
 * it is the right one. Names seen: "Intel(R) UHD Graphics 770" (Windows),
 * "ANGLE (AMD, AMD Radeon(TM) Graphics (0x00001638) Direct3D11 ..." (ANGLE),
 * "ANGLE (Apple, ANGLE Metal Renderer: Apple M1 Max, ..." (macOS) and
 * "Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)" (Mesa).
 * docs/BLACKHOLE-ENGINE-DEFAULTS.md lists the GPUs; keep the two in step. */
#include <stdlib.h>
#include <string.h> /* strcasestr; from ncz_compat.h, included before this, in the SDL builds */

static inline int bh_gpu_named(const char *r, const char *const *names)
{
    for (; *names; ++names) if (strcasestr(r, *names)) return 1;
    return 0;
}

/* A three-digit Mali core of the series "g71" or "g72": G710, G715, G720, G725. The
 * two-digit G71 and G72 of 2016 and 2017 are far slower and are not meant. */
static inline int bh_gpu_mali_series(const char *r, const char *series)
{
    for (const char *p = r; (p = strcasestr(p, series)); ++p)
        if (p[3] >= '0' && p[3] <= '9') return 1;
    return 0;
}

/* Low-tier integrated parts, software and virtual GPUs. */
static inline int bh_gpu_lite_igpu(const char *r)
{
    static const char *const names[] = {
        "llvmpipe", "softpipe", "lavapipe", "adreno", "powervr", "videocore", "v3d",
        "radeon r2", "radeon r3", "radeon r4", "stoney", "kabini", "mullins", NULL};
    /* Mali spans two orders of magnitude. The Immortalis parts and the G71x/G72x cores (the Sky1 board has a
     * Mali-G720-Immortalis, measured at 60 fps at 1080p) are full; the rest stay lite. */
    if (strcasestr(r, "mali"))
        return !(strcasestr(r, "immortalis") || bh_gpu_mali_series(r, "g71") || bh_gpu_mali_series(r, "g72"));
    return bh_gpu_named(r, names);
}

static inline int bh_gpu_is_lite(const char *r)
{
    static const char *const cards[] = {
        "radeon hd", "radeon r5", "radeon r7", "caicos", "turks", "cedar", "oland", "hainan",
        "geforce gt ", "geforce 9", "geforce 8", "geforce mx", "geforce 6", "geforce 7", "geforce 2", "geforce 3",
        "geforce 4", "geforce 5", "nv1", "nva", "nvc", "nvd", "nve", NULL};
    if (!r) return 0;
    if (strcasestr(r, "intel")) return !(strcasestr(r, "xe") || strcasestr(r, "arc"));
    return bh_gpu_lite_igpu(r) || (!strcasestr(r, "mali") && bh_gpu_named(r, cards));
}

/* All Intel graphics except Arc. Lunar Lake and the Arc cards may come
 * without the brand name; their chip is then in the name. */
static inline int bh_gpu_weak_intel(const char *r)
{
    static const char *const strong[] = {
        "arc(", "arc ", "(lnl", "(bmg", "(dg2", "(ptl", "0x000064a0", "0x00006420", NULL};
    return strcasestr(r, "intel") && !bh_gpu_named(r, strong);
}

/* Ray marching is not offered here at all: not in any menu, not from a saved
 * setting, and it is not compiled. Intel graphics (all but Arc) through
 * Direct3D: the Direct3D shader compiler needed more than 25 minutes for one
 * scene on an Iris Xe. This is the one condition to lift once a fast compile
 * has been measured there; NCZ_BLACKHOLE_INTEL_RAY=on lifts it for a
 * measurement. */
static inline int bh_gpu_ray_hidden(const char *r)
{
    const char *on = getenv("NCZ_BLACKHOLE_INTEL_RAY");
    if (on && !strcmp(on, "on")) return 0;
    return r && strcasestr(r, "direct3d") && bh_gpu_weak_intel(r);
}

/* AMD processors: up to 8 Vega or 4 newer compute units. */
static inline int bh_gpu_weak_radeon(const char *r)
{
    /* Small parts sold under their own number. The space keeps out 7740M and the like. */
    static const char *const small[] = {" 610m", " 660m", " 740m", " 820m", " 840m", NULL};
    /* "Radeon Graphics" says nothing about the size. Mesa adds the chip: */
    static const char *const chips[] = {
        "raven", "picasso", "renoir", "lucienne", "cezanne", "barcelo", "raphael", "mendocino", "phoenix2", NULL};
    /* ANGLE adds the device. These come in a strong size (pci.ids): 1681 and 164d
     * Rembrandt (660M, 680M), 15bf Phoenix and 1900 Hawk Point (up to 780M), 150e
     * Strix (880M, 890M), 1586 Strix Halo, 1114 Krackan (840M, 860M). The
     * plain name does not tell the size, so they keep their engine. The plain name
     * without a device number is the small kind: Windows says it for Ryzen 4000,
     * 5000 and 7000 desktop, while the strong ones are sold under a number. */
    static const char *const strong[] = {
        "0x00001681", "0x0000164d", "0x000015bf", "0x00001900", "0x0000150e", "0x00001586", "0x00001114", NULL};
    const char *vega = strcasestr(r, "vega ");
    if (!strcasestr(r, "radeon")) return 0;
    if (bh_gpu_named(r, small) || bh_gpu_named(r, chips)) return 1;
    if (vega && !strcasestr(r, "pro vega")) {
        int units = atoi(vega + 5); /* Vega 3 to 11 are processors, 56 and 64 are cards */
        return units > 0 && units <= 11;
    }
    /* "Radeon R7 Graphics" is a processor, "Radeon R7 200 Series" a card. */
    static const char *const apu[] = {
        "r2 graphics", "r3 graphics", "r4 graphics", "r5 graphics", "r6 graphics", "r7 graphics", NULL};
    if (bh_gpu_named(r, apu)) return 1;
    if (strcasestr(r, "radeonsi") || strcasestr(r, "radv") || strcasestr(r, "drm ")) return 0;
    return (strcasestr(r, "radeon graphics") || strcasestr(r, "radeon(tm) graphics")) && !bh_gpu_named(r, strong);
}

/* Apple's phone chips, also used in small Macs. The M series is not here, nor
 * "Apple GPU", which hides the chip and may be either. */
static inline int bh_gpu_apple_a(const char *r)
{
    for (const char *p = r; (p = strcasestr(p, "apple a")); p += 7)
        if (p[7] >= '0' && p[7] <= '9') return 1;
    return 0;
}

static inline int bh_gpu_is_weak_igpu(const char *r)
{
    static const char *const virtual_gpu[] = {
        "swiftshader", "microsoft basic render", "virgl", "svga3d", "parallels", "virtualbox", NULL};
    if (!r || !*r) return 0;
    if (strcasestr(r, "intel")) return bh_gpu_weak_intel(r) || strcasestr(r, "swiftshader") != NULL;
    if (r[0] == 'F' && r[1] == 'D' && r[2] >= '0' && r[2] <= '9') return 1; /* Adreno in Mesa: "FD690" */
    /* Every Mali draws the cells by default, the large ones too: on Sky1 some
     * ray-marched scenes take seconds a frame. Picture quality is unchanged. */
    if (strcasestr(r, "mali")) return 1;
    return bh_gpu_lite_igpu(r) || bh_gpu_weak_radeon(r) || bh_gpu_apple_a(r) || bh_gpu_named(r, virtual_gpu);
}

#endif
