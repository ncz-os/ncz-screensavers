#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""bh_verify — compare repeated `meson test` runs of a bh branch against the release base.

`scripts/verify_bh_branch.sh` does the git and meson orchestration and leaves one
`meson test` JSON log per run on each side.  This module is the part that decides:

  * which tests differ between the runs of one side  (flaky)
  * which tests fail on the merged tree in ALL runs but not on the base (regressions)
  * which tests failed on the base in all runs and pass merged (fixed)
  * whether the branch is `mergeable`

The rules are the brief's: four runs, a branch is mergeable when every run is
either green or identical to the measured baseline failure set, and there is no
regression.  A test that changes its result between runs is never mergeable: it
cannot be shown to be baseline-identical.

Exit codes: 0 mergeable, 1 not mergeable, 2 harness/usage error.

Usage:
  bh_verify.py compare --merged-dir DIR --baseline-dir DIR \
      --branch bh/x-rebased-20261030 --base release/0.8.19-20261029 \
      [--json OUT] [--expect-baseline-failures 14]
  bh_verify.py parse FILE        # one testlog, as JSON
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

PASS = "pass"
FAIL = "fail"
SKIP = "skip"
XFAIL = "xfail"
XPASS = "xpass"
TIMEOUT = "timeout"
ERROR = "error"
INTERRUPT = "interrupt"

BAD = frozenset({FAIL, TIMEOUT, ERROR, XPASS, INTERRUPT})

_RESULT_MAP = {
    "OK": PASS,
    "PASS": PASS,
    "FAIL": FAIL,
    "SKIP": SKIP,
    "EXPECTEDFAIL": XFAIL,
    "UNEXPECTEDPASS": XPASS,
    "TIMEOUT": TIMEOUT,
    "ERROR": ERROR,
    "INTERRUPT": INTERRUPT,
}

# Fallback for when the JSON log is missing: meson's console summary lines,
# " 12/58 ncz_options            OK              0.05s".
_STDOUT_LINE = re.compile(
    r"^\s*\d+/\d+\s+(?P<name>.+?)\s+(?P<result>OK|FAIL|SKIP|TIMEOUT|EXPECTEDFAIL|UNEXPECTEDPASS|ERROR|INTERRUPT|IGNORED)\s+\d+(?:\.\d+)?s",
    re.MULTILINE,
)


class HarnessError(RuntimeError):
    """The inputs are not usable: a missing or unreadable run, or an empty one."""


def _map_result(raw: object) -> str:
    text = str(raw).strip().upper()
    return _RESULT_MAP.get(text, text.lower())


def parse_testlog(text: str) -> dict[str, str]:
    """One meson testlog JSON document -> ``{test name: normalised result}``."""
    try:
        data = json.loads(text)
    except ValueError as exc:
        try:
            data = [json.loads(line) for line in text.splitlines() if line.strip()]
        except ValueError:
            raise HarnessError(f"testlog is not JSON: {exc}") from exc
        if not data or not all(isinstance(entry, dict) for entry in data):
            raise HarnessError("expected one test object per line") from exc
    if isinstance(data, dict):
        data = data.get("tests", [data])
    if not isinstance(data, list):
        raise HarnessError("testlog is not a list of test entries")
    results: dict[str, str] = {}
    for entry in data:
        if not isinstance(entry, dict):
            continue
        name = entry.get("name") or entry.get("test")
        result = entry.get("result")
        if name is None or result is None:
            continue
        results[str(name)] = _map_result(result)
    return results


def parse_stdout(text: str) -> dict[str, str]:
    """Fallback parser for the console summary of ``meson test``."""
    return {match.group("name").strip(): _map_result(match.group("result")) for match in _STDOUT_LINE.finditer(text)}


def read_run(path: Path) -> dict[str, str]:
    """Read one run: the JSON testlog if present, else its console log beside it."""
    json_path = Path(path)
    if json_path.suffix != ".json":
        json_path = json_path.with_suffix(".json")
    if json_path.is_file():
        results = parse_testlog(json_path.read_text(encoding="utf-8", errors="replace"))
    else:
        console = json_path.with_suffix(".log")
        if not console.is_file():
            raise HarnessError(f"no testlog for run {json_path.name} (looked for {json_path} and {console})")
        results = parse_stdout(console.read_text(encoding="utf-8", errors="replace"))
    if not results:
        raise HarnessError(f"run {json_path.name} recorded no test results")
    return results


def read_runs(directory: Path, runs: int | None = None) -> list[dict[str, str]]:
    """One input per run, preferring JSON over the console log."""
    directory = Path(directory)
    if not directory.is_dir():
        raise HarnessError(f"no run directory at {directory}")
    files = sorted({path.with_suffix(".json") for ext in ("json", "log")
                    for path in directory.glob(f"run*.{ext}")})
    if runs is not None and len(files) != runs:
        raise HarnessError(f"{directory} holds {len(files)} run logs, expected {runs}")
    if not files:
        raise HarnessError(f"no run logs in {directory}")
    return [read_run(path) for path in files]


def _statuses(runs: list[dict[str, str]], name: str) -> list[str]:
    """The test's status in every run; a test absent from a run is an ``error``."""
    return [run.get(name, ERROR) for run in runs]


