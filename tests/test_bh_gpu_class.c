/* SPDX-License-Identifier: Apache-2.0 */
/* Which GPU names get the cells under the engine setting auto
 * (src/bh_gpu_class.h), and that the picture quality class is as before. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "bh_gpu_class.h"
#include <stdio.h>

static const char *const weak[] = {
    "Mali-G720-Immortalis",
    "Mali-G720-Immortalis MC10 (Panfrost)",
    /* Intel */
    "Intel(R) Iris(R) Xe Graphics",
    "ANGLE (Intel, Intel(R) Iris(R) Xe Graphics (0x000046A8) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.101.7085)",
    "Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)",
    "Mesa Intel(R) Graphics (ADL GT2)",
    "Mesa Intel(R) Graphics (RPL-P)",
    "Intel(R) UHD Graphics 770",
    "ANGLE (Intel, Intel(R) UHD Graphics 620 (0x00005917) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "Mesa Intel(R) UHD Graphics 630 (CFL GT2)",
    "Mesa Intel(R) UHD Graphics (TGL GT1)",
    "Intel(R) HD Graphics 4000",
    "Mesa Intel(R) HD Graphics 520 (SKL GT2)",
    "Mesa Intel(R) Iris(R) Plus Graphics (ICL GT2)",
    "Intel(R) Graphics",
    "Mesa Intel(R) Graphics (MTL)",
    /* Intel Macs: expected names, not observed */
    "ANGLE (Intel Inc., ANGLE Metal Renderer: Intel(R) UHD Graphics 630, Unspecified Version)",
    "ANGLE (Intel Inc., ANGLE Metal Renderer: Intel(R) Iris(TM) Plus Graphics 655, Unspecified Version)",
    "Intel Iris Pro OpenGL Engine",
    /* AMD */
    "AMD Radeon(TM) Graphics",
    "ANGLE (AMD, AMD Radeon(TM) Graphics (0x00001638) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "ANGLE (AMD, AMD Radeon(TM) Graphics (0x0000164E) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "AMD Radeon Graphics (radeonsi, renoir, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon Graphics (radeonsi, raphael_mendocino, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon Vega 3 Graphics (radeonsi, raven2, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon(TM) Vega 8 Graphics",
    "AMD Radeon(TM) RX Vega 11 Graphics",
    "AMD Radeon(TM) 610M",
    "AMD Radeon 660M (radeonsi, rembrandt, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon 740M Graphics (radeonsi, phoenix2, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon Graphics (radeonsi, phoenix2, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon(TM) 840M Graphics",
    "AMD Radeon R7 Graphics (radeonsi, carrizo, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon(TM) R5 Graphics",
    "ANGLE (AMD, AMD Radeon(TM) R3 Graphics (0x00009851) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "AMD Radeon(TM) R2 Graphics",
    "AMD Radeon(TM) R4 Graphics",
    "AMD Radeon R4 Graphics (radeonsi, stoney, ACO, DRM 3.64, 7.3.10)",
    /* Apple A series: expected names, not observed */
    "Apple A18 Pro",
    "Apple A17 Pro GPU",
    "ANGLE (Apple, ANGLE Metal Renderer: Apple A18 Pro, Unspecified Version)",
    /* Arm boards, phones and laptops */
    "Adreno (TM) 690",
    "ANGLE (Qualcomm, Qualcomm(R) Adreno(TM) X1-85 GPU Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "FD690",
    "Mali-G52",
    "Mali-G610 (Panfrost)",
    "PowerVR B-Series BXE-4-32",
    "V3D 7.1.7",
    "VideoCore VI HW",
    /* software and virtual */
    "llvmpipe (LLVM 21.1.0, 256 bits)",
    "softpipe",
    "ANGLE (Google, Vulkan 1.3.0 (SwiftShader Device (Subzero) (0x0000C0DE)), SwiftShader driver)",
    "ANGLE (Microsoft, Microsoft Basic Render Driver Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "virgl (llvmpipe (LLVM 21.1.0, 256 bits))",
    "SVGA3D; build: RELEASE;  LLVM;",
};

