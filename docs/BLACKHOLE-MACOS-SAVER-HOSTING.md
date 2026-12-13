# Black Hole on macOS: why the saver is black, and in-process hosting

Status 2026-12-13. Measured on an Apple M1 Max, macOS 27.2.1 (26B131), two
3840x2160 displays, Xcode 27.2 (`DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer`),
with the 0.1.8 saver installed in `~/Library/Screen Savers`. Every statement
below is marked **measured**, **read from the system log**, or **inferred**.
No screen saver activation was started for this work. One saver session that
the system started by itself (idle timeout) was observed while it ran; the one
check that still needs a deliberate activation is in "Activation test".

## 1. How macOS hosts a `.saver` bundle today

- **Measured.** The bundle is loaded by
  `/System/Library/Frameworks/ScreenSaver.framework/PlugIns/legacyScreenSaver.appex`
  (an ExtensionKit extension; an x86-64 twin sits next to it).
- **Read from the system log.** WallpaperAgent starts it
  (`makeWallpaper for '[screenSaver] .../NCZ Black Hole.saver'`, then
  `legacyScreenSaver` launches with identity
  `xpcservice<com.apple.ScreenSaver.Engine.legacyScreenSaver([osservice<com.apple.wallpaper.agent>])>`).
  The saver view therefore lives in a helper process and its picture is shown
  by another process's window.
- **Measured** (`codesign -d --entitlements -` on the appex). The host runs in
  an App Sandbox with these entitlements: `app-sandbox`,
  `cs.disable-library-validation` (this is why an ad-hoc signed bundle loads),
  `network.client`, `network.server`, `files.user-selected.read-only`,
  `files.bookmarks.app-scope`, `assets.pictures.read-only`, read-only access to
  `/` (`temporary-exception.files.absolute-path.read-only`), Mach lookups for
  `com.apple.CARenderServer`, `com.apple.CoreDisplay.master`,
  `com.apple.nsurlstorage-cache`, `com.apple.ViewBridgeAuxiliary`, and two
  private keys.
- **Measured.** Its container is
  `~/Library/Containers/com.apple.ScreenSaver.Engine.legacyScreenSaver/Data`.
  `HOME` and `NSHomeDirectory()` point there; the real home is readable but not
  writable (checked with the sandboxed test host, section 3).
- **Read from the system log.** amfid notes
  `NCZBlackHoleSaver not valid: ... adhoc signed` and the bundle loads anyway.
  Ad-hoc signing is not what makes the saver black.

## 2. Root cause of the black saver

The 0.1.8 view fills its own area black and starts `NCZ Black Hole.app` (inside
the bundle) with `NSTask`, expecting that process to put a fullscreen window
over the saver.

What happens, in order:

1. **The helper launch is not blocked.** Read from the system log for
   2026-12-12 14:32:43 to 19:02:36: WallpaperAgent makes the saver,
   `legacyScreenSaver[63659]` starts in its sandbox, and 0.7 s later two
   `NCZ-BlackHole` processes (63662, 63663; one per display) connect to the
   window server. They stay alive for 4 h 30 min (re-executing once, at 14:37:45,
   for the scene rotation) and end in the same second as the host.
   The only sandbox denial logged for the helpers is a Mach lookup of
   `com.apple.powerlog.plxpclogger.xpc` at exit; there is no `NSLog` from the
   view's failure branch.
2. **The helper runs and renders inside the sandbox.** Measured: the host's
   container holds `.cache/ncz-screensavers/blackhole-heavy-scenes.txt` with
   five lines naming `ANGLE (Apple, ANGLE Metal Renderer: Apple M1 Max, ...)`.
   The engine writes a line there only after 40 consecutive slow frames on a
   live GL context. `blackhole-scene-history.txt` in the same directory was
   last written 2026-12-12 14:37:45, the time of a logged re-exec.
   Also measured with the sandboxed test host: the same engine binary started
   with `NSTask` under the host's public entitlements gets a GL context
   (`ANGLE Metal Renderer`), opens its window and presents frames (506 and 664
   frames in 12 s, against 642 and 663 without the sandbox).
