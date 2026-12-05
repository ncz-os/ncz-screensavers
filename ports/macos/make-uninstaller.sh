#!/bin/bash
# usage: ports/macos/make-uninstaller.sh <out.app> <icon-1024.png>
# Double-click uninstaller: asks once, then removes the apps, the saver, caches and the installer receipt.
set -eu
out="$1"; icon="$2"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d "${TMPDIR:-$HOME/Projects}/uninstwork.XXXXXX")"
trap 'rm -rf "$work"' EXIT
rm -rf "$out"
osacompile -o "$out" "$here/uninstall/uninstall.applescript"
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
iconutil -c icns "$s" -o "$out/Contents/Resources/applet.icns"
cp "$here/set-default.sh" "$out/Contents/Resources/set-default.sh"
rm -f "$out/Contents/Resources/Assets.car"
/usr/libexec/PlistBuddy -c "Delete :CFBundleIconName" "$out/Contents/Info.plist" 2>/dev/null || true
/usr/libexec/PlistBuddy -c "Set :CFBundleName 'Uninstall NCZ Black Hole'" "$out/Contents/Info.plist" 2>/dev/null || true
codesign --force --deep --sign - "$out"
