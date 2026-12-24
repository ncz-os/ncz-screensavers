#!/usr/bin/env python3
"""Use the shader's small disk-density functions when baking sparse cubes."""

from pathlib import Path
import re
import sys


def disk_field(source: str) -> str:
    begin = source.find("float diskStructClumps(")
    if begin < 0:
        raise ValueError("missing diskStructClumps start marker")
    end = source.find("// End shared voxel disk density.", begin)
    if end < 0:
        raise ValueError("missing end marker after diskStructClumps")
    field = source[begin:end]
    for name in ("diskStructClumps", "diskStructStreams"):
        field, count = re.subn(rf"^float (?={name}\s*\()", "static float ",
                               field, flags=re.MULTILINE)
        if count != 1:
            raise ValueError(f"expected one {name} definition before the end marker")
        if not re.search(rf"{name}\([^)]*\bfloat\s+orbit_rate\s*,\s*float\s+flowTime\s*\)", field):
            raise ValueError(f"expected {name} to end with float orbit_rate and float flowTime parameters")
    field, count = re.subn(r"\bmax\(\s*r\s*,\s*0?\.5\s*\)", "fmaxf(r,.5f)", field)
    if count != 1:
        raise ValueError("expected one max(r,.5) radius floor in the disk field")
    return field


def main() -> None:
    shader = Path(sys.argv[1])
    try:
        field = disk_field(shader.read_text(encoding="utf-8"))
    except ValueError as error:
        raise SystemExit(f"{shader}: {error}") from None
    Path(sys.argv[2]).write_text(field, encoding="utf-8")


if __name__ == "__main__":
    main()
