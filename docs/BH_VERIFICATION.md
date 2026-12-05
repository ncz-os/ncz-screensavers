# BH branch verification

Twelve `blackhole` branches have structured approvals but cannot be merged,
because nobody can say reproducibly whether merging one breaks the test suite.
This document describes the harness that answers that question and records only
the verdicts that were actually measured. A merge verdict is tied to the base it
was measured against: the release line moved after the first measurement, so the
table is dated and the base's tip is recorded beside it.

> **Status (2026-11-03): the merge stage was re-measured; no test verdict exists.**
> All twelve branches were run through the harness again against the release
> base as it stands after the telemetry overlay landed (`release/0.8.19-20261029`
> = `b533c18e`): **nine conflict, three merge cleanly** (`look-consolidated`,
> `plugin-new-options`, `scientific-caveats`). The 2026-10-31 table was measured
> against `1fd2867`, the base *before* that merge, and has gone stale —
> `baked-noise` now conflicts too. None of the three clean merges has been built
> or tested. No branch is `mergeable`. See
> [the measured table](#the-twelve-branches).

## What the harness does

`scripts/verify_bh_branch.sh <branch>`:

1. **Refuses a tmpfs/ramfs work directory.** A build tree on tmpfs fills the
   host's memory and truncates the logs the verdict is computed from.
2. **Clones fresh** into the work directory (`--repo` defaults to this
   checkout's origin) and **merges the branch into the release base in a
   scratch branch only**, `bh-verify/<slug>`. Nothing is pushed, no existing
   checkout is touched, and no `bh/*` branch is ever merged for real.
3. **Builds and tests the merged tree**: `meson setup --wipe`,
   `meson compile`, then `meson test` **four times**, keeping every run's JSON
   testlog (`--logbase runN`).
4. **Repeats the four runs on the release base alone**, in a second build
   directory, so the baseline is measured on the same machine in the same
   session rather than assumed from an earlier report.
5. **Compares** both sides with `scripts/bh_verify.py` and writes the verdict.

```sh
# on the build host, from a checkout of this repo
scripts/verify_bh_branch.sh bh/corona-rebased-20261030
scripts/verify_bh_branch.sh bh/look2-rebased-20261030 --work ~/bh-verify/look2 --json /tmp/look2.json

# options
#   --repo URL|PATH   repository to clone (default: this checkout's origin)
#   --work DIR        work directory (default: $HOME/bh-verify/<branch slug>)
#   --base REF        release base (default: origin/release/0.8.19-20261029)
#   --runs N          runs per side (default: 4; minimum 2)
#   --json PATH       verdict output (default: <work>/verdict.json)
#   --expect-baseline-failures N   known baseline failure count (default: 14)
#   --merge-only      stop after the scratch merge (no build)
#   --clean           remove the work directory after the verdict
```

`--merge-only` answers the first question on any host, including one that cannot
build the tree (`wayland-client`, EGL). It writes `verdict: merge_ok_unbuilt`
with `merge: clean` and exits 0, or `verdict: merge_conflict` and exits 1. It is
the mode used for the table below on a host with no GPU stack:

```sh
for b in astra-enhancements baked-noise corona; do
    scripts/verify_bh_branch.sh "bh/${b}-rebased-20261030" --merge-only \
        --work "$HOME/bh-verify/mo-$b"
done
```

The work directory keeps the merge log, the setup/compile logs, one console log
and one JSON testlog per run on each side, and the verdict. That is everything a
reviewer needs to check a `mergeable` claim without re-running the build.

## The verdict

```json
{
  "branch": "bh/corona-rebased-20261030",
  "base": "origin/release/0.8.19-20261029",
  "runs": 4,
  "flaky": [],
  "regressions": [],
  "fixed": [],
  "exit": 0,
  "verdict": "mergeable",
  "intermittent": [],
  "merged_failures": ["gpu-egl", "..."],
  "baseline_failures": ["gpu-egl", "..."],
  "baseline_flaky": [],
  "baseline_failure_count": 14,
  "baseline_failure_count_matches": true
}
```

| field | meaning |
|---|---|
| `runs` | runs performed per side |
| `flaky` | result changes between the merged runs — cannot be shown baseline-identical |
| `regressions` | bad in **all four** merged runs and **not** a measured baseline failure |
| `intermittent` | passes on the base but fails in **some** merged runs (reported beside `regressions` so the "in all four" rule stays exact) |
| `fixed` | failed in all baseline runs, passes in all merged runs |
| `merged_failures` / `baseline_failures` | the stable failure sets used for the comparison |
| `verdict` | `mergeable`, `not_mergeable`, `merge_conflict`, `merge_ok_unbuilt`, `build_failed`, `base_missing`, `branch_not_fetched`, `harness_error` |

**A branch is `mergeable`** when every merged run is either green or fails
exactly the measured baseline set, and there is no regression, no intermittent
failure and no flakiness.

Exit codes: `0` mergeable, `1` not mergeable **or** the scratch merge conflicts,
`2` harness error (missing branch, missing base, build failure, unusable logs).
A merge conflict is reported as `not_mergeable` because the branch cannot land
as-is — resolve it and re-run.

### The known baseline

Fourteen GPU-environment tests fail identically on the release branch; they are
the baseline, not a branch defect. The harness **measures** that set rather than
trusting the number, and `--expect-baseline-failures 14` records whether the
measured count still matches. A baseline that has grown means the build host
changed; investigate before trusting any verdict from it.

## The comparison logic is tested

`scripts/test_bh_verify_20261031.py` covers the decision rules on fake result
files — no meson, no clone, no GPU — including the cases that matter:

- four green runs are mergeable;
- baseline-identical failures are not regressions;
- a failure in all four merged runs is a regression; one that fails in a single
  run is intermittent and still blocks;
- a result that changes between runs is flaky;
- a baseline failure that passes merged is `fixed` and does not block;
- a test missing from a run counts as an error, and a test the baseline never
  ran is a regression rather than a baseline failure;
- wrong run counts, empty logs and missing directories are harness errors;
- the CLI writes the document and returns its exit code.

```sh
python3 scripts/test_bh_verify_20261031.py          # 21 tests
python3 -m unittest discover -s scripts -p 'test_*.py'
```

## The twelve branches

Verdicts are recorded only when the harness was actually run against the branch
on the build host; a blank verdict is an open question, not an approval.

Measured 2026-11-03 on Linux with meson 1.11.1, base
`release/0.8.19-20261029` = `b533c18e` (the merge of the telemetry overlay),
every branch run with `--merge-only` in a fresh clone per branch.

| branch (`bh/…-rebased-20261030`) | tip's merge base is the release base | scratch merge | conflicted files | test verdict |
|---|---|---|---|---|
| `astra-enhancements` | **no** | conflict | 5 — `assets/screensaver-chooser/options/blackhole.tsv`, `docs/BLACKHOLE-OPTIONS.md`, `src/blackhole_opts.h`, `src/gles3_blackhole.c`, `vendor/blackhole/blackhole.frag` | cannot be reached |
| `baked-noise` | **no** | conflict | 2 — `meson.build`, `src/gles3_blackhole.c` | cannot be reached |
| `bipolar-debris` | **no** | conflict | 8 — the 5 of `astra-enhancements`, `assets/screensaver-chooser/options/presets/blackhole/enhanced.conf`, `src/gles3_harness.c`, `src/ncz_stats.h` | cannot be reached |
| `camera-tracks-hole` | **no** | conflict | 4 — `assets/screensaver-chooser/options/blackhole.tsv`, `src/gles3_blackhole.c`, `tools/bh-card/README.md`, `tools/bh-card/ncz-bh-card` | cannot be reached |
| `corona` | **no** | conflict | 1 — `vendor/blackhole/blackhole.frag` | cannot be reached |
| `enhanced-framing-sol` | **no** | conflict | 1 — `src/gles3_blackhole.c` | cannot be reached |
| `higher-order-images` | **no** | conflict | 1 — `src/gles3_blackhole.c` | cannot be reached |
| `inclination-sweep` | **no** | conflict | 5 — `CHANGELOG.md`, `assets/screensaver-chooser/options/blackhole.tsv`, `src/blackhole_opts.h`, `src/gles3_blackhole.c`, `vendor/blackhole/blackhole.frag` | cannot be reached |
| `look-consolidated` | yes | clean | — | **not run** (merge stage only) |
| `look2` | **no** | conflict | 5 — same five as `inclination-sweep` | cannot be reached |
| `plugin-new-options` | yes | clean | — | **not run** (merge stage only) |
| `scientific-caveats` | **no** | clean | — | **not run** (merge stage only) |

**What this says.** Only three branches can be offered to the harness for a test
verdict (`look-consolidated`, `plugin-new-options`, `scientific-caveats`). The
other nine conflict with the release base in the blackhole options/GLES files
(`baked-noise` in `meson.build` and `src/gles3_blackhole.c`), so no amount of
testing makes them mergeable — they need a rebase, and the `-rebased-20261030`
name overstates what was done: for eight of them the merge base is *not* the
release base. `scientific-caveats` merges despite not being based on it (its
merge base is `66cab55a`, an earlier release tip) only because it does not touch
the files the release base moved.

**Why this differs from the 2026-10-31 table.** That run measured against
`1fd2867`, the release base *before* the telemetry overlay merge (`b533c18e`)
moved `src/blackhole_opts.h`, `src/gles3_blackhole.c`, `meson.build` and the
blackhole option schema again. A branch that merged into the older base is not
thereby mergeable into the newer one: `baked-noise` moved from clean to
conflicting, and the conflict lists of `bipolar-debris` and `camera-tracks-hole`
grew. Re-run `--merge-only` whenever the release base moves; the table is only
valid for the base it names.

Every row above is reproducible with `--merge-only` on any machine that can clone
the repo.

## Out of scope

The harness does not merge, push, tag, package, or deploy anything, and it does
not touch the twelve `bh/*` branches. It only reads them. Deciding to merge a
`mergeable` branch stays with the operator.

## Limits worth knowing

- `meson test` reports, not per-frame rendering. A branch that passes every test
  and still looks wrong on screen is `mergeable` by this definition; visual
  verification remains `tools/bh-sweep.sh` on the GPU host.
- The four runs detect flakiness strong enough to change a result in four
  attempts. A rarer race can still slip through.
- The baseline is measured in the same session on the same host on purpose. A
  verdict is therefore only comparable with verdicts from that host **and** from
  that base commit: the release line moves, and a branch that merged cleanly
  yesterday can conflict today (see above).
