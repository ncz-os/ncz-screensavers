// SPDX-License-Identifier: Apache-2.0
// ANGLE's optional ASTC software decompressor, which the static ANGLE build leaves out.
// The engine uploads no compressed textures, so these are not reached; they fail cleanly.
#include <cstddef>
enum astcenc_profile : int { P0 };
enum astcenc_error : int { ASTCENC_ERR_BAD_PARAM = 1 };
struct astcenc_config; struct astcenc_context; struct astcenc_image; struct astcenc_swizzle;
astcenc_error astcenc_config_init(astcenc_profile, unsigned, unsigned, unsigned, float, unsigned, astcenc_config *) { return ASTCENC_ERR_BAD_PARAM; }
astcenc_error astcenc_context_alloc(const astcenc_config *, unsigned, astcenc_context **c) { if (c) *c = nullptr; return ASTCENC_ERR_BAD_PARAM; }
astcenc_error astcenc_decompress_image(astcenc_context *, const unsigned char *, size_t, astcenc_image *, const astcenc_swizzle *, unsigned) { return ASTCENC_ERR_BAD_PARAM; }
astcenc_error astcenc_decompress_reset(astcenc_context *) { return ASTCENC_ERR_BAD_PARAM; }
void astcenc_context_free(astcenc_context *) {}
const char *astcenc_get_error_string(astcenc_error) { return "astc unavailable"; }