3. **The helper's window never reaches the front.** Read from the system
   log, for both helpers, right after their start:
   `WindowServer ... CPS: Denying NCZ Black Hole the right to be in front because it is not in the list of permittedFrontASNs`,
   and RunningBoard reports them `running-NotVisible` throughout.
   Measured with the sandboxed test host: a windowed helper's window is at
   window level 0 (the normal level).
4. **The saver picture is shown by loginwindow, far above the helper's
   window. Measured** during a saver session the system started on its own
   after five idle minutes (2026-12-12 20:31; nothing was activated for this
   work), with `SaverHarness --window-scan` and `ps` ten minutes into the
   session:

   | Owner | Window level | On screen | Size and position |
   |---|---|---|---|
   | loginwindow | 2004 | yes | 1920x1080 at 0,0 |
   | loginwindow | 2003 | yes | 1920x1080 at 1920,0 |
   | loginwindow | 2001 | yes | 30000x30000 (shield) |
   | NCZ Black Hole (helper 99195) | 25 | yes | 1920x1080 at 0,0 |
   | NCZ Black Hole (helper 99194) | 25 | yes | 1920x1080 at 1920,0 |
   | legacyScreenSaver (99184) | -2147483625 | no | 1920x1080, one per display |

   Both helpers were children of `legacyScreenSaver[99184]`, each using 8 to
   18 % of a CPU core and about 160 MB, each holding
   `PreventUserIdleDisplaySleep`. A screenshot taken at the same moment
   (3840x2160) is black. Level 25 is what SDL gives a fullscreen window
   (main menu level plus one); the saver picture sits at 2003 and 2004 in
   windows owned by loginwindow, and the host's own windows are not on screen
   at all (its view is shown remotely).

So the black screen is the view's own black fill, shown above a helper window
that is running but stacked below. Signing, quarantine, Gatekeeper's `rejected`
assessment of the inner app and library validation are not involved
(measured: the helper executes and renders).

Side effects of the helper design found on the way:

- **Read from the system log.** Each helper holds
  `PreventUserIdleDisplaySleep "NCZ Black Hole using SDL_DisableScreenSaver"`
  for its whole life (age 04:29:51 at exit on 12-12): the displays never sleep
  while this saver runs.
- **Measured.** Options and caches resolve through `$HOME`, which is the
  host's container, so the saver reads and writes
  `Containers/.../Data/.cache/ncz-screensavers` and would look for
  `render.conf` under the container, not under the user's real
  `~/.config/ncz-screensavers`. Whether the Settings app's choices reach the
  saver was not tested.
