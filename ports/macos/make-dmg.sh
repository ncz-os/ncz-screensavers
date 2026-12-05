#!/bin/bash
# usage: ports/macos/make-dmg.sh <app-bundle> <out.dmg> <background-source.png>
# Themed disk image: background art, drag-to-install text, positioned icons.
set -eu
app="$1"; dmg="$2"; src="$3"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d "${TMPDIR:-$HOME/Projects}/dmgwork.XXXXXX")"
trap 'rm -rf "$work"' EXIT
vol="NCZ Black Hole"
mkdir -p "$work/stage/.background"
cp -R "$app" "$work/stage/"
ln -s /Applications "$work/stage/Applications"
python3 "$here/dmg-background.py" "$src" "$work/stage/.background/background.png"
rw="$work/rw.dmg"
hdiutil create -srcfolder "$work/stage" -volname "$vol" -fs HFS+ -format UDRW -ov "$rw" >/dev/null
hdiutil detach "/Volumes/$vol" >/dev/null 2>&1 || true
hdiutil attach "$rw" -noverify >/dev/null
mnt="/Volumes/$vol"
osascript <<OSA
tell application "Finder"
  tell disk "$vol"
    open
    set current view of container window to icon view
    set toolbar visible of container window to false
    set statusbar visible of container window to false
    set the bounds of container window to {200, 120, 860, 520}
    set opts to the icon view options of container window
    set arrangement of opts to not arranged
    set icon size of opts to 112
    set text size of opts to 12
    set background picture of opts to file ".background:background.png"
    set position of item "NCZ Black Hole.app" of container window to {170, 205}
    set position of item "Applications" of container window to {490, 205}
    close
    open
    update without registering applications
    delay 2
    close
  end tell
end tell
OSA
sync
hdiutil detach "$mnt" >/dev/null
rm -f "$dmg"
hdiutil convert "$rw" -format UDZO -imagekey zlib-level=9 -o "$dmg" >/dev/null
ls -la "$dmg"
