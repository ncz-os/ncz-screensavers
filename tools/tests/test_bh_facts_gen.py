# SPDX-License-Identifier: Apache-2.0
"""tools/bh_facts_gen.py: every fact carries a well-formed https source, raw ids
are unique across input files, and the generator reads UTF-8 regardless of locale."""

import os
import pathlib
import subprocess
import sys

import pytest

TOOLS = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import bh_facts_gen as gen

GOOD = "https://arxiv.org/abs/1602.03837"
TEXT = "A fact that is long enough to pass the length check."


def make_root(
    tmp_path, files, caption="A caption that is long enough to pass the check."
):
    (tmp_path / "data").mkdir()
    (tmp_path / "src").mkdir()
    for name, rows in files.items():
        lines = ["id\ttext\tsource"] + ["\t".join(r) for r in rows]
        (tmp_path / "data" / name).write_text("\n".join(lines) + "\n", encoding="utf-8")
    (tmp_path / "data" / "blackhole-objects.tsv").write_text(
        f"id\tcaption\nobj\t{caption}\n", encoding="utf-8"
    )
    return tmp_path


def test_shipped_data_passes_and_header_is_current():
    assert gen.main(["--check"]) == 0


def test_shipped_sources_are_all_https():
    for path in sorted((gen.ROOT / "data").glob("blackhole-facts-*.tsv")):
        for line in path.read_text(encoding="utf-8").splitlines()[1:]:
            source = line.split("\t")[2]
            assert gen.source_error(source) is None, (path.name, line)


@pytest.mark.parametrize(
    "source",
    [
        "",
        "arXiv:1602.03837",
        "doi:10.1088/0264-9381/32/6/065001",
        "Michell 1784, Phil. Trans. R. Soc. 74",
        "http://arxiv.org/abs/1602.03837",
        "https://",
        "https://nodots/abs/1",
        "https://arxiv.org/abs/1602 03837",
        "see https://arxiv.org/abs/1602.03837",
    ],
)
def test_bad_sources_rejected(tmp_path, source):
    root = make_root(tmp_path, {"blackhole-facts-general.tsv": [("a", TEXT, source)]})
    with pytest.raises(SystemExit, match="https URL"):
        gen.rows(root)
    with pytest.raises(SystemExit):
        gen.main(["--check"], root)


def test_missing_source_column_rejected(tmp_path):
    root = make_root(tmp_path, {})
    (root / "data" / "blackhole-facts-general.tsv").write_text(
        f"id\ttext\na\t{TEXT}\n", encoding="utf-8"
    )
    with pytest.raises(SystemExit, match="https URL"):
        gen.rows(root)


def test_good_source_accepted(tmp_path):
    root = make_root(tmp_path, {"blackhole-facts-general.tsv": [("a", TEXT, GOOD)]})
    assert ("g-a", TEXT) in gen.rows(root)


def test_raw_id_duplicate_across_files_rejected(tmp_path):
    root = make_root(
        tmp_path,
        {
            "blackhole-facts-general.tsv": [("same", TEXT, GOOD)],
            "blackhole-facts-culture.tsv": [("same", TEXT + " Again.", GOOD)],
        },
    )
    with pytest.raises(SystemExit, match="duplicate fact id same"):
        gen.rows(root)


def test_utf8_data_reads_under_c_locale(tmp_path):
    root = make_root(
        tmp_path,
        {
            "blackhole-facts-general.tsv": [
                ("a", "Kerr found it – in 1963, a spinning solution.", GOOD)
            ]
        },
        caption="A caption with an en dash – that is long enough.",
    )
    code = (
        f"import sys, pathlib; sys.path.insert(0, {str(TOOLS)!r}); import bh_facts_gen as g; "
        f"r = g.rows(pathlib.Path({str(root)!r})); print(len(r))"
    )
    env = dict(
        os.environ, LC_ALL="C", LANG="C", PYTHONUTF8="0", PYTHONCOERCECLOCALE="0"
    )
    done = subprocess.run(
        [sys.executable, "-c", code],
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )
    assert done.returncode == 0, done.stderr
    assert done.stdout.strip() == "2"


# ---- review round 2: URL validation ----


