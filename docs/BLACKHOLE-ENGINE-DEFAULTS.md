# NCZ Black Hole: which engine runs

Black Hole has two engines. The ray marcher traces bent light and is costly. The
voxel engine draws lensed cells and is light. This page says which one runs. It
must match the code: `src/bh_engine.h` (rules), `src/bh_gpu_class.h` (GPUs) and
`bh_engine_setup` in `src/gles3_blackhole.c`.

## Step 1: rules, in order (first match wins)

| # | If | Then |
|---|----|------|
| 1 | The scene can only be drawn one way | That engine. In 0.8.41 both engines draw all seven scenes. The one exception is `render=voxel-lensed` in the tidal disruption, which is a ray-marched view |
| 2 | The machine reads hot and the limits for "hot" still apply 15 seconds later, or it is a model known to run hot (MacBookPro16,1) | Voxel. A known model starts on voxel and stays there under `auto` and `alternate`. Where ray marching was asked for, by name or by `kerr=on`, every machine starts on it and moves when it gets hot. `thermal-control` or `thermal-voxel` off turns this rule off |
| 3 | The user picked an engine (`raymarch`, `voxel`, `alternate`) | The user's choice |
| 4 | The user turned on ray-traced spin (`kerr=on`) | Ray march |
| 5 | Otherwise (`auto`) | Voxel, on every GPU |

When the voxel engine cannot draw on a machine, the ray marcher takes over. If
the user picked `voxel` by name, the older cube view is shown instead. While the
ray marcher is still being built, every other setting shows a star field with a
short note and switches when the build is ready.

When the ray marcher cannot be built, the voxel engine draws for the rest of the
session, also when the user picked `raymarch`. The setting is kept, and the next
start tries again. The saver ends only when neither engine works.

On Windows and Linux nobody waits for the ray marcher to be built: see
"Building the ray marcher".

Windows does not change scenes while the saver runs: each start picks one.

A still picture (`capture`) uses the ray marcher unless `render=voxel` is given.

Scenes planned for later will use rule 1: wormhole (ray march); SS 433,
colliding winds, pulsar, magnetar and supernovae (voxel).

## Building the ray marcher (Windows and Linux)

The built program is kept per user. It is "ready" when the saver finds the
program binary for this exact shader source, GPU and driver and the driver takes
it: `%LOCALAPPDATA%\ncz-os\blackhole` on Windows,
`$XDG_CACHE_HOME/ncz-os/blackhole` (or `~/.cache/...`) for the Linux packages, the
SDL data folder for the Linux download. A driver's own shader cache is not
asked: nothing can be read from it.

When it is not ready, the saver draws with the voxel engine from the first
frame, on every GPU and also when the user picked `raymarch`. Under `auto` it
queues the build in the same way while the voxel engine draws. No compile screen
appears. It queues the sources and starts a second copy of itself that builds
them. The saver does not switch while it runs; a later start (also the next
scene of a rotating saver or lock screen) uses the ray marcher.

The builder:

- is detached from the saver (on Windows it leaves the launcher's job object; on
  Linux it has its own session and no file of the saver's open) and stays after
  the saver is dismissed;
- runs at idle priority, one at a time (a lock the system releases when the
  process ends);
- ends itself after an hour on one program (`NCZ_BH_BUILD_TIMEOUT`, seconds);
- tries a program three times, then not again for seven days;
- writes `builder.log` beside the cache.

It holds a GL context only while it builds, and takes no suspend inhibitor.

Nothing compiles the ray marcher in the running saver, on any system. Where no
builder can be had (no writable cache, or a driver with no program binary
format), the saver stays on the voxel engine. A still picture (`capture`) on a
cold cache draws with voxels too. `NCZ_BLACKHOLE_BACKGROUND=off` compiles in
the saver and is for diagnostics and tests only. Installers and package scripts
compile nothing.

## Step 2: the default

`auto` draws with the voxel engine on every GPU, so a new install shows a
picture at once and compiles nothing in front of the user. On Linux, Windows and
macOS the ray marcher of the scene on screen is built meanwhile, as above, and
is used from a later scene or start when `raymarch` or `alternate` asks for it.
The wormhole has no voxel form, so it stays out of the rotation until it is
built. A saved `voxel` choice builds nothing.

The GPU table (`src/bh_gpu_class.h`) still rates systems for `alternate` and for
quality limits.

## Which OpenGL draws on Windows

On Intel, NVIDIA and AMD hardware the engine uses the vendor's own OpenGL driver
with an ES 3.0 context (`src/bh_gl_win32.c`), elsewhere ANGLE over Direct3D 11.
The settings' "Graphics path" (or `NCZ_BH_GL=angle|wgl`) chooses. Two failures
(no context, no first picture, a shader build that fails, crashes or runs past
15 minutes) send that driver version back to ANGLE for a week. The path is
tested on Intel Iris Xe only; NVIDIA and AMD on Windows are untested.

## No ray marcher on Intel graphics on Windows

On Intel graphics other than Arc, drawing through Direct3D, the ray marcher is
not offered and not compiled: no menu entry, no hotkey, and a saved `raymarch`,
`alternate` or `kerr=on` draws the cells. The one condition is
`bh_gpu_ray_hidden` in `src/bh_gpu_class.h`, to be lifted when a fast compile
has been measured there.

## Notes

- One table in the code serves Windows, macOS and Linux, and later iOS.
- The names of Intel Macs are in the table too, but the Mac download runs on
  Apple silicon only.
- Some drivers say only "Radeon Graphics". The chip or device number in the name
  then decides; a chip sold in small and large sizes keeps the old behavior. With
  neither, it counts as small, because the large ones carry a model number.
- "Assumed" and "not measured" rows change only after a real measurement.
- A measurement is: voxel and ray march frames per second, time to first
  picture, and heat after 10 minutes.
- To measure next: a UHD PC, MacBook Neo, iPhone 18 Pro Max,
  iPhone 17, Apple TV 4K, an AMD low-end processor, an Adreno laptop.
