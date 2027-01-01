# SPDX-License-Identifier: Apache-2.0
"""Black Hole telemetry overlay: engine wiring and the toggle's end-to-end map.

``tests/test_blackhole_overlay.c`` and ``tests/test_blackhole_telemetry_opt.c``
cover the geometry, the text composition and the option parsing. This module
guards what those cannot see: that the engine actually draws the overlay as the
FINAL pass of its own frame (not as a second client), that it is drawn only when
the toggle is on, that the toggle is wired through every surface the other
Black Hole booleans use (option table, both chooser TSVs, the presets, the
reference config, the GSettings schema and the plugin settings page), and that
the deprecated card is no longer installed.

Text checks over the sources, so no binary or GPU is needed.
"""

import pathlib
import re

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
C_SRC = (ROOT / "src" / "gles3_blackhole.c").read_text()


def _src(name):
    """A source under src/, or "" when it does not exist yet (the missing
    module is then reported by the wiring tests, not by a collection error)."""
    p = ROOT / "src" / name
    return p.read_text() if p.exists() else ""


OVERLAY_H = _src("blackhole_overlay.h")
OVERLAY_C = _src("blackhole_overlay.c")
OPTS_H = (ROOT / "src" / "blackhole_opts.h").read_text()
TSV = (
    ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv"
).read_text()
SCHEMA = (ROOT / "config" / "dev.ncz.screensaver.gschema.xml").read_text()
MESON = (ROOT / "meson.build").read_text()


def test_frame_jet_duty_respects_the_layer_gate():
    duty = re.search(r"double\s+duty\s*=\s*([^,]+),", C_SRC)
    assert duty
    assert re.fullmatch(r"\(b->effects\s*&\s*BH_LAYER_JET\)\s*\?\s*b->jet_duty\s*:\s*0\.",
                        duty[1])
    assert re.search(r"glUniform1f\(s->jet_duty,\s*s->frame_jet_duty\)", C_SRC)
    assert re.search(r"st\.rendered_jet\s*=\s*s->frame_jet\s*;", C_SRC)


def test_overlay_is_drawn_by_the_engine_after_the_scene():
    """The overlay pass runs inside the engine's draw, after the scene pass."""
    assert "bh_overlay_pass(s,rw,rh,rw,rh,bt," in C_SRC, (
        "the engine never draws the overlay"
    )
    assert "bh_draw_telemetry(s,w,h,bt,cam_rs,NULL)" in C_SRC, (
        "the overlay pass never draws the telemetry"
    )
    draw = C_SRC.index("static void draw_blackhole(ModeInfo*m){")
    body = C_SRC[draw : C_SRC.index("\nvoid ncz_hack_overlay_native_target", draw)]
    scene_pass = body.index("bh_draw_pass(s,rw,rh,bt,")
    overlay_pass = body.index("bh_overlay_pass(")
    assert overlay_pass > scene_pass, (
        "the overlay must be a final pass: drawn after the scene, so bloom and "
        "tone mapping do not touch it"
    )
    # The outlined pass issues the foreground glyph draw after its outline.
    assert "bh_draw_outlined(&g_bho_lay,w,h,NULL)" in C_SRC
    assert "bho_draw_ink(l,w,h,dark);" in C_SRC


def test_overlay_includes_the_shared_header():
    assert '#include "blackhole_overlay.h"' in C_SRC
    # One implementation, compiled into the engine and into the tests.
    assert "bho_layout_build(" in OVERLAY_C
    assert "bho_format_mmss" in OVERLAY_H


def test_overlay_has_no_runtime_font_loading():
    """No new dependency and no font file at run time: the atlas is compiled in."""
    for src in (OVERLAY_H, OVERLAY_C):
        assert "FreeType" not in src and "freetype" not in src
        assert "fontconfig" not in src
        assert ".ttf" not in src
    assert "bho_glyph_rows" in OVERLAY_C or "glyph" in OVERLAY_C.lower()


