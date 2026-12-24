#!/usr/bin/env python3
import subprocess
import sys

binary, version_script = sys.argv[1:]
text = subprocess.run([binary, "--about"], check=True, text=True,
                      stdout=subprocess.PIPE).stdout
version = subprocess.run([version_script], check=True, text=True,
                         stdout=subprocess.PIPE).stdout.strip()
required = ["Copyright (c) 2026 NCZ OS", "Otto Seiskari", "Adriwin",
            "steeltroops-ai", "SDL3", "ANGLE", "libpng", "MIT License",
            "Permission is hereby granted", "zlib", "BSD-3-Clause",
            "does not collect", "Contents/Resources/Licenses"]
missing = [item for item in required if item not in text]
if missing:
    raise SystemExit("missing about text: " + ", ".join(missing))
if "Version " + version not in text:
    raise SystemExit("about version does not match ports/bh-version.sh")
if "CC-BY-NC" in text and "CC-BY-NC Milky Way texture is not used" not in text:
    raise SystemExit("about text claims use of CC-BY-NC material")
