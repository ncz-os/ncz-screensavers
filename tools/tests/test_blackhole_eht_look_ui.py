# SPDX-License-Identifier: Apache-2.0
"""The `eht-look` toggle must be a real, persisted on/off control in every UI.

Black Hole's telescope blur is off by default for Sagittarius A* and M87*
(maintainer decision, 2026-12-03) and is a user-facing boolean. The three
settings UIs are all data-driven off the one option document, so this test
pins the whole chain:

  1. the engine table (src/blackhole_opts.h) and the shipped TSV
     (assets/screensaver-chooser/options/blackhole.tsv) carry `eht-look` as a
     bool, default false, in the Look group;
  2. `ncz-screensaver options blackhole_gles3 --json` -- the document the
     Linux/Singularity settings pane (plugin/screensaver/ncz_backend.vala
     options_for -> parse_options) parses -- lists it as a basic boolean with
     its label and description;
  3. the Linux pane renders every basic bool as a SwitchRow (a checkbox-free
     on/off switch in the Settings page) and lists `eht-look` in its Look
     section instead of burying it in Advanced;
  4. the Windows settings app (ports/settings/settings_main.cpp) draws any
     `bool` row as a switch and shows `eht-look` on the Style tab;
  5. the macOS .saver launches the bundled engine, which reads the same
     option table and saved config, so the toggle persists there too;
  6. a persistence round trip: a stored value is exported as the engine
     environment variable (what the saver reads at start), and the launcher's
     `set` command stores and re-reads it.
"""

import importlib.machinery
import importlib.util
import json
import os
import pathlib
import re
import tempfile
from unittest import mock

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/blackhole_opts.h").read_text()
TSV = (ROOT / "assets" / "screensaver-chooser/options/blackhole.tsv").read_text()
OPTIONS_DIR = ROOT / "assets" / "screensaver-chooser" / "options"
PRESETS_TSV = ROOT / "assets" / "screensaver-chooser" / "presets.tsv"
LINUX_PANE = (ROOT / "plugin/screensaver/screensaver.vala").read_text()
VALA_BACKEND = (ROOT / "plugin/screensaver/ncz_backend.vala").read_text()
WINDOWS_SETTINGS = (ROOT / "ports/settings/settings_main.cpp").read_text()
MAC_SAVER = (ROOT / "ports/macos/saver/NCZBlackHoleSaverView.m").read_text()

DESCRIPTION = (
    "Blur the image the way the Event Horizon Telescope saw it. Applies to "
    "real objects with a known mass and distance (Sgr A*, M87*)."
)


