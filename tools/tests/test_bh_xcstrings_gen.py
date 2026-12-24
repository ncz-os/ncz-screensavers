#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The Xcode String Catalog generator (tools/bh_xcstrings_gen.py).

Checks the generator on the real inputs (a catalog strings.json from
bh_catalog_export and apple/Resources/ui-strings.json):

  * test_roundtrip_keys: every key from both inputs appears exactly once in
    the String Catalog, with its English value;
  * test_format: the output parses, has sourceLanguage en and version 1.0,
    keys are sorted, and each key carries extractionState "manual" and an `en`
    stringUnit with state "translated";
  * test_duplicate_key_fails: the same key in the catalog and the UI strings
    exits 2 and names the key.

Exit status: 0 when every check passed, 1 on any failure.
"""

import json
import os
import pathlib
import subprocess
import sys
import tempfile
import traceback

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "bh_xcstrings_gen.py"
UI = ROOT / "apple" / "Resources" / "ui-strings.json"


def fixture_catalog_strings(path):
    """A small catalog strings.json hand-built in the export tool's shape."""
    doc = {
        "enr.sgr-a-star.summary": "The black hole at the centre of our galaxy.",
        "enr.sgr-a-star.note": "Measured from the orbits of nearby stars.",
        'enr.sgr-a-star.field.0.label': "Mass",
        'enr.sgr-a-star.field.0.value': "4.3 million suns",
        'enr.sgr-a-star.field.0.method': "Stellar orbits",
        "fact.o-sgr-a-star": 'Sagittarius A* is "our" black hole.',
        "obj.sgr-a-star.caption": "The black hole at the centre of the Milky Way.",
        "obj.sgr-a-star.name": "Sagittarius A*",
        "obj.sgr-a-star.type": "Supermassive black hole",
    }
    path.write_text(json.dumps(doc, ensure_ascii=False) + "\n", encoding="utf-8")
    return doc


def run_tool(catalog, out, extra=()):
    return subprocess.run(
        [sys.executable, str(TOOL), "--catalog", str(catalog), "--ui", str(UI),
         "-o", str(out), *extra],
        capture_output=True,
        text=True,
        timeout=120,
    )


def test_roundtrip_keys():
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        cat = d / "strings.json"
        out = d / "Localizable.xcstrings"
        cat_doc = fixture_catalog_strings(cat)
        ui_doc = json.loads(UI.read_text(encoding="utf-8"))
        proc = run_tool(cat, out)
        assert proc.returncode == 0, proc.stderr
        doc = json.loads(out.read_text(encoding="utf-8"))
        strings = doc["strings"]
        expected = {}
        expected.update(cat_doc)
        expected.update(ui_doc)
        assert set(strings) == set(expected), (
            set(strings) ^ set(expected)
        )
        assert len(strings) == len(expected)
        for key, value in expected.items():
            unit = strings[key]["localizations"]["en"]["stringUnit"]
            assert unit["value"] == value, key
            assert unit["state"] == "translated", key


def test_format():
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        cat = d / "strings.json"
        out = d / "Localizable.xcstrings"
        fixture_catalog_strings(cat)
        proc = run_tool(cat, out)
        assert proc.returncode == 0, proc.stderr
        raw = out.read_text(encoding="utf-8")
        doc = json.loads(raw)
        assert doc["sourceLanguage"] == "en", doc.get("sourceLanguage")
        assert doc["version"] == "1.0", doc.get("version")
        keys = list(doc["strings"])
        assert keys == sorted(keys), "keys are not sorted"
        for key, entry in doc["strings"].items():
            assert entry["extractionState"] == "manual", key
            assert list(entry["localizations"]) == ["en"], key
            unit = entry["localizations"]["en"]["stringUnit"]
            assert set(unit) == {"state", "value"}, key
            assert unit["state"] == "translated", key
            assert isinstance(unit["value"], str) and unit["value"], key
        assert raw.endswith("\n")
        # the UI chrome keys the plan names are present
        for key in ("code.error.empty", "code.error.bad_char", "code.error.bad_length",
                    "code.error.typo", "code.error.newer", "catalog.unknown"):
            assert key in doc["strings"], key
        assert doc["strings"]["code.error.typo"]["localizations"]["en"]["stringUnit"]["value"] == (
            "That code has a typo. Check each character and try again."
        )
        assert doc["strings"]["code.error.newer"]["localizations"]["en"]["stringUnit"]["value"] == (
            "This code is from a newer version. Update the app to open it."
        )


def test_duplicate_key_fails():
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        cat = d / "strings.json"
        out = d / "Localizable.xcstrings"
        ui_key = sorted(json.loads(UI.read_text(encoding="utf-8")))[0]
        cat.write_text(json.dumps({ui_key: "duplicate from the catalog"}) + "\n",
                       encoding="utf-8")
        proc = run_tool(cat, out)
        assert proc.returncode == 2, (proc.returncode, proc.stderr)
        assert ui_key in proc.stderr, proc.stderr
        assert not out.exists(), "the duplicate run wrote an output file"
        # the same key twice inside one input is also caught by the JSON
        # parser's last-wins rule only if it differs; the tool checks across
        # inputs, so a self-duplicate in catalog is not an error here


def test_real_catalog_export():
    """The generator consumes the real export: all its keys appear once."""
    binary = os.environ.get("NCZ_BH_CATALOG_EXPORT") or str(
        ROOT / "build-check" / "bh_catalog_export"
    )
    if not os.path.isfile(binary):
        print("note: catalog export binary not found; test_real_catalog_export skipped")
        return
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        cat = d / "strings.json"
        out = d / "Localizable.xcstrings"
        proc = subprocess.run(
            [binary, "--json", str(d / "catalog.json"), "--strings", str(cat)],
            capture_output=True, text=True, timeout=120,
        )
        assert proc.returncode == 0, proc.stderr
        cat_doc = json.loads(cat.read_text(encoding="utf-8"))
        ui_doc = json.loads(UI.read_text(encoding="utf-8"))
        proc = run_tool(cat, out)
        assert proc.returncode == 0, proc.stderr
        doc = json.loads(out.read_text(encoding="utf-8"))
        assert set(doc["strings"]) == set(cat_doc) | set(ui_doc)
        assert len(doc["strings"]) == len(cat_doc) + len(ui_doc)


def main():
    tests = [
        test_roundtrip_keys,
        test_format,
        test_duplicate_key_fails,
        test_real_catalog_export,
    ]
    failed = 0
    for t in tests:
        try:
            t()
            print(f"ok: {t.__name__}")
        except Exception:
            failed += 1
            print(f"FAIL: {t.__name__}", file=sys.stderr)
            traceback.print_exc(file=sys.stderr)
    if failed:
        print(f"xcstrings: {len(tests) - failed}/{len(tests)} passed", file=sys.stderr)
        return 1
    print(f"xcstrings: {len(tests)}/{len(tests)} passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
