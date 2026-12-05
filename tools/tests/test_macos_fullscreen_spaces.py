"""The SDL harness must opt out of native fullscreen Spaces before SDL_Init on macOS.

One engine process runs per display. With native fullscreen Spaces and the
"Displays have separate Spaces" setting off, only the newest fullscreen window
draws and the other display stays black.
"""
import pathlib

SRC = pathlib.Path(__file__).resolve().parents[2] / "src" / "gles3_harness_sdl.c"


def _text():
    return SRC.read_text()


def test_hint_is_set_to_zero_inside_the_apple_block():
    text = _text()
    hint = text.index("SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES")
    apple = text.rindex("#ifdef __APPLE__", 0, hint)
    endif = text.index("#endif", hint)
    assert "#endif" not in text[apple:hint]
    assert apple < hint < endif
    line = text[hint : text.index(";", hint)]
    assert '"0"' in line


def test_hint_is_set_before_video_init():
    text = _text()
    assert text.index("SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES") < text.index("SDL_Init(SDL_INIT_VIDEO)")


def test_fullscreen_hides_dock_and_menu_bar_outside_saver_mode():
    text = _text()
    assert "setPresentationOptions:" in text
    assert "else if (fullscreen) hide_dock_and_menu_bar();" in text


def test_saver_mode_window_does_not_take_input_from_the_host():
    text = _text()
    assert "SDL_PROP_WINDOW_CREATE_FOCUSABLE_BOOLEAN" in text
    assert "setIgnoresMouseEvents:" in text
    assert "if (saver_mode) saver_let_input_through(app.window);" in text


def test_saver_exit_does_not_depend_on_window_events():
    text = _text()
    assert "CGEventSourceCounterForEventType" in text
    assert "static bool saver_hid_exit" in text
    assert text.count("saver_hid_exit()") == 2
    assert "ScreenSaverEngine" in text


def test_mac_settings_app_is_built_and_packaged():
    import pathlib
    root = pathlib.Path(__file__).resolve().parents[2]
    build = (root / "ports/settings/build-macos.sh").read_text()
    assert "NCZ Black Hole Settings.app" in build and "CFBundleIconFile" in build
    assert "NCZ Black Hole Settings.app" in (root / "ports/macos/package.sh").read_text()
    assert "hasConfigureSheet { return YES; }" in (root / "ports/macos/saver/NCZBlackHoleSaverView.m").read_text()
    assert "legacyScreenSaver/Data" in (root / "ports/settings/settings_main.cpp").read_text()


def test_settings_preview_is_fullscreen():
    import pathlib
    src = (pathlib.Path(__file__).resolve().parents[2] / "ports/settings/settings_main.cpp").read_text()
    assert 'args{exe, "--fullscreen"}' in src


def test_render_scale_starts_from_1080p_budget():
    import pathlib
    root = pathlib.Path(__file__).resolve().parents[2]
    assert "NCZ_RENDER_START_PIXELS (1920.0 * 1080.0)" in (root / "src/ncz_render.h").read_text()
    text = _text()
    assert "double start_scale = app.scale;" in text
    assert "ncz_render_scale_init(&app.controller, start_scale, floor_scale, app.scale," in text


def test_random_scene_default_rotation_and_heavy_scene_learning():
    import pathlib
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
    import pathlib
    src = (pathlib.Path(__file__).resolve().parents[2] / "ports/settings/settings_main.cpp").read_text()
    assert "static void add_preset(const fs::path &path)" in src
    assert "add_preset(e.path());" in src and "add_preset(p.path());" in src