def test_toggle_is_read_from_the_option_set():
    assert 'ncz_opts_get_bool(&g_o,"telemetry")' in C_SRC, (
        "the engine never reads the telemetry toggle"
    )


def test_contrast_toggle_is_read_from_the_option_set():
    assert 'ncz_opts_get_bool(&g_o,"telemetry-contrast")' in C_SRC, (
        "the engine never reads the telemetry-contrast toggle"
    )


def test_contrast_off_keeps_amber_only():
    """With contrast off the foreground stays amber, independent of prior ink."""
    draw = C_SRC[C_SRC.index("static void bh_draw_telemetry(State*s") :]
    draw = draw[: draw.index("static int bh_flight_active")]
    assert "if(!g_b.telemetry||w<1||h<1)return;" in draw
    assert "bh_draw_outlined(&g_bho_lay,w,h,dark);" in draw
    assert "bho_contrast_feed(" in draw
    # The off branch is the plain amber draw, and the ink state is cleared
    # so re-enabling starts from the power-on state.
    assert "bh_draw_outlined(&g_bho_lay,w,h,NULL);" in draw
    assert "bho_contrast_reset_all(g_bho_ink)" in draw


def test_contrast_sampling_is_small_and_not_per_frame():
    """Read one clipped rectangle per corner at the telemetry cadence."""
    draw = C_SRC.split("static float bh_telemetry_sample_corner",1)[1].split("static void bh_draw_telemetry",1)[0]
    assert draw.count("bh_read_draw_pixels(") == 1
    assert "bho_grid_luminance(px,rw,rh)" in draw
    gate = C_SRC[C_SRC.index("static void bh_draw_telemetry(State*s") :]
    assert "BHO_CONTRAST_DT" in gate
    assert "bho_contrast_tick(" in gate, (
        "the cadence gate lives in the pure-C module so it is unit-testable"
    )


def test_contrast_option_row_in_table():
    m = re.search(r'\{"telemetry-contrast",\s*NCZ_OPT_BOOL,\s*"true"', OPTS_H)
    assert m, "telemetry-contrast is not an on-by-default boolean in BH_OPTS"


def test_contrast_option_row_in_tsv():
    for line in TSV.splitlines():
        f = line.split("\t")
        if f and f[0] == "telemetry-contrast":
            assert f[1] == "bool", "TSV type"
            assert f[2] == "true", "TSV default"
            assert f[-1] == "NCZ_BLACKHOLE_TELEMETRY_CONTRAST", "TSV env alias"
            return
    raise AssertionError("telemetry-contrast missing from blackhole.tsv")


def test_toggle_off_skips_the_pass_entirely():
    """Off means: no GL calls, so the scene pixels cannot change."""
    assert "if(!g_b.telemetry||w<1||h<1)return;" in C_SRC, (
        "the overlay pass is not guarded by the toggle: it would touch pixels "
        "even when telemetry is off"
    )


def test_option_row_in_table():
    m = re.search(r'\{"telemetry",\s*NCZ_OPT_BOOL,\s*"true"', OPTS_H)
    assert m, "telemetry is not an on-by-default boolean in BH_OPTS"


def test_option_row_in_tsv():
    for line in TSV.splitlines():
        f = line.split("\t")
        if f and f[0] == "telemetry":
            assert f[1] == "bool", "TSV type"
            assert f[2] == "true", "TSV default"
            assert f[-1] == "NCZ_BLACKHOLE_TELEMETRY", "TSV env alias"
            return
    raise AssertionError("telemetry missing from blackhole.tsv")


def test_presets_turn_it_on():
    presets = (
        ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"
    )
    for name in ("cygnus.conf", "enhanced.conf"):
        text = (presets / name).read_text()
        assert re.search(r"^telemetry=true$", text, re.MULTILINE), (
            f"{name} must turn the overlay on"
        )


def test_reference_conf_documents_the_key():
    conf = (ROOT / "config" / "blackhole.conf").read_text()
    assert re.search(r"^#?\s*telemetry=", conf, re.MULTILINE), (
        "the shipped blackhole.conf reference does not mention the key"
    )


