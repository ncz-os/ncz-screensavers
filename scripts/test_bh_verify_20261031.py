#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Tests for scripts/bh_verify.py — the comparison logic only, on fake result files.

No meson, no clone, no GPU: every case is four small ``runN.json`` files written
into a temporary directory, which is exactly the shape the shell harness leaves
behind. Run with ``python3 scripts/test_bh_verify_20261031.py`` or
``python3 -m unittest discover -s scripts -p 'test_*.py'``.
"""

from __future__ import annotations

import contextlib
import io
import json
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import bh_verify as bv

BASE = "release/0.8.19-20261029"
BRANCH = "bh/corona-rebased-20261030"


def log(results: dict[str, str]) -> list[dict]:
    """One fake meson testlog document."""
    return [{"name": name, "result": result} for name, result in results.items()]


def write_runs(directory: pathlib.Path, runs: list[dict[str, str]]) -> pathlib.Path:
    directory.mkdir(parents=True, exist_ok=True)
    for index, results in enumerate(runs, start=1):
        (directory / f"run{index}.json").write_text(json.dumps(log(results)), encoding="utf-8")
    return directory


def repeated(results: dict[str, str], runs: int = 4) -> list[dict[str, str]]:
    return [dict(results) for _ in range(runs)]


class ParseTests(unittest.TestCase):
    def test_meson_result_names_are_normalised(self):
        results = bv.parse_testlog(
            json.dumps(log({"a": "OK", "b": "FAIL", "c": "SKIP", "d": "TIMEOUT", "e": "EXPECTEDFAIL", "f": "ERROR"}))
        )
        self.assertEqual(
            results, {"a": "pass", "b": "fail", "c": "skip", "d": "timeout", "e": "xfail", "f": "error"}
        )

    def test_a_document_wrapped_in_a_tests_key_is_accepted(self):
        self.assertEqual(bv.parse_testlog(json.dumps({"tests": log({"a": "OK"})})), {"a": "pass"})

    def test_meson_json_lines_and_single_row(self):
        rows = [json.dumps(row) for row in log({"first": "OK", "second": "FAIL"})]
        self.assertEqual(bv.parse_testlog(rows[0]), {"first": "pass"})
        self.assertEqual(bv.parse_testlog("\n".join(rows)), {"first": "pass", "second": "fail"})
        with self.assertRaises(bv.HarnessError):
            bv.parse_testlog(rows[0] + "\n" + rows[1][:-1])

    def test_run_discovery_counts_console_only_runs_once(self):
        with tempfile.TemporaryDirectory() as td:
            directory = pathlib.Path(td)
            (directory / "run1.json").write_text(json.dumps(log({"a": "OK"})))
            for n in (1, 2):
                (directory / f"run{n}.log").write_text("1/1 a INTERRUPT 0.01s\n")
            self.assertEqual(bv.read_runs(directory, 2), [{"a": "pass"}, {"a": "interrupt"}])

    def test_incomplete_entries_are_skipped(self):
        text = json.dumps([{"name": "a", "result": "OK"}, {"name": "b"}, {"result": "FAIL"}, "junk"])
        self.assertEqual(bv.parse_testlog(text), {"a": "pass"})

    def test_non_json_is_a_harness_error(self):
        with self.assertRaises(bv.HarnessError):
            bv.parse_testlog("{not json")

    def test_the_console_summary_is_a_fallback(self):
        console = (
            " 1/58 ncz_options                        OK              0.05s\n"
            " 2/58 blackhole-options-doc             FAIL            1.20s\n"
            " 3/58 harness_cfg                       SKIP            0.00s\n"
            "\nOk: 1\n"
        )
        self.assertEqual(bv.parse_stdout(console), {"ncz_options": "pass", "blackhole-options-doc": "fail", "harness_cfg": "skip"})

    def test_a_run_without_a_json_log_uses_its_console_log(self):
        with tempfile.TemporaryDirectory() as td:
            path = pathlib.Path(td) / "run1.json"
            path.with_suffix(".log").write_text(" 1/2 ncz_options   OK   0.05s\n", encoding="utf-8")
            self.assertEqual(bv.read_run(path), {"ncz_options": "pass"})

    def test_a_missing_run_is_a_harness_error(self):
        with tempfile.TemporaryDirectory() as td, self.assertRaises(bv.HarnessError):
            bv.read_run(pathlib.Path(td) / "run1.json")


class CompareTests(unittest.TestCase):
    def test_four_green_runs_are_mergeable(self):
        verdict = bv.compare(repeated({"a": "pass"}), repeated({"a": "pass"}), branch=BRANCH, base=BASE)
        self.assertEqual(verdict["verdict"], "mergeable")
        self.assertEqual(verdict["exit"], 0)
        self.assertEqual((verdict["flaky"], verdict["regressions"], verdict["fixed"]), ([], [], []))
        self.assertEqual(verdict["runs"], 4)

    def test_the_known_baseline_failures_are_not_regressions(self):
        baseline = {"gpu-egl": "fail", "gpu-wayland": "fail", "ok": "pass"}
        merged = dict(baseline)
        verdict = bv.compare(repeated(merged), repeated(baseline), branch=BRANCH, base=BASE)
        self.assertEqual(verdict["verdict"], "mergeable")
        self.assertEqual(verdict["regressions"], [])
        self.assertEqual(sorted(verdict["baseline_failures"]), ["gpu-egl", "gpu-wayland"])
        self.assertEqual(sorted(verdict["merged_failures"]), ["gpu-egl", "gpu-wayland"])

    def test_a_failure_in_all_four_merged_runs_is_a_regression(self):
        baseline = {"a": "pass"}
        merged = {"a": "pass", "b": "fail"}
        verdict = bv.compare(repeated(merged), repeated(baseline), branch=BRANCH, base=BASE)
        self.assertEqual(verdict["regressions"], ["b"])
        self.assertEqual(verdict["verdict"], "not_mergeable")
        self.assertEqual(verdict["exit"], 1)

    def test_a_failure_in_one_merged_run_is_intermittent_not_a_regression(self):
        baseline = repeated({"a": "pass"})
        merged = [{"a": "pass"}, {"a": "fail"}, {"a": "pass"}, {"a": "pass"}]
        verdict = bv.compare(merged, baseline, branch=BRANCH, base=BASE)
        self.assertEqual(verdict["regressions"], [])
        self.assertEqual(verdict["intermittent"], ["a"])
        self.assertEqual(verdict["flaky"], ["a"])
        self.assertEqual(verdict["verdict"], "not_mergeable")

    def test_a_result_that_changes_between_runs_is_flaky(self):
        baseline = repeated({"a": "pass", "b": "pass"})
        merged = [{"a": "pass", "b": "pass"}, {"a": "skip", "b": "pass"}, {"a": "pass", "b": "pass"}, {"a": "pass", "b": "pass"}]
        verdict = bv.compare(merged, baseline, branch=BRANCH, base=BASE)
        self.assertEqual(verdict["flaky"], ["a"])
        self.assertEqual(verdict["regressions"], [])
        self.assertEqual(verdict["verdict"], "not_mergeable")

    def test_a_baseline_failure_that_passes_merged_is_fixed(self):
        baseline = {"a": "fail", "b": "pass"}
        merged = {"a": "pass", "b": "pass"}
        verdict = bv.compare(repeated(merged), repeated(baseline), branch=BRANCH, base=BASE)
        self.assertEqual(verdict["fixed"], ["a"])
        self.assertEqual(verdict["regressions"], [])
        self.assertEqual(verdict["verdict"], "mergeable")

    def test_a_test_missing_from_one_merged_run_counts_as_an_error(self):
        baseline = repeated({"a": "pass", "b": "pass"})
        merged = [{"a": "pass", "b": "pass"}, {"a": "pass"}, {"a": "pass", "b": "pass"}, {"a": "pass", "b": "pass"}]
        verdict = bv.compare(merged, baseline, branch=BRANCH, base=BASE)
        self.assertEqual(verdict["flaky"], ["b"])
        self.assertEqual(verdict["verdict"], "not_mergeable")

    def test_the_timeout_and_error_states_count_as_failures(self):
        verdict = bv.compare(repeated({"a": "timeout", "b": "error"}), repeated({"a": "pass", "b": "pass"}), branch=BRANCH, base=BASE)
        self.assertEqual(verdict["regressions"], ["a", "b"])

    def test_unexpected_pass_and_interrupt_are_not_green(self):
        merged = bv.parse_testlog(json.dumps(log({"a": "UNEXPECTEDPASS", "b": "INTERRUPT"})))
        verdict = bv.compare([merged], [{"a": "pass", "b": "pass"}], branch=BRANCH, base=BASE)
        self.assertEqual(verdict["regressions"], ["a", "b"])
        self.assertEqual(verdict["exit"], 1)

    def test_a_mismatched_run_count_is_a_harness_error(self):
        with self.assertRaises(bv.HarnessError):
            bv.compare(repeated({"a": "pass"}, 4), repeated({"a": "pass"}, 3), branch=BRANCH, base=BASE)

    def test_the_expected_baseline_count_is_recorded(self):
        verdict = bv.compare(
            repeated({"a": "pass"}), repeated({"a": "pass"}), branch=BRANCH, base=BASE, expect_baseline_failures=14
        )
        self.assertEqual(verdict["baseline_failure_count"], 0)
        self.assertFalse(verdict["baseline_failure_count_matches"])


class CommandTests(unittest.TestCase):
    def _dirs(self, td: str, merged_runs, baseline_runs):
        merged = write_runs(pathlib.Path(td) / "merged", merged_runs)
        baseline = write_runs(pathlib.Path(td) / "baseline", baseline_runs)
        return merged, baseline

    def test_the_cli_writes_the_verdict_and_returns_its_exit(self):
        with tempfile.TemporaryDirectory() as td:
            merged, baseline = self._dirs(td, repeated({"a": "pass", "b": "fail"}), repeated({"a": "pass"}))
            out = pathlib.Path(td) / "verdict.json"
            with contextlib.redirect_stdout(io.StringIO()):
                rc = bv.main(
                    [
                        "compare",
                        "--merged-dir", str(merged),
                        "--baseline-dir", str(baseline),
                        "--branch", BRANCH,
                        "--base", BASE,
                        "--runs", "4",
                        "--json", str(out),
                    ]
                )
            self.assertEqual(rc, 1)
            document = json.loads(out.read_text(encoding="utf-8"))
            self.assertEqual(document["regressions"], ["b"])
            self.assertEqual(document["runs"], 4)
            self.assertEqual(document["branch"], BRANCH)
            self.assertEqual(document["base"], BASE)

    def test_a_green_branch_exits_zero(self):
        with tempfile.TemporaryDirectory() as td:
            merged, baseline = self._dirs(td, repeated({"a": "pass"}), repeated({"a": "pass"}))
            with contextlib.redirect_stdout(io.StringIO()):
                rc = bv.main(["compare", "--merged-dir", str(merged), "--baseline-dir", str(baseline), "--branch", BRANCH, "--base", BASE])
            self.assertEqual(rc, 0)

    def test_a_missing_run_directory_exits_two(self):
        with tempfile.TemporaryDirectory() as td:
            _merged, baseline = self._dirs(td, repeated({"a": "pass"}), repeated({"a": "pass"}))
            with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
                rc = bv.main(
                    [
                        "compare",
                        "--merged-dir", str(pathlib.Path(td) / "absent"),
                        "--baseline-dir", str(baseline),
                        "--branch", BRANCH,
                        "--base", BASE,
                    ]
                )
            self.assertEqual(rc, 2)

    def test_a_wrong_run_count_exits_two(self):
        with tempfile.TemporaryDirectory() as td:
            merged, baseline = self._dirs(td, repeated({"a": "pass"}, 3), repeated({"a": "pass"}, 4))
            with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
                rc = bv.main(
                    [
                        "compare",
                        "--merged-dir", str(merged),
                        "--baseline-dir", str(baseline),
                        "--branch", BRANCH,
                        "--base", BASE,
                        "--runs", "4",
                    ]
                )
            self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
