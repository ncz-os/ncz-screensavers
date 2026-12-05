# Black Hole screensaver: known performance issues

Measured on an Apple M1 Max (ANGLE over Metal) in a 1920x1080 window, shaders cached, frames per second
at four render sizes. Frame rates are approximate and will differ on other machines. A heavy scene's cost follows
the number of pixels drawn, so a smaller render size makes it faster.

| Scene | 1920x1080 | 1280x720 | 960x540 | 660x370 |
|---|---|---|---|---|
| single (default look) | 51 | 58 | 58 | 58 |
| binary | 5 | 13 | 23 | 45 |
| merger | 6 | 10 | 18 | 38 |
| tidal-disruption | 5 | 12 | 18 | 35 |
| three-body | 5 | 13 | 18 | 41 |

The quasar and galaxy-zoom scenes have not been re-measured at these sizes.

What this means for you:

- The default scene is `random`. Scenes that still cannot hold a playable frame rate on your graphics card
  are dropped automatically after a few seconds and remembered
  (`~/.cache/ncz-screensavers/blackhole-heavy-scenes.txt`).
- Pin a scene with `scene` in the settings app if you want one regardless of speed.
- The screensaver knows roughly how fast your graphics card is (from its name, using published throughput
  figures) and how heavy each scene is. It leaves out of the `random` rotation any scene that cannot reach
  about 18 fps even at 960x540, and starts each remaining scene at the render size that should hold that rate;
  the adaptive controller then adjusts from measured frame times. Cards it does not recognise keep the old
  behaviour (all scenes, slow ones dropped after a few seconds). On an Apple M1 Max this means the heavy scenes
  start at about 0.52 to 0.58 of the window size and settle at roughly 700x400 to 840x470 on a 1080p window, and the default scene runs at native size. On an Intel Iris Xe, UHD or HD,
  or a software renderer, only `single` is offered; newer Intel Arc integrated graphics also get `galaxy-zoom`; the heavy
  scenes need roughly a GeForce RTX 3060 class card or better. Set `NCZ_BLACKHOLE_SCENES=all` to turn this off, or pin a scene in the settings app.
- Windows compiles shaders on first run through Direct3D, and this depends on the CPU: measured on an Iris Xe
  about 4 minutes for `single` and `galaxy-zoom`, and over 15 minutes without finishing for `binary`, `merger`
  and `tidal-disruption`. The splash shows an elapsed time, a typical time, and "still working" if it runs long.

## Linux, default scene, real-time, 1536x960 (headless, median frame time)

| GPU | single |
|---|---|
| NVIDIA RTX 2060 Mobile | 9 ms (about 110 fps), GPU fully clocked |
| AMD RX 5500M | 13 ms (about 77 fps) |
| Intel UHD 630 / Comet Lake GT2 | 100 to 112 ms (about 9 fps) before the render scale drops |

Only the default scene can be measured headless on Linux; the other scenes need a live
session on the machine. Intel integrated graphics depends on the adaptive render scale.
The Mali GPU on the Sky1 board also needs a live session.

## Fix list

1. Metal performance of merger, binary, three-body, quasar and tidal-disruption (target 20 fps or better at 1080p internal on Apple silicon).
2. Jets and bloom cost a large share of the merger frame; make both cheaper or adaptive.
3. Telescope blur (EHT look) cost; verify and reduce.
4. Galaxy-zoom: do not zoom out as far as it does now; the first frame at 4K takes about 900 ms.
5. Cut first-run shader compile time on Windows (about 4 minutes for the default scene on Iris Xe).
6. Windows keeps its first random scene (no rotation) until a restart-free scene switch exists.
7. HUD text auto-contrast over bright regions.
8. Realism pass: lens boost, photon ring and disk gains, closer camera, far-side lensed image.
