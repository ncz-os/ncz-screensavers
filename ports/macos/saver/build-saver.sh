#!/bin/bash
# usage: ports/macos/saver/build-saver.sh <dist-dir> [version]
# Wraps the app bundle in <dist-dir> into NCZ Black Hole.saver. Ad-hoc signed.
set -eu
dist="$1"; ver="${2:-0.1.0}"
here="$(cd "$(dirname "$0")" && pwd)"
saver="$dist/NCZ Black Hole.saver"
rm -rf "$saver"
mkdir -p "$saver/Contents/MacOS" "$saver/Contents/Resources"
clang -arch arm64 -bundle -fobjc-arc -mmacosx-version-min=12.0 -o "$saver/Contents/MacOS/NCZBlackHoleSaver" \
    "$here/NCZBlackHoleSaverView.m" -framework ScreenSaver -framework Cocoa -framework IOSurface -framework QuartzCore
cp -R "$dist/NCZ Black Hole.app" "$saver/Contents/Resources/"
cat > "$saver/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>NCZ Black Hole</string>
<key>CFBundleIdentifier</key><string>com.ncz-os.blackhole.saver</string>
<key>CFBundleExecutable</key><string>NCZBlackHoleSaver</string>
<key>CFBundlePackageType</key><string>BNDL</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$ver</string>
<key>NSPrincipalClass</key><string>NCZBlackHoleSaverView</string>
<key>LSMinimumSystemVersion</key><string>12.0</string>
</dict></plist>
PL
codesign --force --deep --sign - "$saver"
codesign --verify --deep --strict "$saver"
ls -d "$saver"
