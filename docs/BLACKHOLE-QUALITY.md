# Black Hole: quality classes and guard rails

## Classes

The saver has two classes. `NCZ_BLACKHOLE_QUALITY=lite|full|auto` selects one; `auto` (the default) reads `GL_RENDERER`.

| class | renderers | what it draws |
|---|---|---|
| lite | llvmpipe, softpipe, lavapipe; any Intel that is not Xe or Arc (HD, UHD, Iris); Mali other than Immortalis and the G71x/G72x cores, Adreno, PowerVR, VideoCore; old or low-tier Radeon (HD, R2 to R7, Stoney, Kabini, Mullins, Caicos, Turks, Cedar, Oland, Hainan) and GeForce (GT, MX, 2 to 9 series, old nouveau chipsets) | the black hole, lensing, the flat disk in the palette colour, and in the tidal disruption the plain star, the gas stream with one octave of noise, 5 fragments as glowing knots, one grain layer and no glow envelope round the star; a fixed SVGA render size (at most 480,000 pixels in the panel's aspect ratio, scaled up to the panel; `NCZ_BLACKHOLE_RENDER_SIZE=WxH` overrides it); at most 120 ray steps; no jets unless a preset or the user sets `jet`; no TAA; the pass is drawn in four bands |
| full | Intel Xe and Arc; Mali Immortalis and G71x/G72x; every other Radeon, GeForce, Quadro and RTX | everything: disk swirl, surface maps, solid fragments, 26 fragments, two grain layers |

The line `[diag] blackhole quality=...` in the log says which class a run got and why.

## Guard rails (every class)

- The ray march has a literal bound (`BH_MARCH_CAP`); the step uniform can only end it sooner. Every inner loop has a literal bound.
- Step floor: no live frame runs fewer than 120 ray steps. Below that rays stop short and regions of the frame stay black (38% of the tidal frame at 64 steps). An earlier version of the budget could push the count to 48; `tools/tests/test_bh_step_clamp.py` now holds the floor.
- Frame budget: a live frame over 100 ms halves the step budget at once, never below the floor; ten seconds of good frames give a quarter back. The budget starts at half. After three trips a full GPU keeps its look: the pass is drawn in bands and the small plane fragments thin from 26 to 12; the victim, its solid pieces and the disk swirl are never removed mid-scene. Captures are exempt.
- The headless loop finishes each frame before issuing the next, ends on a lost context, and refuses sizes over 1536x960 unless the run is a capture.
- Bands: on the lite class, after budget trips, and on targets over five megapixels the pass is split into scissored strips with a flush between them.

Not done: a full GPU that trips the budget does not get the lite shader variant (that needs a rebuild of the program), and a lost context is only detected in the headless loop.

## Hang gate

`tools/bh-hang-gate.sh` runs presets headless and paced on a real GPU and fails on the first kernel line that reports a GPU hang, reset, fence or ring timeout, killing the run when it sees one. Run it on the weak GPU of a product before a release:

```sh
tools/bh-hang-gate.sh --device pci-0000_00_02_0 --size 1280x720 --seconds 60 --min-fps 20
```

`--self-test` checks the pattern only and runs in the ordinary test suite (`tools/tests/test_bh_hang_gate.py`).
