#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# usage: ports/bh-version.sh
# Prints the Black Hole release version (x.y.z): the newest "## Black Hole x.y.z"
# heading of CHANGELOG.md. The macOS and Windows packagers use it when no
# version argument is given, so every platform's package carries the same one.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
ver="$(sed -n 's/^## Black Hole \([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\).*/\1/p' "$here/../CHANGELOG.md" | head -n 1)"
if [ -z "$ver" ]; then
    echo "bh-version.sh: no '## Black Hole x.y.z' heading in CHANGELOG.md" >&2
    exit 1
fi
printf '%s\n' "$ver"
