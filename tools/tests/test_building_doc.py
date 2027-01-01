"""FB49: docs/BUILDING.md must stay in sync with the build files.

The doc documents the build options and a set of commands; this is the
drift gate that fails when a command or option cited in the doc no longer
matches the files that define it:

- every `tools/<script>` and `launcher/tests/<script>` cited must exist;
- every meson test name cited must be declared in `meson.build`,
  `launcher/meson.build` or `contrib/gtk4-reference-app/meson.build`;
- the meson options table must agree with `meson_options.txt`: every
  option cited exists with the same type, the documented default equals
  the declared default, and the table covers the whole option file;
- every `ncz-screensaver <cmd> [--flag] ...` line in a code block must
  use a subcommand and flags the launcher actually registers.

meson files are not Python, so `meson_options.txt` is parsed line by line.

Run: python3 -m pytest tools/tests/test_building_doc.py
"""
import ast
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOC = ROOT / "docs" / "BUILDING.md"
MESON_FILES = [
    ROOT / "meson.build",
    ROOT / "launcher" / "meson.build",
    ROOT / "contrib" / "gtk4-reference-app" / "meson.build",
]
MESON_OPTS = ROOT / "meson_options.txt"
LAUNCHER = ROOT / "launcher" / "ncz-screensaver"


def doc_text():
    assert DOC.is_file(), "docs/BUILDING.md missing"
    return DOC.read_text()


def test_cited_tool_scripts_exist():
    text = doc_text()
    for script in set(re.findall(r"`tools/([A-Za-z0-9_.-]+)`", text)):
        assert (ROOT / "tools" / script).is_file(), f"cited tool missing: tools/{script}"
    for script in set(re.findall(r"`launcher/tests/([A-Za-z0-9_.-]+)`", text)):
        assert (ROOT / "launcher" / "tests" / script).is_file(), (
            f"cited script missing: launcher/tests/{script}")


def meson_test_names():
    names = set()
    for f in MESON_FILES:
        names.update(re.findall(r"\btest\(\s*'([^']+)'", f.read_text()))
    return names


def test_cited_meson_tests_exist():
    declared = meson_test_names()
    for name in set(re.findall(r"`([a-z0-9]+-[\w-]*)`", doc_text())):
        if not name.endswith(
            ("-in-sync", "-gate", "-smoke", "-roll", "-logic", "-battles",
             "-precision", "-cadence", "-probe", "-gl-clean", "-dryrun",
             "-lint", "-exit-status", "-coverage", "-determinism",
             "-generator", "-automaton", "-options", "-precedence",
             "-aliases", "-in-sync", "-json-in-sync")):
            continue
        if any(d == name or d.startswith(name) for d in declared):
            continue
        # e.g. `blank-saver-*` is a prefix; `xst-core` etc. checked above
        if name.endswith("*"):
            assert any(d.startswith(name[:-1]) for d in declared), (
                f"no meson test matches {name!r}")
        else:
            assert name in declared, f"cited meson test {name!r} not declared"


def meson_options():
    """{name: (type, default)} from meson_options.txt, parsed line by line
    (meson syntax is not Python)."""
    out = {}
    text = MESON_OPTS.read_text()
    # The description strings contain `)` inside the quotes, so stop at the
    # line-start `)` that closes the option() call.
    for m in re.finditer(r"option\(\s*\n\s*'([^']+)'(.*?)\n\)", text, re.DOTALL):
        name, body = m.group(1), m.group(2)
        t = re.search(r"type:\s*'(\w+)'", body)
        v = re.search(r"value:\s*['\"]?([^,')\s]+)", body)
        out[name] = (t.group(1) if t else None,
                     v.group(1) if v else None)
    return out


def doc_option_rows():
    """{name: (type, default)} from the doc's meson options table."""
    rows = {}
    for line in doc_text().splitlines():
        m = re.match(
            r"^\|\s*`([a-z0-9_-]+)`\s*\|\s*([a-z]+)\s*\|\s*`([^`|]*)`", line)
        if m and m.group(2) in ("boolean", "feature", "string", "combo"):
            rows[m.group(1)] = (m.group(2), m.group(3).strip())
    return rows


def test_doc_option_table_matches_meson_options_txt():
    opts = meson_options()
    rows = doc_option_rows()
    assert rows, "no meson option rows found in the doc table"
    missing = set(opts) - set(rows)
    assert not missing, f"meson options missing from the doc table: {sorted(missing)}"
    for name, (type_, value) in opts.items():
        doc_type, doc_default = rows[name]
        assert doc_type == type_, (
            f"option {name}: doc type {doc_type!r} != meson_options.txt {type_!r}")
        assert doc_default == str(value), (
            f"option {name}: doc default {doc_default!r} != "
            f"meson_options.txt value {value!r}")
    extra = set(rows) - set(opts)
    assert not extra, (
        f"doc table rows not meson options (invented): {sorted(extra)}")


def launcher_cli():
    """{subcommand: [flags]} parsed from the launcher argparse tree."""
    tree = ast.parse(LAUNCHER.read_text())
    parsers = []
    for node in ast.walk(tree):
        if (isinstance(node, ast.Call)
                and isinstance(node.func, ast.Attribute)
                and node.func.attr == "add_parser"
                and node.args
                and isinstance(node.args[0], ast.Constant)):
            parsers.append((node.lineno, node.args[0].value))
    cmds = {name: [] for _, name in parsers}
    for node in ast.walk(tree):
        if (isinstance(node, ast.Call)
                and isinstance(node.func, ast.Attribute)
                and node.func.attr == "add_argument"
                and node.args
                and isinstance(node.args[0], ast.Constant)
                and node.args[0].value.startswith("--")):
            for start, name in sorted(parsers, reverse=True):
                if node.lineno >= start:
                    cmds[name].append(node.args[0].value)
                    break
    return cmds


def test_doc_launcher_commands_exist():
    cli = launcher_cli()
    assert "start" in cli and "list" in cli and "doctor" in cli, (
        "launcher CLI parse found no subcommands; parser shape changed?")
    for line in doc_text().splitlines():
        m = re.search(r"ncz-screensaver ([a-z][\w-]*)(.*)", line)
        if not m:
            continue
        cmd, rest = m.group(1), m.group(2)
        if cmd not in cli:
            # Prose mentions like `ncz-screensaver calibrate` in a table row
            # are checked the same way.
            assert cmd in ("", "meson") or "ncz-screensaver" not in line
            raise AssertionError(f"doc runs `ncz-screensaver {cmd}`; "
                                 f"not a registered subcommand")
        for flag in re.findall(r"\s(--[\w-]+)", rest):
            assert flag in cli[cmd], (
                f"`ncz-screensaver {cmd} {flag}`: launcher has no such flag")
