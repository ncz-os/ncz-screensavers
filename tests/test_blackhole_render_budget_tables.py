#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The Black Hole render-budget tables exist in three places that must agree.

  * src/gles3_blackhole.c: bh_scene_cost() and the BH_GPU_SCORES[] array (the
    C saver's own copy, always compiled in);
  * data/blackhole-scene-cost.tsv: the shared table both the C saver and the
    lock-screen feed read;
  * launcher/ncz-screensaver-feed: BH_SCENE_COST and BH_GPU_SCORE, the feed's
    fallback literals for a checkout without the data file.

A drift between any two of them silently changes the per-scene render budget,
so this test fails on any difference: a missing or extra entry, or a changed
value.

Run: python3 tests/test_blackhole_render_budget_tables.py
"""
import ast
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCENE_C = ROOT / "src" / "gles3_blackhole.c"
TABLE = ROOT / "data" / "blackhole-scene-cost.tsv"
FEED = ROOT / "launcher" / "ncz-screensaver-feed"

failed = 0


def check(name, cond, detail=""):
    global failed
    print(("  PASS: " if cond else "  FAIL: ") + name + (f" ({detail})" if detail and not cond else ""))
    if not cond:
        failed += 1


# A C floating literal as the tables spell it: decimal, optional exponent.
NUM = r"[0-9.]+(?:[eE][+-]?[0-9]+)?"


# C is whitespace-insensitive: brace placement, spacing around `*`, `=` and
# `,`, and line breaks inside a table are all free to change without altering
# the data. These helpers locate a brace-delimited table by name and walk its
# braces, so reformatting the C source never breaks the test.
PAIR = r'\{\s*"([^"]+)"\s*,\s*(' + NUM + r')\s*\}'


def brace_block(text, start):
    """The text between the first '{' at or after `start` and its matching
    '}', honoring nested braces and skipping string and character literals."""
    i = text.index("{", start)
    depth, begin, k = 0, i + 1, i
    while k < len(text):
        ch = text[k]
        if ch == '"' or ch == "'":
            quote = ch
            k += 1
            while k < len(text) and text[k] != quote:
                k += 2 if text[k] == "\\" else 1
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[begin:k]
        k += 1
    raise SystemExit("unbalanced braces in src/gles3_blackhole.c")


def find_definition(text, pattern):
    """Offset of the definition matching `pattern` (a regex that ends at the
    '{' or just before it), raising SystemExit when absent."""
    m = re.search(pattern, text)
    if not m:
        raise SystemExit(f"not found in src/gles3_blackhole.c: {pattern}")
    return m.start()


def c_pair_values(body):
    """{name: float} for every {"name", number} initializer in `body`."""
    return {name: float(value) for name, value in re.findall(PAIR, body)}


def parse_c_scene_cost(text):
    """bh_scene_cost(): the scene cost table literal."""
    start = find_definition(text, r"\bbh_scene_cost\s*\(\s*const\s+char\s*\*\s*\w+\s*\)")
    return c_pair_values(brace_block(text, start))


def parse_c_gpu_scores(text):
    """BH_GPU_SCORES: the GPU score table literal."""
    start = find_definition(text, r"\bBH_GPU_SCORES\s*\[\s*\]\s*=")
    return c_pair_values(brace_block(text, start))


def parse_shared_table(path):
    """(scene_costs, gpu_scores) from a kind<TAB>name<TAB>value table."""
    costs, scores = {}, {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 3:
            raise SystemExit(f"malformed line in {path}: {line!r}")
        kind, name, raw = parts[0].strip(), parts[1].strip(), parts[2].strip()
        if kind == "scene-cost":
            costs[name] = float(raw)
        elif kind == "gpu-score":
            scores[name] = float(raw)
        else:
            raise SystemExit(f"unknown kind in {path}: {line!r}")
    return costs, scores


def parse_feed_literals(path):
    """(BH_SCENE_COST, BH_GPU_SCORE) dict literals from the feed, read without
    importing it (the module loads the launcher at import time)."""
    tree = ast.parse(path.read_text(encoding="utf-8"))
    found = {}
    for node in tree.body:
        if not isinstance(node, ast.Assign) or len(node.targets) != 1:
            continue
        name = getattr(node.targets[0], "id", None)
        if name in ("BH_SCENE_COST", "BH_GPU_SCORE"):
            found[name] = ast.literal_eval(node.value)
    for name in ("BH_SCENE_COST", "BH_GPU_SCORE"):
        if name not in found:
            raise SystemExit(f"{name} not found in {path}")
    return found["BH_SCENE_COST"], found["BH_GPU_SCORE"]


def values_equal(a, b):
    return a.keys() == b.keys() and all(abs(a[k] - b[k]) < 1e-12 for k in a)


def describe(a, b):
    missing = sorted(set(a) - set(b))
    extra = sorted(set(b) - set(a))
    changed = sorted(k for k in set(a) & set(b) if abs(a[k] - b[k]) >= 1e-12)
    bits = []
    if missing:
        bits.append(f"missing {missing[:6]}")
    if extra:
        bits.append(f"extra {extra[:6]}")
    if changed:
        bits.append("changed " + ", ".join(f"{k}: {a[k]} != {b[k]}" for k in changed[:6]))
    return "; ".join(bits)


def main():
    print("== C numeric literals: scientific notation parses in full ==")
    # A C table entry may be written 1.2e-3 or 3E4; the parsers must keep the
    # exponent rather than truncating at the mantissa.
    for literal, want in (("1.2e-3", 1.2e-3), ("3E4", 3e4), ("1e+5", 1e5),
                          (".5", 0.5), ("100.", 100.0), ("0", 0.0)):
        fake = 'static double bh_scene_cost(const char*scene){\n {"x",%s},{NULL,0}\n}' % literal
        got = parse_c_scene_cost(fake)
        check(f"scene cost literal {literal} -> {want}", got.get("x") == want, repr(got))
        fake = 'BH_GPU_SCORES[]={\n {"x",%s},{NULL,0}}' % literal
        got = parse_c_gpu_scores(fake)
        check(f"gpu score literal {literal} -> {want}", got.get("x") == want, repr(got))

    print("== C formatting changes do not break the table locators ==")
    # The same data, spelled with the whitespace and brace placement a C formatter
    # is free to choose: spaces around * and =, indent, line breaks inside the
    # table, and the closing brace on its own line or beside the last entry.
    SCENE_SPELLINGS = [
        # compact, as the tree writes it today
        'static double bh_scene_cost(const char*scene){\n static const struct{const char*n;double k;}t[]={{"x",12.},{"y",1.2e-3},{NULL,0}};\n}',
        # spaced pointer and paren
        'static double bh_scene_cost(const char *scene) {\n static const struct{const char*n;double k;}t[] = {\n  {"x", 12.}, {\n   "y", 1.2e-3}, {NULL, 0}\n };\n}',
        # closing brace of the function on the last code line, no trailing newline
        'static double bh_scene_cost (const char * scene) {\n t[]={{"x",12.},{"y",1.2e-3} }; }',
    ]
    for n, spelling in enumerate(SCENE_SPELLINGS, 1):
        got = parse_c_scene_cost(spelling)
        check(f"scene table spelling {n} parses",
              got == {"x": 12.0, "y": 1.2e-3}, repr(got))

    GPU_SPELLINGS = [
        'typedef struct{const char*name;double score;}BhGpuScore;\nstatic const BhGpuScore BH_GPU_SCORES[]={\n {"x",1.5},{"y",.01},{NULL,0}\n};',
        'typedef struct{const char*name;double score;}BhGpuScore;\nstatic const BhGpuScore BH_GPU_SCORES [ ] = {\n  { "x" , 1.5 },\n  { "y" , .01 }, { NULL , 0 } };',
        'BhGpuScore BH_GPU_SCORES[ ]={\n {"x",1.5}, {"y",.01}, {NULL,0}};',
    ]
    for n, spelling in enumerate(GPU_SPELLINGS, 1):
        got = parse_c_gpu_scores(spelling)
        check(f"gpu score table spelling {n} parses",
              got == {"x": 1.5, "y": 0.01}, repr(got))
    # a nested brace inside the table must not end the walk early
    check("braces inside a table entry are balanced",
          parse_c_gpu_scores(
              'BH_GPU_SCORES[]={{nested,{"x",1.5}},{"y",.01},{NULL,0}}')
          == {"x": 1.5, "y": 0.01})

    c_text = SCENE_C.read_text(encoding="utf-8")
    c_costs = parse_c_scene_cost(c_text)
    c_scores = parse_c_gpu_scores(c_text)
    table_costs, table_scores = parse_shared_table(TABLE)
    feed_costs, feed_scores = parse_feed_literals(FEED)

    print("== shared table matches the C saver ==")
    check("data/blackhole-scene-cost.tsv has the C scene costs",
          values_equal(c_costs, table_costs), describe(c_costs, table_costs))
    check("data/blackhole-scene-cost.tsv has the C GPU scores",
          values_equal(c_scores, table_scores), describe(c_scores, table_scores))

    print("== the feed fallback literals match the C saver ==")
    check("ncz-screensaver-feed BH_SCENE_COST matches the C table",
          values_equal(c_costs, feed_costs), describe(c_costs, feed_costs))
    check("ncz-screensaver-feed BH_GPU_SCORE matches the C table",
          values_equal(c_scores, feed_scores), describe(c_scores, feed_scores))

    print("== the feed reads the shared table ==")
    feed_text = FEED.read_text(encoding="utf-8")
    check("the feed names the shared table path",
          "data/blackhole-scene-cost.tsv" in feed_text)
    check("the feed loads the shared table at runtime",
          "def load_budget_tables(" in feed_text
          and "def budget_tables(" in feed_text
          and "gpu_score_table()" in feed_text
          and "scene_cost_table()" in feed_text)

    print("")
    print("== RESULT: %s ==" % ("FAIL" if failed else "PASS"))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
