#!/usr/bin/env python3
"""Compare an ANSI frame from the Rust port against one from the Python oracle.

Dev/test helper only (never shipped, never needed by CI).

    ./compare_ansi.py reference.ans candidate.ans [--colours]

Compares glyphs exactly, and colours exactly unless --colours is given, in which
case the documented +-2-per-channel tolerance is applied. Prints the first
differing cells and a total, and exits non-zero on any mismatch.
"""
import re
import sys

SGR = re.compile(rb"\x1b\[([0-9;]*)m")
CUP_LINE = re.compile(rb"\x1b\[(\d+);(\d+)H")


def parse(raw: bytes):
    """Parse a full-screen frame into rows of (char, rgb-or-None)."""
    rows = []
    cur = []
    rgb = None
    i = 0
    line_no = 0
    while i < len(raw):
        if raw.startswith(b"\x1b[0m", i):
            rgb = None
            i += 4
            continue
        m = SGR.match(raw, i)
        if m:
            params = m.group(1).split(b";")
            if params and params[0] == b"38" and len(params) == 5 and params[1] == b"2":
                rgb = (int(params[2]), int(params[3]), int(params[4]))
            elif params and params[0] == b"38" and len(params) == 3 and params[1] == b"5":
                n = int(params[2])

                def c(x):
                    return 0 if x == 0 else 55 + x * 40

                if n < 16:
                    rgb = None
                elif n < 232:
                    n -= 16
                    rgb = (c(n // 36), c((n % 36) // 6), c(n % 6))
                else:
                    v = 8 + (n - 232) * 10
                    rgb = (v, v, v)
            elif len(params) == 2 and params[0] in (b"1", b"22") and 30 <= int(params[1]) <= 37:
                n = int(params[1]) - 30
                low, high = (85, 255) if params[0] == b"1" else (0, 170)
                rgb = tuple(high if n & bit else low for bit in (1, 2, 4))
            elif params and params[0].isdigit():
                rgb = None
            i = m.end()
            continue
        m = CUP_LINE.match(raw, i)
        if m:
            i = m.end()
            continue
        b = raw[i : i + 1]
        if b == b"\n":
            rows.append(cur)
            cur = []
            i += 1
            continue
        cur.append((b.decode("latin-1"), rgb))
        i += 1
    if cur:
        rows.append(cur)
    return rows


def main(argv):
    tol = "--colours" in argv or "--colors" in argv
    paths = [a for a in argv if not a.startswith("--")]
    ref = parse(open(paths[0], "rb").read())
    got = parse(open(paths[1], "rb").read())
    if len(ref) != len(got):
        print(f"row count differs: ref {len(ref)} got {len(got)}")
    glyph_bad = sum(abs(len(a)-len(b)) for a,b in zip(ref,got))
    colour_bad = 0
    shown = 0
    for r in range(min(len(ref), len(got))):
        if len(ref[r]) != len(got[r]):
            print(f"row {r}: width differs: ref {len(ref[r])} got {len(got[r])}")
        for c in range(min(len(ref[r]), len(got[r]))):
            (rc, rrgb), (gc, grgb) = ref[r][c], got[r][c]
            bad = rc != gc
            if not bad and rrgb != grgb:
                if not tol or rrgb is None or grgb is None:
                    bad = True
                else:
                    bad = any(abs(a - b) > 2 for a, b in zip(rrgb, grgb))
            if bad:
                if rc != gc:
                    glyph_bad += 1
                else:
                    colour_bad += 1
                if shown < 25:
                    shown += 1
                    print(f"  r{r} c{c}: ref {rc!r} {rrgb}  got {gc!r} {grgb}")
    total = glyph_bad + colour_bad
    print(
        f"{len(ref)}x{len(ref[0]) if ref else 0}: {glyph_bad} glyph mismatches, "
        f"{colour_bad} colour mismatches"
    )
    return 0 if total == 0 and len(ref) == len(got) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