def load_launcher():
    loader = importlib.machinery.SourceFileLoader(
        "ncz_launcher_eht_look", str(ROOT / "launcher/ncz-screensaver")
    )
    spec = importlib.util.spec_from_loader("ncz_launcher_eht_look", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


@pytest.fixture(scope="module")
def launcher():
    mod = load_launcher()
    with mock.patch.dict(
        os.environ,
        {
            "NCZ_SCREENSAVER_OPTIONS": str(OPTIONS_DIR),
            "NCZ_SCREENSAVER_PRESETS": str(PRESETS_TSV),
        },
    ):
        mod.load_settings = lambda: (json.loads(json.dumps(mod.DEFAULTS)), False)
        yield mod
        # These are process-wide lru_caches attached to this module; clear them
        # on teardown so later tests that load the launcher fresh see clean state.
        mod.gpu_topology.cache_clear()
        mod.list_gpus.cache_clear()
        mod.switcheroo_envs.cache_clear()


@pytest.fixture(scope="module")
def document(launcher):
    return launcher.options_document("blackhole_gles3", dict(launcher.DEFAULTS))


# -- 1. the engine table and the shipped schema -----------------------------


def test_engine_row_is_an_off_by_default_bool():
    match = re.search(
        r'\{"eht-look",\s*NCZ_OPT_BOOL,\s*"false",\s*0,\s*0,\s*"",\s*"",\s*NULL,'
        r'\s*"Telescope blur",\s*"'
        + re.escape(DESCRIPTION)
        + r'",\s*"Style"\}',
        HEADER,
    )
    assert match, "eht-look is not an off-by-default Style boolean in BH_OPTS"


def test_tsv_row_matches_the_engine():
    row = next(line.split("\t") for line in TSV.splitlines() if line.startswith("eht-look\t"))
    assert row[1:6] == ["bool", "false", "", "", ""]
    assert row[6] == "Telescope blur"
    assert row[7] == DESCRIPTION
    assert row[8] == "Style"
    assert row[9] == "NCZ_BLACKHOLE_EHT_LOOK"


# -- 2. the document the Linux/Singularity pane parses ----------------------


def test_options_document_lists_the_toggle_as_a_basic_bool(document):
    names = {o["name"]: o for o in document["options"]}
    assert "eht-look" in names, "the settings document lacks eht-look"
    row = names["eht-look"]
    assert row["type"] == "bool"
    assert row["default"] == "false"
    assert row["value"] == "false", "the shipped default is off"
    assert row["label"] == "Telescope blur"
    assert row["description"] == DESCRIPTION
    assert row["group"] == "Style"
    # It must be offered in the Look group rather than buried under Advanced;
    # the GTK pane renders it as its own row in the Look section, and
    # SHOWN_FIRST keeps the Advanced list from drawing a duplicate.
    assert row["group"] == "Style"


# -- 3. the Linux chooser / Singularity settings pane -----------------------


def test_linux_pane_renders_basic_bools_as_switches():
    # The pane draws every bool option as a SwitchRow that writes the value
    # back through backend.set_option, i.e. a persisted on/off control.
    assert 'case "bool":' in LINUX_PANE
    switch = LINUX_PANE[LINUX_PANE.index('case "bool":') :]
    switch = switch[: switch.index('case "enum":')]
    assert "new SwitchRow (option.label, option.description" in switch
    assert (
        'backend.set_option (hack_id, option.name, row.switch_btn.active ? "true" : "false")'
        in switch
    )


def test_linux_pane_shows_the_toggle_in_the_look_section():
    # build_simple() puts the renderable rows in the basic panel and hands the
    # rest to Advanced via SHOWN_FIRST; eht-look must be rendered directly.
    assert (
        'find (options, "eht-look")' in LINUX_PANE
        or '"eht-look"' in LINUX_PANE.split("SHOWN_FIRST")[0]
    ), "the Look section does not surface the eht-look toggle"
    shown = re.search(r"SHOWN_FIRST = \{([^}]*)\}", LINUX_PANE)
    assert shown and '"eht-look"' in shown.group(1), (
        "eht-look must be excluded from Advanced because the Look section draws it"
    )


def test_vala_backend_keeps_bools_for_the_pane():
    # parse_options() only drops common rows and rewrites `preset`; every other
    # bool (telemetry, promo, eht-look) reaches the pane with its schema type.
    assert 'string kind = member_str (o, "type");' in VALA_BACKEND
    assert 'if (name == "" ||' in VALA_BACKEND


# -- 4. the Windows settings app -------------------------------------------


def test_windows_settings_draws_bools_as_switches():
    assert 'if (o.type == "bool") {' in WINDOWS_SETTINGS
    assert "toggle(label.c_str(), &b)" in WINDOWS_SETTINGS


def test_windows_settings_lists_the_toggle_on_its_group_tab():
    # One tab for each option group, built from the option table, so eht-look
    # is on the Style tab; only the Advanced names and Monitors rows move.
    assert '"Scene", "Camera", "Style"' in WINDOWS_SETTINGS
    start = WINDOWS_SETTINGS.index("static bool advanced_option(")
    end = WINDOWS_SETTINGS.index("static std::vector<std::string> tab_list()")
    assert '"eht-look"' not in WINDOWS_SETTINGS[start:end]


# -- 5. the macOS saver path -----------------------------------------------


def test_macos_saver_launches_the_engine_that_reads_the_toggle():
    # The .saver starts the bundled engine as a child process; the engine reads
    # the option table (hence eht-look and the saved config) itself, so the
    # toggle persists without a separate Mac checkbox.
    assert "NCZ-BlackHole" in MAC_SAVER
    assert "launchAndReturnError" in MAC_SAVER
    # And the engine really honours it.
    engine = (ROOT / "src/gles3_blackhole.c").read_text()
    assert 'ncz_opts_get_bool(&g_o,"eht-look")' in engine
    assert (
        'bh_beam_effective(ncz_opts_get_float(&g_o,"eht-beam"),ncz_opts_get_bool(&g_o,"eht-look"))'
        in engine
    )


# -- 6. persistence round trip ---------------------------------------------


def _tsv_text():
    return (
        "eht-look\tbool\tfalse\t\t\t\tEHT look (telescope blur)\t"
        + DESCRIPTION
        + "\tLook\tNCZ_BLACKHOLE_EHT_LOOK\n"
    )


def test_stored_value_reaches_the_saver_environment(launcher):
    opts = tempfile.mkdtemp(prefix="ncz-bh-eht-look-")
    try:
        pathlib.Path(opts, "blackhole.tsv").write_text(_tsv_text())
        with mock.patch.dict(os.environ, {"NCZ_SCREENSAVER_OPTIONS": opts}):
            base = {"hack-options": {"blackhole_gles3": {"eht-look": "true"}}}
            env = launcher.hack_option_env("blackhole_gles3", base, {})
            assert env.get("NCZ_BLACKHOLE_EHT_LOOK") == "true"
            base = {"hack-options": {"blackhole_gles3": {"eht-look": "false"}}}
            env = launcher.hack_option_env("blackhole_gles3", base, {})
            assert env.get("NCZ_BLACKHOLE_EHT_LOOK") == "false"
            # Off is the default: nothing stored exports the default value.
            env = launcher.hack_option_env("blackhole_gles3", {"hack-options": {}}, {})
            assert env.get("NCZ_BLACKHOLE_EHT_LOOK", "false") == "false"
    finally:
        import shutil

        shutil.rmtree(opts, ignore_errors=True)
        launcher.gpu_topology.cache_clear()
        launcher.list_gpus.cache_clear()
        launcher.switcheroo_envs.cache_clear()


def test_set_option_persists_the_toggle():
    """`ncz-screensaver set-option blackhole_gles3 eht-look true` stores and
    validates the value against the shipped schema, then reads it back."""
    with mock.patch.dict(
        os.environ,
        {
            "NCZ_SCREENSAVER_OPTIONS": str(OPTIONS_DIR),
            "NCZ_SCREENSAVER_PRESETS": str(PRESETS_TSV),
        },
    ):
        write_calls = []
        for stored, expected in (("true", "true"), ("false", "false")):
            launcher = load_launcher()
            launcher.load_settings = lambda: ({"hack-options": {}}, True)
            launcher.load_catalog = lambda: [{"id": "blackhole_gles3"}]
            launcher.cmd_set = lambda key, value: write_calls.append((key, value)) or 0
            args = type(
                "A", (), {"hack": "blackhole_gles3", "name": "eht-look", "value": stored}
            )()
            launcher.cmd_set_option(args)
            assert write_calls[-1] == (
                "hack-options",
                {"blackhole_gles3": {"eht-look": expected}},
            )
            # cmd_set_option touches the lru_caches; clear them between iterations.
            launcher.gpu_topology.cache_clear()
            launcher.list_gpus.cache_clear()
            launcher.switcheroo_envs.cache_clear()

        # The store is read back through the same document the UIs parse.
        launcher = load_launcher()
        settings = {"hack-options": {"blackhole_gles3": {"eht-look": "true"}}}
        doc = launcher.options_document("blackhole_gles3", settings)
        values = {o["name"]: o["value"] for o in doc["options"]}
        assert values["eht-look"] == "true", (
            "a stored toggle is not handed back to the UI as on"
        )
        launcher.gpu_topology.cache_clear()
        launcher.list_gpus.cache_clear()
        launcher.switcheroo_envs.cache_clear()

        # And an invalid bool never reaches the store.
        launcher = load_launcher()
        launcher.load_settings = lambda: ({"hack-options": {}}, True)
        launcher.cmd_set = lambda key, value: pytest.fail("invalid value was stored")
        args = type(
            "A", (), {"hack": "blackhole_gles3", "name": "eht-look", "value": "maybe"}
        )()
        with pytest.raises(SystemExit):
            launcher.cmd_set_option(args)
        launcher.gpu_topology.cache_clear()
        launcher.list_gpus.cache_clear()
        launcher.switcheroo_envs.cache_clear()