def test_gschema_has_the_key():
    assert '<key name="blackhole-telemetry" type="b">' in SCHEMA
    block = SCHEMA[SCHEMA.index('name="blackhole-telemetry"') :][:600]
    assert "<default>true</default>" in block, "GSettings default must be on"


def test_plugin_settings_page_lists_the_key():
    """The plugin page is built from the chooser schema, so the TSV row is the
    entry; the Vala backend must still allow the key through if it filters."""
    page = ROOT / "plugin" / "screensaver" / "ncz_backend.vala"
    if page.exists():
        text = page.read_text()
        # The page is generated from the chooser schema, so the TSV row is the
        # entry; the Vala backend must not filter the key out either.
        assert "telemetry" in text, "the plugin page never mentions telemetry"
        # And the key must not sit on a hardcoded deny-list.
        for line in text.splitlines():
            if "telemetry" in line:
                low = line.lower()
                assert "deny" not in low and "blacklist" not in low, (
                    f"telemetry is filtered out of the page: {line.strip()}"
                )


def test_no_overlay_code_in_the_card_tool():
    """The card is deprecated, not fixed: the overlay lives in the engine."""
    assert "bh-card" not in OVERLAY_C
    assert "hack.log" not in OVERLAY_C


def test_meson_builds_the_overlay_tests():
    assert "tests/test_blackhole_overlay.c" in MESON
    assert "tests/test_blackhole_telemetry_opt.c" in MESON
    assert "src/blackhole_overlay.c" in MESON


def test_deprecated_card_is_not_installed():
    """Nothing in the packaging names the old card: no unit, no watcher."""
    for rel in (
        "debian/rules",
        "debian/ncz-screensavers.postinst",
        "meson.build",
    ):
        path = ROOT / rel
        if not path.exists():
            continue
        text = path.read_text()
        assert "ncz-bh-card" not in text, f"{rel} still installs the deprecated card"


def test_overlay_gl_resources_are_released_on_teardown():
    """The engine's free_cb must drop the overlay's GL objects, or a session
    that turned the overlay on leaks its program, buffers and texture."""
    free = C_SRC[C_SRC.index("static void free_blackhole(ModeInfo*m)") :]
    free = free[: free.index("static void reshape_blackhole")]
    assert "bho_release()" in free, "free_blackhole never releases the overlay"


def test_launcher_bridge_keys_on_the_option_name():
    """The bridge fills the `telemetry` option, so its existence check must be
    on the option name the schema dict is keyed by. Checking the gschema key
    ('blackhole-telemetry') there would never match and silently disable the
    toggle; the schema key is only the source of the value."""
    launcher = (ROOT / "launcher" / "ncz-screensaver").read_text()
    start = launcher.index("def hack_option_env(")
    body = launcher[start : launcher.index("\ndef ", start + 10)]
    assert '"telemetry" in schema' in body, (
        "the bridge must test the option name 'telemetry', not the schema key"
    )
    assert '"blackhole-telemetry" in schema' not in body, (
        "the schema dict is keyed by option name: checking the gschema key "
        "here never matches"
    )
    assert 'settings.get("blackhole-telemetry")' in body, (
        "the gschema key must be read as the value source"
    )


