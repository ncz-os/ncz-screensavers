/* SPDX-License-Identifier: Apache-2.0 */
/* Frozen copy of src/bh_infall.[ch] at commit 23575d28 (before body scaling), with every
 * external symbol renamed bhl_*. test_bh_infall.c compares the live code with
 * scale-bodies=off against this reference. Do not edit the .inc or the legacy header. */
#define bhi_profiles bhl_profiles
#define bhi_profile bhl_profile
#define bhi_class_mask bhl_class_mask
#define bhi_bound bhl_bound
#define bhi_advance bhl_advance
#define bhi_radial_velocity bhl_radial_velocity
#define bhi_init bhl_init
#define bhi_update bhl_update
#define bhi_pack bhl_pack
#define bhi_pack_tidal bhl_pack_tidal
#define bhi_nucleus_caps bhl_nucleus_caps
#define bhi_nucleus_seed bhl_nucleus_seed
#define bhi_nucleus_pack bhl_nucleus_pack
#define bhi_torus_depth bhl_torus_depth
#include "bh_infall_legacy_impl.inc"

void bhl_run(uint32_t seed, int profile, int cap, unsigned mask, double rate,
             const double *class_roll, double time, double mass, double strength, int tcap,
             float pack[BHI_MAX][BHI_TEXELS][4], float tidal[BHI_MAX][BHI_TEXELS][4],
             float debris[][BHI_TEXELS][4], int *debris_count_out)
{
    BhiPopulation pop;
    bhi_init(&pop, seed, profile, cap, mask, rate, class_roll);
    bhi_update(&pop, time);
    bhi_pack(&pop, pack);
    *debris_count_out = bhi_pack_tidal(&pop, mass, strength, tcap, tidal, debris);
}
