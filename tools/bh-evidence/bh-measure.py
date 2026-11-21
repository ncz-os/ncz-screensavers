#!/usr/bin/env python3
"""bh-measure.py -- measure black-hole screensaver frames without any deps.

WHY THIS EXISTS
  The arm64 test boards have no PIL and no numpy, and the acceptance criteria for
  this screensaver are geometric, not aesthetic: the hole must stay near the
  centre, the shadow must stay inside a radius band, and the view must never look
  static. This decodes the 16-bit PNGs the engine's capture mode writes and
  reports exactly those three numbers plus a motion score.

USAGE
  bh-measure.py FRAME.png [FRAME.png ...]        one row per frame (TSV)
  bh-measure.py --motion A.png B.png             centring of A, motion A->B
  bh-measure.py --json A.png B.png ...           one JSON document

METRICS
  centre%    distance from the frame centre to the estimated hole centre, as a
             percentage of frame height. <=4 is the aim clamp's contract.
  radius%    median angular radius of the shadow (walk out from the hole centre
             until the lensed ring brightens), as a percentage of frame height.
             The product band is 5-25.
  motion     mean |dL| between the two frames, 0-1.
  changed%   pixels whose luminance moved more than 8/255.

NOTE ON THE CENTRE ESTIMATE
  The ring is found by walking 36 rays outward from the brightest-region centroid
  and taking the first radius where luminance crosses 30% of the frame's p99. That
  is the inner edge of the lensed disk, i.e. the shadow's rim. It deliberately
  does NOT use a "dark blob" threshold: deep space is as dark as the shadow, so a
  darkness test cannot tell the two apart.
"""
import json
import struct
import sys
import zlib

MAX_W = 320          # downsample target: fast enough on a Cortex-A76, fine for geometry
RAY_COUNT = 36
RING_LEVEL = 0.30    # fraction of p99 that counts as "the bright ring"
P99_MIX = 0.99