- **Measured.** On this Mac the wallpaper store
  (`~/Library/Application Support/com.apple.wallpaper/Store/Index.plist`)
  selects `NCZ Black Hole.saver` in all 164 idle entries (set 2026-12-08 by
  the installer's `set-default.sh`). `defaults -currentHost read
  com.apple.screensaver` still prints `Word of the Day`, but that key is not
  what macOS 14 and later use. The pre-install store (163 x Word of the Day,
  1 x aerial) is in `Index.plist.ncz-backup`.

What a fix cannot do: raise the helper's window. The window server refuses to
bring the helper to the front, and a window level above the saver's is not
something a sandboxed child of the saver host is given. The picture has to be
drawn by the saver view itself.

## 3. Test host

`ports/macos/saver/harness/` builds `SaverHarness.app` and
`SaverHarnessSandbox.app` (`build-harness.sh <out-dir>`). Both load a `.saver`
bundle, make one `ScreenSaverView` per window (spread over the displays), call
`startAnimation` / `stopAnimation`, and report on stderr. The windows are
ordinary titled windows that never take the keyboard focus. The sandbox copy
is signed with the public entitlements of the system host
(`legacy-host.entitlements`); the two private ones cannot be given to an ad-hoc
signed program, so it is close to the real host, not identical.

| Option | Use |
|---|---|
| `--saver PATH --seconds N` | run the saver's view for N seconds |
| `--views N` | N views, one window each, across the displays |
| `--preview` | `isPreview:YES` |
| `--cycles N` | create, run, stop and release the views N times; reports views still alive and memory footprint |
| `--occlude` | take the windows off screen for the middle third of the run |
| `--snapshot DIR` | write the view's own PNG of the current frame (views that implement `nczDebugSnapshotPNG`) |
| `--probe-home` | print home directories and what is readable or writable |
| `--exec-probe PROGRAM ARGS...` | start a child with `NSTask` and list its windows once a second |
| `--window-scan OWNERS` | open nothing; list the windows of the named processes and everything at level 500 or above |

## 4. In-process hosting prototype

`ports/macos/saver/metal/` builds `NCZ Black Hole Metal Prototype.saver`
(`build-metal-saver.sh <out-dir>`; bundle id
`com.ncz-os.blackhole.saver.metalproto`; ad-hoc signed; 104 KB; builds in
about 2 s). It draws an animated test pattern, not the Black Hole. It exists
to settle the hosting model the Metal engine will sit in:

- The view's backing layer is a `CAMetalLayer` (`makeBackingLayer`). There is
  no `NSTask`, no second process and no second window.
- The shader is a precompiled `default.metallib` in the bundle's Resources
  (`xcrun metal` + `xcrun metallib` at build time), loaded with
  `newLibraryWithURL:`. Nothing is compiled from source at run time.
- One view per display. Each view picks the Metal device that drives its
  screen (`CGDirectDisplayCopyCurrentMetalDevice`) and owns its queue and
  pipeline.
- Frames come from the view's display link (`-[NSView displayLinkWithTarget:selector:]`,
  macOS 14+). The host's `animateOneFrame` timer draws at full rate only when
  there is no link or the link has produced no tick half a second after it
  started. A link that ticked and then went quiet normally means the view is
  off screen; then one frame a second is drawn, so the picture cannot freeze
  for good in a host that stops the link while still showing the view.
- The display link holds a weak proxy, so a view can be released while a link
  exists. `stopAnimation`, leaving the window and `dealloc` invalidate it.
- Rendering pauses on `stopAnimation`, on display sleep
  (`NSWorkspaceScreensDidSleepNotification`), on the distributed notification
  `com.apple.screensaver.willstop`, and when the window reports itself
  occluded after having once reported itself visible. The last condition is
  written that way on purpose: in the test host the window's occlusion state
  never reported "visible" while the window was plainly on screen, so a plain
  occlusion check would have left the view black.
- Preview (`isPreview`) uses the same renderer at 1x scale and 30 fps.
- At most two frames are in flight; when the GPU is behind, a frame is dropped
  instead of queued.
- Log lines: subsystem `com.ncz-os.blackhole.saver`, category `host`.

Measured in the test host (2026-12-13, logs in the work directory, not in the
repository):

| Test | Result |
|---|---|
| Two views, one per display, 6 s | 360 frames each, all from the display link; snapshots show the pattern (not black); `display=0` and `display=1` |
| Same, sandboxed host | 360 frames each; bundle loads; metallib loads from the bundle |
| Preview 296x184, 4 s | 117 frames (30 fps), drawable 296x184 |
| Windows off screen for 3 s | 2 frames in the 3 s off screen (the one-per-second rule), full rate again after (361 at the end) |
| 30 cycles of create, run 1 s, stop, release, two views | 0 views alive after every cycle; footprint 16.3 MB after cycle 0 and 16.8 MB after cycle 29 |
| Display link disabled (`NCZ_SAVER_NO_LINK=1`), 4 s | 241 frames, all from the host timer |
| Two views at 3840x2000 pixels, 4 s | 239 and 240 frames |

What the prototype does not prove:

- That the real host shows a `CAMetalLayer`-backed view (inferred from the
  entitlement for `com.apple.CARenderServer` and from Metal savers by other
  vendors; not run here).
- Which frame source runs in the real host (display link or timer; the
  host's own windows were measured off screen, so the link may not tick there), what the
  host's window reports for occlusion, whether `stopAnimation` and the
  `willstop` notification arrive, and how many views the host creates and
  keeps. The view logs each of these; the activation test collects the log.
- Display sleep and wake handling (the notifications are wired, not exercised).
- Anything about the engine: its global state, memory, shader cost.

## 5. Activation test (takes over the displays; run only when expected)

`ports/macos/saver/harness/activation-test.sh <X.saver> <SaverHarness binary> <evidence-dir> [seconds]`

It saves the wallpaper store, selects the saver, starts it with
`open -a ScreenSaverEngine`, records processes and the window stack once a
second, stops the saver, restores the store byte for byte, removes the copy it
installed and writes the unified log of the window to the evidence directory.
`--dry-run` skips the store change and the activation (tested: store hash
unchanged). The store edit is the same one `ports/macos/set-default.sh` makes.
The full run has not been executed.

The 0.1.8 saver no longer needs this test: section 2 item 4 was measured
during a session the system started itself. What remains is one 15 s run with
the Metal prototype. Expected: the pattern on every display, `first frame` and
`frames=` lines in the log from `legacyScreenSaver`, one view per display, and
loginwindow windows at levels 2003 and 2004 as above.

The run ends with the store exactly as it was before the run, which on this
Mac means NCZ Black Hole stays selected. Putting Word of the Day back is a
separate step: `ports/macos/set-default.sh --restore` (uses the 12-08 backup)
or System Settings.

## Interim fix: frame relay (0.1.9-interim)

The helper's windows sit below the system's saver windows, so they are never
seen. The saver view therefore does not show a helper window. The helper engine
(`NCZ-BlackHole --saver-relay=PATH --relay-size=WxH --watch-parent`) renders in a
hidden window and, in place of the buffer swap, reads each finished frame back
(pixel buffer objects, one frame of latency) and publishes it into a shared
memory file (`src/ncz_saver_relay.h`: header plus three BGRA slots, top row
first, newest slot named by an atomic index, reader claim so a slot in use is
never overwritten). The view maps the file, copies the newest slot into one of
three IOSurfaces and sets it as its layer contents; it polls at 120 Hz and shows
the newest frame, so a slow engine never stalls the view. One helper per view
(one per display); the file lives in the host's container temp directory and is
removed when the view stops. A helper that exits is restarted (at most six
times). In relay mode the engine no longer holds a display sleep assertion
(`SDL_HINT_VIDEO_ALLOW_SCREENSAVER`).

The frame is at most 1920x1080 pixels (same aspect as the view);
`NCZ_RELAY_PIXELS` raises or lowers that for measurements. The layer scales it
to the screen.

Measured on an M1 Max (macOS 27.2.1), engine alone, frame size 1920x1080:
single hole 53 fps, binary 37, galaxy-zoom 49, quasar 54, merger and
three-body about 28, tidal-disruption about 27 (all GPU bound; the same scene
without the readback runs at the same rate). At 3840x2160: single 26 to 39,
merger 21 to 28. Read back plus publish cost 0.1 ms plus 0.3 to 0.5 ms (1080p)
or 0.8 to 1.3 ms (4K) of engine time; the reader's copy into an IOSurface is
0.3 to 0.5 ms (1080p) and about 1.2 ms (4K); the frame is 0.8 to 1.1 ms old when
the reader sees it. Engine process: 4 to 21 percent of one core, 125 to 180 MB
(1080p), 330 to 350 MB (4K). `ports/macos/saver/relay-bench.sh` reproduces
these numbers.

### Helper lifetime (relay2)

The host process (legacyScreenSaver) can outlive its sessions and keep the views
of finished sessions. Helper lifetime therefore follows the session, not the host:

- A view ends its helper, relay file, frame ring and polling timer on
  stopAnimation, on `com.apple.screensaver.willstop` / `didstop`, when its window
  closes or it leaves its window, and when its window is not visible (no window
  or ordered out) for more than 2 s. A view that stays hidden for 30 s ends its
  session. Window occlusion and a missing screen are logged
  ("window reports occluded ... ignored") but not acted on, because the real host
  draws through loginwindow and reports its own windows as off screen;
  `NCZ_RELAY_OCCLUSION=1` makes them count.
- Heartbeat: the view writes `heartbeat_ns` into the relay header at every poll
  while it is live and visible. The helper pauses rendering after 1 s without
  one, exits with status 75 after 3 s (30 s allowed for the first one, shader
  bake) and removes its file. `--watch-parent` stays.
- A helper that exits on its own while its view is live and visible is restarted
  (at most 6 times); a stopped or hidden view never restarts one.
- At most one helper per view and never more than `[NSScreen screens].count` in
  the host process; views hidden for 2 s give up their helper first. Relay files
  of dead host pids are swept at launch.

Log lines (subsystem `com.ncz-os.blackhole.saver`, category `relay`) to expect on
the real host, `log show --predicate 'subsystem == "com.ncz-os.blackhole.saver" AND category == "relay"' --last 20m`:
`engine started pid=N ... helper count K displays D` (K never above D),
`window reports occluded=... (ignored)` once per view, `stopAnimation shown=N`
and `end session (com.apple.screensaver.willstop|didstop|removed from window|...)`
followed by `helper count 0 displays D`, `helper pid=N exited status=15 reason=2`
for the requested stop, `helper pid=N exited status=75 reason=1 (heartbeat stale exit)`
if a helper outlived its view. After a dismiss, `ps` must show no
`NCZ-BlackHole` child of legacyScreenSaver within about 5 s and the container tmp
dir no `ncz-bh-relay-*.shm`. Test: ports/macos/saver/relay-leak-test.sh <dist>.

### One scene helper, mirrors, compile screen (relay3)

The real host creates more views than screens (three for two displays, two on one
screen), which broke a per-view helper cap and left a screen black. relay3 runs
exactly ONE scene helper per host process, sized to the primary screen
(`NSScreen.mainScreen`). It delivers each frame to every attached view: the
primary screen shows the scene, every other view mirrors the same IOSurface
aspect-fit, so no screen is black and the GPU renders one scene. The helper lives
while any attached view is live and visible. Each view has a role
(scene, mirror, data); `NCZ_BH_SECOND_SCREEN=mirror|data` or the defaults key
`SecondScreen` of `com.ncz-os.blackhole.saver` picks the role of non-primary
screens (default mirror). `data` is a stub panel that says it is not implemented.

Compile screen: in relay mode the engine's own bake splash frames are published
to the relay (synchronous readback, state flag COMPILING in the header). Until a
frame with light in it has arrived, and whenever frames stall for more than 1.5 s
(a new scene building its shader), every view shows its own screen over the
picture: "Compiling shaders for this display..." with a slow progress bar and the
version; after 30 s "Still compiling...", and if the helper cannot run, "could not
start its renderer" instead of black.

Test: relay-leak-test.sh T5 (3 views over 2 screens: one helper, every view shows
frames with non-black mean luminance, compile screen up at 0.4 s). Log lines:
`view attached to the scene helper`, `didstart ... role=scene|mirror|data`,
`first frame after N s`, `frames=... views=N`.

### Start path (relay4)

relay3 on the real host logged three `init view` lines and nothing else until
`stopAnimation`: no helper ever started, both screens kept the compile screen. A
harness mode that never calls startAnimation (`--host-order never-start`)
reproduces exactly that on relay3. relay4:

- Every start decision is logged at default level: `startAnimation called ...`,
  `viewDidMoveToWindow ...`, `start (how): window= window.screen= screen key=
  primary key= (mainScreen set|nil) screens= role=`, `not starting (...)`,
  `didstart`, and `start FAILED` with the exception (start runs in @try).
- Self-start: a view that is in a window 3 s after it got one and was never started
  starts itself (`watchdog: startAnimation was not called ... starting by myself`).
  The visibility rules still stop the helper when the view is really hidden.
- Error watchdog: 10 s after the window appeared, no helper process means the error
  text and `watchdog 10 s: no helper process (...)`; the helper also logs
  `watchdog: no helper process N s after attach`.
- The primary screen is `NSScreen.mainScreen`, or the first of `NSScreen.screens`
  when mainScreen is nil (as in a host with no key window).
- The `SecondScreen` preferences read is gone (a cross-domain preferences read from
  the sandboxed host is not worth the risk); `NCZ_BH_SECOND_SCREEN` only.
- Harness: `--host-order start-first|window-first|never-start` creates all views
  with no window, windows at level -2147483625; relay-leak-test.sh T6 runs the three
  orders, each also with `NCZ_RELAY_TEST_NO_MAINSCREEN=1`.
