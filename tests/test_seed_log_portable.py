#!/usr/bin/env python3
"""bh_seed_log.h must define open() flags that mingw lacks before it uses them,
so the Windows build compiles (O_CLOEXEC and O_NOFOLLOW are POSIX-only)."""
import pathlib
import re
import sys

src = pathlib.Path(__file__).resolve().parent.parent / "src" / "bh_seed_log.h"
text = src.read_text()
use = text.index("open(path")
for flag in ("O_CLOEXEC", "O_NOFOLLOW"):
    m = re.search(r"#ifndef %s\n#define %s 0\n#endif" % (flag, flag), text)
    if not m or m.start() > use:
        sys.exit("%s fallback missing or after its first use" % flag)
print("ok")
