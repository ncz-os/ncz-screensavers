#!/usr/bin/env python3
"""Build src/blackhole_facts.h from the data/blackhole-facts-*.tsv files and the object catalog captions.

usage: bh_facts_gen.py [--check]
"""

import csv
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TRANSLIT = {"ʻ": "'", "ō": "o", "ā": "a", "’": "'", "–": "-", "—": "-"}
MAX_LEN = 170
SOURCE_MAX = 2048
LABEL_RE = re.compile(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\Z")
TLD_RE = re.compile(r"[A-Za-z]{2,63}\Z")
# RFC 3986: the scheme is case-insensitive; authority is DNS host plus an optional decimal port (no user info,
# no IP-literal brackets); path, query and fragment use pchar = unreserved /
# pct-encoded (%XX hex) / sub-delims / ":" / "@", plus "/" and, after the
# path, "?". Raw braces, backslashes, quotes, "<", ">", "|", "^", "`" and a
# bare "%" are not in the set.
_PCHAR = r"(?:[A-Za-z0-9\-._~!$&'()*+,;=:@]|%[0-9A-Fa-f]{2})"
URL_RE = re.compile(
    r"(?i:https)://(?P<host>[A-Za-z0-9.\-]+)(?::(?P<port>[0-9]+))?"
    rf"(?P<path>(?:/(?:{_PCHAR}|/)*)?)"
    rf"(?:\?(?:{_PCHAR}|[/?])*)?"
    rf"(?:#(?:{_PCHAR}|[/?])*)?"
)


def source_error(source):
    """Why a source cell is not one well-formed https URL, or None.

    The cell must be printable ASCII without any white space (also none at its
    ends), at most SOURCE_MAX characters, https with a DNS-shaped host (dotted
    labels of 1..63 letters, digits and inner hyphens, an alphabetic final
    label), no user info, an optional port in 1..65535, then an optional path,
    query or fragment that starts right after the authority."""
    if not source:
        return "empty"
    if len(source) > SOURCE_MAX:
        return f"longer than {SOURCE_MAX} characters"
    if any(not 0x21 <= ord(c) <= 0x7E for c in source):
        return "contains white space, a control or a non-ASCII character"
    if "\\" in source or "<" in source or ">" in source or '"' in source:
        return "contains a character not allowed in a URL"
    match = URL_RE.fullmatch(source)
    if not match:
        if source[: len("https://")].lower() != "https://":
            return "not https"
        rest = source[len("https://") :]
        authority = re.split(r"[/?#]", rest, maxsplit=1)[0]
        if "@" in authority:
            return "has user info"
        if "[" in authority or "]" in authority:
            return "bracketed host not allowed"
        if "%" in authority:
            return "percent escape in host"
        if re.search(r"%(?![0-9A-Fa-f]{2})", rest):
            return "malformed percent escape"
        return "host or URL characters outside the allowed grammar"
    host, port = match.group("host"), match.group("port")
    labels = host.split(".")
    if len(labels) < 2 or not all(LABEL_RE.match(x) for x in labels):
        return "host is not a dotted DNS name"
    if not TLD_RE.match(labels[-1]):
        return "host does not end in an alphabetic label"
    if len(host) > 253:
        return "host too long"
    if port is not None and not 1 <= int(port) <= 65535:
        return "port out of range"
    return None


def check_source(where, source):
    reason = source_error(source or "")
    if reason:
        raise SystemExit(f"{where}: source is not a well-formed https URL ({reason})")
    return source


def clean(text):
    for k, v in TRANSLIT.items():
        text = text.replace(k, v)
    text = " ".join(text.split())
    bad = [c for c in text if ord(c) < 32 or ord(c) > 126]
    if bad:
        raise SystemExit(f"non-ascii character in fact: {''.join(bad)!r}")
    if len(text) > MAX_LEN:
        raise SystemExit(f"fact too long ({len(text)}): {text}")
    return text


def rows(root=ROOT):
    out, seen, raw = [], set(), {}
    for path in sorted((root / "data").glob("blackhole-facts-*.tsv")):
        stem = path.stem[len("blackhole-facts-") :]
        prefix = (
            "g-"
            if stem == "general"
            else "x-"
            if stem == "cosmos"
            else "f-" + stem + "-"
        )
        with open(path, newline="", encoding="utf-8") as f:
            for r in csv.DictReader(f, delimiter="\t"):
                if not (r.get("id") and r.get("text")):
                    raise SystemExit(f"{path.name}: row without id or text")
                rid = r["id"].strip()
                check_source(f"{path.name}: {rid}", r.get("source"))
                # Raw ids must be unique across the input files, not only after the
                # per-file prefix is added.
                if rid in raw:
                    raise SystemExit(
                        f"duplicate fact id {rid} in {raw[rid]} and {path.name}"
                    )
                raw[rid] = path.name
                out.append((prefix + rid, clean(r["text"])))
    with open(root / "data/blackhole-objects.tsv", newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f, delimiter="\t")
        for col in ("id", "caption"):
            if col not in (reader.fieldnames or []):
                raise SystemExit(f"data/blackhole-objects.tsv has no {col} column")
        for r in reader:
            if r["caption"].strip():
                out.append(("o-" + r["id"], clean(r["caption"])))
    for i, _ in out:
        if i in seen:
            raise SystemExit("duplicate fact id " + i)
        seen.add(i)
    return out


def render(root=ROOT):
    lines = [
        "/* SPDX-License-Identifier: Apache-2.0 */",
        "/* Generated by tools/bh_facts_gen.py from data/blackhole-facts-*.tsv and",
        " * data/blackhole-objects.tsv. Do not edit. */",
        "#ifndef BLACKHOLE_FACTS_H",
        "#define BLACKHOLE_FACTS_H",
        "",
        "typedef struct { const char *id, *text; } bh_fact;",
        "",
        "static const bh_fact bh_facts[] = {",
    ]
    for i, t in rows(root):
        escaped = t.replace("\\", "\\\\").replace('"', '\\"')
        lines.append(f'    {{"{i}", "{escaped}"}},')
    lines += [
        "};",
        "",
        "#define BH_FACT_COUNT (sizeof bh_facts / sizeof bh_facts[0])",
        "",
        "#endif",
        "",
    ]
    return "\n".join(lines)


def main(argv, root=ROOT):
    out = root / "src/blackhole_facts.h"
    text = render(root)
    if "--check" in argv:
        return 0 if out.exists() and out.read_text(encoding="utf-8") == text else 1
    out.write_text(text, encoding="utf-8")
    print("wrote", out, sum(1 for _ in rows(root)), "facts")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
