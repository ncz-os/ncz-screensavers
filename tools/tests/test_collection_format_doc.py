#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The collection format doc must only cite repo paths that exist.

docs/COLLECTION-CONFIG-FORMAT.md names the hosts, the library, the broken-id
pool and the tests that pin the format. When the tree moves under it (the
macOS collection port plan it once cited was withdrawn), a dangling citation
misleads the next porter; this gate fails on any cited path that is gone.

Run: python3 tools/tests/test_collection_format_doc.py
 or: python3 -m pytest tools/tests/test_collection_format_doc.py
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOC = ROOT / "docs" / "COLLECTION-CONFIG-FORMAT.md"


def cited_repo_paths():
    text = DOC.read_text()
    return set(re.findall(
        r"`((?:ports|docs|assets|tests|tools|src|include)/[A-Za-z0-9_.*\-/]+)`",
        text))


def missing_citations():
    cited = cited_repo_paths()
    if not cited:
        return ["<no repo paths cited in the collection format doc>"]
    missing = []
    for path in sorted(cited):
        if "*" in path:
            if not list(ROOT.glob(path)):
                missing.append(path)
        elif not (ROOT / path).exists():
            missing.append(path)
    return missing


def test_cited_repo_paths_exist():
    missing = missing_citations()
    assert not missing, "cited paths missing: %s" % ", ".join(missing)


def main():
    missing = missing_citations()
    if missing:
        for path in missing:
            print("cited path missing: %s" % path, file=sys.stderr)
        return 1
    print("collection format doc: all cited paths exist")
    return 0


if __name__ == "__main__":
    sys.exit(main())