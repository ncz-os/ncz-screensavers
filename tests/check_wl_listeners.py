#!/usr/bin/env python3
"""Flag explicit NULLs in designated Wayland listener initializers.

libwayland-client aborts the whole process ("listener function for opcode N
is NULL") when the compositor sends an event whose listener slot is NULL, so
every slot of every *_listener initializer must name a handler.
Omitted members and positional initializers require separate review.
"""
import re
import sys
from pathlib import Path

SRC = Path(sys.argv[1] if len(sys.argv) > 1 else "src/gles3_harness.c")


def main():
    text = SRC.read_text()
    bad = []
    tables = 0
    for m in re.finditer(r"\bstruct (wl_\w+|wp_\w+|xdg_\w+|zwlr_\w+)_listener\s+(\w+)\s*=\s*\{(.*?)\};", text, re.S):
        tables += 1
        for slot in re.finditer(r"\.(\w+)\s*=\s*NULL\b", m.group(3)):
            bad.append(f"{m.group(2)}.{slot.group(1)}")
    if tables == 0:
        print("no listener tables found: wrong source path?")
        return 2
    if bad:
        print("NULL listener slots (libwayland aborts on these events): " + ", ".join(bad))
        return 1
    print(f"ok: {tables} listener tables, no explicit NULL slots")
    return 0


if __name__ == "__main__":
    sys.exit(main())
