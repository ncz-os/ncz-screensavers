/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_FEED_WELCOME_H
#define NCZ_FEED_WELCOME_H
#include "lock_framesrc_proto.h"
#include <string.h>

static inline int ncz_feed_welcome(const char *buf, size_t size, struct lfs_output *out) {
    struct lfs_msg m;
    struct lfs_welcome w;
    if (size < sizeof m + sizeof w + sizeof *out) return 0;
    memcpy(&m, buf, sizeof m);
    memcpy(&w, buf + sizeof m, sizeof w);
    if (m.magic != LFS_MAGIC || m.type != LFS_WELCOME || m.len != size - sizeof m ||
        w.abi != LFS_VERSION || w.transport != LFS_TRANSPORT_SHM || !w.n_outputs ||
        w.n_outputs > (m.len - sizeof w) / sizeof *out) return 0;
    memcpy(out, buf + sizeof m + sizeof w, sizeof *out);
    return 1;
}
#endif
