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
- Intel integrated graphics on Windows (for example Iris Xe) may fall well below 20 fps in
  the full-quality class and take minutes to compile shaders on first run.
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
5. Intel Iris Xe on Windows is classed as a full-quality GPU; re-class it and cut first-run shader compile time.
6. Windows keeps its first random scene (no rotation) until a restart-free scene switch exists.
7. HUD text auto-contrast over bright regions.
8. Realism pass: lens boost, photon ring and disk gains, closer camera, far-side lensed image.
