#!/bin/bash
# usage: ports/settings/build-macos.sh <imgui-dir> <out-dir> [version] [icon.png]
# Builds "NCZ Black Hole Settings.app" (SDL3 + Dear ImGui, native OpenGL), ad-hoc signed.
# Needs SDL3 from ports/macos/build-deps.sh (bundled into the app). The settings app starts the
# separately installed "NCZ Black Hole.app" for its Preview button.
set -eu
imgui="$1"; out="$2"; ver="${3:-0.1.0}"; icon="${4:-}"
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../.."
app="$out/NCZ Black Hole Settings.app"
min="$(cat "$root/ports/macos/min-macos")"
sdlp="$(pkg-config --variable=prefix sdl3)"
rm -rf "$app"; mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$app/Contents/Frameworks"
clang++ -arch arm64 -std=c++17 -O2 -mmacosx-version-min="$min" \
  -I"$imgui" -I"$imgui/backends" $(pkg-config --cflags sdl3) \
  "$here/settings_main.cpp" "$imgui"/imgui.cpp "$imgui"/imgui_draw.cpp "$imgui"/imgui_tables.cpp "$imgui"/imgui_widgets.cpp \
  "$imgui"/backends/imgui_impl_sdl3.cpp "$imgui"/backends/imgui_impl_opengl3.cpp \
  -o "$app/Contents/MacOS/NCZ-BlackHole-Settings" $(pkg-config --libs sdl3) -framework OpenGL -framework Cocoa
lib="$(readlink -f "$sdlp/lib/libSDL3.0.dylib")"
cp "$lib" "$app/Contents/Frameworks/libSDL3.0.dylib"; chmod u+w "$app/Contents/Frameworks/libSDL3.0.dylib"
install_name_tool -id "@rpath/libSDL3.0.dylib" "$app/Contents/Frameworks/libSDL3.0.dylib"
dep="$(otool -L "$app/Contents/MacOS/NCZ-BlackHole-Settings" | awk '/libSDL3/{print $1; exit}')"
install_name_tool -change "$dep" "@rpath/libSDL3.0.dylib" "$app/Contents/MacOS/NCZ-BlackHole-Settings"
install_name_tool -add_rpath "@executable_path/../Frameworks" "$app/Contents/MacOS/NCZ-BlackHole-Settings"
cp "$root/assets/screensaver-chooser/options/blackhole.tsv" "$app/Contents/Resources/blackhole-options.tsv"
cp -R "$root/assets/screensaver-chooser/options/presets/blackhole" "$app/Contents/Resources/presets"
iconkey=""
if [ -n "$icon" ] && [ -f "$icon" ]; then
    set_dir="$out/settings-icon.iconset"; rm -rf "$set_dir"; mkdir -p "$set_dir"
    for s in 16 32 128 256 512; do
        sips -z $s $s "$icon" --out "$set_dir/icon_${s}x${s}.png" >/dev/null
        sips -z $((s*2)) $((s*2)) "$icon" --out "$set_dir/icon_${s}x${s}@2x.png" >/dev/null
    done
    iconutil -c icns "$set_dir" -o "$app/Contents/Resources/NCZBlackHoleSettings.icns"; rm -rf "$set_dir"
    iconkey="<key>CFBundleIconFile</key><string>NCZBlackHoleSettings</string>"
fi
cat > "$app/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>NCZ Black Hole Settings</string>
<key>CFBundleDisplayName</key><string>NCZ Black Hole Settings</string>
<key>CFBundleIdentifier</key><string>com.ncz-os.blackhole.settings</string>
<key>CFBundleExecutable</key><string>NCZ-BlackHole-Settings</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$ver</string>
<key>LSMinimumSystemVersion</key><string>$min</string>
<key>NSHighResolutionCapable</key><true/>
<key>LSApplicationCategoryType</key><string>public.app-category.utilities</string>
$iconkey
</dict></plist>
PL
codesign --force --deep --sign - "$app"; codesign --verify --deep --strict "$app"
"$root/ports/macos/check-min-macos.sh" "$app"
echo "$app"
