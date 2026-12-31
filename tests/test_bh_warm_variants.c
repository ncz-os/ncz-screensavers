/* SPDX-License-Identifier: Apache-2.0 */
/* Test the warm shader variant enumeration and define generation. */

#include "bh_warm_variants.h"
#include "blackhole_scenes.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(func) do { \
    tests_run++; \
    printf("Test: %s... ", #func); \
    if (func()) { \
        tests_passed++; \
        printf("PASS\n"); \
    } else { \
        printf("FAIL\n"); \
    } \
} while(0)

static int test_warm_variants_count(void)
{
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    
    /* Must have at least one variant */
    if (count == 0) return 0;
    if (!variants) return 0;
    
    /* Verify all variants have valid scene IDs */
    for (size_t i = 0; i < count; i++) {
        if (variants[i].scene < 0) return 0;
    }
    
    return 1;
}

static int test_variant_index_lookup(void)
{
    /* Test finding the basic single-hole scene */
    int idx = bh_warm_variant_index(
        BH_SC_SINGLE,  /* scene */
        0,             /* light */
        0,             /* kerr */
        0,             /* ambient_volumes */
        0,             /* tidal */
        0,             /* tde_solid */
        0,             /* lite */
        0,             /* disk_streaks */
        0,             /* infall_sprite */
        0,             /* infall_camera */
        0,             /* zoom_no_jet */
        0              /* zoom_baked_noise */
    );
    
    if (idx < 0) return 0;
    
    /* Verify we can find it again */
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    if (idx >= (int)count || variants[idx].scene != BH_SC_SINGLE) return 0;
    
    return 1;
}

static int test_zoom_variants(void)
{
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    char buf[512];
    for (int no_jet = 0; no_jet <= 1; ++no_jet) {
        for (int baked = 0; baked <= 1; ++baked) {
            int idx = bh_warm_variant_index(BH_SC_GALAXY, 0, 0, 0, 0, 0,
                                            0, 0, 0, 0, no_jet, baked);
            if (idx < 0 || (size_t)idx >= count) return 0;
            BhShaderVariant v = variants[idx];
            int len = bh_variant_defines(&v, buf, sizeof buf);
            if (len < 0 || (size_t)len != strlen(buf)) return 0;
            if ((strstr(buf, "BH_ZOOM_NO_JET") != NULL) != no_jet ||
                (strstr(buf, "BH_ZOOM_BAKED_NOISE") != NULL) != baked) return 0;
            if (no_jet && !strstr(buf, "#define BH_ZOOM_NO_JET 1\n")) return 0;
            if (baked && !strstr(buf, "#define BH_ZOOM_BAKED_NOISE 1\n")) return 0;
            if (bh_variant_defines(&v, buf, (size_t)len) >= 0) return 0;
            if (!no_jet && !baked) continue;
            v.infall_sprite = 1;
            if (bh_variant_defines(&v, buf, sizeof buf) >= 0) return 0;
            v.infall_sprite = 0;
            v.scene = BH_SC_SINGLE;
            if (bh_variant_defines(&v, buf, sizeof buf) >= 0) return 0;
        }
    }
    return 1;
}

static int test_variant_defines_generation(void)
{
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    if (count == 0) return 0;
    
    char buf[1024];
    
    /* Generate defines for the first variant */
    int len = bh_variant_defines(&variants[0], buf, sizeof(buf));
    if (len < 0) return 0;
    
    /* Must contain BH_SCENE */
    if (!strstr(buf, "#define BH_SCENE")) return 0;
    if (!strstr(buf, "#define BH_THERMAL 1")) return 0;
    if (!strstr(buf, "#define BH_LIGHT")) return 0;
    if (!strstr(buf, "#define BH_INFALL_CAMERA")) return 0;
    /* The length must match what was written. */
    if (len != (int)strlen(buf)) return 0;
    
    return 1;
}

/* BH_THERMAL and BH_NEW_PALETTES are runtime uniform gates, not variant
 * axes: the define block carries BH_THERMAL 1 (matching the engine's load()
 * block) and never a BH_NEW_PALETTES macro -- no such macro exists in the
 * shader. The block must be identical for every variant on these two. */
static int test_runtime_gates_not_emitted_per_variant(void)
{
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    if (count == 0) return 0;

    char buf[1024];
    for (size_t i = 0; i < count; i++) {
        int len = bh_variant_defines(&variants[i], buf, sizeof(buf));
        if (len < 0) return 0;
        if (!strstr(buf, "#define BH_THERMAL 1")) return 0;
        if (strstr(buf, "BH_NEW_PALETTES")) return 0;
    }
    return 1;
}

static int test_variant_defines_with_kerr(void)
{
    size_t count;
    const BhShaderVariant *variants = bh_warm_variants(&count);
    
    /* Find a variant with kerr enabled */
    const BhShaderVariant *kerr_variant = NULL;
    for (size_t i = 0; i < count; i++) {
        if (variants[i].kerr) {
            kerr_variant = &variants[i];
            break;
        }
    }
    
    if (!kerr_variant) {
        /* No kerr variant in the table, but that's ok - just skip */
        return 1;
    }
    
    char buf[1024];
    int len = bh_variant_defines(kerr_variant, buf, sizeof(buf));
    if (len < 0) return 0;
    
    /* Must contain BH_KERR */
    if (!strstr(buf, "#define BH_KERR")) return 0;
    
    return 1;
}

static int test_multi_light_predicate(void)
{
    /* Binary scene should use light */
    if (!bh_variant_multi_light(BH_SC_BINARY, 1)) return 0;
    if (bh_variant_multi_light(BH_SC_BINARY, 0)) return 0;
    
    /* Single scene should never use light */
    if (bh_variant_multi_light(BH_SC_SINGLE, 1)) return 0;
    
    /* TDE scene should never use light */
    if (bh_variant_multi_light(BH_SC_TDE, 1)) return 0;
    
    return 1;
}

static int test_tde_solid_predicate(void)
{
    /* TDE scene with high quality should use solid bodies */
    if (!bh_variant_tde_solid(BH_SC_TDE, 0, 0)) return 0;
    
    /* TDE scene with lite class should not use solid bodies */
    if (bh_variant_tde_solid(BH_SC_TDE, 1, 0)) return 0;
    
    /* TDE scene with low quality should not use solid bodies */
    if (bh_variant_tde_solid(BH_SC_TDE, 0, 1)) return 0;
    
    /* Single scene should never use solid bodies */
    if (bh_variant_tde_solid(BH_SC_SINGLE, 0, 0)) return 0;
    
    return 1;
}

int main(void)
{
    printf("=== bh_warm_variants tests ===\n");
    
    TEST(test_warm_variants_count);
    TEST(test_variant_index_lookup);
    TEST(test_zoom_variants);
    TEST(test_variant_defines_generation);
    TEST(test_runtime_gates_not_emitted_per_variant);
    TEST(test_variant_defines_with_kerr);
    TEST(test_multi_light_predicate);
    TEST(test_tde_solid_predicate);
    
    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);
    
    return (tests_passed == tests_run) ? 0 : 1;
}