def test_overlay_restores_every_gl_state_it_changes():
    """The pass must leave the GL context exactly as it found it: every state
    it sets is queried before and put back after, or the next frame of the
    scene renders with the overlay's blend equation / depth test."""
    body = OVERLAY_C[OVERLAY_C.index("static void bho_draw_pass(") :]
    body = body[: body.index("\n#else")]
    ink_body = OVERLAY_C[OVERLAY_C.index("void bho_draw_ink(") :]
    ink_body = ink_body[: ink_body.index("\n#else")]
    pass_body = OVERLAY_C[OVERLAY_C.index("static void bho_draw_pass(") :]
    pass_body = pass_body[: pass_body.index("static int bho_init(")]
    # Blend factors: the RGB pnames are the queryable state. The *_ALPHA
    # tokens are glBlendFunc factors, not glGetIntegerv pnames.
    assert "glGetIntegerv(GL_BLEND_SRC_RGB" in ink_body
    assert "glGetIntegerv(GL_BLEND_DST_RGB" in ink_body
    assert "glGetIntegerv(GL_BLEND_SRC_ALPHA" in ink_body
    assert "glGetIntegerv(GL_BLEND_DST_ALPHA" in ink_body
    # Equation and depth test are set (in the per-ink pass), so they must be
    # saved and restored (in the ink entry that owns the GL state).
    assert "glBlendEquation(GL_FUNC_ADD)" in pass_body
    assert "GL_BLEND_EQUATION_RGB" in ink_body
    assert "glBlendEquationSeparate((GLenum)prev_eq, (GLenum)prev_eq_a)" in ink_body
    assert "glDisable(GL_DEPTH_TEST)" in pass_body
    assert "glIsEnabled(GL_DEPTH_TEST)" in ink_body, (
        "the depth test is disabled but never saved"
    )
    assert "glEnable(GL_DEPTH_TEST)" in ink_body, (
        "the depth test is disabled but never restored"
    )


def test_overlay_symbols_resolve_to_real_declarations():
    """Every symbol the overlay block uses is declared in the file that owns
    it. (Reviewers kept reporting sc/cam_rs/bho_release as undefined: they are
    all present, so pin them and stop the churn.)"""
    # BhOpts owns the scene config the encounter corner reads.
    opts_blk = C_SRC[C_SRC.index("} BhOpts;") - 2000 : C_SRC.index("} BhOpts;")]
    assert "BhSceneCfg sc;" in opts_blk, "BhOpts has no sc member"
    assert "int telemetry;" in opts_blk, "BhOpts has no telemetry member"
    # State owns the eye distance the clock corner reports.
    state_blk = C_SRC[: C_SRC.index("} State;")]
    state_blk = state_blk[state_blk.rindex("typedef struct") :]
    assert "float cam_rs;" in state_blk, "State has no cam_rs member"
    # The engine includes the header that declares the overlay entry points.
    assert '#include "blackhole_overlay.h"' in C_SRC
    for sym in ("bho_draw", "bho_release", "bho_layout_build"):
        assert f" {sym}(" in OVERLAY_H, f"{sym} is not declared in blackhole_overlay.h"


def test_capture_composites_telemetry_after_scene_average_and_display_conversion():
    body = C_SRC[C_SRC.index("static int bh_capture_still(State*s){") :]
    average = body.index("g_cap.acc[i]/=(float)ns")
    display = body.index("if(lin){", average)
    overlay = body.index("bh_draw_telemetry(s,g_cap.W,g_cap.H", display)
    export = body.index("if(png16(", overlay)
    assert average < display < overlay < export
    assert "rgba[4*i+3]/255.f" in body  # premultiplied composite


def test_overlay_uploads_instances_and_reads_the_red_font_channel():
    assert "n * sizeof *inst" in OVERLAY_C
    assert "GL_STREAM_DRAW" in OVERLAY_C
    assert "texture(atlas, uv).r" in OVERLAY_C
    assert "glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)" in OVERLAY_C
    assert "glyph_scale" in OVERLAY_C


def test_hud_shows_reproducible_launch_seed():
    fields = C_SRC.split('static void bh_telemetry_fields(', 1)[1].split('\n}', 1)[0]
    # The float uniform loses low bits of auto seeds above 2**24.
    assert 'f->seed=s->launch_seed;' in fields


def _gles_block():
    """The overlay's GLES3 shader/atlas helpers, or "" without a GL build."""
    start = OVERLAY_C.find("#define BHO_ATLAS_COLS")
    if start < 0:
        return ""
    end = OVERLAY_C.find("void bho_release(", start)
    return OVERLAY_C[start:end]


def test_capture_composes_promo_without_telemetry_or_caption():
    cap = C_SRC.split('static int bh_capture_still(State*s){', 1)[1]
    assert 'if(g_b.promo||g_b.telemetry||bh_caption_visible(' in cap


