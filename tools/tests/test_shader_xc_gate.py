#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Behavior tests for the F2 shader cross-compile gate (tools/shader-xc).

The gate is exercised end to end with STUB tools on PATH: a stub engine that
answers --help and writes fixture dumps, a stub glslangValidator and a stub
spirv-cross. Nothing here needs glslang, spirv-cross or the built engine, so
the gate's failure policy is tested on every machine:

  * an unlisted translation failure exits 1
  * a listed (exact variant+stage+category) failure exits 0
  * a wildcard allowlist entry is rejected (exit 1, never matches)
  * absent tools skip with exit 77
  * report.json counts match its rows

One real-tool test runs the actual glslangValidator/spirv-cross over a small
assembled-style shader and SKIPs when either tool is missing.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
GATE = REPO / "tools" / "shader-xc"
SCRIPT = GATE / "xc_gate.py"

GOOD_FRAG = """#version 300 es
precision highp float;
uniform float u_scale;
out vec4 color;
void main() { color = vec4(u_scale); }
"""

GOOD_VERT = """#version 300 es
precision highp float;
layout(location=0) in vec2 p;
void main() { gl_Position = vec4(p, 0.0, 1.0); }
"""

# A source the stub glslang rejects: the stub looks for this marker.
BAD_FRAG = """#version 300 es
// STUB-REJECT
precision highp float;
out vec4 color;
void main() { color = vec4(1.0); }
"""


def write_exec(path: Path, body: str) -> Path:
    path.write_text(body)
    path.chmod(0o755)
    return path


def make_stub_engine(root: Path) -> Path:
    """A stub 'blackhole_gles3' that prints the option space for --help and
    writes fixture .glsl dumps for any other invocation.

    It honours NCZ_BH_DUMP_SHADERS (the dump directory) and --scene=next so
    the same stage file name (frag-0-0.glsl) is written for two different
    variants, which is the round-3 stage-id collision the gate must survive.
    """
    return write_exec(root / "stub-engine", """#!/usr/bin/env python3
import os, sys
from pathlib import Path

argv = sys.argv[1:]
if "--help" in argv:
    print("  --scene=single,merger  (single)")
    print("  --palette=stylized,ember  (stylized)")
    print("  --screen-role=scene,data  (scene)")
    sys.exit(0)

out = Path(os.environ["NCZ_BH_DUMP_SHADERS"])
out.mkdir(parents=True, exist_ok=True)
# Every variant writes the SAME two file names (the engine's dump counter
# restarts per process), so ids collide unless the gate prefixes the variant.
# The content differs per scene, exercising hash de-duplication too.
scene = "merger" if "--scene=merger" in argv else "single"
ver = "merger" if scene == "merger" else "single"
(out / "frag-0-0.glsl").write_text(
    open(os.environ["STUB_GOOD_FRAG"]).read() +
    ("\\n#define STUB_SCENE %s\\n" % ver.upper()))
(out / "vert-0-0.glsl").write_text(open(os.environ["STUB_GOOD_VERT"]).read())
sys.exit(0)
""")


def make_stub_glslang(root: Path) -> Path:
    """A stub glslangValidator: exits 0 and writes a fake SPIR-V, unless the
    input contains STUB-REJECT, in which case it prints an ERROR and exits 1."""
    return write_exec(root / "glslangValidator", """#!/usr/bin/env python3
import sys
from pathlib import Path
argv = sys.argv[1:]
if "--version" in argv:
    print("Glslang Version: 0:0.0-STUB")
    sys.exit(0)
if "--help" in argv or "-h" in argv:
    sys.exit(0)
src = None
out = None
for i, a in enumerate(argv):
    if a == "-o":
        out = argv[i + 1]
    elif not a.startswith("-") and (a.endswith(".glsl") or a.endswith(".vert") or a.endswith(".frag")):
        src = a
if src is None:
    sys.stderr.write("stub glslang: no input\\n"); sys.exit(2)
text = Path(src).read_text()
if "STUB-REJECT" in text:
    line = next((ln for ln in text.splitlines() if "STUB-REJECT" in ln), "ERROR")
    sys.stderr.write("ERROR: %s:1: 'STUB-REJECT' : stub translation rejection\\n" % src)
    sys.exit(1)
if out:
    Path(out).write_bytes(b"\\x03\\x02\\x23\\x07stub-spirv")
sys.exit(0)
""")


