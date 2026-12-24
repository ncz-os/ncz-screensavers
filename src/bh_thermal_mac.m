/* SPDX-License-Identifier: Apache-2.0 */
#import <Foundation/Foundation.h>
#include <sys/sysctl.h>
#include <string.h>
#include "bh_thermal.h"

BhHeatReading bh_heat_read(void)
{
    BhHeatReading result = {0};
    @autoreleasepool {
        switch (NSProcessInfo.processInfo.thermalState) {
        case NSProcessInfoThermalStateNominal: result.level = BHT_NOMINAL; break;
        case NSProcessInfoThermalStateFair: result.level = BHT_WARM; break;
        case NSProcessInfoThermalStateSerious: result.level = BHT_HOT; break;
        case NSProcessInfoThermalStateCritical: result.level = BHT_CRITICAL; break;
        default: break;
        }
    }
    result.recovery = result.level;
    strcpy(result.sensor, "ProcessInfo");
    return result;
}

int bh_heat_known_model(void)
{
    char model[64] = {0};
    size_t size = sizeof model;
    return sysctlbyname("hw.model", model, &size, NULL, 0) == 0 &&
           size == sizeof "MacBookPro16,1" &&
           !memcmp(model, "MacBookPro16,1", size);
}
