# Black Hole on-screen text at drawable resolution

## Problem

The HUD corners, the rotating facts, the promo URL and the object caption are drawn with a compiled-in
bitmap font (`src/bho_glyphs.c`, NEAREST atlas, integer glyph scale). They used to be drawn into the same
frame as the scene. When the scene renders below the drawable (render scale under 1, the adaptive
controller, a render-height cap, a 1080p scene on a 4K backing) the frame is upscaled afterwards, and the
upscale resamples the glyphs with the picture: every one-texel stroke becomes a two- or three-pixel ramp.

## What changed (SDL harness: macOS and Windows)

`src/gles3_harness_sdl.c` renders the scene into a smaller render target and stretches it to the drawable
with `glBlitFramebuffer(..., GL_LINEAR)`. When that target exists the harness now

1. announces the drawable size before the scene draw (`ncz_hack_overlay_native_target`),
2. blits as before and binds the default framebuffer,
3. calls `ncz_hack_overlay_native_draw`, which draws the whole overlay (corners, facts, promo, caption) at
   drawable size, 1:1 with the pixels,

and only then dumps (`NCZ_FRAME_DUMP`) and swaps. Both hooks are weak, like the existing
`ncz_hack_fixed_render_size`.

In the engine (`src/gles3_blackhole.c`) the scene draw leaves the overlay owed instead of drawing it when a
larger drawable was announced (`src/blackhole_native_overlay.h`, pure state, unit tested). It draws it
itself, exactly as before, when nothing was announced (Wayland harness, no scaling) or when the scene is
the drawable. One of the two paths runs per frame, never both.

- **Size.** `bho_set_scene_size()` tells the layout the scene frame's size. The glyph scale is the scene
  frame's scale times the drawable/scene ratio, rounded to a whole number, so the text keeps the on-screen
  size it had (exactly for integer ratios, within half a glyph step otherwise). Margins and positions
  follow the drawable. Without it a 4K drawable would pick scale 3 (33 px cells) where a 1080p scene
  upscaled shows 22 px.
- **Content.** The HUD still reports the scene frame (`render_w x render_h`, `shadow ... px`, `hor geo ... px`).
- **Contrast ink.** The background luminance readback now reads the drawable (after the upscale, before the
  overlay is drawn) at the drawable-size block rectangles. The ink hysteresis, plate and sample-cadence state
  are not keyed by size and survive a switch between the two paths and any resize.
- **Capture.** `--capture` draws the overlay at the capture size as before and never declares a scene size.
  `NCZ_BLACKHOLE_LONGCAP` thumbnails are taken inside the scene draw, so on a scaled frame they no longer
  contain the HUD.

Tests: `tests/test_blackhole_overlay_native.c` (ownership state, layout and rasterised-glyph equivalence at
k times the texel size, no overlaps at drawable size for every catalogue object),
`tools/tests/test_blackhole_native_overlay_wiring.py` (call order in the harness and the engine).

## Linux (Wayland harness): options, not implemented

There the EGL window surface is created at the reduced size and `wp_viewport` makes the compositor scale it
(`apply_render_size` in `src/gles3_harness.c`). The engine never sees a native-size surface, so the hooks
above are not called and the text is soft whenever the scene is scaled. Figures are arithmetic, not
measurements; none of this was run on a Linux host.

| Option | What it does | Cost | Risk |
|---|---|---|---|
| A. Native surface plus scene FBO | Keep the EGL surface at drawable size, render the scene into an FBO at scene size, `glBlitFramebuffer` to the surface, then call the same two hooks. `wp_viewport` is dropped while the hack announces the hooks. Same shape as the SDL harness. | One full-drawable blit per frame: 33 MB written per 4K frame (about 2 GB/s at 60 fps) plus a scene-size read; the compositor no longer scales, and may scan the buffer out directly. | Small code in the harness, gated on the weak hook so other hacks keep today's path. Loses compositor-side scaling hardware on SoCs that have a display scaler; check on the Mali (lite, 800x600) class first. Frame dump, headless capture and `report_framebuffer` must read the surface, not the FBO. |
| B. Native-size overlay subsurface | Keep `wp_viewport` for the scene. Add a `wl_subsurface` (ARGB, native size or one tight rectangle per text block) with its own EGL surface and draw the overlay there only when the text changes (4 Hz numeric refresh, 2 Hz ink sample), not every frame. Contrast sampling reads the scene buffer at scene-scaled rectangles. | Lowest steady cost: text rasterised a few times a second, compositor blends a mostly empty layer (a full-size ARGB layer is a 33 MB read per frame; tight rectangles are under 2% of that). | Largest change: `wl_subcompositor` is not bound today; second `EGLSurface` and `eglMakeCurrent` switching; the child must not be vblank-paced with the parent (swap interval 0) and its commits must be ordered with the parent's; layer-shell parent; the parent may lose direct scanout; behaviour differs across compositors. |
| C. Better scaler in the compositor | Ask the compositor for a sharper filter on the viewport. | None. | No protocol exists for it; not available. |
| D. Anti-aliased or distance-field text in the scene frame | Hides stair-steps, does not remove the resampling blur. | Small. | Does not meet the goal. |

Recommendation: A, as a Linux phase after the macOS GPU proof, behind the same hook contract, and measured
with `NCZ_BLACKHOLE_PERF_LOG` (`frame_t`) on one host per GPU class (Mali on O6N, an Intel iGPU, an AMD
host) before it is the default. Keep the `wp_viewport` path for any class where the blit does not fit the
frame budget, and treat B as the optimisation for that class only if the numbers demand it.
