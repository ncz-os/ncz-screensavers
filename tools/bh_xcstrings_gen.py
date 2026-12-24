#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate an Xcode String Catalog (Localizable.xcstrings) from the catalog
string table and the UI chrome strings.

    bh_xcstrings_gen.py --catalog strings.json --ui apple/Resources/ui-strings.json \
                        -o Localizable.xcstrings

Both inputs are flat JSON objects: key -> English text. The output is the
String Catalog JSON format (sourceLanguage "en", version "1.0", each key with
extractionState "manual" and an `en` stringUnit with state "translated"), keys
sorted, so the same inputs always give byte-identical output.

Exit status: 0 on success; 2 when a key is duplicated between the two inputs
(the offending key is printed on stderr) or an input cannot be read.

Every user-visible string reaches the Swift app shells through a key: the
catalog content (`obj.*`, `fact.*`, `enr.*`) comes from the export tool's
strings.json, the UI chrome (`code.error.*`, `catalog.*`) from
apple/Resources/ui-strings.json. This tool only merges them for Xcode.
"""

import argparse
import json
import sys


def load_flat(path, what):
    try:
        with open(path, "r", encoding="utf-8") as f:
            data = json.load(f)
    except (OSError, ValueError) as e:
        print(f"bh_xcstrings_gen: cannot read {what} {path}: {e}", file=sys.stderr)
        raise SystemExit(2)
    if not isinstance(data, dict):
        print(f"bh_xcstrings_gen: {what} {path} is not a JSON object", file=sys.stderr)
        raise SystemExit(2)
    for key, value in data.items():
        if not isinstance(key, str) or not key:
            print(f"bh_xcstrings_gen: {what} {path} has an empty key", file=sys.stderr)
            raise SystemExit(2)
        if not isinstance(value, str):
            print(
                f"bh_xcstrings_gen: {what} {path} key {key} is not a string",
                file=sys.stderr,
            )
            raise SystemExit(2)
    return data


def merge(catalog, ui):
    """Both inputs, checked for a key that appears in both (exit 2)."""
    dupes = sorted(set(catalog) & set(ui))
    if dupes:
        print(
            "bh_xcstrings_gen: duplicate key in catalog and ui: "
            + ", ".join(dupes),
            file=sys.stderr,
        )
        raise SystemExit(2)
    merged = {}
    merged.update(catalog)
    merged.update(ui)
    return merged


def xcstrings(merged):
    """The String Catalog JSON object with keys sorted."""
    strings = {}
    for key in sorted(merged):
        strings[key] = {
            "extractionState": "manual",
            "localizations": {
                "en": {
                    "stringUnit": {
                        "state": "translated",
                        "value": merged[key],
                    }
                }
            },
        }
    return {"sourceLanguage": "en", "strings": strings, "version": "1.0"}


def render(doc):
    """Byte-stable output: sorted keys, two-space indent, trailing newline."""
    # json.dumps with sort_keys keeps the nested dictionaries stable too.
    return json.dumps(doc, ensure_ascii=False, indent=2, sort_keys=True) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description="Generate Localizable.xcstrings")
    ap.add_argument("--catalog", required=True, help="strings.json from bh_catalog_export")
    ap.add_argument("--ui", required=True, help="ui-strings.json (UI chrome keys)")
    ap.add_argument("-o", "--output", required=True, help="Localizable.xcstrings to write")
    args = ap.parse_args(argv)

    catalog = load_flat(args.catalog, "catalog strings")
    ui = load_flat(args.ui, "UI strings")
    merged = merge(catalog, ui)
    text = render(xcstrings(merged))
    try:
        with open(args.output, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    except OSError as e:
        print(f"bh_xcstrings_gen: cannot write {args.output}: {e}", file=sys.stderr)
        return 2
    print(f"bh_xcstrings_gen: wrote {len(merged)} keys to {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