def test_data_screen_uses_the_rendered_animation_clock():
    publish = C_SRC.split('static void bh_session_publish(')[1].split('\n}')[0]
    assert 'bh_session_publish(s,bt);' in C_SRC
    assert 'bh_telemetry_fields(s,bt,bt,' in publish
    assert 'g_b.speed=ncz_opts_get_float(&g_o,"speed")' in C_SRC
    fields = C_SRC.split('static void bh_telemetry_fields(', 1)[1].split('\n}', 1)[0]
    assert 'if(bh_disk_active(g_b.sc.scene,g_b.flow))per_anim*=bh_disk_clock(s->mass,1.);' in fields


def test_data_screen_converts_probe_inclination_to_elevation():
    publish = C_SRC.split('static void bh_session_publish(')[1].split('\n}')[0]
    assert 'if(s->observer_R>1.f)' in publish
    assert 'st.view_deg=fabsf(90.f-s->observer_inc)' in publish
    assert 'else if(g_b.incl>=0.f)' in publish


def test_overlay_shader_fixes_from_review():
    """The overlay's shader and atlas path has no hardcoded glyph geometry and
    no implicit-alpha sampling (review findings on blackhole_overlay.c).

    * the R8 glyph atlas carries coverage in .r; .a is implicitly 1.0 for an
      R8 texture, so sampling .a would paint every cell solid;
    * the vertex shader takes the glyph dimensions, the atlas pitch and the
      glyph count from uniforms (cell_size / cell_pitch / glyph_count) set by
      bho_draw_ink, not from 5.0/8.0/96.0 literals;
    * strtok is not thread-safe and rewrites its input: the renderer label is
      tokenised without it -- either with strtok_r or with an explicit cursor
      walk over the buffer (an all-whitespace label yields no tokens);
    * every uniform location is validated before the pass draws.
    """
    gl = _gles_block()
    if not gl:
        pytest.skip("overlay built without the GLES3 path")
    fs = gl[gl.index("static const char *BHO_FS") :]
    fs = fs[: fs.index("};")]
    assert "texture(atlas, uv).r" in fs
    assert "texture(atlas, uv).a" not in fs, "fragment shader samples R8 alpha"

    vs = gl[gl.index("static const char *BHO_VS") :]
    vs = vs[: vs.index("};")]
    for lit in ("5.0", "8.0", "96.0"):
        assert lit not in vs, f"vertex shader hardcodes {lit}"
    assert "cell_size" in vs and "cell_pitch" in vs and "glyph_count" in vs

    short = OVERLAY_C[OVERLAY_C.index("void bho_short_renderer(") :]
    short = short[: short.index("/* ---- composition")]
    assert "strtok(" not in short, "bho_short_renderer uses non-thread-safe strtok"
    assert "strtok_r(" in short or "char *cursor = tmp;" in short, (
        "bho_short_renderer tokenises the label in a thread-safe way "
        "(strtok_r or an explicit cursor walk)"
    )

    init = gl[gl.index("static int bho_init(") :]
    init = init[: init.index("/* The compiled-in font")]
    assert "glGetUniformLocation" in init
    assert "< 0" in init and "goto fail" in init, (
        "uniform locations are fetched but never rejected"
    )


def test_scene_readouts_follow_the_current_frame():
    hud = (ROOT / "src/bh_scene_hud.h").read_text()
    assert "s->voxel.points.galaxy:s->galaxy_geometry" in hud
    assert "if(g.scale<=0.f)" in hud and "if(g.arms>0)" in hud
    assert "s->sf.gal[" not in hud
    assert "ts,whole,g_b.sc.grb_burst" in hud
    assert "T/whole:1.)/bsh_speed()" in hud
    assert "f->has_spin=!bhx_scene(" in C_SRC
    assert "if(f->no_horizon||" in C_SRC
    assert "st.has_spin=f.has_spin" in C_SRC
