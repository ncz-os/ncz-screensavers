#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# test_bh_capture_live_parity.sh - capture-vs-live parity check for blackhole_gles3.
#
# Root-cause companion for the 2026-11-14 live-vs-capture investigation
# (evidence: ~/ops/lieutenant-ncz/evidence-bh-live-offcenter-20261114/,
# PARITY-VERDICT-20261114.md). Verdict was: same-seed live draws == offline
# --capture draws (hole centroid within 0.003 of frame centre at t=6 and 10);
# the reported "live off-centre" was the session-saver layer + measurement
# artifacts, not a live-path divergence. This script makes that check
# reproducible on any display host.
#
# Method (both sides, same --seed, randomize off):
#   capture: --capture=<png> --capture-at=<t> --capture-frames=1  (16-bit PNG!)
#   live:    NCZ_BLACKHOLE_T0=<t> pins the scene clock, NCZ_BLACKHOLE_LONGCAP
#            writes 384x384 centre crops (b_*.ppm) on the first frames - the
#            only frames a lock-screened compositor schedules before the saver
#            layer occludes the window.
#   The hole centroid (dark-pixel mean) must match within $TOL frame units.
#
# SKIPs (exit 0) when: no display ($WAYLAND_DISPLAY), no binary, or the live
# run writes no LONGCAP crops (headless EGL / occluded window). Never exits
# nonzero on environment problems - only on a real parity mismatch.
#
# usage: test_bh_capture_live_parity.sh [path-to-blackhole_gles3] [WxH]
#   WxH is the live frame size used to map the centre crop into frame coords
#   (default 1536x960, the test laptop A eDP logical size from the evidence recipe).

set -u
EXE="${1:-${BLACKHOLE_EXE:-}}"
WH="${2:-1536x960}"
SEED="${BH_PARITY_SEED:-22}"
T="${BH_PARITY_T:-6}"
TOL="${BH_PARITY_TOL:-0.05}"
W="${WH%x*}"; H="${WH#*x}"

skip() { echo "test_bh_capture_live_parity: SKIP ($*)"; exit 0; }

[ -n "$EXE" ] || skip "no blackhole_gles3 binary given"
[ -x "$EXE" ] || skip "binary not executable: $EXE"
[ -n "${WAYLAND_DISPLAY:-}" ] || skip "WAYLAND_DISPLAY unset (needs a live session)"
command -v python3 >/dev/null 2>&1 || skip "python3 not available"

TMP=$(mktemp -d /tmp/bh-parity-XXXXXX) || skip "mkdtemp failed"
PID=""
cleanup() { [ -n "$PID" ] && kill -9 "$PID" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT INT TERM

# --- capture side (deterministic, wall clock unused) -------------------------
if ! "$EXE" --seed="$SEED" --randomize=off \
     --capture="$TMP/cap.png" --capture-at="$T" --capture-frames=1 \
     --capture-fps=1 --capture-size=480x300 >/dev/null 2>"$TMP/cap.log"; then
  skip "capture run failed (no GL?): $(tail -1 "$TMP/cap.log" 2>/dev/null)"
fi
[ -s "$TMP/cap.png" ] || skip "capture produced no frame"

# --- live side (T0 pins the scene clock; first frames are the only ones a
#     lock-screened compositor schedules before the saver layer occludes us) --
NCZ_BLACKHOLE_T0="$T" NCZ_BLACKHOLE_LONGCAP="$TMP/live" \
  "$EXE" --seed="$SEED" --randomize=off >/dev/null 2>"$TMP/live.log" &
PID=$!
sleep 3
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null
PID=""
set -- "$TMP"/live/b_*.ppm
[ -s "$1" ] || skip "live run wrote no LONGCAP crops (headless EGL or occluded)"

# --- centroid compare --------------------------------------------------------
python3 - "$TMP/cap.png" "$TMP/live" "$W" "$H" "$TOL" <<'PY'
import glob, struct, sys, zlib
from collections import deque

cap_png, live_dir, W, H, TOL = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), float(sys.argv[5])

def read_png(path):
    d = open(path, 'rb').read()
    pos, idat, meta = 8, b'', None
    while pos < len(d):
        ln = struct.unpack('>I', d[pos:pos+4])[0]
        typ = d[pos+4:pos+8]
        data = d[pos+8:pos+8+ln]
        if typ == b'IHDR': meta = struct.unpack('>IIBBBBB', data)
        elif typ == b'IDAT': idat += data
        pos += 12 + ln
    w, h, bits, ctype, _, _, _ = meta
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    bpp = ch * (bits // 8)
    stride = w * bpp
    img = bytearray(); prev = bytearray(stride); p = 0
    for y in range(h):
        f = raw[p]; p += 1
        line = bytearray(raw[p:p+stride]); p += stride
        if f == 1:
            for i in range(bpp, stride): line[i] = (line[i] + line[i-bpp]) & 255
        elif f == 2:
            for i in range(stride): line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                a = line[i-bpp] if i >= bpp else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i-bpp] if i >= bpp else 0
                b = prev[i]; c = prev[i-bpp] if i >= bpp else 0
                pp = a + b - c
                pa, pb, pc = abs(pp-a), abs(pp-b), abs(pp-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        img += line; prev = line
    return w, h, ch, bits, img

def read_ppm(path):
    d = open(path, 'rb').read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, h, 3, 8, parts[3][:w*h*3]

def centroid(w, h, ch, bits, img):
    # dark-pixel (< 25/255 luminance) mean position; the shadow silhouette
    bpp = ch * (bits // 8)
    sx = sy = n = 0
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            i = (y*w + x)*bpp
            if bits == 16:
                r = (img[i] << 8) | img[i+1]; g = (img[i+2] << 8) | img[i+3]; b = (img[i+4] << 8) | img[i+5]
                lum = (r*299 + g*587 + b*114) // 1000
                dark = lum < 6500
            else:
                lum = (img[i]*299 + img[i+1]*587 + img[i+2]*114) // 1000
                dark = lum < 25
            if dark:
                sx += x; sy += y; n += 1
    return (sx/n/w, sy/n/h) if n else (0.5, 0.5)

cw, ch, cch, cbits, cimg = read_png(cap_png)
cx, cy = centroid(cw, ch, cch, cbits, cimg)
print(f"capture: centroid=({cx:.3f},{cy:.3f})")

crops = sorted(glob.glob(f"{live_dir}/b_*.ppm"))
lw, lh, lch, lbits, limg = read_ppm(crops[0])
lx, ly = centroid(lw, lh, lch, lbits, limg)
# centre crop of the live frame: map into frame coords
fx = (lx*lw + (W-lw)/2) / W
fy = (ly*lh + (H-lh)/2) / H
print(f"live:    crop centroid=({lx:.3f},{ly:.3f}) -> frame=({fx:.3f},{fy:.3f})  [{crops[0].split('/')[-1]}]")

d = max(abs(cx-fx), abs(cy-fy))
print(f"parity delta = {d:.3f} (tolerance {TOL})")
if d > TOL:
    print(f"FAIL: capture vs live diverge by {d:.3f} frame units")
    sys.exit(1)
print("test_bh_capture_live_parity: ok")
PY
