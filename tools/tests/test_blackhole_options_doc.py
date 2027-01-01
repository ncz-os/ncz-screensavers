"""FB49 (from FB29): the black-hole options doc must stay in sync with source.

`docs/BLACKHOLE_OPTIONS.md` documents every option `blackhole_gles3` exposes
and every shader uniform it drives. This test is the drift gate:

- the option names in the doc's `## Options` table must equal the `BH_OPTS`
  table in `src/blackhole_opts.h` exactly — an option added or removed in
  source without the doc changing fails here;
- the option set must also match the chooser TSV row set (the TSV is what
  `blackhole-schema-in-sync` pins against the binary `--dump-schema`);
- every shader uniform the doc names must be bound in
  `src/gles3_blackhole.c` — the bound set is reconstructed from the `L` /
  `LS` binding macros in `init_blackhole`;
- the type, choice list and default in each row are the ones in `BH_OPTS`,
  and the doc's "all N options" claim matches the rows it lists.

Names the doc mentions in prose or comments but that are not user-settable
options (CPU-side structs, legacy env aliases, internal C identifiers) live
in `tools/tests/blackhole_doc_allowlist.tsv`, one per line with a reason;
anything on the allowlist must still appear in the source, and the allowlist
itself is pinned by a count test so it cannot grow silently.

The mutation test writes to `tmp_path` only: the committed doc is never
edited by a test.

Run: python3 -m pytest tools/tests/test_blackhole_options_doc.py
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from blackhole_pp_select import select_non_sdl_branches  # noqa: E402

DOC = ROOT / "docs" / "BLACKHOLE_OPTIONS.md"
OPTS_H = ROOT / "src" / "blackhole_opts.h"
RENDERER = ROOT / "src" / "gles3_blackhole.c"
TSV = ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv"
ALLOWLIST = pathlib.Path(__file__).with_name("blackhole_doc_allowlist.tsv")

#: `NCZ_OPT_*` in `src/ncz_options.h`, as the doc spells them.
TYPE_NAMES = {
    "NCZ_OPT_STRING": "string",
    "NCZ_OPT_ENUM": "enum",
    "NCZ_OPT_FLOAT": "float",
    "NCZ_OPT_INT": "int",
    "NCZ_OPT_BOOL": "bool",
    "NCZ_OPT_LIST": "list",
}

#: Type spellings that mean the same thing on both sides. `NCZ_OPT_LIST` is a
#: comma-separated string and the chooser column the doc's type cell comes
#: from has no list type, so `cycle-palettes` is `string` there; any other
#: mismatch (a float documented as int, an enum as string) still fires.
TYPE_EQUIVALENTS = {("list", "string")}


def read_internal_allowlist(path=ALLOWLIST):
    """The annotated allowlist as {name: reason}; comments and blanks skipped."""
    entries = {}
    for number, line in enumerate(pathlib.Path(path).read_text().splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        parts = line.split("\t")
        assert len(parts) == 2, f"{path.name}:{number}: expected name<TAB>reason"
        name, reason = (part.strip() for part in parts)
        assert reason, f"{path.name}:{number}: {name} needs a reason"
        entries[name] = reason
    return entries


# Names the doc mentions that are not BH_OPTS entries (prose, struct fields,
# legacy env aliases), each with its reason in the allowlist file.
INTERNAL_NAMES = set(read_internal_allowlist())


def doc_text():
    return DOC.read_text()


def options_table_text():
    """The body of the `## Options` table only — the uniform tables below
    also have backticked identifiers in the first column and must not be
    mistaken for option names."""
    m = re.search(r"^## Options\n(.*?)(?=^## )", doc_text(), re.MULTILINE | re.DOTALL)
    assert m, "## Options section not found in doc"
    return m.group(1)


def doc_option_names():
    """Option names from the `## Options` table (column-1 backticked
    identifier on table rows)."""
    return set(
        re.findall(r"^\|\s*`([a-z0-9_-]+)`\s*\|", options_table_text(), re.MULTILINE)
    )


def header_option_names():
    text = OPTS_H.read_text()
    # "Retired" rows are read for old settings only and are not options to document.
    retired = set(re.findall(r'^\s*\{"([a-z0-9-]+)"[^{}]*"Retired"\}', text, re.MULTILINE))
    return set(re.findall(r'^\s*\{"([a-z0-9-]+)"', text, re.MULTILINE)) - retired


def tsv_option_names():
    return {l.split("\t")[0] for l in TSV.read_text().splitlines() if l.strip()}


def test_doc_option_table_matches_source():
    """Drift gate: option added or removed in BH_OPTS without the doc
    changing fails."""
    doc = doc_option_names()
    hdr = header_option_names()
    assert len(doc) >= 70, f"doc option table looks gutted: {len(doc)}"
    assert doc == hdr, (
        f"missing from doc: {sorted(hdr - doc)}; invented in doc: {sorted(doc - hdr)}"
    )


def test_doc_option_table_matches_chooser_tsv():
    doc = doc_option_names()
    tsv = tsv_option_names()
    assert doc == tsv, (
        f"missing from doc: {sorted(tsv - doc)}; invented in doc: {sorted(doc - tsv)}"
    )


def doc_uniform_names():
    return set(re.findall(r"`(u_[a-z0-9_]+)`", doc_text()))


def renderer_bound_uniforms():
    """The uniforms `init_blackhole` binds. The `L`/`LS` macros are local to
    that function, so reconstruct from every `L(...)` and `LS(..., "u_..")`
    call site outside macro lines."""
    src = RENDERER.read_text()
    names = set()
    for line in src.splitlines():
        stripped = line.lstrip()
        if stripped.startswith(("#define", "#undef")):
            continue
        names.update("u_" + m for m in re.findall(r"\bL\(([a-z0-9_]+)\)", line))
    names.update(re.findall(r'\bLS\([a-z0-9_]+,\s*"(u_[a-z0-9_]+)"\)', src))
    return names


def test_every_doc_uniform_is_bound():
    doc = doc_uniform_names()
    assert len(doc) >= 90, f"uniform coverage looks gutted: {len(doc)}"
    bound = renderer_bound_uniforms()
    missing = sorted(doc - bound)
    assert not missing, f"doc uniforms not bound in gles3_blackhole.c: {missing}"


def test_internal_allowlist_is_minimal():
    """Every allowlisted name must actually appear in the source files (the
    doc cites it for a reason) and the allowlist stays small and explicit."""
    src = OPTS_H.read_text() + RENDERER.read_text()
    gone = sorted(n for n in INTERNAL_NAMES if n not in src)
    assert not gone, f"allowlist entries no longer in source: {gone}"
    leaked = INTERNAL_NAMES & header_option_names()
    assert not leaked, (
        f"allowlist entries are real options; move them to the doc table: "
        f"{sorted(leaked)}"
    )
    assert len(INTERNAL_NAMES) <= 32, "allowlist grew; review the entries"
    reasons = read_internal_allowlist()
    short = sorted(name for name, reason in reasons.items() if len(reason) < 10)
    assert not short, f"allowlist reasons too terse to be useful: {short}"


# --------------------------------------------------------------------------
# types, choice lists and defaults
# --------------------------------------------------------------------------


def split_c_fields(body):
    """Split a C initialiser body on its top-level commas, strings respected."""
    fields, current, quoted, escaped = [], "", False, False
    for char in body:
        if quoted:
            current += char
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
        elif char == ",":
            fields.append(current.strip())
            current = ""
            continue
        current += char
    if current.strip():
        fields.append(current.strip())
    return fields


def c_string(field):
    """The contents of a C string literal, or `""` for NULL."""
    field = field.strip()
    if field == "NULL":
        return ""
    match = re.fullmatch(r'"((?:[^"\\]|\\.)*)"', field)
    assert match, f"not a string literal: {field!r}"
    return match.group(1).replace('\\"', '"')


def c_defines(*texts):
    """The `#define NAME "value"` macros the option table's choices use."""
    out = {}
    for text in texts:
        for match in re.finditer(r'^#define\s+(\w+)\s+"([^"]*)"', text, re.MULTILINE):
            out[match.group(1)] = match.group(2)
    return out


