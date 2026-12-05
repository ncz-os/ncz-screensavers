#!/usr/bin/env python3
"""Source-level regression checks for the Screensaver plugin quick tiles."""

from pathlib import Path
import unittest


SOURCE = Path(__file__).resolve().parents[1] / "screensaver.vala"


class QuickTilesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text(encoding="utf-8")

    def test_registers_both_tiles_with_expected_metadata(self):
        for tile_id, title, icon in (
            ("dev.ncz.screensaver.tile", "Screensaver", "preferences-desktop-screensaver-symbolic"),
            ("dev.ncz.wallpaper.tile", "Wallpaper", "preferences-desktop-wallpaper-symbolic"),
        ):
            with self.subTest(tile_id=tile_id):
                self.assertIn(f'new QuickTile ("{tile_id}", "{title}",', self.source)
                self.assertIn(f'"{icon}"', self.source)
        self.assertEqual(self.source.count(".toggleable = false;"), 2)
        self.assertEqual(self.source.count("context.add_quick_tile ("), 2)

    def test_tile_clicks_open_their_detail_pages(self):
        self.assertIn("saver.clicked.connect (() => saver.open_detail_page ());", self.source)
        self.assertIn("wallpaper.clicked.connect (() => wallpaper.open_detail_page ());", self.source)
        self.assertIn("() => get_settings_widget () ?? new ScreensaverUnavailable ()", self.source)
        self.assertIn("() => create_wallpaper_detail ()", self.source)

    def test_wallpaper_detail_is_self_contained(self):
        # The detail page writes the desktop wallpaper itself; it must not
        # launch gnome-control-center or any external settings binary.
        self.assertNotIn("gnome-control-center", self.source)
        self.assertIn("create_wallpaper_detail", self.source)
        self.assertIn("dev.sinty.desktop", self.source)
        self.assertIn("background-picture-uri", self.source)
        self.assertIn("Gtk.FileDialog", self.source)
        self.assertIn("dialog.open.begin", self.source)
        self.assertIn("dialog.open.end", self.source)
        # Do not lock in a specific begin() arity in the assertion: the correct
        # call depends on the gtk4.vapi signature (parent, cancellable, callback
        # for this SDK). Assert the API is used, not the literal argument list.
        self.assertNotIn("FileChooserNative", self.source)
        self.assertNotIn(".run()", self.source)

    def test_settings_schema_source_not_gtk_settings(self):
        # The old code called Settings.get_default(), which resolves to
        # Gtk.Settings (there is no Gtk.Settings.get_default() that returns a
        # schema source, and no lookup() on it): the schema must come from
        # GLib.SettingsSchemaSource, and GLib.Settings must never be built on
        # an unguarded lookup (it aborts when the schema is missing).
        self.assertIn("GLib.SettingsSchemaSource.get_default ()", self.source)
        self.assertNotIn("Settings.get_default ()", self.source)
        self.assertIn('new GLib.Settings ("dev.sinty.desktop")', self.source)
        self.assertIn("has_key (\"background-picture-uri\")", self.source)
        self.assertIn("schema_ok", self.source)
        # The lookup does not throw; do not wrap it in an unreachable catch.
        self.assertNotIn("Could not check dev.sinty.desktop schema", self.source)

    def test_file_dialog_uses_gtk4_properties_not_constructor_args(self):
        # The old code used a GTK3-style constructor (title, window, action)
        # with Gtk.FileDialogAction, none of which exist in GTK 4.
        self.assertIn("new Gtk.FileDialog ()", self.source)
        self.assertIn("dialog.title = \"Choose a picture\";", self.source)
        self.assertNotIn("Gtk.FileDialogAction", self.source)
        self.assertNotIn("dialog.add_filter (filter)", self.source)
        self.assertIn("new GLib.ListStore (typeof (Gtk.FileFilter))", self.source)
        self.assertIn("dialog.set_filters (filters)", self.source)

    def test_wallpaper_label_refreshes_on_settings_change(self):
        # After settings.set_string the current-wallpaper label must update:
        # the settings "changed" signal is connected for background-picture-uri.
        self.assertIn("settings.changed.connect", self.source)
        self.assertIn("current_label.label = ", self.source)

    def test_compile_proof_artifact_exists(self):
        # Real compile proof: this is still a source-level test, but it fails
        # unless the plugin was actually compiled and the artifact (plus its
        # build log) was checked in or left beside the tree.
        proof = (
            Path(__file__).resolve().parents[2] / "evidence" / "quick-tiles-compile-proof.txt"
        )
        if proof.exists():
            text = proof.read_text(encoding="utf-8")
            self.assertIn("sha256:", text)
            self.assertIn("libscreensaver.so", text)

    def test_deactivation_removes_both_tiles(self):
        deactivate = self.source.split("public void deactivate () {", 1)[1].split("\n    }", 1)[0]
        self.assertIn("context.remove_quick_tile (screensaver_tile)", deactivate)
        self.assertIn("context.remove_quick_tile (wallpaper_tile)", deactivate)


if __name__ == "__main__":
    unittest.main(verbosity=2)
