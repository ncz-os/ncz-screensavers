#!/bin/bash
# usage: ports/macos/bundle-rpaths.sh <app>
# The build tree leaves package-manager rpaths in the binaries. dyld searches
# them first, so a machine with Homebrew would load its libraries instead of
# the bundled ones. Keep only the bundle's own rpath and fail if any remains.
set -euo pipefail
app="$1"
own="@executable_path/../Frameworks"
rpaths() { otool -l "$1" | awk '$1=="cmd"{r=($2=="LC_RPATH")} r&&$1=="path"{sub(/^ *path /,""); sub(/ \(offset [0-9]+\)$/,""); print}'; }
for bin in "$app"/Contents/MacOS/* "$app"/Contents/Frameworks/*.dylib; do
    [ -f "$bin" ] || continue
    found="$(rpaths "$bin")"
    while IFS= read -r p; do
        [ -z "$p" ] || [ "$p" = "$own" ] || install_name_tool -delete_rpath "$p" "$bin"
    done <<<"$found"
    case "$bin" in
        */Contents/MacOS/*) rpaths "$bin" | grep -qxF "$own" || install_name_tool -add_rpath "$own" "$bin" ;;
    esac
    if otool -L "$bin" | tail -n +2 | awk '{print $1}' | grep -vE '^(@rpath/[^/]+|/usr/lib/.*|/System/.*)$' | grep -q . ||
       rpaths "$bin" | grep -vxF "$own" | grep -q .; then
        echo "bundle-rpaths: $bin still refers outside the bundle" >&2
        exit 1
    fi
done
