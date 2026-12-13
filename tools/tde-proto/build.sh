#!/bin/bash
# build the prototype against the Homebrew SDL3; run with TDE_ANGLE pointing at a libANGLE.dylib
#
# The compiler's own exit status is the script's exit status: a failed or missing compile
# must not report success. Diagnostics are filtered for readability only.
cd "$(dirname "$0")" || exit 1

if ! command -v clang >/dev/null 2>&1; then
    echo "build.sh: clang not found" >&2
    exit 1
fi
if ! pkg-config --exists sdl3; then
    echo "build.sh: sdl3 not found via pkg-config" >&2
    exit 1
fi

clang -O2 $(pkg-config --cflags sdl3) tde.c -o tde $(pkg-config --libs sdl3) -lm 2>build.log
status=$?
grep -E "error|warning: (implicit|incompatible)" build.log | head -20
if [ $status -ne 0 ]; then
    echo "build.sh: compile failed (exit $status)" >&2
    exit $status
fi
if [ ! -x tde ]; then
    echo "build.sh: compile reported success but no tde binary exists" >&2
    exit 1
fi
rm -f build.log
exit 0
