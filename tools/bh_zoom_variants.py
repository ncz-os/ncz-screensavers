# SPDX-License-Identifier: Apache-2.0
"""Galaxy primary shader inputs shared by the GLES, desktop and Metal checks."""

# load() emits these in order. Both are presence tests, so an inactive
# switch must be absent even when the selected value would be zero.
ZOOM_VARIANTS = {
    "zoom": (),
    "zoom-no-jet": ("BH_ZOOM_NO_JET",),
    "zoom-baked": ("BH_ZOOM_BAKED_NOISE",),
    "zoom-no-jet-baked": ("BH_ZOOM_NO_JET", "BH_ZOOM_BAKED_NOISE"),
}