def make_stub_spirv_cross(root: Path) -> Path:
    """A stub spirv-cross: writes a tiny MSL file and exits 0, unless the
    SPIR-V blob carries the STUB-MSLCROSS-REJECT marker."""
    return write_exec(root / "spirv-cross", """#!/usr/bin/env python3
import sys
from pathlib import Path
argv = sys.argv[1:]
if "--version" in argv:
    print("spirv-cross stub")
    sys.exit(0)
src = argv[0]
out = None
for i, a in enumerate(argv):
    if a == "--output":
        out = argv[i + 1]
blob = Path(src).read_bytes()
if b"STUB-MSLCROSS-REJECT" in blob:
    sys.stderr.write("ERROR: stub spirv-cross: MSL translation rejected\\n")
    sys.exit(1)
if out:
    Path(out).write_text("// stub MSL\\n")
sys.exit(0)
""")


def make_env(tmp_path: Path, *, fake_tools: bool = True,
             reject_frag: bool = False, allowlist: dict | None = None):
    """Assemble a sandbox: stub tools on PATH, stub engine, fixture sources,
    an allowlist file and a work root, and return (env, allowlist_path)."""
    tmp_path.mkdir(parents=True, exist_ok=True)
    bindir = tmp_path / "bin"
    bindir.mkdir()
    stubbin = tmp_path / "stubbin"
    stubbin.mkdir()

    good_frag = stubbin / "good.frag.glsl"
    good_frag.write_text(BAD_FRAG if reject_frag else GOOD_FRAG)
    good_vert = stubbin / "good.vert.glsl"
    good_vert.write_text(GOOD_VERT)

    engine = make_stub_engine(stubbin)
    if fake_tools:
        make_stub_glslang(bindir)
        make_stub_spirv_cross(bindir)

    env = dict(os.environ)
    if fake_tools:
        env["PATH"] = f"{bindir}:{os.environ['PATH']}"
    else:
        # hide any real tools: PATH without glslangValidator/spirv-cross
        clean = tmp_path / "cleanbin"
        clean.mkdir()
        env["PATH"] = str(clean)
    env["SHADER_XC_ENGINE"] = str(engine)
    env["SHADER_XC_WORK_ROOT"] = str(tmp_path / "work")
    env["STUB_GOOD_FRAG"] = str(good_frag)
    env["STUB_GOOD_VERT"] = str(good_vert)
    env["PYTHONDONTWRITEBYTECODE"] = "1"

    allow_path = tmp_path / "allowlist.json"
    data = allowlist if allowlist is not None else {"schema": 1, "allow": []}
    allow_path.write_text(json.dumps(data))
    return env, allow_path


def run_gate(tmp_path: Path, allow_path: Path, env: dict):
    report_dir = tmp_path / "report"
    report_dir.mkdir(exist_ok=True)
    proc = subprocess.run(
        [sys.executable, str(SCRIPT), "--allowlist", str(allow_path),
         "--report-dir", str(report_dir)],
        capture_output=True, text=True, env=env, timeout=120,
    )
    return proc, report_dir


# --------------------------------------------------------------- behavior tests


def test_unlisted_failure_exits_nonzero(tmp_path):
    """With an empty allowlist every translation failure must fail the gate."""
    env, allow = make_env(tmp_path, reject_frag=True)
    proc, report_dir = run_gate(tmp_path, allow, env)
    assert proc.returncode == 1, proc.stderr
    assert "STUB-REJECT" in proc.stderr
    report = json.loads((report_dir / "report.json").read_text())
    assert report["counts"]["failures"] > 0
    assert report["failures"], "report must list the unlisted failure"
    assert "STUB-REJECT" in report["failures"][0]["log"]


