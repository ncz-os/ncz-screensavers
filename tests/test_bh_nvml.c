/* SPDX-License-Identifier: Apache-2.0 */
/* The NVIDIA temperature path, against tests/nvml-stub. NVML is loaded once
 * per process, so the "not an NVIDIA renderer" case comes first. */
#define _POSIX_C_SOURCE 200809L
#include "bh_thermal.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static BhHeatReading at(const char *celsius)
{
    assert(setenv("STUB_NVML_TEMP", celsius, 1) == 0);
    return bh_heat_read();
}

int main(int argc, char **argv)
{
    assert(setenv("NCZ_BH_HWMON_ROOT", "/nonexistent", 1) == 0);
    assert(setenv("NCZ_BH_THERMAL_ROOT", "/nonexistent", 1) == 0);
    (void)argv;
    if (argc > 1) { /* the driver refuses to start */
        assert(setenv("STUB_NVML_INIT", "9", 1) == 0);
        bh_heat_set_gl_vendor("NVIDIA Corporation");
        assert(at("80").level == BHT_UNKNOWN);
        return 0;
    }
    assert(at("95").level == BHT_UNKNOWN);
    bh_heat_set_gl_vendor("Intel");
    assert(at("95").level == BHT_UNKNOWN);
    bh_heat_set_gl_vendor(NULL);
    assert(at("95").level == BHT_UNKNOWN);

    bh_heat_set_gl_vendor("NVIDIA Corporation");
    /* No thresholds: warm at 80, hot at 87. */
    BhHeatReading r = at("60");
    assert(r.level == BHT_NOMINAL && r.millicelsius == 60000 && !strcmp(r.sensor, "nvml/gpu0"));
    assert(at("79").level == BHT_NOMINAL && at("80").level == BHT_WARM);
    assert(at("86").level == BHT_WARM && at("87").level == BHT_HOT);
    assert(at("105").level == BHT_CRITICAL);
    /* The measured RTX 2060: slowdown 93 and a rated maximum above it. */
    assert(setenv("STUB_NVML_SLOWDOWN", "93", 1) == 0);
    assert(setenv("STUB_NVML_MAX", "102", 1) == 0);
    assert(at("79").level == BHT_NOMINAL && at("80").level == BHT_WARM);
    assert(at("87").level == BHT_HOT && at("93").level == BHT_CRITICAL);
    /* A part with less room backs off sooner. */
    assert(setenv("STUB_NVML_MAX", "83", 1) == 0);
    assert(at("82").level == BHT_WARM && at("83").level == BHT_HOT);
    assert(unsetenv("STUB_NVML_MAX") == 0);
    assert(setenv("STUB_NVML_SLOWDOWN", "88", 1) == 0);
    assert(at("82").level == BHT_WARM && at("83").level == BHT_HOT);
    assert(at("88").level == BHT_CRITICAL);
    /* A failed temperature query is a missing sensor. */
    assert(at("0").level == BHT_UNKNOWN);
    return 0;
}
