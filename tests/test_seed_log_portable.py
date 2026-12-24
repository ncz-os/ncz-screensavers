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
    # The fallback block may pick a platform value (Darwin's real flag on
    # macOS, where strict -std=c11 hides it) but must define 0 for the rest
    # (mingw), and must come before the first open().
    m = re.search(
        r"#ifndef %s\n(?:#\s*(?:if|ifdef|else|define|endif)[^\n]*\n)*?#\s*define %s 0\n(?:#\s*(?:endif|else|define)[^\n]*\n)*?#endif" % (flag, flag),
        text,
    )
    if not m or m.end() > use:
        sys.exit("%s fallback missing or after its first use" % flag)
print("ok")
