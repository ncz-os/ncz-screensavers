/* SPDX-License-Identifier: Apache-2.0 */
/* "Share my scene" codes, as the Apple apps write and read them
 * (ports/ios/app/ShareCode.swift). */
#ifndef BH_SHARE_CODE_H
#define BH_SHARE_CODE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* lines: "key=value" separated by newlines, starting "v=". Writes the code,
 * without separators. Returns its length, or 0 when it does not fit. */
size_t bh_share_code(const char *lines, char *out, size_t cap);

/* The other way (bh_share_decode.c): the lines inside a code as it was typed or
 * pasted, also from inside a link or a message. BH_SHARE_OK fills `lines`. */
enum { BH_SHARE_OK, BH_SHARE_EMPTY, BH_SHARE_UNREADABLE, BH_SHARE_TYPO, BH_SHARE_NEWER };
int bh_share_decode(const char *input, char *lines, size_t cap);
#ifdef __cplusplus
}
#endif
#endif
