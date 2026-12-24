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


def test_fullscreen_auto_hides_dock_and_menu_bar_outside_saver_mode():
    # Auto-hide (not hide) keeps the menu bar reachable at the top edge, so
    # Settings and View > Exit Full Screen work in fullscreen too.
    text = _text()
    assert "setPresentationOptions:" in text
    assert "kAutoHideDock | kAutoHideMenuBar" in text
    assert "if (!saver_mode && !relay_path) set_mac_fullscreen_chrome(app.window, fullscreen);" in text


def test_fullscreen_and_windowed_toggle_outside_saver_mode():
    text = _text()
    assert "bh_settings_mac_take_fullscreen_toggle()" in text
    assert "SDL_SetWindowFullscreen(app.window, fullscreen);" in text
    assert "event.key.key == SDLK_ESCAPE && !about_open" in text


def test_saver_mode_window_does_not_take_input_from_the_host():
    text = _text()
    assert "SDL_PROP_WINDOW_CREATE_FOCUSABLE_BOOLEAN" in text
    assert "setIgnoresMouseEvents:" in text
    # Hosted by the system saver: input passes through. The store app's own idle
    # viewer (NCZ_IDLE_VIEWER) takes the input that ends it instead.
    assert "if (saver_mode && !idle_viewer()) saver_let_input_through(app.window);" in text
    assert "if (saver_mode && !idle_viewer()) SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_FOCUSABLE_BOOLEAN, false);" in text


def test_idle_viewer_leaves_the_system_screen_saver_alone():
    text = _text()
    killall = text.index('"/usr/bin/killall"')
    assert "if (!idle_viewer()) {" in text[killall - 200 : killall]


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


def test_escape_never_quits_the_mac_app_outside_saver_mode():
    # Esc leaves fullscreen; in a window it is ignored (Command-Q quits).
    text = _text()
    assert "!saver_mode && !relay_path) {\n                continue;" in text


def test_escape_never_quits_during_shader_compilation():
    # The compile splash pumps its own events: on the Mac it must follow the
    # main loop's policy (Esc leaves fullscreen or is ignored), not quit.
    text = _text()
    start = text.index("int ncz_harness_splash_frame(")
    body = text[start:text.index("\n}\n", start)]
    apple = body.index("#ifdef __APPLE__")
    quit_check = body.index("SDLK_ESCAPE) ||")
    assert apple < quit_check
    # A target state, so a second Esc or a key repeat cannot undo the first.
    assert "if (now) g_splash_want_fs = 0;" in body
    assert "if (!event.key.repeat) g_splash_want_fs = !now;" in body
    assert "!saver_mode && !relay_path" in body
    # The main loop applies a toggle queued during compilation.
    assert "if ((bool)g_splash_want_fs != fullscreen) fs_toggle_pending = true;" in text
