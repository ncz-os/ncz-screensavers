/* SPDX-License-Identifier: Apache-2.0 */
/* Frame relay between the Black Hole engine process and the macOS screen
 * saver view. The engine renders off screen and publishes each finished frame
 * into a shared memory file; the saver view maps the same file and draws the
 * newest frame into its own layer. The file holds a header and three frame
 * slots (triple buffer): the writer never touches the slot that is published
 * or the slot the reader has claimed, so a frame is never torn.
 *
 * Pixels are 8-bit BGRA (opaque), top row first, tightly packed (stride = width * 4).
 * This header is shared by C (engine) and Objective-C (saver view). */
#ifndef NCZ_SAVER_RELAY_H
#define NCZ_SAVER_RELAY_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define NCZ_RELAY_MAGIC 0x4c525a4eu /* "NZRL" */
#define NCZ_RELAY_VERSION 1u
#define NCZ_RELAY_SLOTS 3u
#define NCZ_RELAY_HDR_BYTES 4096u
#define NCZ_RELAY_NO_SLOT 0xffffffffu
#define NCZ_RELAY_STATE_STARTING 0u
#define NCZ_RELAY_STATE_COMPILING 1u /* the engine is baking shaders and publishes its own progress frames */
#define NCZ_RELAY_STATE_RUNNING 2u
#define NCZ_RELAY_EXIT_STALE 75 /* engine exit status: the viewer stopped sending heartbeats */

typedef struct {
    uint32_t magic, version;
    uint32_t width, height, stride, slots;
    uint64_t slot_bytes;
    _Atomic uint32_t ready;        /* 1 once the header above is final */
    _Atomic uint32_t latest;       /* newest published slot or NCZ_RELAY_NO_SLOT */
    _Atomic uint32_t reading;      /* slot the reader holds or NCZ_RELAY_NO_SLOT */
    _Atomic uint32_t writer_pid;
    _Atomic uint64_t frames;       /* frames published so far */
    _Atomic uint64_t stamp_ns[NCZ_RELAY_SLOTS]; /* CLOCK_MONOTONIC_RAW ns at publish */
    _Atomic uint32_t state;        /* NCZ_RELAY_STATE_* */
    _Atomic uint64_t heartbeat_ns; /* CLOCK_MONOTONIC_RAW ns, written by the viewer while it is live and visible */
} ncz_relay_hdr;

static inline size_t ncz_relay_file_bytes(uint32_t w, uint32_t h)
{
    return NCZ_RELAY_HDR_BYTES + (size_t)NCZ_RELAY_SLOTS * w * h * 4;
}

static inline uint8_t *ncz_relay_slot(ncz_relay_hdr *hd, uint32_t i)
{
    return (uint8_t *)hd + NCZ_RELAY_HDR_BYTES + (size_t)i * hd->slot_bytes;
}

/* Reader: claim the newest slot. Returns its index or NCZ_RELAY_NO_SLOT when
 * no frame has been published. Release with ncz_relay_release. */
static inline uint32_t ncz_relay_claim(ncz_relay_hdr *hd)
{
    for (int tries = 0; tries < 8; tries++) {
        uint32_t s = atomic_load(&hd->latest);
        if (s == NCZ_RELAY_NO_SLOT) return s;
        atomic_store(&hd->reading, s);
        if (atomic_load(&hd->latest) == s) return s;
    }
    atomic_store(&hd->reading, NCZ_RELAY_NO_SLOT);
    return NCZ_RELAY_NO_SLOT;
}

static inline void ncz_relay_release(ncz_relay_hdr *hd) { atomic_store(&hd->reading, NCZ_RELAY_NO_SLOT); }

#ifdef NCZ_RELAY_ENGINE
/* Engine side (needs a current GLES 3 context for ncz_relay_capture). */
int ncz_relay_open(const char *path, int width, int height);
/* Read the bottom-left-origin RGBA frame of the current read framebuffer and
 * publish it. Returns 0 on success. */
int ncz_relay_capture(void);
/* Same, but synchronous: for frames the engine will not follow up with another soon (bake progress). */
int ncz_relay_capture_now(void);
void ncz_relay_set_state(unsigned state);
void ncz_relay_count_only(void);
void ncz_relay_close(int unlink_file);
int ncz_relay_active(void);
/* Age in ms of the viewer heartbeat; before the first heartbeat, the time since the file was opened minus grace_ms (never negative until grace ends). */
double ncz_relay_heartbeat_age_ms(double grace_ms);
void ncz_relay_stats(unsigned long *frames, double *read_ms, double *copy_ms);
#endif
#endif