# ---------------------------------------------------------------- PNG decoding
def _paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def read_png(path, *, rgb=False):
    """Return rows of 0–255 luma or normalized RGB triples."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, w = 8, [], None
    h = depth = ctype = interlace = None
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        ctag = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctag == b"IHDR":
            w, h, depth, ctype, _comp, _filt, interlace = struct.unpack(">IIBBBBB", body)
        elif ctag == b"IDAT":
            idat.append(body)
        elif ctag == b"IEND":
            break
    if interlace:
        raise ValueError(f"{path}: interlaced PNGs are not produced by capture mode")
    raw = zlib.decompress(b"".join(idat))
    channels = {0: 1, 2: 3, 4: 2, 6: 4}[ctype]
    bpp = channels * (depth // 8)
    stride = w * bpp
    out, prev = [], bytearray(stride)
    off = 0
    for _y in range(h):
        ft = raw[off]
        off += 1
        line = bytearray(raw[off:off + stride])
        off += stride
        if ft == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 0xFF
        elif ft == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif ft == 3:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif ft == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                c = prev[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + _paeth(a, prev[i], c)) & 0xFF
        out.append(bytes(line))
        prev = line

    step = max(1, w // MAX_W)
    rows = []
    for y in range(0, h, step):
        line = out[y]
        px = []
        if depth == 16:
            for x in range(0, w, step):
                base = x * bpp
                if channels >= 3:
                    r = line[base] << 8 | line[base + 1]
                    g = line[base + 2] << 8 | line[base + 3]
                    b = line[base + 4] << 8 | line[base + 5]
                    px.append((r / 65535, g / 65535, b / 65535) if rgb else
                              (0.2126 * r + 0.7152 * g + 0.0722 * b) / 257.0)
                else:
                    v = line[base] << 8 | line[base + 1]
                    px.append((v / 65535,) * 3 if rgb else v / 257.0)
        else:
            for x in range(0, w, step):
                base = x * bpp
                if channels >= 3:
                    r, g, b = line[base:base + 3]
                    px.append((r / 255, g / 255, b / 255) if rgb else
                              0.2126 * r + 0.7152 * g + 0.0722 * b)
                else:
                    v = line[base]
                    px.append((v / 255,) * 3 if rgb else float(v))
        rows.append(px)
    return len(rows[0]), len(rows), rows


# ------------------------------------------------------------------- geometry
def pct(sorted_vals, q):
    if not sorted_vals:
        return 0.0
    i = min(len(sorted_vals) - 1, max(0, int(q * (len(sorted_vals) - 1))))
    return sorted_vals[i]


def analyse(path):
    """Locate the shadow: the largest dark region that the bright ring encloses.

    Deep space is as dark as the shadow, so a plain darkness threshold cannot
    separate them. What separates them is topology: the lensed disk wraps the
    shadow, so the shadow is a dark region the frame border cannot reach. If the
    ring has a gap the shadow leaks into space and we say so instead of guessing.
    """
    w, h, rows = read_png(path)
    flat = [v for row in rows for v in row]
    s = sorted(flat)
    lo, hi = pct(s, 0.01), pct(s, P99_MIX)
    hi = max(hi, 1.0)
    bright = 0.35 * hi
    seen = [[False] * w for _ in range(h)]
    best = None
    for y0 in range(h):
        for x0 in range(w):
            if seen[y0][x0] or rows[y0][x0] >= bright:
                continue
            stack = [(x0, y0)]
            seen[y0][x0] = True
            n = sx = sy = 0.0
            edge = False
            blob = []
            while stack:
                x, y = stack.pop()
                blob.append((x, y))
                n += 1
                sx += x
                sy += y
                if x in (0, w - 1) or y in (0, h - 1):
                    edge = True
                for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if 0 <= nx < w and 0 <= ny < h and not seen[ny][nx] and rows[ny][nx] < bright:
                        seen[ny][nx] = True
                        stack.append((nx, ny))
            if edge or n < 0.0008 * w * h:
                continue
            # a shadow is roughly round: reject thin slivers the disk encloses.
            # Measure the width over THIS blob only (seen[] spans every blob
            # visited so far and overestimates), and enforce the rejection the
            # comment promises: a sliver is far wider than the diameter of a
            # round blob with the same area.
            cyi = int(sy / n)
            band = [bx for (bx, by) in blob
                    if max(0, cyi - 2) <= by < min(h, cyi + 3)]
            if not band:
                continue
            bw = 1 + max(band) - min(band)
            diam = 2.0 * (n / 3.141592653589793) ** 0.5
            if bw > 3.0 * diam:
                continue
            if best is None or n > best[0]:
                best = (n, sx / n, sy / n, bw)
    if best is None:
        # ring gap: fall back to the frame centre, and say the estimate is weak
        cx, cy = w / 2.0, h / 2.0
        rad = None
        gapped = True
    else:
        n, cx, cy, bw = best
        rad = (n / 3.141592653589793) ** 0.5      # equivalent radius of the area
        gapped = False
    # radius from the rim, measured along rays out of the centre (more faithful
    # than area when the disk crosses in front of the shadow). The rim points
    # form a circle, so their mean is a better centre than a dark blob's centroid:
    # iterate three times from the blob centre and let it converge.
    hit = RING_LEVEL * hi
    rim = None
    for _ in range(3):
        radii, pts = [], []
        for i in range(RAY_COUNT):
            ang = 2.0 * 3.141592653589793 * i / RAY_COUNT
            dx, dy = __import__("math").cos(ang), __import__("math").sin(ang)
            r = 0.0
            while r < 0.5 * min(w, h):
                x = int(round(cx + dx * r))
                y = int(round(cy + dy * r))
                if not (0 <= x < w and 0 <= y < h):
                    break
                if rows[y][x] >= hit:
                    radii.append(r)
                    pts.append((cx + dx * r, cy + dy * r))
                    break
                r += 0.5
        if len(pts) < RAY_COUNT // 3:
            break
        cx = sum(p[0] for p in pts) / len(pts)
        cy = sum(p[1] for p in pts) / len(pts)
        radii.sort()
        rim = radii[len(radii) // 2]
    off = ((cx - w / 2) ** 2 + (cy - h / 2) ** 2) ** 0.5
    return dict(frame=path, w=w, h=h, ok=not gapped,
                centre_pct=round(100.0 * off / h, 2),
                radius_pct=round(100.0 * rim / h, 2) if rim else None,
                area_radius_pct=round(100.0 * rad / h, 2) if rad else None,
                ring_hits=len(radii), gapped=gapped,
                mean=round(sum(flat) / len(flat), 1),
                p99=round(hi, 1), dark=round(lo, 1), rows=rows)


def fingerprint(path, side=16):
    """16x16 luminance fingerprint, contrast-normalised.

    Perception, not parameters: two shots 1 r_s apart near the horizon look
    nothing alike, two shots 1 r_s apart at 100 r_s look identical. A
    low-resolution, mean-removed, unit-variance fingerprint compares what the
    eye gets rather than what the option table says.
    """
    w, h, rows = read_png(path)
    out = []
    for gy in range(side):
        y0 = gy * h // side
        y1 = max(y0 + 1, (gy + 1) * h // side)
        for gx in range(side):
            x0 = gx * w // side
            x1 = max(x0 + 1, (gx + 1) * w // side)
            tot = n = 0.0
            for y in range(y0, min(y1, h)):
                row = rows[y]
                for x in range(x0, min(x1, w)):
                    tot += row[x]
                    n += 1
            out.append(tot / n if n else 0.0)
    mean = sum(out) / len(out)
    var = (sum((v - mean) ** 2 for v in out) / len(out)) ** 0.5 or 1.0
    return [(v - mean) / var for v in out]


def distance(fa, fb):
    """1 - Pearson correlation of the fingerprints: 0 = the same picture."""
    n = min(len(fa), len(fb))
    dot = sum(fa[i] * fb[i] for i in range(n)) / n
    return round(1.0 - max(-1.0, min(1.0, dot)), 4)


def diversity(paths):
    fps = [(p, fingerprint(p)) for p in paths]
    pairs = []
    for i in range(len(fps)):
        for j in range(i + 1, len(fps)):
            pairs.append(dict(a=paths[i].split("/")[-1], b=paths[j].split("/")[-1],
                              dist=distance(fps[i][1], fps[j][1])))
    pairs.sort(key=lambda x: x["dist"])
    same = [p for p in pairs if p["dist"] < 0.10]
    return pairs, same


def motion(a, b):
    ra = read_png(a)[2]
    rb = read_png(b)[2]
    h = min(len(ra), len(rb))
    w = min(len(ra[0]), len(rb[0]))
    tot = changed = 0
    n = 0
    for y in range(h):
        ra_y, rb_y = ra[y], rb[y]
        for x in range(w):
            d = abs(ra_y[x] - rb_y[x])
            tot += d
            if d > 8:
                changed += 1
            n += 1
    return round(tot / n / 255.0, 4), round(100.0 * changed / max(n, 1), 1)


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    as_json = "--json" in argv
    argv = [a for a in argv if a != "--json"]
    want_div = "--diversity" in argv
    argv = [a for a in argv if a != "--diversity"]
    if want_div:
        # perceptual spread across a set: how different are these shots really?
        pairs, same = diversity(argv)
        print(f"{len(argv)} frames, {len(pairs)} pairs")
        print("closest pairs (dist 0.00 = identical, >=0.35 = clearly a different shot):")
        for p in pairs[:8]:
            print(f"  {p['dist']:.3f}  {p['a']} <-> {p['b']}")
        if pairs:
            dists = [p["dist"] for p in pairs]
            dists.sort()
            print(f"min={dists[0]:.3f} median={dists[len(dists)//2]:.3f} max={dists[-1]:.3f}")
        print(f"near-duplicates (dist<0.10): {len(same)}"
              + ("  <-- clustering" if len(same) > max(1, len(pairs) // 10) else ""))
        if as_json:
            print(json.dumps(dict(pairs=pairs[:50], near_duplicates=len(same)), indent=1))
        return 0
    do_motion = "--motion" in argv
    argv = [a for a in argv if a != "--motion"]
    results = []
    for p in argv:
        try:
            results.append(analyse(p))
        except Exception as exc:                     # noqa: BLE001 - report, never crash a battery
            results.append(dict(frame=p, ok=False, why=f"{type(exc).__name__}: {exc}"))
    pairs = []
    if do_motion and len(argv) >= 2:
        for i in range(len(argv) - 1):
            try:
                m, ch = motion(argv[i], argv[i + 1])
                pairs.append(dict(a=argv[i], b=argv[i + 1], motion=m, changed_pct=ch))
            except Exception as exc:                 # noqa: BLE001
                pairs.append(dict(a=argv[i], b=argv[i + 1], error=str(exc)))
    if as_json:
        print(json.dumps(dict(frames=[{k: v for k, v in r.items() if k != "rows"} for r in results],
                              pairs=pairs), indent=1))
        return 0
    print("frame\tcentre%\tradius%\tok\tmean\tp99\twhy")
    for r in results:
        print(f"{r['frame'].split('/')[-1]}\t{r.get('centre_pct','')}\t{r.get('radius_pct','')}\t"
              f"{r.get('ok')}\t{r.get('mean','')}\t{r.get('p99','')}\t{r.get('why','')}")
    for p in pairs:
        if "error" in p:
            print(f"motion {p['a'].split('/')[-1]}->{p['b'].split('/')[-1]}: {p['error']}")
        else:
            print(f"motion {p['a'].split('/')[-1]}->{p['b'].split('/')[-1]}: "
                  f"{p['motion']} changed={p['changed_pct']}%")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
