#!/bin/bash
# usage: ports/windows/package.sh <build-dir> <out-dir> [version]
# Needs zig (cross C compiler) and makensis. Stages files, builds the .scr stub, builds the installer.
set -eu
build="$1"; out="$2"; ver="${3:-0.1.0}"
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
stage="$out/stage"
rm -rf "$stage"; mkdir -p "$stage/app"
sdl="$build/ports/sdl"
cp "$sdl"/blackhole_gles3.exe "$sdl"/SDL3.dll "$sdl"/libEGL.dll "$sdl"/libGLESv2.dll "$sdl"/d3dcompiler_47.dll "$stage/app/"
[ -f "$sdl/blackhole_settings.exe" ] && cp "$sdl/blackhole_settings.exe" "$stage/app/"
cp -R "$sdl/shaders" "$sdl/presets" "$stage/app/"
cp "$root/assets/screensaver-chooser/options/blackhole.tsv" "$stage/app/blackhole-options.tsv"
cp "$root/LICENSE" "$stage/LICENSE.txt"
cat >> "$stage/LICENSE.txt" <<'TXT'

Third-party components: SDL3 (zlib license), ANGLE (BSD-3-Clause, The ANGLE Project Authors).
TXT
zig cc -target x86_64-windows-gnu -O2 -Wl,--subsystem,windows -o "$stage/NCZ-BlackHole.scr" "$here/saver_stub.c"
makensis -V2 -DVERSION="$ver" -DSTAGE="$stage" -DOUTDIR="$out" "$here/installer.nsi"
ls -la "$out"/NCZ-BlackHole-Setup-"$ver".exe
