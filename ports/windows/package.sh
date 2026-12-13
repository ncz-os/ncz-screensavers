#!/bin/bash
# usage: ports/windows/package.sh <ABSOLUTE build-dir> <ABSOLUTE out-dir> [version]
# version defaults to the Black Hole release version (ports/bh-version.sh).
# Produces NCZ-BlackHole-Setup-<ver>.exe (machine-wide, admin) and NCZ-BlackHole-UserSetup-<ver>.exe (per-user, no admin).
# Needs zig (cross C compiler) and makensis. Stages files, builds the .scr stub, builds the installer.
set -eu
build="$1"; out="$2"
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
ver="${3:-$("$here/../bh-version.sh")}"
stage="$out/stage"
rm -rf "$stage"; mkdir -p "$stage/app"
# Version resource fields for the .scr (same "x.y.z" the installers are built with).
resver="$(printf '%s' "${ver#v}" | awk -F. '{printf "%d,%d,%d,0", $1+0, $2+0, $3+0}')"
sdl="$build/ports/sdl"
cp "$sdl"/blackhole_gles3.exe "$sdl"/SDL3.dll "$sdl"/libEGL.dll "$sdl"/libGLESv2.dll "$sdl"/d3dcompiler_47.dll "$stage/app/"
# The settings helper is optional: only copy it when the build produced it.
# An explicit if keeps the optional copy independent of set -e semantics.
if [ -f "$sdl/blackhole_settings.exe" ]; then
    cp "$sdl/blackhole_settings.exe" "$stage/app/"
fi
cp -R "$sdl/shaders" "$sdl/presets" "$stage/app/"
cp "$root/assets/screensaver-chooser/options/blackhole.tsv" "$stage/app/blackhole-options.tsv"
cp "$root/LICENSE" "$stage/LICENSE.txt"
cat >> "$stage/LICENSE.txt" <<'TXT'

Third-party components: SDL3 (zlib license), ANGLE (BSD-3-Clause, The ANGLE Project Authors).
TXT
# The resource script carries string resource ID 1, the name Screen Saver
# Settings shows. Both installer flavors ship this same .scr.
zig rc /:auto-includes gnu -DVER="${resver}" -fo "$stage/saver_resources.res" "$here/saver_resources.rc"
zig cc -target x86_64-windows-gnu -O2 -Wl,--subsystem,windows -o "$stage/NCZ-BlackHole.scr" "$here/saver_stub.c" "$stage/saver_resources.res" -luser32 -lgdi32 -lkernel32
rm -f "$stage/saver_resources.res"
makensis -V2 -DVERSION="$ver" -DSTAGE="$stage" -DOUTDIR="$out" "$here/installer.nsi"
makensis -V2 -DPERUSER -DVERSION="$ver" -DSTAGE="$stage" -DOUTDIR="$out" "$here/installer.nsi"
for f in "$out"/NCZ-BlackHole-Setup-"$ver".exe "$out"/NCZ-BlackHole-UserSetup-"$ver".exe; do ls -la "$f"; shasum -a 256 "$f"; done