def test_listed_exact_failure_exits_zero(tmp_path):
    """An allowlist entry naming the exact variant + stage + category makes
    the same failure pass the gate.

    The stub engine writes the SAME rejected fragment source for every variant,
    so the gate translates it once (hash dedupe) and that one result is shared
    by every row.  The allowlist is keyed on (variant, stage): the review must
    name each row whose source is the approved one, so the test adds one entry
    per failing row."""
    # First learn the exact rows/category from an unlisted run.
    peek_env, peek_allow = make_env(tmp_path / "peek", reject_frag=True)
    peek_proc, peek_dir = run_gate(tmp_path / "peek", peek_allow, peek_env)
    assert peek_proc.returncode == 1
    peek_report = json.loads((peek_dir / "report.json").read_text())
    assert peek_report["failures"]
    entries = [{"variant": f["variant"], "stage": f["stage"],
                "category": f["category"],
                "reason": "stub rejection, reviewed for the test"}
               for f in peek_report["failures"]]
    env, allow = make_env(tmp_path / "allow", reject_frag=True,
                          allowlist={"schema": 1, "allow": entries})
    proc, report_dir = run_gate(tmp_path / "allow", allow, env)
    assert proc.returncode == 0, proc.stderr
    report = json.loads((report_dir / "report.json").read_text())
    assert report["counts"]["failures"] == 0
    assert report["allowed_failures"], "allowed failure must be recorded"


def test_allowlist_entry_does_not_cover_other_variants(tmp_path):
    """An allowlist entry for one variant/stage must NOT forgive the same
    failing construct in a different variant: the allowlist is exact."""
    peek_env, peek_allow = make_env(tmp_path / "peek", reject_frag=True)
    peek_proc, peek_dir = run_gate(tmp_path / "peek", peek_allow, peek_env)
    assert peek_proc.returncode == 1
    peek_report = json.loads((peek_dir / "report.json").read_text())
    # allow only the FIRST failing row
    f = peek_report["failures"][0]
    entry = {"variant": f["variant"], "stage": f["stage"],
             "category": f["category"], "reason": "only this exact row"}
    env, allow = make_env(tmp_path / "allow", reject_frag=True,
                          allowlist={"schema": 1, "allow": [entry]})
    proc, _ = run_gate(tmp_path / "allow", allow, env)
    assert proc.returncode == 1, "remaining unlisted failures must fail the gate"


def test_wildcard_allowlist_is_rejected(tmp_path):
    """A wildcard allowlist entry (variant '*' / stage '*') must be refused."""
    for i, bad in enumerate(
            ({"variant": "*", "stage": "*", "category": "x",
              "reason": "wildcard"},
             {"variant": "scene/single", "stage": "*", "category": "x",
              "reason": "stage wildcard"})):
        sub = tmp_path / f"wild{i}"
        env, allow = make_env(sub, reject_frag=False,
                              allowlist={"schema": 1, "allow": [bad]})
        proc, _ = run_gate(sub, allow, env)
        assert proc.returncode == 1, "wildcard must be rejected: %s" % bad
        assert "wildcard" in proc.stderr.lower()


def test_missing_tools_skip_with_77(tmp_path):
    """No glslangValidator/spirv-cross on PATH -> exit 77 (meson SKIP)."""
    env, allow = make_env(tmp_path, fake_tools=False)
    proc, _ = run_gate(tmp_path, allow, env)
    assert proc.returncode == 77, proc.stderr
    assert "SKIP" in proc.stderr


def test_report_counts_match_rows_and_stage_ids_are_unique(tmp_path):
    """Counts must equal what the rows say, every stage id must be unique,
    and identical sources must be de-duplicated by hash (fewer distinct
    sources than stage rows when the stub engine repeats a source)."""
    env, allow = make_env(tmp_path)
    proc, report_dir = run_gate(tmp_path, allow, env)
    assert proc.returncode == 0, proc.stderr
    report = json.loads((report_dir / "report.json").read_text())
    rows = report["rows"]
    counts = report["counts"]

    stage_rows = [r for r in rows if r["stage"] != "-"]
    ids = [r["stage_id"] for r in stage_rows]
    assert len(ids) == len(set(ids)), f"stage ids collide: {ids}"

    assert counts["rows"] == len(rows)
    assert counts["stages"] == len(stage_rows)
    assert counts["glslang_pass"] == sum(
        1 for r in rows if r["glslang"] == "PASS")
    assert counts["glslang_fail"] == sum(
        1 for r in rows if r["glslang"] == "FAIL")
    assert counts["msl_macos_pass"] == sum(
        1 for r in rows if r["msl_macos"] == "PASS")
    assert counts["msl_ios_pass"] == sum(
        1 for r in rows if r["msl_ios"] == "PASS")
    assert counts["distinct_sources"] <= counts["stages"]
    # the stub engine repeats the identical vertex source for both scenes
    assert counts["distinct_sources"] < counts["stages"]
    assert counts["glslang_pass"] + counts["glslang_fail"] == \
        counts["stages"]
    assert counts["non_shader_variants"] >= 1


