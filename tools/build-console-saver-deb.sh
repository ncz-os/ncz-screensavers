#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# build-console-saver-deb.sh - build the ncz-console-saver (and ncz-bh-console)
# binary packages out of the tree with dpkg-deb, for hosts or test runs that
# want the built .deb without a full debhelper run. It reads the same
# metadata debian/control declares so the layout cannot drift.
#
# usage: build-console-saver-deb.sh OUT_DIR [ARCH]
#   OUT_DIR  directory to write the .deb files into (created if missing)
#   ARCH     native architecture (default: dpkg --print-architecture).
#             A --target triple is never accepted here: always build
#             natively for the machine architecture.
#
# The cargo target dir, the CARGO_HOME config and the staging tree stay
# inside OUT_DIR, so nothing is written to /tmp and no path outside the
# workspace is touched. cargo is pointed at the Debian system registry
# /usr/share/cargo/registry (librust-libc-dev) and the committed Cargo.lock
# is used --locked: no network, no new crate versions.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:?usage: build-console-saver-deb.sh OUT_DIR [ARCH]}
OUT=$(mkdir -p "$OUT" && cd "$OUT" && pwd)
HOSTARCH=$(dpkg --print-architecture)
ARCH=${2:-$HOSTARCH}
if [ "$ARCH" != "$HOSTARCH" ]; then
    echo "build-console-saver-deb.sh: ARCH=$ARCH differs from the native architecture $HOSTARCH" >&2
    exit 1
fi

CARGO=${CARGO:-cargo}
if ! command -v "$CARGO" >/dev/null 2>&1; then
    for c in "$HOME/.cargo/bin/cargo" "$HOME/.rustup/toolchains"/*/bin/cargo; do
        [ -x "$c" ] && CARGO=$c && break
    done
fi
command -v "$CARGO" >/dev/null 2>&1 || { echo "build-console-saver-deb: cargo not found" >&2; exit 1; }

VERSION=$(sed -n '1s/^ncz-screensavers (\([^)]*\)).*/\1/p' "$ROOT/debian/changelog")
[ -n "$VERSION" ] || { echo "build-console-saver-deb: no version in debian/changelog" >&2; exit 1; }

TARGET=$OUT/cargo-target
STAGE=$OUT/stage
CARGO_HOME_DIR=$OUT/cargo-home
rm -rf "$STAGE"
mkdir -p "$STAGE" "$CARGO_HOME_DIR"
# Point cargo at the Debian system registry the same way debian/rules does,
# so the build needs no crate cache in the caller's ~/.cargo.
printf '%s\n' \
    '[source.crates-io]' 'replace-with = "debian"' '' \
    '[source.debian]' 'directory = "/usr/share/cargo/registry"' \
    > "$CARGO_HOME_DIR/config.toml"

# Build both Rust binaries from their committed Cargo.lock.
for crate in bh-console/rust bh-console/saver; do
    (
        cd "$ROOT/tools/$crate"
        CARGO_HOME=$CARGO_HOME_DIR CARGO_TARGET_DIR=$TARGET \
            "$CARGO" build --release --locked
    )
done

# The Hive text renderer uses the shared HUD and bus code without GLES.
"${CC:-cc}" -std=c11 -O2 -pthread -I"$ROOT/src" \
    "$ROOT/src/hive_console.c" "$ROOT/src/hive_bus.c" "$ROOT/src/hive_hud.c" \
    "$ROOT/src/bho_glyphs.c" -lm -o "$OUT/ncz-hive-console"

# ncz-bh-console
B=$STAGE/ncz-bh-console
mkdir -p "$B/DEBIAN" "$B/usr/bin"
install -m 0755 "$TARGET/release/ncz-bh-console" "$B/usr/bin/ncz-bh-console"
cat > "$B/DEBIAN/control" <<EOC
Package: ncz-bh-console
Version: $VERSION
Architecture: $ARCH
Maintainer: Jason Perlow <jperlow@gmail.com>
Section: x11
Priority: optional
Description: color ASCII black hole for text consoles
 The text-console renderer behind the Magnetar Server console screen saver:
 a color ASCII black hole drawn with ANSI escapes, designed as a burn-in
 screen saver with near-zero CPU use. It runs on a virtual console and is
 driven by ncz-console-saver; it has no X11, Wayland or GPU dependency.
EOC

# ncz-console-saver
S=$STAGE/ncz-console-saver
mkdir -p "$S/DEBIAN" "$S/usr/bin" "$S/usr/lib/systemd/system" "$S/etc/ncz" \
    "$S/usr/share/doc/ncz-console-saver"
install -m 0755 "$TARGET/release/ncz-console-saver" "$S/usr/bin/ncz-console-saver"
install -m 0755 "$OUT/ncz-hive-console" "$S/usr/bin/ncz-hive-console"
install -m 0644 "$ROOT/tools/bh-console/saver/packaging/ncz-console-saver.service" \
    "$S/usr/lib/systemd/system/ncz-console-saver.service"
install -m 0644 "$ROOT/tools/bh-console/saver/packaging/console-saver.conf" \
    "$S/etc/ncz/console-saver.conf"
install -m 0644 "$ROOT/tools/bh-console/saver/README.md" \
    "$S/usr/share/doc/ncz-console-saver/README.md"
printf '/etc/ncz/console-saver.conf\n' > "$S/DEBIAN/conffiles"
for script in preinst postinst prerm; do
    install -m 0755 "$ROOT/debian/ncz-console-saver.$script" "$S/DEBIAN/$script"
done
cat > "$S/DEBIAN/control" <<EOC
Package: ncz-console-saver
Version: $VERSION
Architecture: $ARCH
Maintainer: Jason Perlow <jperlow@gmail.com>
Section: x11
Priority: optional
Depends: curl, ncz-bh-console (>= $VERSION)
Recommends: systemd
Description: console screen saver daemon for the text console
 Watches console idleness (evdev input devices with hotplug rescan, logind
 IdleHint or the VT atime as fallbacks), honors the inhibitors (ncz test
 lease, KD_GRAPHICS on the active VT, sleep/suspend inhibitors) and runs
 ncz-bh-console on a verified-free virtual console, restoring the console on
 any input. Removed input devices are dropped on POLLERR/POLLHUP/ENODEV and
 the watch always blocks at least 100 ms per iteration, with a spin backstop
 behind it, so a dead device can never pin a core.
EOC

dpkg-deb --root-owner-group -b "$B" "$OUT/ncz-bh-console_${VERSION}_${ARCH}.deb" >/dev/null
dpkg-deb --root-owner-group -b "$S" "$OUT/ncz-console-saver_${VERSION}_${ARCH}.deb" >/dev/null
ls -l "$OUT"/ncz-bh-console_"${VERSION}"_"${ARCH}".deb "$OUT"/ncz-console-saver_"${VERSION}"_"${ARCH}".deb