static const char *const keeps[] = {
    "ANGLE (Apple, ANGLE Metal Renderer: Apple M1, Unspecified Version)",
    "ANGLE (Apple, ANGLE Metal Renderer: Apple M1 Max, Version 27.3 (Build 26C62))", /* observed */
    "ANGLE (Apple, ANGLE Metal Renderer: Apple M4 Pro, Unspecified Version)",
    "Apple M5",
    "Apple GPU",
    "AMD Radeon(TM) 680M",
    "ANGLE (AMD, AMD Radeon(TM) Graphics (0x00001681) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "AMD Radeon 760M Graphics (radeonsi, phoenix, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon 780M Graphics (radeonsi, phoenix, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon(TM) 880M Graphics",
    "AMD Radeon(TM) 890M Graphics",
    "AMD Radeon(TM) 8060S Graphics",
    "AMD Radeon Graphics (radeonsi, strix_halo, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon Graphics (radeonsi, navi14, ACO, DRM 3.64, 7.3.10)",
    "AMD Radeon Pro 5500M (radeonsi, navi14, ACO, DRM 3.64, 7.3.10)",
    "ANGLE (AMD, ANGLE Metal Renderer: AMD Radeon Pro 5300M, Unspecified Version)",
    "ANGLE (AMD, ANGLE Metal Renderer: AMD Radeon Pro Vega 16, Unspecified Version)",
    "AMD Radeon RX Vega 56",
    "Radeon RX Vega",
    "AMD Radeon RX 7700S",
    "AMD Radeon R7 200 Series",
    "Intel(R) Arc(TM) Graphics",
    "Intel(R) Arc(TM) A770 Graphics",
    "Intel(R) Arc(TM) 140V GPU (16GB)",
    "Mesa Intel(R) Arc(tm) Graphics (MTL)",
    "Mesa Intel(R) Graphics (LNL)",
    "Mesa Intel(R) Graphics (BMG G21)",
    "NVIDIA GeForce RTX 2060/PCIe/SSE2",
    "NVIDIA GeForce GT 1030/PCIe/SSE2",
    "NVIDIA Tegra Orin (nvgpu)/integrated",
    "Some GPU nobody has heard of",
    "",
};

/* The quality class must not move: name, lite or not. */
static const struct { const char *name; int lite; } quality[] = {
    {"Mesa Intel(R) UHD Graphics 630 (CFL GT2)", 1}, {"Intel(R) Iris(R) Xe Graphics", 0},
    {"Intel(R) Arc(TM) A770 Graphics", 0}, {"llvmpipe (LLVM 21.1.0, 256 bits)", 1},
    {"Mali-G52", 1}, {"Mali-G71", 1}, {"Mali-G72 (Panfrost)", 1}, {"Mali-G710", 0}, {"Mali-G715", 0}, {"Mali-G720-Immortalis", 0}, {"Adreno (TM) 690", 1}, {"V3D 7.1.7", 1},
    {"AMD Radeon Graphics (radeonsi, renoir)", 0}, {"AMD Radeon R4 Graphics", 1}, {"AMD Radeon R7 200 Series", 1},
    {"NVIDIA GeForce GT 1030/PCIe/SSE2", 1}, {"NVIDIA GeForce RTX 2060/PCIe/SSE2", 0}, {"NV134", 1},
    {"ANGLE (Apple, ANGLE Metal Renderer: Apple M1 Max, Unspecified Version)", 0}, {"Apple A18 Pro", 0},
};

int main(void)
{
    int bad = 0;
    for (size_t i = 0; i < sizeof weak / sizeof *weak; ++i)
        if (!bh_gpu_is_weak_igpu(weak[i])) { fprintf(stderr, "should draw cells: %s\n", weak[i]); ++bad; }
    for (size_t i = 0; i < sizeof keeps / sizeof *keeps; ++i)
        if (bh_gpu_is_weak_igpu(keeps[i])) { fprintf(stderr, "should keep its engine: %s\n", keeps[i]); ++bad; }
    for (size_t i = 0; i < sizeof quality / sizeof *quality; ++i)
        if (bh_gpu_is_lite(quality[i].name) != quality[i].lite) { fprintf(stderr, "quality moved: %s\n", quality[i].name); ++bad; }
    if (bh_gpu_is_weak_igpu(NULL) || bh_gpu_is_lite(NULL)) ++bad;
    /* No ray marcher at all: Intel but Arc, and only through Direct3D. */
    static const struct { const char *name; int hidden; } ray[] = {
        {"ANGLE (Intel, Intel(R) Iris(R) Xe Graphics (0x000046A8) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.101.7085)", 1},
        {"ANGLE (Intel, Intel(R) UHD Graphics 770 Direct3D11 vs_5_0 ps_5_0)", 1},
        {"ANGLE (Intel, Intel(R) Arc(TM) A770 Graphics Direct3D11 vs_5_0 ps_5_0)", 0},
        {"Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)", 0},
        {"Intel(R) Iris(R) Xe Graphics", 0}, /* the driver's own OpenGL on Windows */
        {"ANGLE (NVIDIA, NVIDIA RTX A5000 Direct3D11 vs_5_0 ps_5_0)", 0},
        {"ANGLE (AMD, AMD Radeon(TM) Graphics (0x00001638) Direct3D11 vs_5_0 ps_5_0)", 0},
    };
    for (size_t i = 0; i < sizeof ray / sizeof *ray; ++i)
        if (!bh_gpu_ray_hidden(ray[i].name) != !ray[i].hidden) { fprintf(stderr, "ray choice wrong: %s\n", ray[i].name); ++bad; }
    if (bh_gpu_ray_hidden(NULL)) ++bad;
    printf("%zu names draw cells, %zu keep their engine\n", sizeof weak / sizeof *weak, sizeof keeps / sizeof *keeps);
    return bad != 0;
}