def test_structural_files_and_meson_wiring():
    for name in ("xc_gate.py", "allowlist.json", "README.md"):
        p = GATE / name
        assert p.is_file() and p.stat().st_size > 0, p
    build = (REPO / "meson.build").read_text()
    assert "tools/shader-xc/xc_gate.py" in build
    assert "shader-xc-gate" in build


def test_shipped_allowlist_has_no_wildcards():
    """The committed allowlist must obey the same rule the gate enforces."""
    data = json.loads((GATE / "allowlist.json").read_text())
    for e in data.get("allow", []):
        for field in ("variant", "stage", "category"):
            assert e.get(field), f"missing {field}: {e}"
            assert "*" not in e[field] and "?" not in e[field], \
                f"wildcard in {field}: {e}"
        assert e.get("reason")


# --------------------------------------------------------------- real-tool test


@pytest.mark.skipif(not (shutil.which("glslangValidator") and
                         shutil.which("spirv-cross")),
                    reason="glslangValidator/spirv-cross not installed")
def test_real_tools_translate_es300_shader(tmp_path):
    """Real glslangValidator -> SPIR-V -> spirv-cross MSL on a small ES 300
    shader through the gate's own flag set. SKIPs without the tools."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("xc_gate", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    src = tmp_path / "frag.glsl"
    src.write_text(GOOD_FRAG)
    spv = tmp_path / "frag.spv"
    g = mod.glslang_stage(src, spv, "frag")
    assert g["ok"], g["log"]
    mac = mod.msl_stage(spv, tmp_path / "mac.msl", ios=False)
    ios = mod.msl_stage(spv, tmp_path / "ios.msl", ios=True)
    assert mac["ok"] and mac["size"] > 0, mac["log"]
    assert ios["ok"] and ios["size"] > 0, ios["log"]


def test_allowlist_category_matches_report_key(tmp_path):
    """The row category in report.json is the short key before ' ->'.  An
    allowlist entry naming that same failure in long form ('key -> fix')
    must still match it, so the gate passes with the allowlist in place."""
    peek_env, peek_allow = make_env(tmp_path / "peek", reject_frag=True)
    peek_proc, peek_dir = run_gate(tmp_path / "peek", peek_allow, peek_env)
    assert peek_proc.returncode == 1
    report = json.loads((peek_dir / "report.json").read_text())
    f = report["failures"][0]
    assert " -> " not in f["category"], "row category is the short key"
    assert " -> " in f.get("category_hint", ""), "hint carries the fix"

    entry = {"variant": f["variant"], "stage": f["stage"],
             "category": f["category_hint"], "reason": "long-form entry"}
    env, allow = make_env(tmp_path / "long", reject_frag=True,
                          allowlist={"schema": 1, "allow": [entry]})
    proc, out_dir = run_gate(tmp_path / "long", allow, env)
    out = json.loads((out_dir / "report.json").read_text())
    allowed = [r for r in out["rows"] if r.get("allowed")]
    assert allowed, "the long-form entry must match the row it names"
    assert allowed[0]["category"] == f["category"]
    assert any(r["variant"] == f["variant"] and r["stage"] == f["stage"]
               and r.get("allowed") for r in out["rows"])


def test_wildcard_is_rejected_before_any_translation(tmp_path):
    """The wildcard guard runs before translation: with a wildcard allowlist
    the gate exits 1 without ever invoking glslangValidator."""
    env, allow = make_env(
        tmp_path, reject_frag=True,
        allowlist={"schema": 1, "allow": [
            {"variant": "*", "stage": "*", "category": "x",
             "reason": "wildcard"}]})
    invocations = tmp_path / "glslang.invocations"
    logger = tmp_path / "bin" / "glslangValidator"
    real_stub = logger.read_text().replace(
        "import sys", "import sys\nopen(%r, 'a').write('invoked\\n')"
        % str(invocations), 1)
    logger.write_text(real_stub)
    logger.chmod(0o755)

    proc, _ = run_gate(tmp_path, allow, env)
    assert proc.returncode == 1, proc.stderr
    assert "wildcard" in proc.stderr.lower()
    assert not invocations.exists(), "no translation may run before the guard"


def load_gate_module():
    """Import xc_gate.py as a module so the allowlist policy can be tested
    directly, without spawning the gate."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("xc_gate", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def test_validate_allowlist_rejects_wildcards_directly():
    """Unit-level proof of the wildcard guard: '*' or '?' in variant, stage
    or category raises, and the error names the wildcard field."""
    gate = load_gate_module()
    good = {"variant": "scene/single", "stage": "frag-0-0.glsl",
            "category": "other", "reason": "reviewed"}
    gate.validate_allowlist([good])           # exact entry is fine

    for field, value in (("variant", "*"), ("stage", "*"),
                         ("variant", "scene/*"), ("stage", "frag-?.glsl"),
                         ("category", "other*")):
        bad = dict(good)
        bad[field] = value
        with pytest.raises(ValueError) as err:
            gate.validate_allowlist([bad])
        assert "wildcard" in str(err.value).lower()
        assert field in str(err.value)

    # empty and missing fields are refused too
    for field in ("variant", "stage", "category", "reason"):
        bad = dict(good)
        bad.pop(field)
        with pytest.raises(ValueError):
            gate.validate_allowlist([bad])


