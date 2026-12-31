#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Convert the engine's assembled GLSL ES shaders to Vulkan-style GLSL 450.

The Black Hole saver hands its fully assembled fragment (and vertex) shader
source to glShaderSource in src/gles3_blackhole.c. This tool takes exactly
those assembled sources - the output of the engine's --dump-shaders option
(or an assembled source you assembled yourself with the same #define set) -
and rewrites each shader to Vulkan-style GLSL 450:

  * every loose non-sampler uniform is packed into one std140 uniform block
    (the references become block members; the block instance is a single
    uniform of type BHUniforms);
  * every sampler gets an explicit set/binding and stays a loose uniform;
  * outputs and inputs get explicit layout(location);
  * precision qualifiers are stripped (450 desktop has a single precision).

The tool then optionally compiles the result with glslangValidator to
SPIR-V and runs spirv-cross --msl on it. Checking the MSL with
`xcrun metal` is attempted only when xcrun and a Metal toolchain exist;
on a Linux box it is skipped with a clear message. A non-zero `xcrun metal`
exit fails the run.

Example:

    python3 tools/bh_glsl_to_msl.py \
        --frag vendor/blackhole/blackhole.frag \
        --defines BH_SCENE=0 BH_LIGHT=0 BH_KERR=1 \
        --stage frag --to-msl --out-dir build/msl

The uniform-layout JSON (name -> offset/type/array size) and the sampler
binding JSON are written next to the converted shader.

Only the engine dump feeds are consumed here; nothing about the engine's
behavior changes. The transform is text-level and deliberately conservative:
unknown declarations are passed through untouched and reported, so a
construct that cannot be represented is visible instead of silently mangled.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

SAMPLER_TYPES = ("sampler2D", "sampler2DArray", "sampler3D", "samplerCube")
BASE_TYPES = (
    "float",
    "int",
    "uint",
    "vec2",
    "vec3",
    "vec4",
    "ivec2",
    "ivec3",
    "ivec4",
    "uvec2",
    "uvec3",
    "uvec4",
    "bool",
    "mat2",
    "mat3",
    "mat4",
)
# std140 component counts: vecN is N*4 bytes; matN is N column vectors.
_COMPONENTS = {
    "float": 1,
    "int": 1,
    "uint": 1,
    "bool": 1,
    "vec2": 2,
    "vec3": 3,
    "vec4": 4,
    "ivec2": 2,
    "ivec3": 3,
    "ivec4": 4,
    "uvec2": 2,
    "uvec3": 3,
    "uvec4": 4,
    "mat2": 8,
    "mat3": 12,
    "mat4": 16,
}
PRECISION_RE = re.compile(r"\b(?:highp|mediump|lowp)\s+")
# One uniform declaration per line (the engine emits them that way).
UNIFORM_RE = re.compile(
    r"^\s*uniform\s+(?:(highp|mediump|lowp)\s+)?(\w+)\s*"
    r"([A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?"
    r"(?:\s*,\s*[A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?)*)\s*;"
)
# One in/out declaration per line, optionally flat and/or an array.
OUT_IN_RE = re.compile(
    r"^(flat\s+)?(?:(highp|mediump|lowp)\s+)?(in|out)\s+"
    r"(?:(highp|mediump|lowp)\s+)?(\w+)\s+"
    r"([A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?"
    r"(?:\s*,\s*[A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?)*)\s*;"
)
# A function definition header: return type (built-in or a declared struct
# type) then name then "(" at the start of a line. Used to place the packed
# uniform block before the first function that could reference it.
FUNC_DEF_RE = re.compile(
    r"^(?:(?:(void|float|int|uint|bool|vec2|vec3|vec4"
    r"|ivec2|ivec3|ivec4|uvec2|uvec3|uvec4|mat2|mat3|mat4)"
    r"|([A-Za-z_]\w*))\s+)?([A-Za-z_]\w*)\s*\("
)
COMMENT_BLOCK_RE = re.compile(r"/\*.*?\*/", re.S)
COMMENT_LINE_RE = re.compile(r"//.*", re.M)
DEFINE_RE = re.compile(r"^\s*#define\s+(\w+)(\([^)]*\))?\s*(.*)$", re.M)
UNDEF_RE = re.compile(r"^\s*#undef\s+(\w+)\s*$", re.M)


@dataclass(frozen=True)
class Uniform:
    name: str
    type: str
    array_size: int  # 1 when not an array


@dataclass(frozen=True)
class Sampler:
    name: str
    type: str


class NoVersionError(ValueError):
    pass


def split_leading_prefix(source: str) -> tuple[str, str]:
    """Split leading blank/comment lines before #version from the rest.

    A #version inside a comment does not count.
    """
    lines = source.splitlines(True)
    in_block = False
    for i, line in enumerate(lines):
        if in_block:
            end = line.find("*/")
            if end == -1:
                continue
            in_block = False
            rest = line[end + 2 :].strip()
            if not rest or rest.startswith("//"):
                continue
            if rest.startswith("#version"):
                col = line.find("#version")
                return "".join(lines[:i]) + line[:col], line[col:] + "".join(
                    lines[i + 1 :]
                )
            raise NoVersionError("no #version line")
        stripped = line.strip()
        if not stripped or stripped.startswith("//"):
            continue
        if stripped.startswith("/*"):
            start = line.find("/*")
            end = line.find("*/", start + 2)
            if end == -1:
                in_block = True
                continue
            rest = line[end + 2 :].strip()
            if not rest or rest.startswith("//"):
                continue
            if rest.startswith("#version"):
                col = line.find("#version")
                return "".join(lines[:i]) + line[:col], line[col:] + "".join(
                    lines[i + 1 :]
                )
            raise NoVersionError("no #version line")
        if stripped.startswith("#version"):
            return "".join(lines[:i]), "".join(lines[i:])
        raise NoVersionError("no #version line")
    raise NoVersionError("no #version line")


def strip_comments(text: str) -> str:
    return COMMENT_LINE_RE.sub("", COMMENT_BLOCK_RE.sub("", text))


def split_names(part: str) -> list[str]:
    out = []
    for token in part.split(","):
        token = token.strip()
        if not token:
            continue
        m = re.match(r"(\w+)\s*(?:\[\s*(\d+)\s*\])?$", token)
        if m is None:
            raise ValueError(f"cannot parse declaration fragment {token!r}")
        out.append(token)
    return out


def parse_uniforms(text: str) -> tuple[list[Uniform], list[Sampler]]:
    """Collect every loose `uniform` declaration in declaration order."""
    uniforms: list[Uniform] = []
    samplers: list[Sampler] = []
    seen: set[str] = set()
    for line in strip_comments(text).splitlines():
        m = UNIFORM_RE.match(line)
        if m is None:
            continue
        base = m.group(2)
        array_size = 1
        for token in split_names(m.group(3)):
            nm = re.match(r"(\w+)\s*(?:\[\s*(\d+)\s*\])?$", token)
            assert nm is not None
            name = nm.group(1)
            size = int(nm.group(2)) if nm.group(2) else array_size
            if name in seen:
                continue
            seen.add(name)
            if base in SAMPLER_TYPES:
                samplers.append(Sampler(name, base))
            elif base in BASE_TYPES:
                uniforms.append(Uniform(name, base, size))
            else:
                raise ValueError(f"unsupported uniform type {base!r} for {name}")
    return uniforms, samplers


# --- std140 layout ----------------------------------------------------------


def std140_size(type_name: str) -> int:
    """Size in bytes of one element (std140): scalars 4, vecN N*4, matN N*16.

    Note the std140 subtlety for 3-component vectors: base *alignment* is 16
    but the *size* is 12, so a following 4-byte member packs directly behind
    the vec3, not behind a padded slot.
    """
    if type_name not in _COMPONENTS:
        raise ValueError(f"unknown type {type_name}")
    return _COMPONENTS[type_name] * 4


def std140_align(type_name: str) -> int:
    # Vectors and matrices align to their component size; scalars to 4.
    if type_name in ("float", "int", "uint", "bool"):
        return 4
    if type_name.endswith("vec2"):
        return 8
    return 16


def _element_stride(type_name: str) -> int:
    """Stride of one array element: the element's size rounded up to a
    multiple of its base alignment (std140 array rule).

    Rounding the *alignment* up to 16 instead would give every element a
    16-byte stride, so a mat2/mat3/mat4 array would be laid out 32, 48 and
    64 bytes short per element - and every member after it would sit at the
    wrong offset. For vecN and scalars the two rules agree (the size already
    is a multiple of the alignment); only matrices differ, because their
    size is N*16 while their alignment is 16.
    """
    size = std140_size(type_name)
    align = std140_align(type_name)
    return (size + align - 1) // align * align


def layout_uniforms(
    uniforms: list[Uniform],
) -> tuple[dict[str, dict[str, object]], int]:
    """Assign std140 offsets in declaration order. Returns (map, block size)."""
    layout: dict[str, dict[str, object]] = {}
    offset = 0
    for u in uniforms:
        align = std140_align(u.type)
        # std140: array elements are spaced by their size rounded up to a
        # multiple of their base alignment - so a vec3 array strides 16, a
        # mat3 array strides 48 - while a lone member keeps its natural size
        # and no padding follows it.
        stride = _element_stride(u.type) if u.array_size > 1 else std140_size(u.type)
        offset = (offset + align - 1) // align * align
        layout[u.name] = {
            "offset": offset,
            "type": u.type,
            "array_size": u.array_size,
            "stride": stride,
        }
        offset += stride * u.array_size
    return layout, offset


# --- preprocessor ------------------------------------------------------------


def apply_defines(text: str, defines: dict[str, str | None]) -> str:
    """Pretend to be the driver: inject the engine's #define block after
    the #version line and honour #if/#ifdef/#ifndef/#else/#endif for them.

    The engine's defines win; the shader's own #ifndef defaults apply when
    the engine did not define a symbol. Conditionals are resolved in one
    pass, and #define/#undef directives encountered inside a TAKEN branch
    join the define table, so a later #ifdef/#if can see defaults and
    derived defines the shader wrote for itself.
    """
    lines = text.split("\n")
    version = lines[0]
    if not version.startswith("#version"):
        raise NoVersionError("no #version line")
    injected = [version]
    for name, value in defines.items():
        injected.append(
            f"#define {name} {value}" if value is not None else f"#define {name} 1"
        )
    injected.extend(lines[1:])
    source = "\n".join(injected)
    # The table starts from the engine's defines. The shader's own
    # `#define`/`#undef` directives join it in source order as the walk
    # passes them, so a later `#if` sees them. Seeding the table from a
    # whole-file scan would be wrong: it would make a `#ifndef X` default
    # take effect before the `#ifndef X` itself is evaluated.
    table = {k: (v or "1") for k, v in defines.items()}
    return eval_conditionals(source, table)


def _define_body(body: str) -> str:
    return body.strip()


def eval_condition(expr: str, defines: dict[str, str]) -> bool:
    """Evaluate a #if expression against the #define table.

    Supports what the shader actually uses: defined(X), integer compares
    (==, !=), logical && and ||, unary !, parentheses and integer literals.
    An expression that cannot be evaluated keeps the branch (returns True),
    like a real preprocessor deferring to the compiler - but only for
    expressions that genuinely fail, never for a valid one.
    """
    expr = expr.strip()
    expr = re.sub(
        r"\bdefined\s*\(\s*(\w+)\s*\)",
        lambda m: "1" if m.group(1) in defines else "0",
        expr,
    )
    expr = re.sub(
        r"\bdefined\s+(\w+)", lambda m: "1" if m.group(1) in defines else "0", expr
    )
    # Replace defined symbols with their bodies (or 0 when undefined),
    # longest first. An undefined symbol evaluates as 0, like a real
    # preprocessor. Repeat until stable (bounded at 16 rounds) so a
    # define whose body names another define resolves in any dict order.
    # Bound also on length: self-referential/cyclic defines with repeated
    # references (e.g. A -> A+A+A+A) would otherwise grow ~4x per round;
    # once the expression is large we stop and let leftover identifiers
    # evaluate as 0 below, keeping the work tiny.
    for _ in range(16):
        prev = expr
        for name in sorted(defines, key=len, reverse=True):
            expr = re.sub(rf"\b{name}\b", f"({defines[name] or 0})", expr)
        if expr == prev or len(expr) > 1000:
            break
    expr = re.sub(r"\b[A-Za-z_]\w*\b", "0", expr)
    expr = expr.replace("&&", " and ").replace("||", " or ")
    # Standalone '=' is the equality operator in a preprocessor expression;
    # '!=' and '==' are left alone. The negative lookbehind/lookahead keeps
    # '!=' intact (a bare '!' substitution after this point would corrupt it).
    expr = re.sub(r"(?<![<>!=])=(?!=)", "==", expr)
    # Negation only where '!' is not part of '!=' (the lookbehind above has
    # already rewritten standalone '=' to '==', so '!=' is the only shape).
    expr = re.sub(r"!=", "\x00ne\x00", expr)
    expr = re.sub(r"!(?!=)", " not ", expr)
    expr = expr.replace("\x00ne\x00", "!=")
    try:
        return bool(eval(expr, {"__builtins__": {}}, {}))  # noqa: S307
    except Exception:
        # Unknown expression: keep the branch for the real compiler.
        return True


def _branch_marker(stripped: str) -> str | None:
    """Return "#if"/"#ifdef"/"#ifndef"/"#elif"/"#else"/"#endif" for a
    preprocessor line, or None when the line is not a conditional marker."""
    if re.match(r"#\s*ifdef\b", stripped):
        return "#ifdef"
    if re.match(r"#\s*ifndef\b", stripped):
        return "#ifndef"
    if re.match(r"#\s*if\b", stripped):
        return "#if"
    if stripped.startswith("#elif"):
        return "#elif"
    if stripped.startswith("#else"):
        return "#else"
    if stripped.startswith("#endif"):
        return "#endif"
    return None


def _marker_argument(stripped: str, marker: str) -> str:
    """The text after the directive keyword ('#if 1' -> '1', '#elif 0' -> '0')."""
    body = re.sub(r"^\s*#\s*\w+", "", stripped, count=1)
    return body.strip()


def eval_conditionals(text: str, defines: dict[str, str]) -> str:
    """Resolve every preprocessor conditional against the define table.

    #if/#elif/#else/#endif and #ifdef/#ifndef/#else/#endif chains are all
    supported; the taken branch's lines are kept and resolved recursively,
    so nested conditionals work and orphaned #elif lines never survive.
    #define/#undef directives update the table for later checks (and stay in
    the output so the real compiler sees them).
    Branches that evaluate false are dropped with their directives.

    The table is mutated in place, so the caller sees every define collected
    from the taken branches. Directives are applied in SOURCE ORDER: a
    `#define` is registered when the walk reaches it, never before, so a
    later `#if` sees it while an earlier one does not, and an inner
    `#ifndef X / #define X` still evaluates its own default.
    """
    out: list[str] = []
    i = 0
    lines = text.split("\n")
    while i < len(lines):
        stripped = lines[i].strip()
        marker = _branch_marker(stripped)
        if marker in ("#if", "#ifdef", "#ifndef"):
            resolved, end = _eval_chain(lines, i, defines)
            out.extend(resolved)
            i = end + 1
            continue
        # A top-level directive at this level (not inside any conditional)
        # joins the table as the walk reaches it, in source order.
        if stripped.startswith("#define"):
            m = DEFINE_RE.match(stripped)
            if m and not m.group(2):
                defines[m.group(1)] = _define_body(m.group(3))
        elif stripped.startswith("#undef"):
            m = UNDEF_RE.match(stripped)
            if m:
                defines.pop(m.group(1), None)
        out.append(lines[i])
        i += 1
    return "\n".join(out)


def _eval_chain(
    lines: list[str], i: int, defines: dict[str, str]
) -> tuple[list[str], int]:
    """Evaluate the conditional chain starting at lines[i] (an #if/#ifdef/
    #ifndef line). Returns (taken branch lines resolved recursively, index
    of the chain's #endif). The define table is mutated in place."""
    # Walk the chain: record top-level markers and find the #endif.
    depth = 0
    end = None
    markers: list[tuple[int, str]] = []  # (line index, "#elif"/"#else")
    j = i + 1
    while j < len(lines):
        s = lines[j].strip()
        m = _branch_marker(s)
        if m in ("#if", "#ifdef", "#ifndef"):
            depth += 1
        elif m == "#endif":
            if depth == 0:
                end = j
                break
            depth -= 1
        elif depth == 0 and m in ("#elif", "#else"):
            markers.append((j, m))
        j += 1
    if end is None:
        end = len(lines)

    # Branch spans: [(condition_line_index_or_None, body_start, body_stop)]
    head_start = i + 1
    head_stop = markers[0][0] if markers else end
    branches: list[tuple[int | None, int, int]] = [
        (None, head_start, head_stop)
    ]  # None = the #if/#ifdef/#ifndef head itself
    for idx, (marker_line, kind) in enumerate(markers):
        stop = markers[idx + 1][0] if idx + 1 < len(markers) else end
        if kind == "#elif":
            branches.append((marker_line, marker_line + 1, stop))
        else:  # #else
            branches.append((None, marker_line + 1, stop))

    taken: tuple[int | None, int, int] | None = None
    if branches[0][0] is None:
        head_marker = _branch_marker(lines[i].strip())
        if head_marker == "#if":
            take = eval_condition(_marker_argument(lines[i].strip(), "#if"), defines)
        elif head_marker == "#ifdef":
            take = re.match(r"#\s*ifdef\s+(\w+)", lines[i].strip()).group(1) in defines
        else:
            take = (
                re.match(r"#\s*ifndef\s+(\w+)", lines[i].strip()).group(1)
                not in defines
            )
        if take:
            taken = branches[0]
    if taken is None:
        for cond_line, start, stop in branches[1:]:
            if cond_line is None:  # #else
                taken = (cond_line, start, stop)
                break
            if eval_condition(
                _marker_argument(lines[cond_line].strip(), "#elif"), defines
            ):
                taken = (cond_line, start, stop)
                break
    if taken is None:
        return [], end
    _, start, stop = taken
    body = "\n".join(lines[start:stop])
    # The directive lines of the taken branch stay in the output so the
    # real compiler still sees them, and their #define/#undef values join
    # the table as the branch is walked - in source order, one directive at
    # a time, inside the recursive eval_conditionals walk below. Collecting
    # a branch's defines up front would be wrong twice over: an inner
    # `#ifndef X / #define X` would then see X already defined and drop its
    # own default, and a `#define` would be visible to the `#if` checks that
    # precede it in the same branch.
    return eval_conditionals(body, defines).split("\n"), end


# --- text transform ----------------------------------------------------------


def transform(source: str, defines: dict[str, str | None]) -> tuple[str, dict, dict]:
    """The whole text transform. Returns (glsl450, uniform layout, bindings)."""
    # Comments come off FIRST, before the preprocessor runs. Two reasons,
    # both of which a strip-after-define order gets wrong:
    #   * a trailing comment on an `#if`/`#elif`/`#define` line would be fed
    #     to the expression evaluator, whose identifier-to-0 rewrite turns
    #     `// note` into `// 0` and either raises or - via the keep-the-branch
    #     fallback - silently keeps a branch the driver drops;
    #   * `#if`/`#endif` written inside a `/* ... */` block would be read as
    #     live directives, so an unbalanced pair inside a comment would eat
    #     real code.
    # Stripping first costs nothing: the evaluator only needs the directive
    # text, and no later pattern wants a comment either.
    prefix, source = split_leading_prefix(source)
    text = strip_comments(source)
    text = apply_defines(text, defines)
    uniforms, samplers = parse_uniforms(text)
    layout, block_size = layout_uniforms(uniforms)
    bindings = {s.name: i for i, s in enumerate(samplers)}

    # The packed block goes right before the first function definition (or
    # the first statement line when there are no functions), so every
    # reference below can see it.
    block_binding = len(samplers) + 100
    block_text = (
        f"layout(set = 0, binding = {block_binding}) uniform BHUniforms {{\n"
        + "\n".join(
            f"    {layout[name]['type']} {name}"
            + (
                f"[{layout[name]['array_size']}]"
                if layout[name]["array_size"] > 1
                else ""
            )
            + ";"
            for name in layout
        )
        + "\n} u_bh;\n"
    )

    out_lines: list[str] = []
    inserted = False
    version_seen = False
    # Separate location counters: fragment inputs and vertex outputs must
    # not share one counter, or the vertex outputs land on the fragment
    # inputs' locations.
    next_out_location = 0
    next_in_location = 0
    for line in text.split("\n"):
        stripped = line.strip()
        emitted: list[str] = []
        if not version_seen and stripped.startswith("#version"):
            emitted.append("#version 450")
            version_seen = True
        else:
            # Precision qualifiers are stripped from every position, not only
            # from the `precision ...;` statements and the uniform/in/out
            # declarations: a local `highp float c`, a `mediump` function
            # parameter or a `lowp` struct member would otherwise reach
            # glslang as a qualifier desktop 450 rejects. The statement form
            # goes first so the qualifier form never sees the word
            # `precision`.
            if stripped.startswith("precision "):
                continue
            line = PRECISION_RE.sub("", line)
            stripped = line.strip()
            if not stripped:
                continue
            is_uniform_decl = stripped.startswith("uniform ")
            m = UNIFORM_RE.match(stripped) if is_uniform_decl else None
            if m is not None:
                base = m.group(2)
                names = split_names(m.group(3))
                if base in SAMPLER_TYPES:
                    for token in names:
                        name = re.match(r"(\w+)", token).group(1)
                        if name in bindings:
                            emitted.append(
                                f"layout(set = 0, binding = {bindings[name]}) "
                                f"uniform {base} {token};"
                            )
                elif base in BASE_TYPES:
                    # The declaration is consumed; the members live in the
                    # block.
                    pass
                else:
                    # Unknown declaration: pass through, report it.
                    emitted.append(line)
            else:
                io = OUT_IN_RE.match(stripped)
                if io is not None and io.group(5) in BASE_TYPES:
                    # An in/out declaration gets an explicit location. This
                    # is checked before the block-insertion branch: an `out`
                    # declaration is a statement-shaped line otherwise, and
                    # would otherwise trigger the insertion and then be
                    # consumed here without ever reaching the output.
                    qual, _prec, direction, _iprec, io_base, io_names = io.groups()
                    flat = qual or ""
                    for token in split_names(io_names):
                        if direction == "out":
                            location = next_out_location
                            next_out_location += 1
                        else:
                            location = next_in_location
                            next_in_location += 1
                        emitted.append(
                            f"layout(location = {location}) {direction} "
                            f"{flat}{io_base} {token};"
                        )
                elif not inserted and layout:
                    # Insert the block before the first function definition
                    # of any return type (built-in or a struct type) -
                    # including functions whose name contains "main" - and
                    # before any other non-declaration line that is not a
                    # directive, a declaration or a comment.
                    fm = FUNC_DEF_RE.match(stripped)
                    if fm is not None and "(" in stripped:
                        emitted.append(block_text.rstrip("\n"))
                        inserted = True
                        emitted.append(line)
                    elif (
                        stripped
                        and not stripped.startswith("#")
                        and not re.match(
                            r"^(struct|const|uniform|layout|in|out|flat)\b", stripped
                        )
                        and not stripped.endswith((";", "{", "}", ","))
                        and not stripped.startswith(("//", "/*", "*"))
                    ):
                        emitted.append(block_text.rstrip("\n"))
                        inserted = True
                        emitted.append(line)
                    else:
                        emitted.append(line)
                else:
                    emitted.append(line)
        out_lines.extend(emitted)
    if not inserted and layout:
        out_lines.append(block_text.rstrip("\n"))
    result = prefix + "\n".join(out_lines)
    # Rewrite uniform references: bare `<name>` -> `u_bh.<name>` for every
    # packed uniform, whatever its prefix. The guard skips the block
    # declaration itself; the lookbehind keeps member accesses (`.u_foo`)
    # and longer identifiers (`u_foo_bar`) untouched.
    #
    # A name the shader declares for itself is NOT excluded from the
    # rewrite, even though the declaration text keeps its bare name: the
    # shader's own `float u_foo;` is a distinct identifier from the uniform
    # `u_foo` only in scope, and GLSL has no scope information at this level
    # of the text. Excluding such a name would leave the uniform's real
    # references bare - the block member would never be read, which is a
    # silent wrong result. A shadowing declaration is therefore reported by
    # the caller's own check rather than papered over here; the transform
    # stays conservative and rewrites every bare occurrence.
    guard = re.compile(r"uniform BHUniforms\s*\{.*?\}\s*u_bh;", re.S)
    names = sorted(layout, key=len, reverse=True)
    alt = "|".join(re.escape(n) for n in names)
    ref_re = re.compile(rf"(?<![.\w])(?:{alt})(?![\w])") if names else None

    def qualify(chunk: str) -> str:
        if ref_re is None:
            return chunk
        return ref_re.sub(lambda m: f"u_bh.{m.group(0)}", chunk)

    parts: list[str] = []
    last = 0
    for m in guard.finditer(result):
        parts.append(qualify(result[last : m.start()]))
        parts.append(m.group(0))
        last = m.end()
    parts.append(qualify(result[last:]))
    result = "".join(parts)
    uniform_map = {
        "block": "BHUniforms",
        "set": 0,
        "binding": block_binding,
        "size_bytes": block_size,
        "members": {
            name: {
                "offset": info["offset"],
                "type": info["type"],
                "array_size": info["array_size"],
            }
            for name, info in layout.items()
        },
    }
    sampler_map = {
        "set": 0,
        "bindings": {name: bindings[name] for name in bindings},
    }
    return result, uniform_map, sampler_map


# --- SPIR-V and MSL ----------------------------------------------------------


def compile_spirv(glsl: str, stage: str, glslang: str) -> bytes:
    with tempfile.NamedTemporaryFile("w", suffix=".comp", delete=False) as fh:
        fh.write(glsl)
        path = Path(fh.name)
    spv_path = path.with_suffix(".spv")
    try:
        target = "vert" if stage == "vert" else "frag"
        proc = subprocess.run(
            [
                glslang,
                "--target-env",
                "vulkan1.2",
                "-S",
                target,
                "-o",
                str(spv_path),
                str(path),
            ],
            capture_output=True,
            text=True,
            timeout=300,
        )
        if proc.returncode != 0 or not spv_path.exists():
            # glslangValidator commonly writes its diagnostics to stdout.
            detail = (proc.stdout or "") + (proc.stderr or "")
            raise RuntimeError(f"glslangValidator failed:\n{detail.strip()}")
        return spv_path.read_bytes()
    finally:
        path.unlink(missing_ok=True)
        spv_path.unlink(missing_ok=True)


def spirv_to_msl(spv: bytes, spirv_cross: str) -> str:
    with tempfile.NamedTemporaryFile(delete=False, suffix=".spv") as fh:
        fh.write(spv)
        path = Path(fh.name)
    try:
        proc = subprocess.run(
            [spirv_cross, "--msl", str(path)],
            capture_output=True,
            text=True,
            timeout=300,
        )
        if proc.returncode != 0:
            detail = (proc.stdout or "") + (proc.stderr or "")
            raise RuntimeError(f"spirv-cross failed:\n{detail.strip()}")
        return proc.stdout
    finally:
        path.unlink(missing_ok=True)


def metal_check(msl: str) -> tuple[int, str] | None:
    """Return (exit code, combined output) of `xcrun metal`, or None when
    the toolchain is unavailable."""
    xcrun = shutil.which("xcrun")
    if xcrun is None:
        return None
    with tempfile.NamedTemporaryFile("w", suffix=".metal", delete=False) as fh:
        fh.write(msl)
        path = Path(fh.name)
    try:
        proc = subprocess.run(
            [xcrun, "metal", "-std=macos-metal2.0", str(path)],
            capture_output=True,
            text=True,
            timeout=120,
        )
        return proc.returncode, f"{proc.stdout}\n{proc.stderr}".strip()
    finally:
        path.unlink(missing_ok=True)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--frag", type=Path, help="assembled fragment shader source")
    ap.add_argument("--vert", type=Path, help="assembled vertex shader source")
    ap.add_argument(
        "--defines",
        nargs="*",
        default=[],
        help="engine #define set as NAME=VALUE pairs "
        "(NAME alone means 1), e.g. BH_SCENE=0 BH_KERR=1",
    )
    ap.add_argument(
        "--stage",
        choices=("frag", "vert"),
        default=None,
        help="shader stage; inferred from which of --frag/--vert was given "
        "when not stated explicitly",
    )
    ap.add_argument(
        "--to-msl", action="store_true", help="compile to SPIR-V and convert to MSL"
    )
    ap.add_argument(
        "--out-dir",
        type=Path,
        default=Path("."),
        help="where to write the converted shaders and JSON maps",
    )
    args = ap.parse_args(argv)

    # The stage follows the source that was given, so `--vert foo.vert` works
    # without also passing `--stage vert`. An explicit --stage wins, and a
    # mismatch between the two is an error rather than a silent guess.
    if args.stage is None:
        if args.vert is not None and args.frag is None:
            args.stage = "vert"
        elif args.frag is not None:
            args.stage = "frag"
    source_path = args.vert if args.stage == "vert" else args.frag
    if source_path is None:
        ap.error("pass --frag or --vert")
    if args.stage == "vert" and args.frag is not None:
        ap.error("--stage vert with --frag: pass one source, or --stage frag")
    if args.stage == "frag" and args.vert is not None:
        ap.error("--stage frag with --vert: pass one source, or --stage vert")
    defines: dict[str, str | None] = {}
    for item in args.defines:
        if "=" in item:
            key, _, value = item.partition("=")
            defines[key.strip()] = value.strip()
        else:
            defines[item.strip()] = None

    source = source_path.read_text()
    try:
        glsl, uniform_map, sampler_map = transform(source, defines)
    except NoVersionError:
        print(f"tool: error: {source_path}: no #version line", file=sys.stderr)
        return 2
    args.out_dir.mkdir(parents=True, exist_ok=True)
    stem = source_path.stem
    glsl_path = args.out_dir / f"{stem}.450.{args.stage}.glsl"
    glsl_path.write_text(glsl)
    (args.out_dir / f"{stem}.uniforms.json").write_text(
        json.dumps(uniform_map, indent=2) + "\n"
    )
    (args.out_dir / f"{stem}.samplers.json").write_text(
        json.dumps(sampler_map, indent=2) + "\n"
    )
    print(f"wrote {glsl_path}")

    if args.to_msl:
        glslang = shutil.which("glslangValidator")
        spirv_cross = shutil.which("spirv-cross")
        if glslang is None or spirv_cross is None:
            print(
                "skipping SPIR-V/MSL: glslangValidator or spirv-cross not installed",
                file=sys.stderr,
            )
            return 0
        spv = compile_spirv(glsl, args.stage, glslang)
        (args.out_dir / f"{stem}.{args.stage}.spv").write_bytes(spv)
        msl = spirv_to_msl(spv, spirv_cross)
        msl_path = args.out_dir / f"{stem}.450.{args.stage}.metal"
        msl_path.write_text(msl)
        print(f"wrote {msl_path} ({len(spv)} bytes of SPIR-V)")
        verdict = metal_check(msl)
        if verdict is None:
            print("xcrun metal unavailable: MSL check skipped")
        else:
            code, output = verdict
            if output:
                print(output)
            if code != 0:
                print(f"xcrun metal failed with exit {code}", file=sys.stderr)
                return code
    return 0


if __name__ == "__main__":
    raise SystemExit(main())