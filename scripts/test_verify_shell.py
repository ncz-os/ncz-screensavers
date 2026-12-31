# SPDX-License-Identifier: Apache-2.0
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


SCRIPTS = Path(__file__).resolve().parent


class ShellHarnessTests(unittest.TestCase):
    def test_partial_baseline_failure_does_not_excuse_merged_failure(self):
        text = (SCRIPTS / 'bh-verify.sh').read_text()
        analyzer = text.split("BH_ANALYZE=$(cat <<'PY'\n", 1)[1].split('\nPY\n', 1)[0]
        with tempfile.TemporaryDirectory() as td:
            merged = Path(td) / 'merged'
            base = Path(td) / 'base'
            merged.write_text(json.dumps({'run': 1, 'tests': {'a': 'fail', 'b': 'fail'}}))
            base.write_text(json.dumps([{'tests': {'a': 'fail', 'b': 'fail'}}, {'tests': {'b': 'fail'}}]))
            result = subprocess.run(['python3', '-c', analyzer + '\nsys.exit(main(sys.argv))',
                                     'bh-verify', 'compare', merged, base], capture_output=True, text=True, check=True)
            self.assertEqual(json.loads(result.stdout), [{'test': 'a', 'run': 1, 'base': ['fail']}])

    def test_repository_with_gitfile_reaches_base_lookup(self):
        with tempfile.TemporaryDirectory() as td:
            home = Path(td).resolve()
            repo = home / 'repo'
            subprocess.run(['git', 'init', '-q', '--separate-git-dir', home / 'metadata', repo], check=True)
            (home / 'meson').touch(mode=0o755)  # Required on PATH but never invoked.
            proc = subprocess.run([SCRIPTS / 'bh-verify.sh', '--repo', repo, '--scratch', home / 'scratch',
                                   '--base', 'absent', 'topic'], text=True, capture_output=True,
                                  env=dict(os.environ, HOME=str(home), PATH=f"{home}:{os.environ['PATH']}"))
            self.assertEqual(proc.returncode, 2, proc.stderr)
            if "must not live on a tmpfs" in proc.stderr:
                self.skipTest("scratch fixture is on tmpfs")
            self.assertIn("cannot resolve base 'absent'", proc.stderr)

    def test_relative_verdict_paths_are_relative_to_caller(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            stub = root / 'git'
            stub.write_text('#!/bin/sh\ncase "$1" in clone) mkdir -p "$5";; rev-parse) echo mock;; esac\n')
            stub.chmod(0o755)
            for args, expected in [([], 'work/verdict.json'), (['--json', 'out/report.json'], 'out/report.json')]:
                proc = subprocess.run([SCRIPTS / 'verify_bh_branch.sh', 'topic', '--repo', 'fixture',
                                       '--work', 'work', '--merge-only', *args], cwd=root,
                                      env=dict(os.environ, PATH=f"{root}:{os.environ['PATH']}"),
                                      text=True, capture_output=True)
                self.assertEqual(proc.returncode, 0, proc.stderr)
                self.assertEqual(json.loads((root / expected).read_text())['verdict'], 'merge_ok_unbuilt')
