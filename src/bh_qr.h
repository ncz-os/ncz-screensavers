/* SPDX-License-Identifier: Apache-2.0 */
/* A small QR code writer (ISO/IEC 18004): byte mode, error correction M,
 * versions 1 to 20 (up to 666 bytes). Plain C, no allocation. */
#ifndef BH_QR_H
#define BH_QR_H
#include <stddef.h>
#include <stdint.h>

#define BH_QR_MAX 97 /* modules a side at version 20 */

/* Fills dark[y * BH_QR_MAX + x] and returns the modules a side, or 0 when the
 * data is too long. The quiet zone is the caller's. */
int bh_qr(const void *data, size_t n, uint8_t dark[BH_QR_MAX * BH_QR_MAX]);
#endif