def opt_table():
    """`BH_OPTS` as {name: {type, default, choices}} — the single source of truth."""
    header = OPTS_H.read_text()
    scenes = (ROOT / "src" / "blackhole_scenes.h").read_text()
    # The doc pins the non-SDL defaults (`taa` auto, `seasonal` off), so
    # read the table as the non-SDL compiler sees it: keep the `#else`
    # branch of every `#ifdef NCZ_SDL` row variant. The selection lives in
    # `blackhole_pp_select` (shared with the presets-doc gate) and tracks
    # nesting, so a row split across the directive boundary still parses.
    body = select_non_sdl_branches(
        header.split("BH_OPTS[] = {", 1)[1].rsplit("};", 1)[0]
    )
    defines = c_defines(header, scenes)
    entries, depth, current, quoted, escaped = [], 0, "", False, False
    for char in body:
        if quoted:
            current += char
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
            current += char
            continue
        if char == "{":
            depth += 1
            if depth == 1:
                # The split removed the array's outer "{", so each option
                # row's own "{" opens at depth 1; depth 2+ is a nested
                # initialiser (none today) and must not restart the row.
                current = ""
                continue
        if char == "}":
            depth -= 1
            if depth == 0:
                entries.append(current)
                continue
        current += char
    assert entries, "BH_OPTS table not found"

    table = {}
    for entry in entries:
        fields = split_c_fields(entry)
        assert len(fields) == 11, (
            f"BH_OPTS row has {len(fields)} fields: {entry[:60]!r}"
        )
        name = c_string(fields[0])
        if c_string(fields[10]) == "Retired":
            continue
        choices = fields[5].strip()
        if choices.startswith('"'):
            choices = c_string(choices)
        else:
            choices = defines[choices]
        table[name] = {
            "type": TYPE_NAMES[fields[1].strip()],
            "default": c_string(fields[2]),
            "choices": choices,
        }
    assert len(table) == len(header_option_names()), "BH_OPTS parse lost a row"
    return table


