#!/bin/bash
# usage: ports/macos/make-site.sh <NCZ Black Hole.app> <out-dir> <version> <build> <bg-source.png>
# The website download: the App Store app itself (signed with Developer ID, without the
# store profile), its settings app and an uninstaller, as a notarized installer in a
# notarized disk image. Env as in sign-release.sh: NCZ_APP_ID, NCZ_PKG_ID, NCZ_NOTARY_PROFILE;
# NCZ_SKIP_NOTARIZE=1 stops after signing.
set -euo pipefail
app="$1"; out="$2"; ver="$3"; bld="$4"; bg="$5"
app_id="${NCZ_APP_ID:?set NCZ_APP_ID}"; pkg_id="${NCZ_PKG_ID:?set NCZ_PKG_ID}"
profile="${NCZ_NOTARY_PROFILE:-NCZ}"
here="$(cd "$(dirname "$0")" && pwd)"; src="$here/../.."
mkdir -p "$out"; out="$(cd "$out" && pwd)"
work="$(mktemp -d "$out/work.XXXXXX")"; trap 'rm -rf "$work"' EXIT
name="NCZ-BlackHole-$ver-build$bld"
sign() { codesign --force --options runtime --timestamp --sign "$app_id" "$@"; }
notarize() { [ "${NCZ_SKIP_NOTARIZE:-0}" = 1 ] && return 0
    xcrun notarytool submit "$1" --keychain-profile "$profile" --wait 2>&1 | tee "$work/notary.log" | tail -4
    grep -q 'status: Accepted' "$work/notary.log" || { echo "NOTARIZATION FAILED: $1" >&2; exit 1; }
    xcrun stapler staple "$1" >/dev/null; }

# set -e: a bad signature, like any failed step, ends the script here.
codesign --verify --deep --strict "$app"
codesign --verify -R='anchor apple generic and certificate leaf[field.1.2.840.113635.100.6.1.13]' "$app" 2>/dev/null ||
    { echo "app is not signed with Developer ID" >&2; exit 1; }
[ ! -e "$app/Contents/embedded.provisionprofile" ] || { echo "app has a store profile" >&2; exit 1; }
[ "$(plutil -extract CFBundleVersion raw "$app/Contents/Info.plist")" = "$bld" ] || { echo "app is not build $bld" >&2; exit 1; }
root="$work/root/Applications"; mkdir -p "$root"
ditto "$app" "$root/NCZ Black Hole.app"

s="$root/NCZ Black Hole Settings.app"; mkdir -p "$s/Contents/MacOS" "$s/Contents/Resources"
min="$(cat "$here/min-macos")"
/usr/bin/clang -fobjc-arc -O2 -Wall -Wextra -arch arm64 -mmacosx-version-min="$min" -I"$src/src" \
    "$here/site/settings_app.m" -framework AppKit -framework ServiceManagement -o "$s/Contents/MacOS/NCZ-BlackHole-Settings"
python3 "$here/make-settings-icon.py" "$src/assets/brand/blackhole-icon-1024.png" "$work/s.png"
mkdir "$work/i.iconset"
for n in 16 32 128 256 512; do
    sips -z $n $n "$work/s.png" --out "$work/i.iconset/icon_${n}x${n}.png" >/dev/null
    sips -z $((n*2)) $((n*2)) "$work/s.png" --out "$work/i.iconset/icon_${n}x${n}@2x.png" >/dev/null
done
iconutil -c icns "$work/i.iconset" -o "$s/Contents/Resources/Settings.icns"
cat > "$s/Contents/Info.plist" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.ncz-os.blackhole.settings</string>
<key>CFBundleName</key><string>NCZ Black Hole Settings</string>
<key>CFBundleExecutable</key><string>NCZ-BlackHole-Settings</string>
<key>CFBundleIconFile</key><string>Settings</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$bld</string>
<key>LSMinimumSystemVersion</key><string>$min</string>
<key>LSUIElement</key><true/>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
XML
sign "$s"
"$here/check-min-macos.sh" "$s"
u="$work/Uninstall NCZ Black Hole.app"
"$here/make-uninstaller.sh" "$u" "$src/assets/brand/blackhole-icon-1024.png" >/dev/null
sign "$u"

mkdir "$work/scripts" "$work/res"
install -m 755 "$here/site/preinstall" "$here/site/postinstall" "$here/set-default.sh" "$work/scripts/"
cp "$here/site/conclusion.html" "$work/res/"
# Install to Applications, not over another copy that macOS happens to know. No identifier
# or version check: macOS would then keep the 0.1 app, which has the same name but another identifier.
pkgbuild --analyze --root "$work/root" "$work/parts.plist" >/dev/null
for i in 0 1; do
    plutil -replace "$i.BundleIsRelocatable" -bool false "$work/parts.plist"
    plutil -replace "$i.BundleIsVersionChecked" -bool false "$work/parts.plist"
    plutil -replace "$i.BundleHasStrictIdentifier" -bool false "$work/parts.plist"
done
pkgbuild --root "$work/root" --component-plist "$work/parts.plist" --scripts "$work/scripts" \
    --identifier com.ncz-os.blackhole.pkg --version "$ver.$bld" --install-location / "$work/component.pkg" >/dev/null
cat > "$work/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="1">
  <title>NCZ Black Hole $ver</title>
  <options customize="never" require-scripts="false" hostArchitectures="arm64"/>
  <domains enable_localSystem="true"/>
  <allowed-os-versions><os-version min="$min"/></allowed-os-versions>
  <conclusion file="conclusion.html"/>
  <choices-outline><line choice="default"/></choices-outline>
  <choice id="default" title="NCZ Black Hole"><pkg-ref id="com.ncz-os.blackhole.pkg"/></choice>
  <pkg-ref id="com.ncz-os.blackhole.pkg">component.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$work/distribution.xml" --resources "$work/res" --package-path "$work" "$work/unsigned.pkg" >/dev/null
rm -f "$out/$name.pkg"
productsign --timestamp --sign "$pkg_id" "$work/unsigned.pkg" "$out/$name.pkg" >/dev/null
notarize "$out/$name.pkg"
"$here/make-dmg.sh" "$out/$name.pkg" "$out/$name.dmg" "$bg" "$u" >/dev/null
codesign --force --timestamp --sign "$app_id" "$out/$name.dmg"
notarize "$out/$name.dmg"
[ "${NCZ_SKIP_NOTARIZE:-0}" = 1 ] || { spctl -a -vv -t install "$out/$name.pkg"; spctl -a -vv -t open --context context:primary-signature "$out/$name.dmg"; }
(cd "$out" && shasum -a 256 "$name.pkg" "$name.dmg" | tee SHA256SUMS)
