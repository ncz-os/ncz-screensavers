#!/bin/bash
# usage: ports/macos/package.sh <build-dir> <out-dir> <libANGLE.dylib> [version] [icon.png]
# Builds NCZ Black Hole.app (SDL3 + ANGLE bundled, ad-hoc signed) and a .dmg.
# The libraries should come from build-deps.sh; check-min-macos.sh fails the build when one needs a newer
# macOS than ports/macos/min-macos.
# If "NCZ Black Hole Settings.app" (ports/settings/build-macos.sh) is already in <out-dir>, the .dmg carries it too.
set -eu
build="$1"; out="$2"; angle="$3"; icon="${5:-}"
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
# Default version: the Black Hole release version (ports/bh-version.sh).
ver="${4:-$("$here/../bh-version.sh")}"
app="$out/NCZ Black Hole.app"
min="$(cat "$here/min-macos")"
sdl="$build/ports/sdl"
# SDL loads this source at launch, including the conditional zoom paths.
# Check the staged copy before replacing a previously packaged app.
if ! cmp -s "$sdl/shaders/blackhole.frag" "$root/vendor/blackhole/blackhole.frag"; then
    echo "package.sh: missing or stale SDL blackhole.frag. Rebuild the SDL target before packaging." >&2
    exit 1
fi
rm -rf "$app" "$out/dmg-stage"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$app/Contents/Frameworks"
cp "$sdl/blackhole_gles3" "$app/Contents/MacOS/NCZ-BlackHole"
cp -R "$sdl/shaders" "$sdl/presets" "$app/Contents/Resources/"
cp "$root/assets/screensaver-chooser/options/blackhole.tsv" "$app/Contents/Resources/blackhole-options.tsv"
cp "$angle" "$app/Contents/Frameworks/libANGLE.dylib"

bundle_dep() {
    local bin="$1" dep
    otool -L "$bin" | tail -n +2 | awk '{print $1}' | while read -r dep; do
        case "$dep" in
            /usr/lib/*|/System/*) ;;
            /*)
                local name; name="$(basename "$dep")"
                if [ ! -f "$app/Contents/Frameworks/$name" ]; then
                    cp "$(readlink -f "$dep")" "$app/Contents/Frameworks/$name"
                    chmod u+w "$app/Contents/Frameworks/$name"
                    install_name_tool -id "@rpath/$name" "$app/Contents/Frameworks/$name"
                    bundle_dep "$app/Contents/Frameworks/$name"
                fi
                install_name_tool -change "$dep" "@rpath/$name" "$bin"
                ;;
        esac
    done
}
bundle_dep "$app/Contents/MacOS/NCZ-BlackHole"
"$here/bundle-rpaths.sh" "$app"
ls "$app/Contents/Frameworks"/libpng*.dylib >/dev/null 2>&1 ||
    { echo "package: built without libpng (no PNG captures); check PKG_CONFIG_PATH in the meson setup" >&2; exit 1; }

iconkey=""
if [ -n "$icon" ] && [ -f "$icon" ]; then
    set_dir="$out/icon.iconset"; rm -rf "$set_dir"; mkdir -p "$set_dir"
    for s in 16 32 128 256 512; do
        sips -z $s $s "$icon" --out "$set_dir/icon_${s}x${s}.png" >/dev/null
        sips -z $((s*2)) $((s*2)) "$icon" --out "$set_dir/icon_${s}x${s}@2x.png" >/dev/null
    done
    iconutil -c icns "$set_dir" -o "$app/Contents/Resources/NCZBlackHole.icns"
    rm -rf "$set_dir"
    iconkey="<key>CFBundleIconFile</key><string>NCZBlackHole</string>"
fi
cat > "$app/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>NCZ Black Hole</string>
<key>CFBundleDisplayName</key><string>NCZ Black Hole</string>
<key>CFBundleIdentifier</key><string>com.ncz-os.blackhole</string>
<key>CFBundleExecutable</key><string>NCZ-BlackHole</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$ver</string>
<key>LSMinimumSystemVersion</key><string>$min</string>
<key>NSHighResolutionCapable</key><true/>
<key>LSApplicationCategoryType</key><string>public.app-category.entertainment</string>
$iconkey
</dict></plist>
PL
cp "$root/LICENSE" "$app/Contents/Resources/LICENSE.txt"
cat >> "$app/Contents/Resources/LICENSE.txt" <<'TXT'

Third-party components: SDL3 (zlib license), ANGLE (BSD-3-Clause, The ANGLE Project Authors; static build from godot-angle-static), libpng (libpng license).
TXT
mkdir -p "$app/Contents/Resources/Licenses"
cp "$root/LICENSE" "$app/Contents/Resources/Licenses/NCZ-Black-Hole-Apache-2.0.txt"
cp "$root/vendor/blackhole-LICENSE.txt" "$app/Contents/Resources/Licenses/black-hole-MIT.txt"
cp "$root"/ports/macos/licenses/*.txt "$app/Contents/Resources/Licenses/"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
"$here/check-min-macos.sh" "$app"

stage="$out/dmg-stage"; mkdir -p "$stage"
cp -R "$app" "$stage/"
[ -d "$out/NCZ Black Hole Settings.app" ] && cp -R "$out/NCZ Black Hole Settings.app" "$stage/"
"$root/ports/macos/saver/build-saver.sh" "$out" "$ver" >/dev/null
cp -R "$out/NCZ Black Hole.saver" "$stage/"
ln -s /Applications "$stage/Applications"
dmg="$out/NCZ-BlackHole-$ver.dmg"
rm -f "$dmg"
hdiutil create -volname "NCZ Black Hole" -srcfolder "$stage" -ov -format UDZO "$dmg" >/dev/null
rm -rf "$stage"
ls -la "$dmg"
echo "The screen saver is in the disk image: double-click NCZ Black Hole.saver to install it."