def doc_rows():
    """The `## Options` rows as {name: {type, default, choices}}.

    The range/choices cell is compared only where the source has a choice
    list: a numeric range is display formatted (`0..4.29497e+09` for
    4294967295), so comparing it would need a tolerance that hides real drift.
    """
    rows = {}
    for line in options_table_text().splitlines():
        match = re.match(
            r"^\|\s*`([a-z0-9][a-z0-9-]*)`\s*\|\s*([a-z]+)\s*\|\s*`([^`]*)`\s*\|\s*([^|]*)\|",
            line,
        )
        if match:
            rows[match.group(1)] = {
                "type": match.group(2),
                "default": match.group(3),
                "choices": match.group(4).strip(),
            }
    return rows


def row_findings(table, rows):
    """Every type, default or choice list the doc states differently."""
    findings = []
    for name in sorted(set(table) & set(rows)):
        opt, row = table[name], rows[name]
        if row["type"] != opt["type"] and (opt["type"], row["type"]) not in (
            TYPE_EQUIVALENTS
        ):
            findings.append(
                f"type differs for {name}: source {opt['type']}, doc {row['type']}"
            )
        same = opt["default"] == row["default"]
        if not same:
            try:
                same = float(opt["default"]) == float(row["default"])
            except ValueError:
                same = False
        if not same:
            findings.append(
                f"default differs for {name}: source {opt['default']!r}, "
                f"doc {row['default']!r}"
            )
        if opt["choices"] and row["choices"] != opt["choices"]:
            findings.append(
                f"choices differ for {name}: source {opt['choices']!r}, "
                f"doc {row['choices']!r}"
            )
    return findings


def test_doc_row_types_defaults_and_choices_match_source():
    assert row_findings(opt_table(), doc_rows()) == []


def test_doc_states_the_number_of_options_it_lists():
    match = re.search(r"all (\d+) options below", doc_text())
    assert match, "the doc no longer states how many options it lists"
    rows = doc_rows()
    assert int(match.group(1)) == len(rows), (
        f"the doc says {match.group(1)} options and lists {len(rows)}"
    )


