# SPDX-License-Identifier: Apache-2.0
"""Black Hole overlay at drawable resolution: harness and engine wiring.

``tests/test_blackhole_overlay_native.c`` covers the ownership state and the
layout. This module guards what it cannot see: the order of the calls in the SDL
harness (announce before the scene draw, collect after the upscale with the
default framebuffer bound, before the frame is dumped or swapped) and that the
engine defers its in-scene overlay only through the ownership state.

Text checks over the sources, so no binary or GPU is needed.
"""

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
HARNESS = (ROOT / "src" / "gles3_harness_sdl.c").read_text()
ENGINE = (ROOT / "src" / "gles3_blackhole.c").read_text()


def _draw_and_swap(src):
    start = src.index("static void draw_and_swap(unsigned long frame)")
    return src[start : src.index("\nint main(", start)]


def harness_order_ok(src):
    """announce < draw_cb < upscale blit < bind 0 < native draw < dump < swap."""
    body = _draw_and_swap(src)
    marks = [
        "ncz_hack_overlay_native_target(app.native_w, app.native_h)",
        "hack->draw_cb(&app.mi)",
        "glBlitFramebuffer(",
        "glBindFramebuffer(GL_FRAMEBUFFER, 0);",
        "ncz_hack_overlay_native_draw();",
        "report_framebuffer(frame)",
        "SDL_GL_SwapWindow(app.window)",
    ]
    at = []
    for m in marks:
        if body.count(m) != 1:
            return False
        at.append(body.index(m))
    return at == sorted(at)


def test_harness_announces_before_and_collects_after_the_upscale():
    assert harness_order_ok(HARNESS)


def test_harness_only_takes_part_when_scaled_and_hooks_exist():
    body = _draw_and_swap(HARNESS)
    assert "if (app.scaled_fbo && ncz_hack_overlay_native_target)" in body
    assert "if (app.scaled_fbo && ncz_hack_overlay_native_draw)" in body
    assert (
        "ncz_hack_overlay_native_target(int native_w, int native_h) __attribute__((weak))"
        in HARNESS
    )
    assert "ncz_hack_overlay_native_draw(void) __attribute__((weak))" in HARNESS


def test_harness_order_check_fires_on_a_mutated_copy():
    """Prove the order check can fail: swap the draw and the swap, drop a hook."""
    body = _draw_and_swap(HARNESS)
    swapped = HARNESS.replace(
        "ncz_hack_overlay_native_draw();", "/* removed */", 1
    ).replace("glFinish();", "ncz_hack_overlay_native_draw();\n    glFinish();", 1)
    assert swapped != HARNESS and not harness_order_ok(swapped)
    late_announce = HARNESS.replace(
        "ncz_hack_overlay_native_target(app.native_w, app.native_h);",
        "/* removed */",
        1,
    ).replace(
        "hack->draw_cb(&app.mi);",
        "hack->draw_cb(&app.mi);\n    ncz_hack_overlay_native_target(app.native_w, app.native_h);",
        1,
    )
    assert late_announce != HARNESS and not harness_order_ok(late_announce)
    assert body  # the real source still passes (above)


def test_engine_defers_only_through_the_ownership_state():
    draw = ENGINE.index("static void draw_blackhole(ModeInfo*m){")
    body = ENGINE[draw : ENGINE.index("\nvoid ncz_hack_overlay_native_target", draw)]
    assert "if(bhn_scene_done(&g_nat,rw,rh))" in body
    assert body.index("bh_meter_frame(s,rw,rh,") < body.index("bhn_scene_done(")
    # the in-scene path is the else branch of the same decision: never both
    assert "}else bh_overlay_pass(s,rw,rh,rw,rh," in body
    assert body.count("bh_overlay_pass(") == 1
    # the deferred pass runs once, at drawable size, scene size declared
    hook = ENGINE[ENGINE.index("void ncz_hack_overlay_native_draw(void){") :]
    hook = hook[: hook.index("\n}\n")]
    assert "if(!bhn_take(&g_nat,&w,&h,&sw,&sh))return;" in hook
    assert "glViewport(0,0,w,h);" in hook
    assert "bh_overlay_pass(s,w,h,sw,sh," in hook


def test_capture_path_keeps_its_own_size_and_order():
    """--capture draws the overlay at the capture size: no scene size declared."""
    cap = ENGINE[ENGINE.index("static int bh_capture_still(State*s){") :]
    cap = cap[: cap.index("static void free_blackhole")]
    assert "bh_draw_telemetry(s,g_cap.W,g_cap.H," in cap
    assert "bh_draw_caption(g_cap.W,g_cap.H," in cap
    assert "bho_set_scene_size" not in cap and "bhn_" not in cap
