# ncz-console-saver

The Magnetar Server console screen-saver daemon (order 2026-11-09 04:40Z).
It runs the colour ASCII black-hole console (`ncz-bh-console`, sibling crate
in `tools/bh-console/rust`) on the text console after a period of idleness and
gives the console back on any input, with no operator action.

## What it does

* **Idle watch** — keyboard/mouse activity via `/dev/input/event*` (evdev),
  with `logind` IdleHint or the active VT's atime as fallbacks. Removed
  devices are dropped (no busy-loop on `POLLERR`/`POLLHUP`/`ENODEV`), new
  devices are picked up by a hotplug rescan (at most every 5 s, immediately
  after a drop), and a spin backstop sleeps 100 ms per iteration if polls
  return instantly with no event. The loop always blocks >= 100 ms.
* **Inhibitors** — the saver does not arm while (a) an ncz test lease is held
  (`/run/ncz/test-lease`, the fleet-ops lease-aware blanking contract,
  `hv/ncz-lt-lease-aware-blank-20261108`), (b) the active VT is in
  `KD_GRAPHICS`, (c) a sleep/suspend inhibitor is held, or (d) someone typed
  within `idle_seconds`.
* **Run** — starts `ncz-bh-console` on a **verified-free** virtual console
  (`VT_OPENQRY` answer minus any VT owned by a getty/login session or another
  open owner, checked via utmp and a `TIOCSCTTY` probe), switches to it, and
  on any input event kills the saver by its exact PID, switches back and
  restores console mode/cursor/colours. Never on serial consoles
  (`ttyS*`/`ttyAMA*`). A spawn failure fails over to the next verified-free
  VT immediately; only when no candidate remains does it count toward
  `max_failures`.
* **Failure backoff** — if the saver exits or crashes, the VT is restored and
  the next attempt happens after the next idle period, backing off on
  repeated failure (`max_failures`, default 3), then it stays off, logs once
  and re-arms automatically after a doubling back-off (10 min, 20 min, ...
  capped at 1 h), logging each re-arm — no manual restart needed.
* **Blanking** — while armed the daemon raises the kernel `consoleblank`
  (default 300 -> 1800): the saver runs first and the kernel blank is only a
  last-resort backstop if the daemon dies. While the saver is running the
  daemon also turns the blank interval off (console escape `ESC[9;0]`, the
  saver's text output does not poke the kernel blank timer, so a saver that
  outlived the backstop was blanked mid-animation) and sets it back when the
  saver ends. The previous value is restored on
  exit. tmux/ssh sessions are untouched (the saver only claims a free VT).

## Packaging (PACKAGE decision)

Shipped through **the existing payload path**: the release build of
`ncz-console-saver` + `ncz-bh-console`, this unit and `/etc/ncz/console-saver.conf`
ride the server image's existing payload (the `ncz-pool`/`ncz-assets` bundles
built by `build/build-image.sh`), not a separate deb. The server post-install
enables `ncz-console-saver.service`; the desktop image is untouched.

## Configuration

`/etc/ncz/console-saver.conf` (see `packaging/console-saver.conf`):

| key | default | meaning |
| --- | --- | --- |
| `enabled` | `1` | `0` disables the daemon on next start |
| `idle_seconds` | `180` | console idleness before arming |
| `grid` | `auto` | `auto` = target VT size (`stty size`), or `COLSxROWS` |
| `colour` | `auto` | `auto` = from `$TERM`, or `16`/`256`/`24` |
| `scene` | `blackhole` | reserved; the console has one scene today |
| `max_failures` | `3` | crashes tolerated before staying off |

## Disabling

* `enabled = 0` in `/etc/ncz/console-saver.conf`, or
* `systemctl disable --now ncz-console-saver` on the server image.

## Tests

* `cargo test` — the idle state machine with a fake clock and fake input
  (`tests/test_idle_state.rs`, incl. VT failover and re-arm schedule), the
  hotplug-aware evdev watch with socketpair/pipe fds (`src/input.rs`), the
  free-VT selection with fake utmp/probe layers (`src/vt.rs`), and the
  configuration parser.
* KVM gate (server image): boot, `idle_seconds = 10`, assert the saver runs on
  the free VT, inject a key, assert the VT is restored and no process is left;
  assert the unit is enabled on server and absent on desktop; CPU <= 2% of one
  core and RSS < 16 MB.
