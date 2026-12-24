#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Keep the native galaxy viewer and its bake on the same shader revision."""
import json
from pathlib import Path
import sys


def main():
    source = Path(sys.argv[1]).read_text(encoding="utf-8")
    with Path(sys.argv[2]).open("w", encoding="utf-8") as header:
        header.write("static const char bh_zoom_shader[] =\n")
        for line in source.splitlines(keepends=True):
            # Escape question marks as well to avoid C11 trigraphs in comments.
            literal = json.dumps(line, ensure_ascii=False).replace("?", r"\?")
            header.write(literal + "\n")
        header.write(";\n")


if __name__ == "__main__":
    main()
