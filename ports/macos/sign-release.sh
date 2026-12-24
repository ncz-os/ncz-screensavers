#!/bin/bash
# usage: ports/macos/sign-release.sh <in.dmg> <out-dir> <version> <bg-source.png>
# Re-signs a built Black Hole macOS release with Developer ID, notarizes and staples it.
# Takes the apps, saver and uninstaller out of an existing dmg's installer package, signs every
# Mach-O and bundle (hardened runtime, secure timestamp), rebuilds the installer with make-pkg.sh,
# signs it with the Installer identity, notarizes it, rebuilds the dmg with make-dmg.sh, signs and
# notarizes that too. Needs the keychain profile NCZ (xcrun notarytool store-credentials).
# Env: NCZ_APP_ID  Developer ID Application identity (name or sha1)
#      NCZ_PKG_ID  Developer ID Installer identity
#      NCZ_NOTARY_PROFILE  notarytool keychain profile (default NCZ)
set -euo pipefail
in="$1"; out="$2"; ver="$3"; bg="$4"
app_id="${NCZ_APP_ID:?set NCZ_APP_ID}"; pkg_id="${NCZ_PKG_ID:?set NCZ_PKG_ID}"
profile="${NCZ_NOTARY_PROFILE:-NCZ}"
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
work="$(mktemp -d "$out/work.XXXXXX")"
mnt="$work/mnt"; mkdir "$mnt"
cleanup() { hdiutil detach "$mnt" >/dev/null 2>&1 || true; rm -rf "$work"; }
trap cleanup EXIT

sign() { codesign --force --options runtime --timestamp --sign "$app_id" "$@"; }
sign_bundle() {  # inner Mach-O files first, then the bundle itself
    local b="$1" f
    while IFS= read -r f; do
        file -b "$f" | grep -q 'Mach-O' && sign "$f"
    done < <(find "$b" -type f \( -name '*.dylib' -o -perm -u+x \) | sort)
    sign "$b"
    codesign --verify --deep --strict --verbose=1 "$b"
}
notarize() { xcrun notarytool submit "$1" --keychain-profile "$profile" --wait --output-format normal 2>&1 | tee "$work/notary.log" | tail -4
    grep -q 'status: Accepted' "$work/notary.log" || { echo "NOTARIZATION FAILED: $1" >&2; exit 1; }; }

hdiutil attach -nobrowse -readonly -mountpoint "$mnt" "$in" >/dev/null
expand="$work/expand"
pkgutil --expand-full "$mnt/Install NCZ Black Hole.pkg" "$expand"
dist="$work/dist"; mkdir "$dist"
cp -R "$expand/component.pkg/Payload/Applications/NCZ Black Hole.app" "$dist/"
s="$expand/component.pkg/Payload/Applications/NCZ Black Hole Settings.app"
[ ! -d "$s" ] || cp -R "$s" "$dist/" # older releases only; Settings is now in the app
cp -R "$expand/component.pkg/Payload/Library/Application Support/NCZ Black Hole/NCZ Black Hole.saver" "$dist/"
cp -R "$mnt/Uninstall NCZ Black Hole.app" "$dist/"
# The uninstaller restores the screen saver with its own copy of set-default.sh: keep it current.
cp "$here/set-default.sh" "$dist/Uninstall NCZ Black Hole.app/Contents/Resources/set-default.sh"
hdiutil detach "$mnt" >/dev/null

for b in "NCZ Black Hole.app" "NCZ Black Hole Settings.app" "NCZ Black Hole.saver" "Uninstall NCZ Black Hole.app"; do
    [ -d "$dist/$b" ] || continue
    echo "== sign $b"; sign_bundle "$dist/$b"
done

unsigned="$work/unsigned.pkg"
"$here/make-pkg.sh" "$dist" "$unsigned" "$ver" >/dev/null
pkg="$out/NCZ-BlackHole-$ver.pkg"; rm -f "$pkg"
productsign --sign "$pkg_id" "$unsigned" "$pkg"
pkgutil --check-signature "$pkg" | head -3
echo "== notarize pkg"; notarize "$pkg"
xcrun stapler staple "$pkg" >/dev/null && echo "pkg stapled"

dmg="$out/NCZ-BlackHole-$ver.dmg"; rm -f "$dmg"
"$here/make-dmg.sh" "$pkg" "$dmg" "$bg" "$dist/Uninstall NCZ Black Hole.app" >/dev/null
codesign --force --timestamp --sign "$app_id" "$dmg"
echo "== notarize dmg"; notarize "$dmg"
xcrun stapler staple "$dmg" >/dev/null && echo "dmg stapled"
xcrun stapler validate "$dmg"; xcrun stapler validate "$pkg"
spctl -a -vv -t open --context context:primary-signature "$dmg" 2>&1 | head -3
spctl -a -vv -t install "$pkg" 2>&1 | head -3
shasum -a 256 "$dmg" "$pkg"
