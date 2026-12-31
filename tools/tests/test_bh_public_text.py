# SPDX-License-Identifier: Apache-2.0
"""Every string the screensaver can show from the object catalog must read as
finished public text: no authoring notes, and nothing cut to fit a limit.

It reads what is compiled in (the generated headers, the hand-written entries in
blackhole_objects.h) and the preset confs, plus the catalog cells behind them,
so it covers every platform build, which all compile these headers."""

import csv
import pathlib
import re
import shutil
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bh_objects_gen as gen

HEADERS = [
    "src/blackhole_objects.h",
    "src/blackhole_objects_gen.h",
    "src/blackhole_objects_data_gen.h",
    "src/blackhole_enrichment_gen.h",
    "src/blackhole_facts.h",
]
PRESETS = ROOT / "assets/screensaver-chooser/options/presets/blackhole"
# Columns of data/blackhole-objects.tsv that reach the screen.
SHOWN_COLUMNS = [
    "name",
    "class",
    "host",
    "constellation",
    "distance_method",
    "mass_method",
    "spin_basis",
    "companion_type",
    "environment",
    "caption",
    "caveats",
]

NOTE = re.compile(
    r"caption-wrap|\bHUD\b|\bwrap in\b|over 90 characters|\bthe UI\b|\bthe engine\b|"
    r"\b(?:do not|don't) (?:quote|call|caption|present)\b|\bcaptions? (?:must|should)\b|"
    r"\b(?:pick one|use the range|prefer about|treat (?:it|the))\b|"
    r"\bshould (?:not )?be (?:shown|labell?ed|treated|presented)\b|"
    r"\bnot computed here\b|\bsources opened\b|\bin the sources (?:read|opened)\b|"
    r"\boperator\b|\bbrief\b(?! (?:burst|signal|X-ray))|\bTODO\b|\bFIXME\b|"
    r"\bunverified\b|\bre-verified\b|\bverified here\b|\bnot (?:\w+ )?verified\b|"
    r"\b(?:not|was|were) (?:opened|searched|examined|tabulated)\b|\bnot (?:re-)?(?:checked|read)\b|"
    r"\b(?:sources?|literature|paper text) (?:I )?(?:opened|read)\b|\b(?:used|checked|measured) here\b|"
    r"\b(?:the |this )catalog(?:'s)? (?:value|range|mentions|uses|keeps|wording|mass|distance|bounds|notes)\b|"
    r"\bper the catalog\b|\bour conversion\b|\bthis audit\b|"
    r"\bI (?:did|have|found|could|read|opened|searched|checked)\b",
    re.IGNORECASE,
)
# A markdown-style bullet left inside running text.
BULLET = re.compile(r"(?:^|[.;] )- [A-Za-z\"]")
BRITISH = re.compile(
    r"\b(?:colour\w*|centres?|metres|millimetre|remodelled|labelled|modelled)\b"
)
# Honest one-word labels the code compares against; not prose. Strings with no
# space (ids, keys) are not prose either.
LABELS = {"unverified"}


def c_strings(path):
    """Every C string literal outside comments, adjacent literals joined."""
    text = (ROOT / path).read_text(encoding="utf-8")
    token = re.compile(
        r'/\*.*?\*/|//[^\n]*|("(?:\\.|[^"\\\n])*"(?:\s*"(?:\\.|[^"\\\n])*")*)',
        re.DOTALL,
    )
    for m in token.finditer(text):
        if m.group(1):
            parts = re.findall(r'"((?:\\.|[^"\\\n])*)"', m.group(1))
            yield re.sub(r"\\(.)", r"\1", "".join(parts))


