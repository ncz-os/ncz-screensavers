# Black Hole golden images

Build `blackhole_gles3` with Meson and install Python Pillow and pytest. Run
from the repository root, substituting the path to the built binary:

```sh
NCZ_BH_TEST_BINARY="$PWD/build/blackhole_gles3" pytest -q tools/tests/test_blackhole_golden.py
python3 tools/bh-golden.py render --binary build/blackhole_gles3 bh-frames
python3 tools/bh-golden.py compare bh-frames --diff-dir bh-diffs
```

The renderer uses surfaceless EGL and Mesa llvmpipe, with fixed time, seed,
80 capture steps, and 320x180 capture size. It loads the shader from the repository root. Each
palette is captured in single and binary scenes, along with the named presets.
The faithful alias is included. Each case carries an explicit seed field: the
two EHT presets (`m87-star`, `sagittarius-a-star`) use the legacy camera and
seed 42 to keep their crescents visible; all other cases use seed 12345. The
seed is passed as the single `--seed` argument, so it is never coupled to
option ordering. The palette coverage test reads the options
schema so a new palette needs matching cases and references.

Each case allows a mean absolute RGB channel error of 0.025 and at most 0.10
of pixels with any channel differing by more than 8/255. References are stored as
lossless RGB PNGs, so the limits cover only real renderer and small Mesa driver
differences. Failures produce a
PNG showing reference, actual, and absolute difference side by side. Inspect
these images before changing tolerances or accepting a visual change.

To deliberately regenerate the references, inspect the rendered frames and run:

```sh
python3 tools/bh-golden.py update --yes --binary build/blackhole_gles3 --work-dir bh-frames
```

Review the changed PNGs and run the tests again. The update command requires
`--yes` and stores lossless RGB PNGs. llvmpipe frames differ from GPU
frames, so these references guard against code regressions, not GPU-specific
looks.

## Swirl texture metric (disk-swirl)

The `swirl` preset (`disk-swirl=1`) renders the disk through a logarithmic-spiral
noise shear. Its gate is `tools/bh-swirl-metric.py`, which needs Pillow and numpy:

```sh
python3 tools/bh-golden.py render --binary build/blackhole_gles3 bh-frames
python3 tools/bh-swirl-metric.py \
    --baseline bh-frames/stylized-single.png \
    --swirl bh-frames/preset-swirl.png
```

It measures the gradient-structure-tensor coherence of the disk luminance inside
the disk only (pixels that are bright and blue-dominant, eroded so the shadow edge
and the photon ring do not count). Combed, near-concentric streaks have coherence
close to 1; filaments that bend and cross lower it. It also measures the arm
contrast: the coefficient of variation of the luminance over the disk footprint, dark
lanes included. The baseline coherence must be at least `0.75`, and the swirl frame must
be either `0.03` less coherent than the baseline or `0.10` higher in arm contrast. The
swirl is drawn as arms of fine strands, which are locally as combed as the flat disk,
so it passes on arm contrast: measured `0.46` for the flat disk and `0.60` for the swirl
reference on 320x180 llvmpipe frames (`0.52` for the earlier, flatter swirl, which fails).

An earlier version of this gate measured the azimuthal luminance CV on a circle
around the frame centre. At the golden geometry the disk is tilted and partly out of
frame, so that circle crosses the shadow and the sky: it read 0.97 for the baseline
and 0.96 for the swirl, so it could not pass either threshold. `--cv` still prints
it for reference. `tools/tests/test_bh_swirl_metric.py` covers the tool, including a
pair with no change, which must fail.

The `preset-swirl` reference is in `tests/golden/`, so `tools/bh-golden.py compare`
covers it with the standard tolerances. It is framed from outside the disk (flight
camera off, 30 degrees above the plane, 34 r_s away) because the preset's own camera
is inside the disk at the capture time. `preset-tidal-disruption-debris` is a second
tidal-disruption reference at scene time 22 s, when the star has been torn apart.

## Fragment surface maps

The solid fragments and the star of the tidal-disruption scene are wrapped in seven
tileable 128x128 height maps (rock, ice, metal, molten, stellar granulation). They are
baked by `tools/bh-fragment-maps.py` into `src/bh_fragment_maps.h`, which is committed;
`--check` fails when the header no longer matches the script and `--sheet FILE.png`
writes the maps side by side to look at. The renderer derives the slopes at load time
and uploads one array texture on unit 13, without a mip chain: the shader reads it with
an explicit LOD inside the integrator loop. The maps are used on discrete bodies only,
never on the disk.

## Capture timing against master (2026-12-01)

Seconds per captured 1280x720 frame, (time for 32 frames - time for 2 frames) / 30, best
of two, on an RTX 4500 Ada that another job kept at 95 to 100 percent throughout. The
capture path (readback, PNG) and that other load dominate these numbers, so they only show
that nothing is grossly slower; they are not a frame-rate measurement.

| case | master | this branch |
|---|---|---|
| tidal-disruption, scene time 20 s | 374 ms | 263 ms |
| tidal-disruption, scene time 40 s | 379 ms | 412 ms |
| flat disk, framed like the swirl reference | - | 226 ms |
| swirl preset, same framing | - | 457 ms |

The swirl row is about twice the flat disk in this measure. No weak or mid GPU has been
measured since the rework.

## Known reference mismatch

`preset-ton-618` does not match its reference: the reference shows a wide dusty band
across the frame and the current build renders none at the golden settings (weak class,
320x180). master fails the same way, on Mesa 25.0 and 26.2 alike, so it is not a
rasterizer difference. It is left failing until someone decides whether the band should
be there. The thermal, faithful and psychedelic references were stale for the same
reason (rendered before later exposure, Kerr and environment changes were merged) and
were regenerated on 2026-12-01 after a visual check. 

With `disk-swirl=0` (the default) 29 of the 32 other frames that master also renders
are pixel-identical to master (llvmpipe, Mesa 25.0); `eht-binary`, `singularity-binary`
and `stylized-binary` each differ in one pixel by one 8-bit level.
