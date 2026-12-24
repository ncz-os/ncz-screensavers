/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_LAYERS_H
#define BH_LAYERS_H

#include <string.h>

enum {
    BH_LAYER_JET = 1u << 0,
    BH_LAYER_NEBULA = 1u << 1,
    BH_LAYER_HOST_GALAXY = 1u << 2,
    BH_LAYER_AMBIENT_VOLUMES = 1u << 3,
    BH_LAYER_TDE_SOLID = 1u << 4,
    BH_LAYER_COMPANION = 1u << 5,
    BH_LAYER_FOLDED_DISK = 1u << 6,
};

static inline unsigned bh_effect_layers(const char *preset)
{
    const unsigned background = BH_LAYER_JET | BH_LAYER_NEBULA | BH_LAYER_HOST_GALAXY;
    const unsigned foreground = BH_LAYER_AMBIENT_VOLUMES | BH_LAYER_TDE_SOLID |
                                BH_LAYER_COMPANION | BH_LAYER_FOLDED_DISK;
    if (!preset)
        return foreground | background;
    if (strcmp(preset, "none") == 0)
        return 0;
    if (strcmp(preset, "basic") == 0)
        return foreground;
    return foreground | background;
}

#endif
