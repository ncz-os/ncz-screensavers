/* SPDX-License-Identifier: Apache-2.0 */
/* The signed update manifest of the Windows app. Plain C, so that
 * tests/test_update_manifest.c can try it. See docs/WINDOWS-UPDATES.md. */
#ifndef BH_UPDATE_MANIFEST_H
#define BH_UPDATE_MANIFEST_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char version[32];
    char url[512];
    char sha256[65]; /* lower-case hex */
    unsigned long size;
} BhManifest;

typedef enum {
    BH_UPDATE_OFFERED,    /* a newer, signed version for this channel */
    BH_UPDATE_CURRENT,    /* signed and for this channel, but not newer */
    BH_UPDATE_BAD         /* unreadable, unsigned, another channel or address */
} BhUpdate;

/* public_key is base64 of the 32 byte Ed25519 key. The installer must lie in
 * the same folder as the manifest (feed_url), so a manifest signed for one
 * place is refused in another. */
BhUpdate bh_update_read(const char *text, size_t length, const char *public_key, const char *channel,
                        const char *feed_url, const char *have, BhManifest *out);

/* Whether dotted version a is newer than b. */
int bh_version_newer(const char *a, const char *b);

#ifdef __cplusplus
}
#endif
#endif
