# Black Hole: baked noise (2026-10-29)

The Black Hole fragment shader used to evaluate a four-octave value-noise
fbm **per pixel** from `hash21` (`vendor/blackhole/blackhole.frag`): sixteen
hash evaluations per `fbm` call, and the disk's turbulence path calls `fbm`
up to nine times per sample. This change bakes those octaves **once at init
on the CPU** into a small tileable RGBA8 texture that the shader samples
instead. A compile-time-safe procedural path is kept as the fallback.

## What is baked, and what is not

| Use | Site | Baked? |
|-----|------|--------|
| Disk turbulence (`fbm`, `noise`) | disk shading ~line 633-700, galaxy ~1284-1297 | **yes** |
| Direction-space sky noise (`skyNoise`) | `nebula()`, ~line 279 | **no — intentionally procedural** |

`skyNoise` stays procedural on purpose. It samples a **3D direction** over the
whole sphere; a 2D texture would reintroduce exactly the longitude seam and
pole singularity that function's own comment ("Direction-space noise has no
longitude seam or pole singularity") was written to avoid. That is the
seam/pole concern the task flagged, and the answer is: keep the procedural
path for that one use.

## The bake

`src/bh_noise_bake.c` / `.h`.

- **Deterministic, fixed seed.** `BH_NOISE_SEED = 0x5EED1234`, and every hash
  is integer (a 64-bit mix), never `fract()` of a float. The same seed
  therefore produces **byte-identical pixels on every host and compiler**.
  The seed is a compile-time constant, not drawn per launch, so the noise
  field is part of the look and is stable across launches of a build.
- **Tileable.** Each octave is a periodic value-noise lattice; octave *k*
  spans `cells << k` lattice cells across the tile and `cells * 8` divides the
  texture size, so every octave shares the tile's period exactly and the
  texture wraps with no seam. `tests/test_bh_noise_bake.c` asserts that the
  wrapped edge delta is no larger than an interior neighbour delta.
- **512x512, cells=64, RGBA8**, `GL_REPEAT` in both axes,
  `GL_LINEAR_MIPMAP_LINEAR` minification with a full mip chain
  (`glGenerateMipmap`). The mips are what keep a minified disk from aliasing
  into a shimmering moire.
- Channels: **R** = base value-noise octave, **G** = the four-octave fbm sum,
  **B** = the base octave at 2x frequency, **A** = the base octave at 4x.
  One fetch replaces the shader's sixteen hashes.
- The fbm's octave ratio is exactly **2** here, not the shader's 2.03: a ratio
  of 2 is what makes the tile exactly periodic. The octave *gains*
  (0.5, 0.25, 0.125, 0.0625) are unchanged, so the amplitude spectrum — what
  the disk's contrast and filament scale read — is the same.
- One-time CPU cost, 512x512, cells=64, `-O2`, best of five runs on the build
  host: **17.5 ms**.

## Fallback

`u_noise_on` is 1 only when the host baked the texture. If the bake fails, the
buffer cannot be allocated, or the user sets `--baked-noise=off`, it is 0 and
the shader takes its original per-pixel `hash21`/`noise`/`fbm` path, unchanged.
The fallback is not a lookalike: with `--baked-noise=off` the AFTER tree
renders **bit-identical** to the BEFORE tree (see the diff column below), which
pins that the procedural path is genuinely still there and unchanged.

The option is declared identically in both schema sources —
`src/blackhole_opts.h` and
`assets/screensaver-chooser/options/blackhole.tsv` (`enum`, default `on`,
choices `on,off`) — and `tools/tests/test_blackhole_baked_noise.py` asserts
they agree.

## Shader specialisations

All **12** specialisations (6 scenes x 2 light modes) compile with
`glslangValidator`, baked path included. `tools/tests/test_blackhole_baked_noise.py`
pins this, and it was checked by hand on the build host:

```
$ for s in 0..5; for l in 0..1: glslangValidator -S frag s{scene}l{light}.frag
SPECIALISATIONS: ok=12 fail=0
```

## BEFORE / AFTER stills

960x540, headless surfaceless capture (`NCZ_HARNESS_HEADLESS=960x540`),
`--capture-at 6/12/24`, `--speed=1`, seed pinned to 1234567, supersample 1.
Presets: **enhanced**, **cygnus**, and **schwarzschild** (the faithful-palette
grounded reference scene — there is no preset literally named `faithful`;
`faithful` is a palette, and `schwarzschild` is the scene that pins it).

