#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fail if a tree about to be published holds closed app sources.

Usage: check-public-tree.py [<tree-ish>] (default HEAD), run inside the repository
that holds the tree. The patterns are the closed-app-sources block of
tools/public-exclude.txt next to this script. Exit 0 clean, 1 found, 2 error.
"""

import fnmatch
import pathlib
import subprocess
import sys


def patterns():
    text = (pathlib.Path(__file__).resolve().parent / "public-exclude.txt").read_text()
    block = text.split("# BEGIN closed-app-sources\n", 1)[1].split(
        "# END closed-app-sources", 1
    )[0]
    return [line.strip() for line in block.splitlines() if line.strip()]


# App interface code that lives inside otherwise public files.
INLINE = {
    "src/gles3_harness_sdl.c": ("bh_settings_mac", "bh_idle_mac"),
    "ports/settings/settings_main.cpp": ("__APPLE__", "_WIN32"),
}


def inline_hits(ref, paths):
    hits = []
    for path, words in INLINE.items():
        if path not in paths:
            continue
        text = subprocess.run(
            ["git", "cat-file", "blob", f"{ref}:{path}"],
            capture_output=True,
            check=True,
        ).stdout.decode(errors="replace")
        if any(word in text for word in words):
            hits.append(f"{path} (inline app code)")
    return hits


def closed(path, pats):
    return any(
        path.startswith(p) if p.endswith("/") else fnmatch.fnmatchcase(path, p)
        for p in pats
    )


def main(argv):
    pats = patterns()
    ref = argv[1] if len(argv) > 1 else "HEAD"
    out = subprocess.run(
        ["git", "ls-tree", "-r", "-z", "--full-tree", "--name-only", ref],
        capture_output=True,
        check=False,
    )
    if out.returncode or not pats:
        print(
            "check-public-tree: cannot read the tree or the pattern block",
            file=sys.stderr,
        )
        return 2
    paths = {p for p in out.stdout.decode().split("\0") if p}
    bad = sorted(p for p in paths if closed(p, pats)) + inline_hits(ref, paths)
    for path in bad:
        print(path)
    print(
        f"check-public-tree: {len(bad)} closed app source path(s) in {ref}",
        file=sys.stderr,
    )
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