def test_mutating_a_copy_of_the_doc_fires_both_directions(tmp_path):
    """The drift gate must fail on a doc that invents, drops or restates an option.

    Every mutation runs on a copy in tmp_path; the committed doc is read only
    and checked to be unchanged at the end.
    """
    original = doc_text()
    table = opt_table()

    def mutated(old, new, count=1):
        assert original.count(old) == count, (
            f"the mutation anchor {old!r} appears {original.count(old)} times, "
            f"this test needs {count}"
        )
        copy = tmp_path / "BLACKHOLE_OPTIONS.md"
        copy.write_text(original.replace(old, new))
        return copy

    # An invented row.
    copy = mutated(
        "| `preset` | string |",
        "| `no-such-option` | float | `1` |  |  |  | Look | x |\n| `preset` | string |",
    )
    mutated_names = doc_option_names_of(copy.read_text())
    assert "no-such-option" in mutated_names
    assert mutated_names != header_option_names(), (
        "the drift gate would not notice an invented row"
    )

    # A dropped row.
    copy = mutated("| `exposure` | float | `1` |", "| not-a-row |")
    mutated_names = doc_option_names_of(copy.read_text())
    assert "exposure" not in mutated_names
    assert mutated_names != header_option_names(), (
        "the drift gate would not notice a dropped row"
    )

    # A restated default.
    copy = mutated("| `exposure` | float | `1` |", "| `exposure` | float | `1.5` |")
    findings = row_findings(table, doc_rows_of(copy.read_text()))
    assert any(f.startswith("default differs for exposure") for f in findings), findings

    # A restated type.
    copy = mutated("| `quality` | enum |", "| `quality` | string |")
    findings = row_findings(table, doc_rows_of(copy.read_text()))
    assert "type differs for quality: source enum, doc string" in findings, findings

    # A restated choice list.
    copy = mutated("| on,off,cinematic |", "| on,off |")
    findings = row_findings(table, doc_rows_of(copy.read_text()))
    assert any(f.startswith("choices differ for doppler") for f in findings), findings

    # A stale count claim.  The anchor tracks the doc's "all N options below"
    # claim: update it whenever option rows are added (107 -> 117 with the
    # restored background/debris and bipolar-jet rows, 118 with
    # telemetry-contrast).
    copy = mutated(f"all {len(doc_rows())} options below", "all 72 options below")
    assert "all 72 options below" in copy.read_text()
    mutated_text = copy.read_text()
    stale = int(re.search(r"all (\d+) options below", mutated_text).group(1))
    assert stale != len(doc_rows_of(mutated_text)), (
        "the count gate would not notice a stale count claim"
    )

    assert doc_text() == original, "the committed doc must not be touched"


def doc_option_names_of(text):
    """Option names in the `## Options` table of an arbitrary doc text."""
    match = re.search(r"^## Options\n(.*?)(?=^## )", text, re.MULTILINE | re.DOTALL)
    assert match, "## Options section not found"
    return set(re.findall(r"^\|\s*`([a-z0-9_-]+)`\s*\|", match.group(1), re.MULTILINE))


def doc_rows_of(text):
    """`doc_rows()` for an arbitrary doc text (used by the mutation test)."""
    match = re.search(r"^## Options\n(.*?)(?=^## )", text, re.MULTILINE | re.DOTALL)
    assert match, "## Options section not found"
    rows = {}
    for line in match.group(1).splitlines():
        row = re.match(
            r"^\|\s*`([a-z0-9][a-z0-9-]*)`\s*\|\s*([a-z]+)\s*\|\s*`([^`]*)`\s*\|\s*([^|]*)\|",
            line,
        )
        if row:
            rows[row.group(1)] = {
                "type": row.group(2),
                "default": row.group(3),
                "choices": row.group(4).strip(),
            }
    return rows


def test_option_tables_are_well_formed_and_unique():
    """Each option row has five cells, sits under a header row, and appears once."""
    lines = (ROOT / "docs" / "BLACKHOLE-OPTIONS.md").read_text().splitlines()
    seen = set()
    in_table = False
    for number, line in enumerate(lines, 1):
        if line.startswith("| Option |"):
            in_table = True
            continue
        if not line.startswith("|"):
            in_table = False
            continue
        if not line.startswith("| `--"):
            continue
        assert in_table, f"line {number}: option row outside a table with a header"
        cells = re.split(r"(?<!\\)\|", line.strip())[1:-1]
        assert len(cells) == 5, f"line {number}: {len(cells)} cells, expected 5"
        name = cells[0].strip()
        assert name not in seen, f"line {number}: duplicate row {name}"
        seen.add(name)
