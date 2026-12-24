#!/bin/bash
# usage: ports/windows/package.sh <ABSOLUTE build-dir> <ABSOLUTE out-dir> [version]
# version defaults to the Black Hole release version (ports/bh-version.sh).
# Produces one NCZ-BlackHole-Setup-<ver>.exe: "Just me" (no admin, default) or "All users" (asks for admin only then).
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
# The Start menu entry and the Settings button of Windows both open this program.
[ -f "$sdl/blackhole_settings.exe" ] || { echo "package.sh: $sdl/blackhole_settings.exe is missing; run ports/settings/build-windows.sh" >&2; exit 1; }
cp "$sdl/blackhole_settings.exe" "$stage/app/"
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
for f in "$out"/NCZ-BlackHole-Setup-"$ver".exe; do ls -la "$f"; shasum -a 256 "$f"; done
