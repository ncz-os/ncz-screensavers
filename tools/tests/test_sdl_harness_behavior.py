"""Source checks for the SDL harness and the settings app."""
import pathlib

SRC = pathlib.Path(__file__).resolve().parents[2] / "src" / "gles3_harness_sdl.c"


def _text():
    return SRC.read_text()


def test_settings_preview_is_fullscreen():
    src = (pathlib.Path(__file__).resolve().parents[2] / "ports/settings/settings_main.cpp").read_text()
    assert 'args{exe, "--fullscreen"}' in src


def test_render_scale_starts_from_1080p_budget():
    root = pathlib.Path(__file__).resolve().parents[2]
    assert "NCZ_RENDER_START_PIXELS (1920.0 * 1080.0)" in (root / "src/ncz_render.h").read_text()
    text = _text()
    assert "double start_scale = app.scale;" in text
    assert "ncz_render_scale_init(&app.controller, start_scale, floor_scale, app.scale," in text


def test_random_scene_default_rotation_and_heavy_scene_learning():
    root = pathlib.Path(__file__).resolve().parents[2]
    opts = (root / "src/blackhole_opts.h").read_text()
    assert '{"scene", NCZ_OPT_ENUM, "random"' in opts
    assert '{"scene-rotate", NCZ_OPT_FLOAT, "300"' in opts
    engine = (root / "src/gles3_blackhole.c").read_text()
    assert "bh_pick_random_scene(b->seed" in engine
    assert "blackhole-heavy-scenes.txt" in engine
    assert "static void bh_scene_watch" in engine and "ncz_harness_relaunch" in engine
    harness = _text()
    assert "int ncz_harness_relaunch(void)" in harness
    assert 'if (!SDL_getenv("NCZ_BLACKHOLE_RELAUNCHED")) spawn_other_displays' in harness


def test_settings_preset_loader_accepts_flat_and_grouped_layouts():
    src = (pathlib.Path(__file__).resolve().parents[2] / "ports/settings/settings_main.cpp").read_text()
    assert "static void add_preset(const fs::path &path)" in src
    assert "add_preset(e.path());" in src and "add_preset(p.path());" in src

