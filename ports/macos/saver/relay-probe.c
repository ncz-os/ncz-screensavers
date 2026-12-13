/* relay-probe: reads a saver frame relay file (src/ncz_saver_relay.h) and
 * reports what arrives: frames per second, age of the newest frame, share of
 * non-black pixels, and optionally one frame as a PPM.
 * usage: relay-probe FILE [--seconds N] [--ppm OUT.ppm] [--copy-bench] [--ppm-after FRAMES] [--heartbeat-for SECONDS] */
#include "../../../src/ncz_saver_relay.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : NULL, *ppm = NULL;
    double secs = 5;
    int bench = 0;
    unsigned long long ppm_after = 30;
    double hb_for = 0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--ppm") && i + 1 < argc) ppm = argv[++i];
        else if (!strcmp(argv[i], "--copy-bench")) bench = 1;
        else if (!strcmp(argv[i], "--heartbeat-for") && i + 1 < argc) hb_for = atof(argv[++i]);
        else if (!strcmp(argv[i], "--ppm-after") && i + 1 < argc) ppm_after = strtoull(argv[++i], NULL, 10);
    }
    if (!path) return 2;
    int fd = -1;
    for (int t = 0; t < 100 && fd < 0; t++) { fd = open(path, O_RDWR); if (fd < 0) usleep(100000); }
    if (fd < 0) { perror("open"); return 1; }
    struct stat st;
    fstat(fd, &st);
    ncz_relay_hdr *hd = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (hd == MAP_FAILED) { perror("mmap"); return 1; }
    while (!atomic_load(&hd->ready)) usleep(10000);
    printf("relay %ux%u slots=%u writer_pid=%u\n", hd->width, hd->height, hd->slots, atomic_load(&hd->writer_pid));
    uint64_t t0 = now_ns(), f0 = atomic_load(&hd->frames), seen = 0, last = f0;
    double age_sum = 0, age_max = 0, copy_ms = 0;
    unsigned long copies = 0;
    uint8_t *buf = bench ? malloc((size_t)hd->slot_bytes) : NULL;
    int saved = 0;
    while ((now_ns() - t0) < (uint64_t)(secs * 1e9)) {
        if (hb_for > 0 && (now_ns() - t0) < (uint64_t)(hb_for * 1e9)) atomic_store(&hd->heartbeat_ns, now_ns());
        uint64_t f = atomic_load(&hd->frames);
        if (f != last) {
            last = f;
            seen++;
            uint32_t s = ncz_relay_claim(hd);
            if (s != NCZ_RELAY_NO_SLOT) {
                double age = (double)(now_ns() - atomic_load(&hd->stamp_ns[s])) * 1e-6;
                age_sum += age;
                if (age > age_max) age_max = age;
                if (bench) { uint64_t c0 = now_ns(); memcpy(buf, ncz_relay_slot(hd, s), hd->slot_bytes); copy_ms += (double)(now_ns() - c0) * 1e-6; copies++; }
                if (ppm && !saved && f > ppm_after) {
                    const uint8_t *p = ncz_relay_slot(hd, s);
                    size_t n = (size_t)hd->width * hd->height, nb = 0;
                    for (size_t i = 0; i < n; i++) if (p[4 * i] | p[4 * i + 1] | p[4 * i + 2]) nb++;
                    printf("frame %llu nonblack=%.1f%%\n", (unsigned long long)f, 100.0 * nb / n);
                    FILE *o = fopen(ppm, "wb");
                    if (o) {
                        fprintf(o, "P6\n%u %u\n255\n", hd->width, hd->height);
                        for (size_t i = 0; i < n; i++) { unsigned char rgb[3] = { p[4 * i + 2], p[4 * i + 1], p[4 * i] }; fwrite(rgb, 1, 3, o); }
                        fclose(o);
                        saved = 1;
                    }
                }
                ncz_relay_release(hd);
            }
        }
        usleep(1000);
    }
    double el = (double)(now_ns() - t0) * 1e-9;
    uint64_t total = atomic_load(&hd->frames) - f0;
    printf("published=%llu in %.1fs = %.1f fps; reader saw %llu; frame age mean=%.1f ms max=%.1f ms\n",
           (unsigned long long)total, el, total / el, (unsigned long long)seen, seen ? age_sum / seen : 0, age_max);
    if (bench && copies) printf("reader copy of %llu bytes: mean %.2f ms\n", (unsigned long long)hd->slot_bytes, copy_ms / copies);
    return 0;
}