def _all(runs: list[dict[str, str]], name: str, statuses: frozenset[str]) -> bool:
    return all(status in statuses for status in _statuses(runs, name))


def _fails_every_run(runs: list[dict[str, str]], name: str) -> bool:
    """True only for a test that is PRESENT in every run and bad in every one.

    A test the baseline never ran (a new test on the branch) is not a baseline
    failure, even though it is absent from every baseline log.
    """
    return all(name in run for run in runs) and _all(runs, name, BAD)


def _any(runs: list[dict[str, str]], name: str, statuses: frozenset[str]) -> bool:
    return any(status in statuses for status in _statuses(runs, name))


def compare(
    merged_runs: list[dict[str, str]],
    baseline_runs: list[dict[str, str]],
    *,
    branch: str,
    base: str,
    expect_baseline_failures: int | None = None,
) -> dict:
    """The verdict document described by the brief.

    ``regressions`` are tests that fail on the merged tree in every run and are
    not a baseline failure (a test that fails on the base in every run is the
    known GPU-environment baseline and is not this branch's problem).
    """
    if not merged_runs or not baseline_runs:
        raise HarnessError("both sides need at least one run")
    if len(merged_runs) != len(baseline_runs):
        raise HarnessError(f"run counts differ: {len(merged_runs)} merged vs {len(baseline_runs)} baseline")

    names = sorted({name for run in [*merged_runs, *baseline_runs] for name in run})
    runs = len(merged_runs)

    flaky = [name for name in names if len(set(_statuses(merged_runs, name))) > 1]
    baseline_flaky = [name for name in names if len(set(_statuses(baseline_runs, name))) > 1]

    merged_failures = [name for name in names if _all(merged_runs, name, BAD)]
    baseline_failures = [name for name in names if _fails_every_run(baseline_runs, name)]

    regressions = [name for name in names if _all(merged_runs, name, BAD) and not _fails_every_run(baseline_runs, name)]
    fixed = [name for name in names if _fails_every_run(baseline_runs, name) and _all(merged_runs, name, frozenset({PASS}))]

    # A test that passes on the base but fails in SOME merged run is also a
    # regression even when it is not in every run — it is reported separately so
    # the "in all four" definition stays exact.
    intermittent = [
        name
        for name in names
        if not _all(merged_runs, name, BAD)
        and _any(merged_runs, name, BAD)
        and _all(baseline_runs, name, frozenset({PASS}))
    ]

    mergeable = not regressions and not flaky and not intermittent

    verdict = {
        "branch": branch,
        "base": base,
        "runs": runs,
        "flaky": flaky,
        "regressions": regressions,
        "fixed": fixed,
        "exit": 0 if mergeable else 1,
        "verdict": "mergeable" if mergeable else "not_mergeable",
        "intermittent": intermittent,
        "merged_failures": merged_failures,
        "baseline_failures": baseline_failures,
        "baseline_flaky": baseline_flaky,
    }
    if expect_baseline_failures is not None:
        verdict["baseline_failure_count"] = len(baseline_failures)
        verdict["baseline_failure_count_matches"] = len(baseline_failures) == expect_baseline_failures
    return verdict


def cmd_compare(args: argparse.Namespace) -> int:
    merged = read_runs(args.merged_dir, args.runs)
    baseline = read_runs(args.baseline_dir, args.runs)
    verdict = compare(
        merged,
        baseline,
        branch=args.branch,
        base=args.base,
        expect_baseline_failures=args.expect_baseline_failures,
    )
    payload = json.dumps(verdict, indent=2, sort_keys=True) + "\n"
    if args.json:
        Path(args.json).parent.mkdir(parents=True, exist_ok=True)
        Path(args.json).write_text(payload, encoding="utf-8")
    sys.stdout.write(payload)
    return int(verdict["exit"])


def cmd_parse(args: argparse.Namespace) -> int:
    results = read_run(Path(args.file))
    sys.stdout.write(json.dumps(results, indent=2, sort_keys=True) + "\n")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="bh_verify", description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)

    compare_cmd = sub.add_parser("compare", help="compare merged runs against baseline runs")
    compare_cmd.add_argument("--merged-dir", required=True, help="directory holding the merged run*.json logs")
    compare_cmd.add_argument("--baseline-dir", required=True, help="directory holding the baseline run*.json logs")
    compare_cmd.add_argument("--branch", required=True)
    compare_cmd.add_argument("--base", required=True)
    compare_cmd.add_argument("--runs", type=int, default=None, help="required number of runs per side")
    compare_cmd.add_argument("--json", default=None, help="write the verdict here as well as stdout")
    compare_cmd.add_argument(
        "--expect-baseline-failures",
        type=int,
        default=None,
        help="warn (in the document) when the measured baseline failure count differs (known: 14)",
    )
    compare_cmd.set_defaults(func=cmd_compare)

    parse_cmd = sub.add_parser("parse", help="print one testlog as JSON")
    parse_cmd.add_argument("file")
    parse_cmd.set_defaults(func=cmd_parse)
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        return int(args.func(args))
    except (HarnessError, OSError) as exc:
        sys.stderr.write(f"bh_verify: {exc}\n")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
