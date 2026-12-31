# SPDX-License-Identifier: Apache-2.0
"""The repository root must stay free of scraped pages and scratch scripts.

A 2026-12-02 research session scraped web pages and wrote ad-hoc arXiv query
scripts into hidden dot-files at the repository root (`.p.html`, `.veil.html`,
`.veil.jpg`, `.q.py`, `.q2.py`); an unfinished run committed them and a review
caught them as accidental commits. This gate pins the removal so the same
stray files cannot land in the root again: no hidden HTML page, no hidden
JPEG, and no hidden ad-hoc query script may be tracked. Deliberate hidden
files with a reviewed purpose (`.gitignore`, `.github/`, `.fleet-hooks/`,
`.zoder-in/`) are outside the gate.

Text checks over the tracked file list, so no binary or network is needed.
"""

import pathlib
import re
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]

# Hidden files/directories that are deliberate infrastructure, not scratch.
ALLOWED_HIDDEN_ROOT = {
    ".git", ".gitignore", ".gitattributes", ".github", ".gitlab",
    ".fleet-hooks", ".zoder-in", ".bh-1-jets.txt",
}

# Patterns that mark a hidden root file as scraped web content or an ad-hoc
# scratch script: a hidden HTML page, a hidden JPEG, or a hidden Python file
# that queries an external API (urllib/requests) without being a tool.
SCRAPED_PAGE = re.compile(r"\.html?$", re.IGNORECASE)
SCRATCH_SCRIPT = re.compile(r"\.py$", re.IGNORECASE)
SCRATCH_IMAGE = re.compile(r"\.(jpe?g|png|gif|webp)$", re.IGNORECASE)


def _tracked_files():
    """Paths tracked by git, one per line, relative to the repository root."""
    out = subprocess.run(
        ["git", "ls-files"], cwd=ROOT, capture_output=True, text=True,
        check=True)
    return [line for line in out.stdout.splitlines() if line]


def _hidden_root_files(paths):
    """Tracked paths whose first path segment is a hidden dot-file."""
    hidden = []
    for p in paths:
        first = p.split("/")[0]
        if first.startswith(".") and first not in ALLOWED_HIDDEN_ROOT:
            hidden.append(p)
    return hidden


def test_no_scraped_page_is_tracked_in_the_repository_root():
    """A hidden .html/.htm page at the root is scraped web content."""
    offenders = [p for p in _hidden_root_files(_tracked_files())
                 if SCRAPED_PAGE.search(p)]
    assert not offenders, (
        "scraped HTML page(s) tracked in the repository root: "
        + ", ".join(offenders)
        + "; keep scraped pages out of the repository (see "
        "docs/research/sky-objects/hero-provenance.md)")


def test_no_scratch_image_is_tracked_in_the_repository_root():
    """A hidden .jpg/.jpeg at the root is a stray preview/download."""
    offenders = [p for p in _hidden_root_files(_tracked_files())
                 if SCRATCH_IMAGE.search(p)]
    assert not offenders, (
        "stray image file(s) tracked in the repository root: "
        + ", ".join(offenders)
        + "; keep downloaded previews out of the repository (see "
        "docs/research/sky-objects/hero-provenance.md)")


def test_no_adhoc_query_script_is_tracked_in_the_repository_root():
    """A hidden .py at the root that queries an external API is scratch."""
    offenders = []
    for p in _hidden_root_files(_tracked_files()):
        if not SCRATCH_SCRIPT.search(p):
            continue
        text = (ROOT / p).read_text(encoding="utf-8", errors="replace")
        if re.search(r"urllib\.request|requests\.(get|post)|urlopen", text):
            offenders.append(p)
    assert not offenders, (
        "ad-hoc query script(s) tracked in the repository root: "
        + ", ".join(offenders)
        + "; keep query scratch out of the repository (see "
        "docs/research/sky-objects/hero-provenance.md)")


def test_the_five_stray_files_stay_removed():
    """The specific files the r2 review caught must never come back."""
    tracked = set(_tracked_files())
    for name in (".p.html", ".q.py", ".q2.py", ".veil.html", ".veil.jpg"):
        assert name not in tracked, f"{name} was re-committed to the root"


@pytest.mark.parametrize("name", [".p.html", ".q.py", ".q2.py",
                                  ".veil.html", ".veil.jpg"])
def test_the_stray_files_are_absent_from_the_worktree(name, tmp_path):
    """The removed files must not be sitting in the working tree either."""
    assert not (ROOT / name).exists(), f"{name} is back in the worktree"