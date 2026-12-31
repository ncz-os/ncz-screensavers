"""Unit tests for the shared preprocessor-branch selection used by the
black-hole doc-drift gates (`blackhole_pp_select.py`).

The gates read `BH_OPTS` the way the non-SDL compiler sees it: no macro is
ever defined on that path, so `#ifdef NCZ_SDL` blocks are skipped and their
`#else` branches kept. These tests pin the emulation's nesting rules and its
handling of the real header, so a future refactor of the shared module cannot
silently change what the drift gates parse.

Run: python3 -m pytest tools/tests/test_blackhole_pp_select.py
"""

import pathlib
import sys

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from blackhole_pp_select import select_non_sdl_branches

ROOT = pathlib.Path(__file__).resolve().parents[2]
OPTS_H = ROOT / "src" / "blackhole_opts.h"


@pytest.mark.parametrize(
    "text,expected",
    [
        # NCZ_SDL is never defined on the non-SDL path: #ifdef skips, #else kept.
        ("#ifdef NCZ_SDL\nA\n#else\nB\n#endif\n", "B"),
        ("#ifndef NCZ_SDL\nA\n#else\nB\n#endif\n", "A"),
        # An unknown macro is undefined here too: #ifdef false, #ifndef true.
        ("#ifdef FOO\nA\n#else\nB\n#endif\n", "B"),
        ("#ifndef FOO\nA\n#else\nB\n#endif\n", "A"),
        # #elif never matches on this path; the true branch is kept.
        ("#ifndef X\nA\n#elif Y\nB\n#else\nC\n#endif\n", "A"),
        ("#ifdef X\nA\n#elif Y\nB\n#else\nC\n#endif\n", ""),
        # Nesting: an outer skipped block hides everything inside it.
        ("A\n#ifdef X\nB\n#ifdef Y\nC\n#else\nD\n#endif\nE\n#else\nF\n#endif\nG\n", "A\nF\nG"),
        # Nesting: an inner #else never leaks into the outer block.
        ("#ifndef X\nA\n#ifdef X\nB\n#endif\nC\n#endif\n", "A\nC"),
        # An unterminated block or a stray `#endif` is refused, not silently
        # misparsed (test_unbalanced_conditionals_are_refused).
        # No directives and empty input pass through.
        ("", ""),
        ("plain\ntext", "plain\ntext"),
        # A row split across the directive boundary keeps one variant only.
        (
            '#ifdef NCZ_SDL\n {"taa", "off",\n#else\n {"taa", "auto",\n#endif\n',
            ' {"taa", "auto",',
        ),
    ],
)
def test_select_non_sdl_branches(text, expected):
    assert select_non_sdl_branches(text) == expected


def test_header_body_selects_the_non_sdl_variants():
    """The real `BH_OPTS` body resolves to the non-SDL defaults the docs pin."""
    header = OPTS_H.read_text()
    body = header.split("BH_OPTS[] = {", 1)[1].rsplit("};", 1)[0]
    out = select_non_sdl_branches(body)
    assert "#ifdef" not in out and "#else" not in out and "#endif" not in out
    # `taa` exists in the header; the non-SDL default is `auto`.
    assert '{"taa", NCZ_OPT_ENUM, "auto"' in out
    assert '"taa", NCZ_OPT_ENUM, "off"' not in out
    # The native build has no `seasonal` row. The conditional gate below
    # keeps this test valid if the row is reintroduced by a later merge;
    # when it returns, its non-SDL default must remain `off`.
    if '"seasonal"' in header:
        assert '{"seasonal", NCZ_OPT_ENUM, "off"' in out
        assert '"seasonal", NCZ_OPT_ENUM, "auto"' not in out


def test_unbalanced_conditionals_are_refused():
    """A stray `#endif` or an unrecognised opener is refused, not guessed at.

    The gate emulates only `#ifdef`/`#ifndef`/`#else`/`#elif`/`#endif`; a
    `#if` the emulation does not recognise would leave its `#endif` dangling,
    so the selection must fail loudly rather than silently misparse the
    table.
    """
    with pytest.raises(ValueError, match="unbalanced"):
        select_non_sdl_branches("#if SOMETHING\nA\n#endif\n")
    with pytest.raises(ValueError, match="unbalanced"):
        select_non_sdl_branches("A\n#endif\n")