@pytest.mark.parametrize(
    "source",
    [
        "https://example..org/ref",
        "https://.example.org/",
        "https://example.org./",
        "https://-bad.example.org/",
        "https://example.org:99999/ref",
        "https://example.org:0/ref",
        "https://example.org:/ref",
        "https://user@example.org/ref",
        "https://example.org/" + "a" * 2100,
        "https://example.org/ref ",
        " https://example.org/ref",
        "https://example.org/a\tb",
        "https://exa mple.org/",
        "https://example.org/\u00e9",
        "https://example.123/ref",
        "https://" + "a" * 64 + ".org/",
        "https://example.org/a<b>",
    ],
)
def test_malformed_urls_rejected(source):
    assert gen.source_error(source) is not None, source


@pytest.mark.parametrize(
    "source",
    [
        "https://example.org?q=r",
        "https://example.org#frag",
        "https://example.org:8443/ref?q=r#f",
        "https://sub.example.co.uk/a/b",
        "https://arxiv.org/abs/gr-qc/0509025",
        "https://doi.org/10.1088/0264-9381/32/6/065001",
        "https://" + "a" * 63 + ".org/",
    ],
)
def test_wellformed_urls_accepted(source):
    assert gen.source_error(source) is None, source


def test_source_cell_with_surrounding_white_space_is_rejected(tmp_path):
    root = make_root(
        tmp_path, {"blackhole-facts-general.tsv": [("a", TEXT, GOOD + " ")]}
    )
    with pytest.raises(SystemExit, match="https URL"):
        gen.rows(root)


def test_overlong_url_is_rejected_in_a_row(tmp_path):
    root = make_root(
        tmp_path,
        {
            "blackhole-facts-general.tsv": [
                ("a", TEXT, "https://example.org/" + "x" * 20000)
            ]
        },
    )
    with pytest.raises(SystemExit, match="https URL"):
        gen.rows(root)


# ---- review round 3: strict URL grammar, no echo of the submitted URL ----


@pytest.mark.parametrize(
    "source",
    [
        "https://example.org/a%zz",
        "https://example.org/a%2",
        "https://example.org/a%",
        "https://example.org/{id}",
        "https://example.org/a}b",
        "https://example.org/a|b",
        "https://example.org/a^b",
        "https://example.org/a`b",
        "https://example.org?q=%G1",
        "https://example.org#f{",
        "https://[::1]/ref",
        "https://[example.org]/ref",
        "https://[2001:db8::1]:8443/ref",
        "https://exa%6Dple.org/ref",
        "https://example.org:80a/ref",
    ],
)
def test_round3_malformed_urls_rejected(source):
    assert gen.source_error(source) is not None, source


@pytest.mark.parametrize(
    "source",
    [
        "https://example.org/a%2Fb",
        "https://example.org/a%7e",
        "https://example.org/a(b)!$&'*+,;=:@",
        "https://example.org/p?q=a/b?c#f/g?h",
    ],
)
def test_round3_rfc3986_characters_accepted(source):
    assert gen.source_error(source) is None, source


def test_rejected_url_with_user_info_is_not_echoed(tmp_path):
    marker = "probe-userinfo-value"
    url = f"https://user:{marker}@example.org/ref"
    root = make_root(tmp_path, {"blackhole-facts-general.tsv": [("row1", TEXT, url)]})
    with pytest.raises(SystemExit) as exc:
        gen.rows(root)
    msg = str(exc.value)
    assert (
        marker not in msg
        and "example.org" not in msg
        and "https://" not in msg.replace("https URL", "")
    )
    assert "blackhole-facts-general.tsv" in msg and "row1" in msg and "user info" in msg


# ---- review round 4: the scheme is case-insensitive (RFC 3986) ----


@pytest.mark.parametrize(
    "source",
    [
        "hTTpS://example.org/ref",
        "HTTPS://arxiv.org/abs/1602.03837",
        "Https://example.org:8443/a?q#f",
    ],
)
def test_mixed_case_scheme_accepted(source):
    assert gen.source_error(source) is None, source


@pytest.mark.parametrize(
    "source,reason",
    [
        ("hTTpS://user@example.org/ref", "has user info"),
        ("HTTPS://[::1]/ref", "bracketed host not allowed"),
        ("hTTpS://example.org/a%zz", "malformed percent escape"),
        ("HTTP://example.org/ref", "not https"),
        ("hTTp://example.org/ref", "not https"),
    ],
)
def test_mixed_case_scheme_keeps_specific_diagnostics(source, reason):
    assert gen.source_error(source) == reason
