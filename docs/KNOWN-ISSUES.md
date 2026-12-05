# Black Hole screensaver: known performance issues

Measured on an Apple M1 Max (ANGLE over Metal), one 3840x2160 display, render scale
fixed at 0.5 (1920x1080 internal), 30 s runs, shaders cached. Frame rates are
approximate and will differ on other machines.

| Scene | Result on this Mac |
|---|---|
| single (default look) | about 26 fps |
| binary | about 10 fps or less |
| merger | about 3 fps; about 6 fps with jets off, about 5 fps with bloom off |
| three-body | about 10 fps or less |
| quasar | about 10 fps or less |
| tidal-disruption | about 4 fps, and 110 to 140 ms per frame at the lowest render scale |
| galaxy-zoom | usable once running, but one 900 ms frame on start at 4K |

What this means for you:

- The default scene is `random`. Scenes that cannot hold a playable frame rate on your
  graphics card are dropped automatically after a few seconds and remembered
  (`~/.cache/ncz-screensavers/blackhole-heavy-scenes.txt`). On this Mac only `single`
  stays in the rotation.
- Pin a scene with `scene` in the settings app if you want one regardless of speed.
- The screensaver knows roughly how fast your graphics card is (from its name, using published throughput
  figures) and how heavy each scene is. It leaves out of the `random` rotation any scene that cannot reach
  about 18 fps even at 960x540, and starts each remaining scene at the render size that should hold that rate;
  the adaptive controller then adjusts from measured frame times. Cards it does not recognise keep the old
  behaviour (all scenes, slow ones dropped after a few seconds). On an Apple M1 Max this means the heavy scenes
  run at roughly 720x400 to 840x470 on a 1080p screen and the default scene at native size. On an Intel Iris Xe
  only `single` is offered. Set `NCZ_BLACKHOLE_SCENES=all` to turn this off, or pin a scene in the settings app.
- Windows compiles shaders on first run through Direct3D, and this depends on the CPU: measured on an Iris Xe
  about 4 minutes for `single` and `galaxy-zoom`, and over 15 minutes without finishing for `binary`, `merger`
  and `tidal-disruption`. The splash shows an elapsed time, a typical time, and "still working" if it runs long.
- Pin a scene with `scene` in the settings app if you want one regardless of speed.
- Intel integrated graphics (UHD, Iris Xe) and software renderers only get the `single` scene in the
  `random` rotation. Measured on an Iris Xe under Windows (ANGLE over Direct3D 11), the first-run shader
  compile takes about 4 minutes for `single` and `galaxy-zoom`, and more than 15 minutes without finishing for
  `binary`, `merger` and `tidal-disruption`. Intel Arc counts as a discrete card and keeps all scenes.
  Pin a scene in the settings app, or set `NCZ_BLACKHOLE_SCENES=all`, to override.
- Lowering the render scale does not fix the scenes above: their cost is inside the shader.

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