def catalog_rows():
    with open(gen.OBJECTS_TSV, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def shown_strings():
    for path in HEADERS:
        for s in c_strings(path):
            yield path, s
    for row in catalog_rows():
        for col in SHOWN_COLUMNS:
            yield f"objects.tsv {row['id']} {col}", row[col]
    for conf in sorted(PRESETS.glob("*.conf")):
        for line in conf.read_text(encoding="utf-8").splitlines():
            if line.startswith(("name=", "description=", "sources=")):
                yield conf.name, line.split("=", 1)[1]


def problems(pattern):
    return sorted(
        {
            f"{where}: {s[:200]}"
            for where, s in shown_strings()
            if s not in LABELS and " " in s and pattern.search(s)
        }
    )


def test_no_authoring_notes():
    assert not problems(NOTE), "\n".join(problems(NOTE))


def test_no_bullet_fragments():
    assert not problems(BULLET), "\n".join(problems(BULLET))


def test_us_spelling():
    assert not problems(BRITISH), "\n".join(problems(BRITISH))


def test_nothing_cut_to_fit():
    """The generators clip over-long cells and end them with '...'."""
    cut = [f"{p}: {s}" for p in HEADERS[1:] for s in c_strings(p) if s.endswith("...")]
    assert not cut, "\n".join(cut)


def test_captions_fit_and_end_as_sentences():
    limit = gen.caption_max()
    captions = [(r["id"], gen.one_line(r["caption"])) for r in catalog_rows()]
    captions += [
        ("blackhole_objects.h", s)
        for s in re.findall(
            r'\.caption = ((?:"[^"\n]*"\s*)+)',
            (ROOT / HEADERS[0]).read_text(encoding="utf-8"),
        )
        for s in ["".join(re.findall(r'"([^"\n]*)"', s))]
    ]
    bad = [(i, c) for i, c in captions if len(c) > limit or not c.endswith(".")]
    assert not bad, bad


def test_every_caveat_reaches_the_screen_text():
    """about_text drops clauses that look like author notes. A catalog cell that
    still needs that filter holds text that is not public."""
    sources = gen.read_sources()
    lost = []
    for row in gen.read_catalog():
        about = gen.about_text(row, sources)
        for clause in gen.ascii_fold(row["caveats"]).replace("\n", ";").split(";"):
            clause = " ".join(clause.split())
            if clause and clause not in about:
                lost.append((row["id"], clause))
    assert not lost, lost


def test_data_screen_wrap_never_splits_a_word(tmp_path):
    """The last wrapped line makes room for "..." at a word boundary."""
    cc = shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    source = (ROOT / "src/blackhole_datapanel.c").read_text(encoding="utf-8")
    start = source.index("static int wrap_text(")
    body = source[start : source.index("\n}\n", start) + 3]
    text = "GRMHD simulations combined with observed ring asymmetry and jet power"
    program = tmp_path / "wrap.c"
    program.write_text(
        "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n"
        + body
        + "int main(int c, char **v) { char l[4][240]; (void)c;\n"
        "  int n = wrap_text(v[1], atoi(v[2]), l, atoi(v[3]));\n"
        "  for (int i = 0; i < n; i++) puts(l[i]);\n  return 0; }\n",
        encoding="utf-8",
    )
    exe = tmp_path / "wrap"
    subprocess.run([cc, "-o", str(exe), str(program)], check=True)
    words = set(text.split())
    for width in range(max(map(len, words)) + 3, len(text)):
        for lines in (1, 2, 3):
            out = subprocess.run(
                [str(exe), text, str(width), str(lines)],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.splitlines()
            for line in out:
                assert len(line) <= width, (width, line)
                assert line.removesuffix("..."), (width, lines, out)
                assert set(line.removesuffix("...").split()) <= words, (
                    width,
                    lines,
                    line,
                )
            joined = " ".join(out).removesuffix("...")
            assert text.startswith(joined), (width, lines, out)
            if joined != text:
                assert out[-1].endswith("..."), (width, lines, out)


def test_no_stray_spaces():
    bad = [
        f"{p}: {s!r}"
        for p in ["src/blackhole_enrichment_gen.h"]
        for s in c_strings(p)
        if " " in s.strip() and s != s.strip()
    ]
    assert not bad, "\n".join(bad)
