#!/bin/bash
# usage: ports/macos/build-deps.sh <prefix>
# Builds the libraries bundled in the macOS app (SDL3, libpng, ANGLE) for the oldest macOS in
# ports/macos/min-macos and installs them in <prefix>. Homebrew's bottles target the macOS they
# were built on, so a bundle made from them does not start on an older system.
# Then: PKG_CONFIG_PATH=<prefix>/lib/pkgconfig meson setup ... with angle_libraries pointing at
# <prefix>/lib/libANGLE.dylib, and package.sh <build> <out> <prefix>/lib/libANGLE.dylib.
# Update ports/macos/licenses when a version changes.
set -euo pipefail
[ $# -eq 1 ] || { sed -n '2s/^# //p' "$0" >&2; exit 2; }
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$1"; prefix="$(cd "$1" && pwd)"
min="$(cat "$here/min-macos")"
export MACOSX_DEPLOYMENT_TARGET="$min"
work="$(mktemp -d "$prefix/work.XXXXXX")"; trap 'rm -rf "$work"' EXIT
jobs="$(sysctl -n hw.ncpu)"

fetch() { # url sha256 file
    curl -fsSL --retry 3 -o "$work/$3" "$1"
    echo "$2  $work/$3" | shasum -a 256 -c - >/dev/null || { echo "build-deps: checksum mismatch for $3" >&2; exit 1; }
}
fetch https://github.com/libsdl-org/SDL/releases/download/release-3.4.16/SDL3-3.4.16.tar.gz \
    7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68 sdl.tar.gz
fetch https://downloads.sourceforge.net/project/libpng/libpng16/1.6.58/libpng-1.6.58.tar.xz \
    28eb403f51f0f7405249132cecfe82ea5c0ef97f1b32c5a65828814ae0d34775 png.tar.xz
fetch https://github.com/godotengine/godot-angle-static/releases/download/chromium%2F8118.1/godot-angle-static-arm64-macos-release.zip \
    e04ab7af05995749ec66f363a720ec72071ff85df6996a36127a4770962ceb6a angle.zip

common=(-DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET="$min"
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_NAME_DIR="$prefix/lib" -DCMAKE_INSTALL_LIBDIR=lib)
build() { # name cmake-args...
    local n="$1"; shift
    mkdir "$work/$n"; tar -xf "$work/$n".tar.* -C "$work/$n" --strip-components 1
    { cmake -S "$work/$n" -B "$work/$n/build" "${common[@]}" "$@" &&
        cmake --build "$work/$n/build" -j "$jobs" &&
        cmake --install "$work/$n/build"; } >"$work/$n.log" 2>&1 || { tail -40 "$work/$n.log" >&2; exit 1; }
}
build sdl -DSDL_TESTS=OFF -DSDL_STATIC=OFF
build png -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_STATIC=OFF -DPNG_FRAMEWORK=OFF
# zlib comes with macOS, which has no pkg-config file for it: without this the build finds no libpng.
for pc in "$prefix/lib/pkgconfig"/libpng*.pc; do
    [ -L "$pc" ] || sed -i '' -e 's/^\(Requires[.a-z]*:\).*zlib.*$/\1/' "$pc"
done

mkdir "$work/angle"; unzip -q "$work/angle.zip" -d "$work/angle"
clang++ -arch arm64 -std=c++17 -O2 -c "$here/astc-stub.cpp" -o "$work/astc-stub.o"
load=(); for a in EGL GLES ANGLE; do load+=("-Wl,-force_load,$work/angle/lib$a.macos.arm64.a"); done
fw=(); for f in Metal QuartzCore IOSurface Foundation AppKit CoreGraphics IOKit CoreFoundation CoreVideo; do fw+=(-framework "$f"); done
clang -arch arm64 -dynamiclib -mmacosx-version-min="$min" -install_name @rpath/libANGLE.dylib \
    -o "$prefix/lib/libANGLE.dylib" "$work/astc-stub.o" "${load[@]}" "${fw[@]}" -lc++

"$here/check-min-macos.sh" --min "$min" "$prefix/lib"/*.dylib
