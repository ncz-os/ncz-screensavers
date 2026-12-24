#!/bin/bash
# usage: ports/linux/package.sh <ABSOLUTE build-dir> <ABSOLUTE out-dir> [version]
# Writes NCZ-BlackHole-<version>-linux-<machine>.tar.gz: one folder with the engine,
# the settings app and the libraries they need. Build the engine with
# -Dplatform_backend=sdl and the settings app with ports/settings/build-linux.sh first.
# Needs patchelf.
set -eu
build="$1"; out="$2"
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
ver="${3:-$("$here/../bh-version.sh")}"
sdl="$build/ports/sdl"
name="NCZ-BlackHole-$ver-linux-$(uname -m)"
app="$out/$name"
rm -rf "$app"; mkdir -p "$app/lib"
cp "$sdl/blackhole_gles3" "$sdl/blackhole_settings" "$app/"
cp -R "$sdl/shaders" "$sdl/presets" "$app/"
cp "$root/assets/screensaver-chooser/options/blackhole.tsv" "$app/blackhole-options.tsv"
cp "$here/install.sh" "$here/uninstall.sh" "$here/README.txt" "$app/"
cp "$root/plugin/screensaver/dev.ncz.screensaver.svg" "$app/ncz-blackhole.svg"
# SDL3 and libpng travel with the program; the C library and the graphics driver
# are the ones of the system.
for lib in libSDL3.so.0 libpng16.so.16; do
    path="$(ldd "$sdl/blackhole_gles3" | awk -v l="$lib" '$1 == l { print $3 }')"
    [ -n "$path" ] || { echo "package.sh: $lib not found" >&2; exit 1; }
    cp -L "$path" "$app/lib/$lib"
    patchelf --set-rpath '$ORIGIN' "$app/lib/$lib"
done
for exe in blackhole_gles3 blackhole_settings; do
    patchelf --set-rpath '$ORIGIN/lib' "$app/$exe"
done
strip "$app/blackhole_gles3" "$app/blackhole_settings"
{
    cat "$root/LICENSE"
    printf '\nThird-party components: SDL3 (zlib license), libpng (PNG Reference Library License), Dear ImGui (MIT License).\n\n'
    cat "$root/ports/macos/licenses/SDL3-LICENSE.txt"; echo
    cat "$root/ports/macos/licenses/libpng-LICENSE.txt"; echo
    cat "$here/imgui-LICENSE.txt"
} > "$app/LICENSE.txt"
tar -C "$out" --owner=0 --group=0 --sort=name -czf "$out/$name.tar.gz" "$name"
sha256sum "$out/$name.tar.gz"
