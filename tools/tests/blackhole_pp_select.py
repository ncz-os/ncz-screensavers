"""Preprocessor conditional selection for the black-hole doc-drift gates.

`src/blackhole_opts.h` wraps a few `BH_OPTS` rows in `#ifdef NCZ_SDL` /
`#else` / `#endif` blocks: the same option row exists twice, once per
platform (e.g. `taa` and `seasonal`). The non-SDL build never defines
`NCZ_SDL` (only `ports/sdl/meson.build` adds `-DNCZ_SDL=1`), and the docs pin
the non-SDL defaults, so the doc-drift gates must read the table the way the
non-SDL compiler sees it: keep the `#else` branch, drop the `#ifdef` one.

Stripping every directive and keeping both variants instead leaves two
row-opens sharing one close, which swallows the rows that follow.

The selection emulates the C preprocessor's nesting rules:

- `#ifdef NAME` / `#ifndef NAME` open a conditional block; on the non-SDL
  path no macro is ever defined, so `#ifdef` conditions are false and
  `#ifndef` conditions are true;
- `#else` switches to the alternate branch; `#elif ...` opens another
  branch (never taken here — none of the table's blocks use one);
- `#endif` closes the innermost open block;
- nested blocks track their own branch state, so an outer skipped block
  hides everything inside it and an inner `#else` never leaks into the
  outer block;
- an unterminated block raises `ValueError`: the real preprocessor errors
  on one, and a gate must fail loudly rather than silently misparse.

This module is shared by `test_blackhole_options_doc.py` and
`test_blackhole_presets_doc.py` so the emulation exists exactly once.
"""

import re

#: One conditional directive: `#ifdef`/`#ifndef` carry a name, `#else`/
#: `#elif`/`#endif` carry none. Other forms (`#if`, `defined(...)`) are not
#: recognised: none appears in `src/blackhole_opts.h`, and an unbalanced
#: conditional is refused rather than guessed at.
_DIRECTIVE = re.compile(r"^\s*#\s*(ifdef|ifndef|else|elif|endif)\b(.*)$")


def select_non_sdl_branches(text):
    """`text` with every conditional block resolved as the non-SDL build.

    `NCZ_SDL` is never defined on that path, so the condition of
    `#ifdef NCZ_SDL` is false: its main branch is skipped and its `#else`
    branch kept; `#ifndef NCZ_SDL` is true: its main branch kept. Any other
    conditional form behaves the same way. Nesting is tracked with the
    standard stack discipline, so a nested `#else` can never flip the
    enclosing block. An unterminated block raises `ValueError` rather than
    silently misparse the table.
    """
    kept = []
    # One frame per open block: [active, any_taken, parent_active].
    # `active` says this block contributes text right now; `any_taken`
    # says a branch was already chosen (so a following `#else`/`#elif`
    # is skipped); `parent_active` says the enclosing block contributes
    # text, gating everything nested inside this one.
    stack = []
    for line in text.splitlines():
        match = _DIRECTIVE.match(line)
        if match:
            kind = match.group(1)
            if kind in ("ifdef", "ifndef"):
                # The non-SDL path never defines any macro: `#ifdef` is
                # false, `#ifndef` is true. A block nested inside a
                # skipped one stays skipped.
                taken = kind == "ifndef"
                parent_active = stack[-1][0] if stack else True
                stack.append([parent_active and taken, taken, parent_active])
            elif kind in ("else", "elif"):
                if stack:
                    _, any_taken, parent_active = stack[-1]
                    # `#else` is selected when the opening condition was
                    # NOT taken and the parent is active; `#elif` never
                    # matches on this path. Either way a branch is now
                    # chosen.
                    stack[-1][0] = parent_active and not any_taken and kind == "else"
                    stack[-1][1] = True
                # A directive outside any block is not valid C; keep the line.
                else:
                    kept.append(line)
            elif kind == "endif":
                if stack:
                    stack.pop()
                else:
                    raise ValueError(
                        "unbalanced conditional: #endif without an opener"
                    )
            continue
        if not stack or stack[-1][0]:
            kept.append(line)
    if stack:
        raise ValueError("unbalanced conditional: block never closed")
    return "\n".join(kept)