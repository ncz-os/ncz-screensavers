#!/bin/bash
# usage: ports/macos/make-pkg.sh <dist-dir> <out.pkg> [version]
# One installer for everything: the app, the settings app and the screen saver.
# <dist-dir> holds "NCZ Black Hole.app", "NCZ Black Hole Settings.app", "NCZ Black Hole.saver".
set -eu
dist="$1"; out="$2"; ver="${3:-0.1.0}"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d "${TMPDIR:-$HOME/Projects}/pkgwork.XXXXXX")"
trap 'rm -rf "$work"' EXIT
root="$work/root"; scripts="$work/scripts"; res="$work/res"
mkdir -p "$root/Applications" "$root/Library/Application Support/NCZ Black Hole" "$scripts" "$res"
cp -R "$dist/NCZ Black Hole.app" "$root/Applications/"
[ -d "$dist/NCZ Black Hole Settings.app" ] && cp -R "$dist/NCZ Black Hole Settings.app" "$root/Applications/"
cp -R "$dist/NCZ Black Hole.saver" "$root/Library/Application Support/NCZ Black Hole/"
cp "$here/set-default.sh" "$root/Library/Application Support/NCZ Black Hole/set-default.sh"
cp "$here/pkg/postinstall" "$scripts/postinstall"; chmod 755 "$scripts/postinstall"
cp "$here/pkg/conclusion.html" "$res/conclusion.html"
pkgbuild --root "$root" --scripts "$scripts" --identifier com.ncz-os.blackhole.pkg --version "$ver" \
    --install-location / "$work/component.pkg" >/dev/null
cat > "$work/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="1">
  <title>NCZ Black Hole $ver</title>
  <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
  <domains enable_localSystem="true"/>
  <conclusion file="conclusion.html"/>
  <choices-outline><line choice="default"/></choices-outline>
  <choice id="default" title="NCZ Black Hole"><pkg-ref id="com.ncz-os.blackhole.pkg"/></choice>
  <pkg-ref id="com.ncz-os.blackhole.pkg">component.pkg</pkg-ref>
</installer-gui-script>
XML
rm -f "$out"
productbuild --distribution "$work/distribution.xml" --resources "$res" --package-path "$work" "$out" >/dev/null
ls -la "$out"
