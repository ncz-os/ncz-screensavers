/* SPDX-License-Identifier: Apache-2.0 */
/* One length contract for a preset id (the <id> of <id>.conf): at most
 * NCZ_PRESET_ID_MAX characters, so every reader's id buffer of
 * NCZ_PRESET_ID_MAX + 1 bytes holds it with its terminator. tools/
 * bh_objects_gen.py enforces the same limit; a test pins that the two agree. */
#ifndef NCZ_PRESET_ID_H
#define NCZ_PRESET_ID_H
#define NCZ_PRESET_ID_MAX 63
#endif