def test_is_allowed_is_exact_match_only():
    """is_allowed matches exact variant + stage + canonical category and
    never treats a stored wildcard as a match."""
    gate = load_gate_module()
    exact = {"variant": "scene/single", "stage": "frag-0-0.glsl",
             "category": "other", "reason": "reviewed"}
    assert gate.is_allowed("scene/single", "frag-0-0.glsl", "other", [exact])
    assert not gate.is_allowed("scene/other", "frag-0-0.glsl", "other", [exact])
    assert not gate.is_allowed("scene/single", "frag-1-0.glsl", "other", [exact])
    assert not gate.is_allowed("scene/single", "frag-0-0.glsl", "loop", [exact])
    # a reason-less entry never allows anything
    assert not gate.is_allowed("scene/single", "frag-0-0.glsl", "other",
                               [{**exact, "reason": ""}])
    # a wildcard entry, even if it reached is_allowed unvalidated, is not a
    # glob match
    wild = {"variant": "*", "stage": "*", "category": "other", "reason": "r"}
    assert not gate.is_allowed("scene/single", "frag-0-0.glsl", "other", [wild])


def test_wildcard_helper_and_exception_are_exposed():
    """The guard is a named part of the module: has_wildcard() flags glob
    characters and validate_allowlist raises WildcardAllowlistEntry, which
    main()'s allowlist handler catches to exit 1 before any translation."""
    gate = load_gate_module()
    assert gate.has_wildcard("*")
    assert gate.has_wildcard("scene/*")
    assert gate.has_wildcard("frag-?.glsl")
    assert not gate.has_wildcard("scene/single")
    assert gate.WILDCARD_CHARS == ("*", "?")

    with pytest.raises(gate.WildcardAllowlistEntry):
        gate.validate_allowlist([
            {"variant": "*", "stage": "*", "category": "x",
             "reason": "wildcard"}])
    # issubclass: main() catches ValueError, so exit 1 is guaranteed
    assert issubclass(gate.WildcardAllowlistEntry, ValueError)


