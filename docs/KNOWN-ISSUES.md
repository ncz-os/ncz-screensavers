# Black Hole screensaver: known performance issues

Measured with release 0.1.8, each scene running for 70 seconds with its specialized shader already saved.
Each cell is the median frame rate over the last half of the run, at the render size the screensaver picked
for that scene (below the number). On screen the rate is capped by the display's refresh rate. Results differ
from machine to machine.

| Scene | Apple M1 Max, macOS, 4K display | NVIDIA RTX 2060 laptop, Linux | AMD Radeon Pro 5500M, Linux | Mali-G720 (CIX Sky1), NCZ-OS |
|---|---|---|---|---|
| single | 83 (3840x2160) | 284 (1920x1080) | 72 (1536x960) | 141 (1920x1080) |
| binary | 32 (2400x1350) | 184 (1920x1080) | 71 (1536x960) | 45 (1920x1080) |
| merger | 35 (3240x1822) | 190 (1920x1080) | 72 (1536x960) | 61 (1920x1080) |
| tidal-disruption | 34 (2160x1214) | 66 (1920x1080) | 58 (1536x960) | 27 (1040x584) |
| three-body | 33 (2520x1418) | 133 (1920x1080) | 72 (1536x960) | 35 (1920x1080) |
| quasar | 31 (3600x2024) | 369 (1920x1080) | 237 (1536x960) | 110 (1920x1080) |
| galaxy-zoom | 44 (3840x2160) | 355 (1920x1080) | 246 (1536x960) | 115 (1680x944) |

Machines: Mac Studio (M1 Max) on a 3840x2160 display; ASUS ROG Zephyrus M15 (RTX 2060); MacBook Pro 16-inch
2019 (Radeon Pro 5500M) running Linux; Radxa Orion O6N (CIX Sky1, Mali-G720 Immortalis) running NCZ-OS.

What this means for you:

- The default scene is `random`. Scenes that still cannot hold a playable frame rate on your graphics card
  are dropped automatically after a few seconds and remembered
  (`~/.cache/ncz-screensavers/blackhole-heavy-scenes.txt`).
- Pin a scene with `scene` in the settings app if you want one regardless of speed.
- The screensaver knows roughly how fast your graphics card is (from its name, using published throughput
  figures) and how heavy each scene is. It leaves out of the `random` rotation any scene that cannot reach
  about 18 fps even at 960x540, and starts each remaining scene at the render size that should hold that rate;
  the adaptive controller then adjusts from measured frame times. Cards it does not recognize keep the old
  behavior (all scenes, slow ones dropped after a few seconds). On an Apple M1 Max this means the heavy scenes
  start at about 0.52 to 0.58 of the window size and settle at roughly 700x400 to 840x470 on a 1080p window, and the default scene runs at native size. On an Intel Iris Xe, UHD or HD,
  or a software renderer, only `single` is offered; newer Intel Arc integrated graphics also get `galaxy-zoom`; the heavy
  scenes need roughly a GeForce RTX 3060 class card or better. Set `NCZ_BLACKHOLE_SCENES=all` to turn this off, or pin a scene in the settings app.
- Shader specialization is on by default: after a few frames the engine bakes the scene's fixed values into
  its shader and keeps that version only when it is faster. The result is saved per scene and graphics card,
  so later runs start directly. The first run of a scene on a card shows a short "optimizing" screen.
- Windows compiles shaders on first run through Direct3D, and this depends on the CPU and driver: on a Surface
  with Intel Iris Xe the first start of 0.1.8 took about 6 minutes. The driver keeps the result, so later
  starts take seconds. A "first run" message is shown meanwhile.

## Fix list

1. Jets and bloom cost a large share of the merger frame; make both cheaper or adaptive.
2. Telescope blur (EHT look) cost; verify and reduce.
3. Galaxy-zoom: do not zoom out as far as it does now; the first frame at 4K takes about 900 ms.
4. Cut first-run shader compile time on Windows (about 6 minutes on Iris Xe).
5. Windows keeps its first random scene (no rotation) until a restart-free scene switch exists.
6. Realism pass: lens boost, photon ring and disk gains, closer camera, far-side lensed image.
