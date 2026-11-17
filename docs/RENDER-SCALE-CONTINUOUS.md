# Continuous render-scale controller

`--render-scale-mode=auto` (the default) no longer walks a discrete ladder
(`1.0 -> 0.75 -> 0.5 -> 0.35`). The harness measures the frame time of every
presented frame and moves a **continuous** scale towards a pacer target,
inside `[NCZ_RENDER_SCALE_MIN, configured scale]`.

Code: `src/ncz_render.h` and `src/ncz_render.c`
(`ncz_render_scale_init`, `ncz_render_scale_update`), driven by
`adapt_render()` in `src/gles3_harness.c`.
Tests: `tests/test_render_scale.c` (meson test `render_scale_controller`).
Shared options: see `RENDER-AND-GUARD.md`.

The controller is pure math: no GL, no clock, no allocation. The harness feeds
it `ncz_stats_last_frame_ms()` and reallocates the render target only when an
update returns 1 (the applied scale actually changed).

## Shape of one update

For every presented frame after the warm-up:

1. **Smooth.** The measured frame time enters an exponential moving average
   with weight `NCZ_SCALE_ALPHA = 0.25`. One slow frame (shader compile,
   compositor hiccup) therefore cannot move the resolution.
2. **Rate the load.** `ratio = smoothed_ms / target_ms`.
3. **Dead band (hysteresis).** `ratio > 1.10` counts a *shrink* sample,
   `ratio < 0.85` counts a *grow* sample; anything in between resets both
   counters and drops any pending change. This is what keeps the controller
   from oscillating around the target.
4. **Streaks.** A shrink acts after `NCZ_SCALE_DOWN_STREAK = 2` consecutive
   slow samples; a grow needs `NCZ_SCALE_UP_STREAK = 30` consecutive fast
   samples. Shrinking is cheap to justify (the user sees stutter), growing is
   expensive if it is a mistake, so the grow is deliberately the patient one.
5. **Step.** The neutral step is `scale / sqrt(ratio)` for a shrink and
   `scale * sqrt(1.0 / ratio)` for a grow (see below).
6. **Per-step clamps.**
   * shrink: at most `NCZ_SCALE_MAX_DOWN = 1/8` —
     `s = max(s, scale - 1/8)`;
   * grow: at most `NCZ_SCALE_MAX_UP = 1/32` —
     `s = min(s, scale + 1/32)` — and at least one grid step
     (`NCZ_SCALE_MIN_UP = 1/32`), because the quantiser below drops moves
     smaller than a grid step, so a grow must clear it to make progress.

   The clamp is a ceiling on how far one step may go, never a floor: an
   overload that is only slightly outside the band moves by one grid step, not
   by the whole 1/8.
7. **Bounds.** The wanted scale is clamped into
   `[min_scale, max_scale]`, where `max_scale` is the configured
   `--render-scale` (the controller never renders above what was configured)
   and the floor is `NCZ_RENDER_SCALE_MIN = 11/32` (the old ladder floor of
   0.35 rounded down onto the grid).
8. **Quantise.** The result is rounded onto the 1/32 grid
   (`NCZ_RENDER_SCALE_STEP = 0.03125`, `floor(s*32 + 0.5)/32`). A move smaller
   than one grid step is discarded, so the render target is only reallocated
   on a coarse grid and the picture does not shimmer between near-identical
   sizes.
9. **Realloc window.** A change is applied at most once every
   `NCZ_RENDER_REALLOC_FRAMES = 30` frames (`NCZ_RENDER_SCALE_STEP`-sized
   moves, see below), because resizing the `wl_egl_window` buffer is the
   expensive part. Until the window opens the wanted value sits in
   `pending`; inside the dead band it is dropped.

The first `NCZ_RENDER_WARMUP_FRAMES = 120` frames are ignored (shader compile,
pipeline warm-up, first frames after a resize), and the very first sample only
seeds the EMA.

## Constants

| Constant | Value | Why |
|---|---|---|
| `NCZ_RENDER_SCALE_STEP` | `1/32` (0.03125) | quantisation grid, ~3 % of the scale; fine enough to be invisible as a size change, coarse enough that the realloc count stays low |
| `NCZ_RENDER_SCALE_MIN` | `11/32` (0.34375) | the old ladder floor 0.35 rounded down onto the grid |
| `NCZ_RENDER_SCALE_MAX` | `1.0` | hard upper bound of the controlled range |
| `NCZ_RENDER_TARGET_MS` | `40` (25 fps) | the pacer target; above a 30 fps feed (33.3 ms) so a deliberately capped saver is not scaled down for doing what it was told |
| `NCZ_RENDER_REALLOC_FRAMES` | `30` | minimum frames between two render-target reallocations |
| `NCZ_RENDER_WARMUP_FRAMES` | `120` | frames ignored before the controller reacts |
| `NCZ_SCALE_ALPHA` | `0.25` | EMA weight of one frame sample |
| `NCZ_SCALE_BAND_HI` / `_LO` | `1.10` / `0.85` | dead band (hysteresis) |
| `NCZ_SCALE_DOWN_STREAK` / `_UP_STREAK` | `2` / `30` | consecutive samples before a shrink / grow |
| `NCZ_SCALE_MAX_DOWN` | `1/8` | largest single shrink step |
| `NCZ_SCALE_MAX_UP` / `NCZ_SCALE_MIN_UP` | `1/32` / `1/32` | largest and smallest single grow step |