| Sheet | Preset |
|-------|--------|
| `enhanced-before-after.jpg` | Enhanced (director camera) |
| `schwarzschild-before-after.jpg` | Schwarzschild, faithful palette |
| `cygnus-before-after.jpg` | Cygnus |

Each sheet is BEFORE (procedural) on the top row and AFTER (baked) on the
bottom row, at t = 6, 12, 24 s, with the per-frame mean absolute difference
printed under each pair.

### Mean absolute difference per pair (0-255 per channel)

One row per (preset, t) pair. The number is the mean absolute difference
between the BEFORE (procedural) and AFTER (baked) frame at that time.

| Preset | Scene time t (s) | mean abs diff |
|--------|------------------|---------------|
| enhanced | 6 | 0.590 |
| enhanced | 12 | 0.863 |
| enhanced | 24 | 0.911 |
| schwarzschild (faithful) | 6 | 0.276 |
| schwarzschild (faithful) | 12 | 0.346 |
| schwarzschild (faithful) | 24 | 0.493 |
| cygnus | 6 | 0.636 |
| cygnus | 12 | 0.867 |
| cygnus | 24 | 0.874 |

**Overall mean |d| = 0.651 / 255**, i.e. under one 8-bit level on average; the
p99 is 6-12 and the max is 24-48 levels on a small fraction of disk pixels
(the field is statistically equivalent, not numerically identical — a
different but equally-lookalike lattice). The look is preserved.

For reference, **BEFORE vs AFTER with `--baked-noise=off` is 0.000 on every
pair (bit-identical)**, which is the strongest evidence that the procedural
fallback path is intact.

## Frame time

Measured on the weak-class host **a Dell laptop, Intel HD Graphics
4000 (IVB GT2), `gpu_tier=low`, Mesa 26.1.6, GLES 3.0**, release build (`-O2`),
960x540, capture at the default 700 ray steps, `preset=enhanced`, seed
1234567. Per-frame cost is the slope between N=4 and N=14 captured frames
(3 reps each), which removes process start, EGL init, shader compile and the
one-time bake.

| Path | ms / frame |
|------|-----------|
| BEFORE (procedural) | 668.2 |
| AFTER, baked | 721.6 |
| AFTER, `--baked-noise=off` | 698.7 |

### Honest result: the baked path is **not** faster here

On the HD 4000 the baked noise is **~+23 ms/frame (+3.3%) vs the procedural
fallback** — slightly *slower*, not cheaper. This frame is bound by the
700-step ray march and the much larger disk/galaxy shading, not by the
`hash21` ALU that baking removes; a texture fetch per `fbm` call costs more
than the sixteen hashes it replaces on this GPU. The later AFTER-vs-BEFORE
delta (+4.6%) is **not** attributable to the noise work: the AFTER tree also
carries everything the base merged after `4eb9f67` (probe camera, continuous
render-scale), which BEFORE does not.

The change is justified for determinism (a fixed, host-independent field), for
one fetch instead of sixteen hashes, and for the fallback; it is **not**
justified as a frame-time win, and no such claim is made in the option help
text. A faster host with a smaller ray budget may see a different balance;
this was measured on the weak-class GPU the task asked for.

## Why `ncz_gl.[ch]` / `gles3_harness.c` show no diff against the base

The WIP this work was rescued from (commit `4417f48`) had re-implemented
surface-type selection in the shared EGL config chooser and asked the
surfaceless platform for `EGL_PBUFFER_BIT`. That is a **regression against the
merged base**, which already fixed headless capture in `bfafeac`
(`ncz_gles3_choose_config_for(dpy, surface_type)` with `EGL_DONT_CARE` on the
surfaceless platform). This branch carries the base's version verbatim in
`src/ncz_gl.c`, `src/ncz_gl.h`, `src/gles3_harness.c` and
`tests/test_egl_colorspace.c`; the baked-noise work needs nothing from them.
Keeping the base's behaviour is what makes the headless captures above work at
all.

## Reproduce

```sh
# build
meson setup build --buildtype=release && ninja -C build blackhole_gles3
# one still (run from the tree root so the shader is found next to the tree)
NCZ_HARNESS_HEADLESS=960x540 ./build/blackhole_gles3 --preset=enhanced \
  --seed=1234567 --capture=/abs/out/t-%04d.png --capture-at=12 \
  --capture-size=960x540 --capture-supersample=1 --capture-frames=1 --speed=1
```

Note: `blackhole_gles3` loads its shader from `vendor/blackhole/blackhole.frag`
relative to the working directory and only falls back to
`/usr/share/ncz-screensavers/shaders/blackhole.frag`. Run capture from the tree
root; a stale installed shader found first would silently shadow the tree's.
