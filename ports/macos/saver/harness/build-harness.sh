#!/bin/bash
# usage: ports/macos/saver/harness/build-harness.sh <out-dir>
# Builds two copies of the saver test host, both ad-hoc signed:
#   SaverHarness.app          plain process
#   SaverHarnessSandbox.app   App Sandbox with the public entitlements of the
#                             system saver host (legacy-host.entitlements)
# legacy-host.entitlements holds the public entitlements of
# ScreenSaver.framework/PlugIns/legacyScreenSaver.appex (macOS 27.2.1) as
# printed by `codesign -d --entitlements -`. Its two private keys
# (com.apple.private.xpc.launchd.per-user-lookup and
# com.apple.security.temporary-exception.yasb) cannot be granted to an ad-hoc
# signed test program and are left out.
# Run: "<out-dir>/SaverHarness.app/Contents/MacOS/SaverHarness" --saver X.saver
set -eu
out="$1"
here="$(cd "$(dirname "$0")" && pwd)"
build_one() {
    local name="$1" id="$2" ent="$3"
    local app="$out/$name.app"
    rm -rf "$app"
    mkdir -p "$app/Contents/MacOS"
    clang -arch arm64 -fobjc-arc -mmacosx-version-min=12.0 -Wall -Wextra -Wno-unused-parameter -Wno-arc-performSelector-leaks \
        -o "$app/Contents/MacOS/SaverHarness" "$here/SaverHarness.m" -framework ScreenSaver -framework Cocoa
    cat > "$app/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>$name</string>
<key>CFBundleIdentifier</key><string>$id</string>
<key>CFBundleExecutable</key><string>SaverHarness</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleVersion</key><string>1</string>
<key>LSUIElement</key><true/>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PL
    if [ -n "$ent" ]; then codesign --force --sign - --entitlements "$ent" "$app"
    else codesign --force --sign - "$app"; fi
    codesign --verify --strict "$app"
    ls -d "$app"
}
build_one SaverHarness com.ncz-os.blackhole.saver-harness ""
build_one SaverHarnessSandbox com.ncz-os.blackhole.saver-harness-sandbox "$here/legacy-host.entitlements"