## Why sqrt

The render target is `scale^2` pixels: the width and the height both scale.
If the shader is fill-bound, the frame time is roughly proportional to the
pixel count, so to bring the frame time from `t` down to the target `T` the
scale has to go as

```
scale_new = scale * sqrt(T / t) = scale / sqrt(ratio)
```

A linear step (`scale * T / t`) would overshoot by the same factor again: a
4x overload would ask for a quarter of the scale when half of it is enough,
and the picture would drop far below what the hardware needs. Sqrt is also the
reason the per-step cap can stay small — the neutral step is proportional to
`sqrt(ratio)`, not to `ratio`.

The model is not exact: there is a resolution-independent cost (state setup,
shader work at fixed invocation counts), which is why the controller is
closed-loop — it re-measures every frame and keeps stepping until the ratio is
back inside the dead band, instead of computing the "right" scale once.

## Reallocation limit

Every applied change resizes the `wl_egl_window` buffer and the GL render
target; on Mali-class parts that is a visible hitch, and doing it every frame
would cost more than the resolution saves. Two mechanisms bound it:

* a change is applied at most once every `NCZ_RENDER_REALLOC_FRAMES = 30`
  frames (about half a second at 60 fps), so a hard overload converges in a
  handful of half-second steps (1/8 per step) rather than in one jump;
* each change is at least one 1/32 grid step, so a converged controller is
  silent (the test in `tests/test_render_scale.c` runs 400 frames after
  convergence and requires zero changes).

A slow and a fast direction share the window: a shrink and a following grow
cannot happen back to back within 30 frames.

## Interaction with `NCZ_MAX_RENDER_HEIGHT`

The controller picks the *scale*; `ncz_render_size()` (`src/ncz_render.c`)
turns scale + `--max-render-height` + the surface size into the actual render
size, and the height cap is applied there, after the scale, with the aspect
ratio preserved:

```
w = nw * scale, h = nh * scale
if (max_h > 0 && h > max_h) { k = max_h / h; w *= k; h = max_h; }
// while capped: w = nw * max_h / nh (independent of scale), h = max_h
```

Consequences:

* the cap is a hard ceiling independent of the controller. On a 4K surface
  with the Mali default cap of 1080, the render height is 1080 at every
  scale at or above `1080/nh` (0.5 on 2160 lines): such scales render the
  same capped
  1920x1080: while the cap applies the aspect-preserving clamp pins both
  dimensions at (nw * max_h / nh, max_h), so the controller's scale has no
  visible effect. Only once the scale goes under `1080/nh` do both dimensions
  shrink with it. The unit test feeds 120 ms frames for 2000
  frames and checks `rh <= 1080` on every frame;
* the cap is not a substitute for the controller. It bounds the size, not the
  load: a capped slow shader still needs a lower scale, and that is what the
  controller provides;
* at scale >= 0.9999 with no cap (or a cap the surface already satisfies) the
  render size is the native size, unchanged from the pre-controller behaviour.

## Logging

Each applied change prints one line, so a run can be replayed:

```
[diag] gles3_harness: adaptive render scale 1.000 -> 0.938 (1900x1069, frame 46.2 ms)
```

`NCZ_STATS_TRACE=1` adds a per-frame `[trace]` line (frame index, inter-frame
interval), the raw input of the controller. Hardware traces on the test hosts
are collected by the orchestrator; this document makes no frame-time claim of
its own. Historical render-size measurements are in
`RENDER-SCALE-MEASUREMENTS.md`.

## Unit tests

`tests/test_render_scale.c` pins:

1. convergence to the pacer target from full scale, then no movement;
2. no oscillation under +/-15 % noisy frame times, and no direction flips
   while recovering from a reduced scale;
3. clamping at the minimum and at the maximum (including "the configured
   scale is the upper bound");
4. the `NCZ_MAX_RENDER_HEIGHT` cap on every frame of a long run;
5. the reallocation rate bound;
6. the warm-up;
7. per-step clamps: a ratio of 1.15 moves one or two 1/32 grid steps (never
   1/8), a 4x overload moves at most 1/8 per applied step and reaches exactly
   1/8, and a grow always moves exactly 1/32.
