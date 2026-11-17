#!/usr/bin/env python3
"""Regenerate the golden frames in `tests/golden/` from the Python oracle.

The oracle is `tools/bh-console/ncz_bh_console.py`. This script is the ONLY
thing that writes `tests/golden/`; `cargo test` only reads it, so CI never needs
Python.

    ./generate-golden.py            # rewrite every golden
    ./generate-golden.py --check    # verify the goldens still match the oracle

Frame names are `SIZE_tTIME_depthDEPTH.ans`, e.g. `80x24_t3_depth24.ans`.
Every frame is rendered with `--no-info`, because the panel reads live system
state (time, load, temperature) and can never be byte-stable.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ORACLE = os.path.join(HERE, "..", "..", "ncz_bh_console.py")
GOLDEN = os.path.join(HERE, "golden")

SIZES = ["80x24", "120x40", "192x60"]
TIMES = ["3", "20", "140"]
DEPTHS = ["16", "256", "24"]
# --blocks is a second character set; cover it at the same sizes and times.
BLOCK_SIZES = ["80x24", "192x60"]


def cases():
    for size in SIZES:
        for t in TIMES:
            for d in DEPTHS:
                yield f"{size}_t{t}_depth{d}.ans", ["--size", size, "--t", t, "--depth", d]
    for size in BLOCK_SIZES:
        for t in ["3", "140"]:
            for d in ["16", "24"]:
                yield (
                    f"{size}_t{t}_depth{d}_blocks.ans",
                    ["--size", size, "--t", t, "--depth", d, "--blocks"],
                )


def render(args):
    cmd = [sys.executable, ORACLE, "--frame", "--no-info", *args]
    return subprocess.run(cmd, check=True, capture_output=True).stdout


def main(argv):
    check = "--check" in argv
    os.makedirs(GOLDEN, exist_ok=True)
    bad = 0
    for name, args in cases():
        want = render(args)
        path = os.path.join(GOLDEN, name)
        if check:
            try:
                have = open(path, "rb").read()
            except OSError:
                print(f"MISSING {name}")
                bad += 1
                continue
            if have != want:
                print(f"STALE   {name}")
                bad += 1
            else:
                print(f"ok      {name}")
        else:
            with open(path, "wb") as f:
                f.write(want)
            print(f"wrote   {name} ({len(want)} bytes)")
    if check:
        print(f"\n{'all goldens match the oracle' if not bad else f'{bad} golden(s) stale'}")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
