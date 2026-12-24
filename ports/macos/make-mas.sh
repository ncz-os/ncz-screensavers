#!/bin/bash
# Build a Mac App Store package from a built NCZ Black Hole.app (viewer only; no Settings app, no Sparkle).
# The version must match the App Store Connect version (1.0); the build number must increase per upload.
# usage: make-mas.sh <built NCZ Black Hole.app> <out-dir> <profile.provisionprofile> [version] [build]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
src="$1"; out="$2"; prof="$3"; ver="${4:-1.0}"; bld="${5:-1}"
[ -f "$src/Contents/Info.plist" ] || { echo "make-mas: $src is not an app bundle" >&2; exit 2; }
# App Store validation requires an .icns with a 512pt @2x image (ITMS 90236); package.sh adds it only
# when given the icon PNG (assets/brand/blackhole-icon-1024.png).
icon_name="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIconFile' "$src/Contents/Info.plist" 2>/dev/null || true)"
icns="$src/Contents/Resources/${icon_name%.icns}.icns"
[ -n "$icon_name" ] && [ -f "$icns" ] || {
    echo "make-mas: $src has no app icon; build it with package.sh ... <version> assets/brand/blackhole-icon-1024.png" >&2; exit 2; }
iconset="$(mktemp -d "${TMPDIR:-/tmp}/make-mas-icon.XXXXXX")"
iconutil -c iconset -o "$iconset/i.iconset" "$icns" && [ -f "$iconset/i.iconset/icon_512x512@2x.png" ] || {
    rm -rf "$iconset"; echo "make-mas: $icns has no 512pt @2x image" >&2; exit 2; }
rm -rf "$iconset"
[ -f "$prof" ] || { echo "make-mas: provisioning profile $prof not found" >&2; exit 2; }
# The output directory is deleted and rebuilt, so it must not hold the inputs.
mkdir -p "$out"
outr=$(cd "$out" && pwd -P); srcr=$(cd "$src" && pwd -P); profr=$(cd "$(dirname "$prof")" && pwd -P)
case "$srcr/" in "$outr"/*) echo "make-mas: the app is inside the output directory $out" >&2; exit 2;; esac
case "$profr/" in "$outr"/*) echo "make-mas: the profile is inside the output directory $out" >&2; exit 2;; esac
[ "$outr" != / ] && [ "$outr" != "$HOME" ] || { echo "make-mas: refusing output directory $out" >&2; exit 2; }
ID="4V3K276K2P.com.ncz-os.blackhole.store"
APPSIGN="Apple Distribution: Jason Perlow (4V3K276K2P)"
PKGSIGN="3rd Party Mac Developer Installer: Jason Perlow (4V3K276K2P)"
rm -rf "$out"; mkdir -p "$out"
app="$out/NCZ Black Hole.app"
cp -R "$src" "$app"
rm -rf "$app/Contents/_CodeSignature"
P="$app/Contents/Info.plist"
plutil -replace CFBundleIdentifier -string com.ncz-os.blackhole.store "$P"
plutil -replace CFBundleShortVersionString -string "$ver" "$P"
plutil -replace CFBundleVersion -string "$bld" "$P"
plutil -replace LSMinimumSystemVersion -string "$(cat "$here/min-macos")" "$P"
plutil -replace LSApplicationCategoryType -string public.app-category.education "$P"
plutil -replace ITSAppUsesNonExemptEncryption -bool false "$P"
cp "$prof" "$app/Contents/embedded.provisionprofile"
# Screen saver mode after idle time: Settings registers this agent with SMAppService
# (name must match BH_IDLE_AGENT in src/bh_settings_mac.m). It runs the app's own
# binary with --idle-watch, which starts the full-screen view after the idle time.
mkdir -p "$app/Contents/Library/LaunchAgents"
cat > "$app/Contents/Library/LaunchAgents/com.ncz-os.blackhole.store.idle.plist" <<LA
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>com.ncz-os.blackhole.store.idle</string>
<key>BundleProgram</key><string>Contents/MacOS/NCZ-BlackHole</string>
<key>ProgramArguments</key><array><string>Contents/MacOS/NCZ-BlackHole</string><string>--idle-watch</string></array>
<key>AssociatedBundleIdentifiers</key><array><string>com.ncz-os.blackhole.store</string></array>
<key>RunAtLoad</key><true/>
<key>KeepAlive</key><dict><key>SuccessfulExit</key><false/></dict>
<key>LimitLoadToSessionType</key><string>Aqua</string>
<!-- Not Background: the view runs under this job, and macOS then gives it so
     little time that a scene falls from 60 frames a second to 6. -->
<key>ProcessType</key><string>Interactive</string>
</dict></plist>
LA
plutil -lint "$app/Contents/Library/LaunchAgents/com.ncz-os.blackhole.store.idle.plist" >/dev/null
# App Store rejects any file carrying com.apple.quarantine (ITMS-91109); strip every xattr before signing.
xattr -cr "$app"
ent="$out/store.entitlements"
cat > "$ent" <<EN
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>com.apple.security.app-sandbox</key><true/>
<key>com.apple.application-identifier</key><string>$ID</string>
<key>com.apple.developer.team-identifier</key><string>4V3K276K2P</string>
</dict></plist>
EN
# Only top-level Frameworks/*.dylib and the main executable are signed below; refuse any other nested code.
extra=$(find "$app/Contents" -type f ! -path "$app/Contents/MacOS/NCZ-BlackHole" ! -path "$app/Contents/_CodeSignature/*" \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \) ! \( -path "$app/Contents/Frameworks/*.dylib" ! -path "$app/Contents/Frameworks/*/*" \) -print)
if [ -n "$extra" ]; then echo "make-mas.sh: unexpected nested code, extend the signing step:" >&2; echo "$extra" >&2; exit 1; fi
for f in "$app"/Contents/Frameworks/*.dylib; do [ -e "$f" ] || continue; codesign --force --sign "$APPSIGN" --timestamp "$f"; done
codesign --force --sign "$APPSIGN" --timestamp --entitlements "$ent" "$app"
codesign --verify --deep --strict --verbose=2 "$app"
"$here/check-min-macos.sh" "$app"
COPYFILE_DISABLE=1 productbuild --component "$app" /Applications --sign "$PKGSIGN" --product "$app/Contents/Info.plist" "$out/NCZ-BlackHole-store.pkg"
