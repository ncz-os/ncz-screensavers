#!/bin/bash
# usage: ports/macos/make-uninstaller.sh <out.app> <icon-1024.png>
# Double-click uninstaller: asks once, then removes the apps, the saver, caches and the installer receipt.
set -eu
out="$1"; icon="$2"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d "${TMPDIR:-$HOME/Projects}/uninstwork.XXXXXX")"
trap 'rm -rf "$work"' EXIT
rm -rf "$out"
mkdir -p "$out/Contents/MacOS" "$out/Contents/Resources"
osacompile -o "$work/syntax.scpt" "$here/uninstall/uninstall.applescript" # syntax check only
cp "$here/uninstall/uninstall.applescript" "$out/Contents/Resources/"
/usr/bin/clang -fobjc-arc -O2 -Wall -Wextra -arch arm64 -mmacosx-version-min="$(cat "$here/min-macos")" \
    "$here/uninstall/main.m" -framework AppKit -o "$out/Contents/MacOS/Uninstall-NCZ-BlackHole"
cat > "$out/Contents/Info.plist" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.ncz-os.blackhole.uninstall</string>
<key>CFBundleName</key><string>Uninstall NCZ Black Hole</string>
<key>CFBundleExecutable</key><string>Uninstall-NCZ-BlackHole</string>
<key>CFBundleIconFile</key><string>uninstall</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>LSMinimumSystemVersion</key><string>$(cat "$here/min-macos")</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
XML
python3 - "$icon" "$work/u.png" <<'PY'
import sys
from PIL import Image, ImageDraw
im = Image.open(sys.argv[1]).convert("RGBA")
d = ImageDraw.Draw(im)
cx, cy, r = 730, 730, 210
d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(190, 35, 35, 255), outline=(255, 255, 255, 255), width=18)
for a, b in (((-80, -80), (80, 80)), ((-80, 80), (80, -80))):
    d.line((cx + a[0], cy + a[1], cx + b[0], cy + b[1]), fill=(255, 255, 255, 255), width=34)
im.save(sys.argv[2])
PY
s="$work/i.iconset"; mkdir -p "$s"
for n in 16 32 128 256 512; do
    sips -z $n $n "$work/u.png" --out "$s/icon_${n}x${n}.png" >/dev/null
    sips -z $((n*2)) $((n*2)) "$work/u.png" --out "$s/icon_${n}x${n}@2x.png" >/dev/null
done
iconutil -c icns "$s" -o "$out/Contents/Resources/uninstall.icns"
cp "$here/set-default.sh" "$out/Contents/Resources/set-default.sh"
codesign --force --deep --sign - "$out"
"$here/check-min-macos.sh" "$out"