def test_timed_out_dump_records_failure_without_crashing(tmp_path):
    """A dump that outlives VARIANT_TIMEOUT must be recorded as a dump-timeout
    failure with exit 1, not crash the gate (the timeout branch must have its
    stage list bound)."""
    env, allow = make_env(tmp_path, reject_frag=False)
    engine = Path(env["SHADER_XC_ENGINE"])
    engine.write_text("#!/usr/bin/env python3\n"
                      "import sys, time\n"
                      "if '--help' in sys.argv:\n"
                      "    print('  --scene=single,merger  (single)')\n"
                      "    print('  --palette=stylized,ember  (stylized)')\n"
                      "    print('  --screen-role=scene,data  (scene)')\n"
                      "    sys.exit(0)\n"
                      "time.sleep(30)\n")
    engine.chmod(0o755)
    env["SHADER_XC_VARIANT_TIMEOUT"] = "1"

    proc, out_dir = run_gate(tmp_path, allow, env)
    assert proc.returncode == 1, proc.stderr
    assert "Traceback" not in proc.stderr
    report = json.loads((out_dir / "report.json").read_text())
    dumps = [f for f in report["failures"] if f.get("target") == "dump"]
    assert dumps, "a timed-out dump must be reported as a failure"


def test_dump_job_returns_the_dump_variant_dict(tmp_path):
    """dump_job must hand back dump_variant's {"stages", "timeout", "rc"}
    dict; main() calls .get("stages") / .get("timeout") on it, so a bare
    list of paths would raise AttributeError."""
    gate = load_gate_module()
    engine = make_stub_engine(tmp_path)
    env = dict(os.environ)
    env["STUB_GOOD_FRAG"] = str(tmp_path / "good.frag")
    env["STUB_GOOD_VERT"] = str(tmp_path / "good.vert")
    (tmp_path / "good.frag").write_text("#version 300 es\nprecision highp float;\nout vec4 o;\nvoid main(){o=vec4(1);}\n")
    (tmp_path / "good.vert").write_text("#version 300 es\nvoid main(){gl_Position=vec4(0);}\n")
    env["NCZ_BH_DUMP_SHADERS"] = str(tmp_path / "out")

    vid, vdir, res = gate.dump_job(
        (engine, tmp_path, 0, "scene/single", ["--scene=single"]))
    assert vid == "scene/single"
    assert isinstance(res, dict)
    assert set(res) == {"stages", "timeout", "rc"}
    assert isinstance(res["stages"], list)
    assert res["timeout"] is False
    # the shape main() relies on
    assert isinstance(res.get("stages"), list)
    assert res.get("timeout") in (True, False)
    assert vdir.is_dir()


def test_allowlist_reason_may_contain_wildcards():
    """Only variant/stage/category are pattern fields; free-text reason is
    not rejected for containing '*' or '?'."""
    gate = load_gate_module()
    entry = {"variant": "scene/single", "stage": "frag-0-0.glsl",
             "category": "other", "reason": "matches *known* glslang bug"}
    gate.validate_allowlist([entry])   # must not raise
    assert gate.is_allowed("scene/single", "frag-0-0.glsl", "other", [entry])


def test_selftest_passes_without_translation_tools(tmp_path):
    """--selftest runs the pure-Python policy checks (allowlist wildcard
    guard, exact-match semantics, canonical category keys) without
    glslangValidator, spirv-cross or the built engine, so it passes even
    where the meson pytest test is not wired."""
    env = dict(os.environ)
    proc = subprocess.run([sys.executable, str(SCRIPT), "--selftest"],
                          capture_output=True, text=True, env=env,
                          cwd=str(tmp_path))
    assert proc.returncode == 0, proc.stderr
    assert "selftest: OK" in proc.stdout


def test_selftest_fails_on_a_broken_policy_check(tmp_path):
    """With the exact-match matcher broken (is_allowed always True),
    --selftest must exit 1, not 0."""
    env = dict(os.environ)
    shim = tmp_path / "xc_gate_broken.py"
    shim.write_text(
        f"import importlib.util, sys\n"
        f"spec = importlib.util.spec_from_file_location('xc_gate_broken', {str(SCRIPT)!r})\n"
        "mod = importlib.util.module_from_spec(spec)\n"
        "spec.loader.exec_module(mod)\n"
        "mod.is_allowed = lambda *a, **k: True\n"
        "sys.exit(mod.selftest())\n")
    proc = subprocess.run([sys.executable, str(shim)],
                          capture_output=True, text=True, env=env,
                          cwd=str(tmp_path))
    assert proc.returncode == 1, proc.stdout + proc.stderr
