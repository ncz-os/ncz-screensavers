/* SPDX-License-Identifier: Apache-2.0 */
/* Engine side of the saver frame relay, see ncz_saver_relay.h.
 * The frame is read back with pixel buffer objects: the read of frame N is
 * queued, and the frame read for N-1 is mapped, flipped to top-row-first and
 * published. That costs one frame of latency and keeps the GPU read off the
 * critical path. NCZ_RELAY_SYNC=1 reads synchronously instead. */
#if defined(_WIN32)
/* The frame relay is the macOS saver's transport (POSIX shared memory). The Windows engine never opens it:
 * these stubs keep the shared harness linking and report the relay as inactive. */
#define NCZ_RELAY_ENGINE 1
#include "ncz_saver_relay.h"
int ncz_relay_active(void) { return 0; }
int ncz_relay_open(const char *path, int width, int height) { (void)path; (void)width; (void)height; return -1; }
int ncz_relay_capture(void) { return -1; }
int ncz_relay_capture_now(void) { return -1; }
void ncz_relay_set_state(unsigned state) { (void)state; }
void ncz_relay_count_only(void) {}
void ncz_relay_close(int unlink_file) { (void)unlink_file; }
double ncz_relay_heartbeat_age_ms(double grace_ms) { (void)grace_ms; return 0.0; }
void ncz_relay_stats(unsigned long *frames, double *read_ms, double *copy_ms)
{
    if (frames) *frames = 0;
    if (read_ms) *read_ms = 0.0;
    if (copy_ms) *copy_ms = 0.0;
}
#else
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#elif !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#define NCZ_RELAY_ENGINE 1
#include "ncz_saver_relay.h"
#include "ncz_gl.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static ncz_relay_hdr *hdr;
static size_t map_bytes;
static char *file_path;
static int fd = -1;
static int w, h, use_pbo, primed;
static GLuint pbo[2];
static uint8_t *sync_buf;
static unsigned long n_frames;
static double read_ms_sum, copy_ms_sum;
static uint64_t opened_ns;

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int ncz_relay_active(void) { return hdr != NULL; }

/* Single-shot per process image: opened once after startup/re-exec, never twice. */
int ncz_relay_open(const char *path, int width, int height)
{
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return -1;
    map_bytes = ncz_relay_file_bytes((uint32_t)width, (uint32_t)height);

    /* Scene rotation re-execs this process in place (same pid). Reopen our
     * existing, fully-ready (ready == 1), geometry-matching relay file instead
     * of unlinking it, so the viewer's mapping keeps seeing our heartbeats. */
    int rfd = open(path, O_RDWR | O_CLOEXEC);
    if (rfd >= 0) {
        struct stat st;
        ncz_relay_hdr probe;
        if (fstat(rfd, &st) == 0 && S_ISREG(st.st_mode) && (size_t)st.st_size == map_bytes &&
            pread(rfd, &probe, sizeof probe, 0) == (ssize_t)sizeof probe &&
            probe.magic == NCZ_RELAY_MAGIC && probe.version == NCZ_RELAY_VERSION &&
            probe.width == (uint32_t)width && probe.height == (uint32_t)height &&
            probe.stride == (uint32_t)width * 4 && probe.slots == NCZ_RELAY_SLOTS &&
            probe.slot_bytes == (uint64_t)width * height * 4 &&
            atomic_load(&probe.writer_pid) == (uint32_t)getpid() &&
            atomic_load(&probe.ready) == 1) {
            void *rm = mmap(NULL, map_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, rfd, 0);
            if (rm != MAP_FAILED) {
                hdr = rm;
                fd = rfd;
                /* Drop the previous image's published slot so the viewer waits
                 * for a fresh frame, but keep `reading`: the viewer may still
                 * hold that slot, and clearing it would let the next publish
                 * overwrite the frame it is drawing. Keep its heartbeat too. */
                atomic_store(&hdr->latest, NCZ_RELAY_NO_SLOT);
                opened_ns = now_ns();
                atomic_store(&hdr->ready, 1);
                file_path = strdup(path);
                w = width;
                h = height;
                const char *rsync = getenv("NCZ_RELAY_SYNC");
                use_pbo = !(rsync && *rsync == '1');
                return 0;
            }
        }
        close(rfd);
    }

    unlink(path);
    fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) { perror("ncz_relay: open"); return -1; }
    if (ftruncate(fd, (off_t)map_bytes) != 0) { perror("ncz_relay: ftruncate"); goto fail; }
    void *m = mmap(NULL, map_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { perror("ncz_relay: mmap"); goto fail; }
    hdr = m;
    memset(hdr, 0, NCZ_RELAY_HDR_BYTES);
    hdr->magic = NCZ_RELAY_MAGIC;
    hdr->version = NCZ_RELAY_VERSION;
    hdr->width = (uint32_t)width;
    hdr->height = (uint32_t)height;
    hdr->stride = (uint32_t)width * 4;
    hdr->slots = NCZ_RELAY_SLOTS;
    hdr->slot_bytes = (uint64_t)width * height * 4;
    atomic_store(&hdr->latest, NCZ_RELAY_NO_SLOT);
    atomic_store(&hdr->reading, NCZ_RELAY_NO_SLOT);
    atomic_store(&hdr->writer_pid, (uint32_t)getpid());
    atomic_store(&hdr->heartbeat_ns, 0);
    opened_ns = now_ns();
    atomic_store(&hdr->ready, 1);
    file_path = strdup(path);
    w = width;
    h = height;
    const char *sync = getenv("NCZ_RELAY_SYNC");
    use_pbo = !(sync && *sync == '1');
    return 0;
fail:
    close(fd);
    fd = -1;
    unlink(path);
    return -1;
}

static void gl_setup(void)
{
    if (use_pbo) {
        glGenBuffers(2, pbo);
        for (int i = 0; i < 2; i++) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[i]);
            glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)w * h * 4, NULL, GL_STREAM_READ);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    } else {
        sync_buf = malloc((size_t)w * h * 4);
    }
}

/* Copy rows of src (RGBA, bottom row first) into a free slot as BGRA with the
 * top row first and alpha forced opaque: the byte order a CoreAnimation
 * IOSurface layer takes without conversion. */
static void publish_flipped(const uint8_t *src)
{
    uint32_t latest = atomic_load(&hdr->latest), reading = atomic_load(&hdr->reading), s = 0;
    while (s == latest || s == reading) s++;
    uint32_t *dst = (uint32_t *)ncz_relay_slot(hdr, s);
    for (int y = 0; y < h; y++) {
        const uint32_t *in = (const uint32_t *)(const void *)(src + (size_t)(h - 1 - y) * (size_t)w * 4);
        uint32_t *out = dst + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            uint32_t v = in[x]; /* little endian: byte 0 = R is the low byte */
            out[x] = 0xff000000u | (v & 0x0000ff00u) | ((v & 0xffu) << 16) | ((v >> 16) & 0xffu);
        }
    }
    atomic_store(&hdr->stamp_ns[s], now_ns());
    atomic_store(&hdr->frames, atomic_load(&hdr->frames) + 1);
    atomic_store(&hdr->latest, s);
}

int ncz_relay_capture(void)
{
    if (!hdr) return -1;
    static int ready_gl;
    if (!ready_gl) { gl_setup(); ready_gl = 1; }
    uint64_t t0 = now_ns();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    uint64_t t1, t2;
    if (use_pbo) {
        static unsigned slot;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[slot]);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        /* Submit this frame before waiting for the last one. Otherwise ANGLE keeps both in one
         * Metal command buffer, the map below waits for both, and the rate drops to about half. */
        glFlush();
        slot ^= 1;
        t1 = now_ns();
        if (primed) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[slot]);
            const uint8_t *p = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, (GLsizeiptr)w * h * 4, GL_MAP_READ_BIT);
            if (p) { publish_flipped(p); glUnmapBuffer(GL_PIXEL_PACK_BUFFER); }
        }
        primed = 1;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        t2 = now_ns();
    } else {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, sync_buf);
        t1 = now_ns();
        publish_flipped(sync_buf);
        t2 = now_ns();
    }
    n_frames++;
    read_ms_sum += (double)(t1 - t0) * 1e-6;
    copy_ms_sum += (double)(t2 - t1) * 1e-6;
    return 0;
}

double ncz_relay_heartbeat_age_ms(double grace_ms)
{
    if (!hdr) return 0;
    uint64_t hb = atomic_load(&hdr->heartbeat_ns), n = now_ns();
    if (hb == 0) {
        double since = (double)(n - opened_ns) * 1e-6;
        return since > grace_ms ? since : 0; /* viewer not seen yet: allow the grace */
    }
    return n > hb ? (double)(n - hb) * 1e-6 : 0;
}

/* Count a frame without reading it back (cost comparison only). */
void ncz_relay_count_only(void)
{
    if (!hdr) return;
    atomic_store(&hdr->frames, atomic_load(&hdr->frames) + 1);
    atomic_store(&hdr->stamp_ns[0], now_ns());
    if (atomic_load(&hdr->latest) == NCZ_RELAY_NO_SLOT) atomic_store(&hdr->latest, 0);
}

void ncz_relay_set_state(unsigned state)
{
    if (hdr) atomic_store(&hdr->state, state);
}

int ncz_relay_capture_now(void)
{
    if (!hdr) return -1;
    if (!sync_buf) sync_buf = malloc((size_t)w * h * 4);
    if (!sync_buf) return -1;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, sync_buf);
    publish_flipped(sync_buf);
    return 0;
}

void ncz_relay_stats(unsigned long *frames, double *read_ms, double *copy_ms)
{
    *frames = n_frames;
    *read_ms = n_frames ? read_ms_sum / n_frames : 0;
    *copy_ms = n_frames ? copy_ms_sum / n_frames : 0;
}

void ncz_relay_close(int unlink_file)
{
    if (hdr) { munmap(hdr, map_bytes); hdr = NULL; }
    if (fd >= 0) { close(fd); fd = -1; }
    if (file_path && unlink_file) unlink(file_path);
    free(file_path);
    file_path = NULL;
    free(sync_buf);
    sync_buf = NULL;
}
#endif /* _WIN32 */
