#!/usr/bin/env python3
"""F2 shader cross-compile gate.

Enumerates every GLSL variant the shipped Black Hole binary assembles at
runtime, dumps each variant once through the engine's own shader dump
(NCZ_BH_DUMP_SHADERS, offscreen/headless with --capture), then cross-compiles
each distinct stage

    glslangValidator -> SPIR-V (Vulkan semantics) -> spirv-cross --msl / --msl-ios

for the macOS and iOS targets.  A summary table goes to tools/shader-xc/report.md
and a machine-readable record to tools/shader-xc/report.json.  Any translation
failure not listed in allowlist.json (with a reason per entry) fails the run
(nonzero).

Stage identity: the engine names each dump "<stage>-<scene>-<counter>.glsl".
Two different variants (e.g. palette/stylized and scene/single) both dump a
"frag-0-0.glsl", so the gate gives every dumped stage a globally unique id
("<variant>#<stage-file>") and deduplicates identical sources by content
hash: the same source is translated once and every row that maps to it
carries the shared result.  report.json records the distinct source count.

Generated artifacts (GLSL dumps, SPIR-V, MSL, capture PNGs) go to a directory
under the meson build dir or a fresh temp dir, never into the source tree.

Variant space (values read from the shipped binary's own --help):

  * scenes      --scene=single,binary,merger,tidal-disruption,galaxy-zoom,
                three-body,quasar,pulsar,magnetar,random
  * palettes    --palette=<24 named palettes>
  * quality     --quality=auto,low,medium,high,ultra
  * data role   --screen-role=scene,data
  * flows       --flow=disk,torus,riaf,spherical
  * styles      --style=classic,enhanced
  * noise mode  --disk-noise-mode=single,dual

classics_shader and xshadertoy programmes are separate binaries (classics_*,
xshadertoy_*), not assembled by gles3_blackhole, so they are excluded from the
Black Hole binary's runtime GLSL variant space.  The exclusion is reported in
report.json.

Package names when the tools are missing:
    Debian/Ubuntu : glslang-tools  spirv-cross
    Fedora        : glslang        spirv-cross
The gate exits 77 (meson SKIP) when either tool is absent and names it.
"""

from __future__ import annotations

import argparse
import concurrent.futures as cf
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]
ALLOWLIST = HERE / "allowlist.json"
REPORT_MD = HERE / "report.md"
REPORT_JSON = HERE / "report.json"

MSL_VERSION = "2.4"
SKIP_CODE = 77
# Seconds per dump; a stuck variant fails loudly.  Overridable for slow hosts
# and for tests that exercise the timeout path.
VARIANT_TIMEOUT = float(os.environ.get("SHADER_XC_VARIANT_TIMEOUT", "300"))
# Software GL (llvmpipe) renders are CPU-heavy: four concurrent dumps starved
# each other into false timeouts on a 12-core host, so the gate runs two.
MAX_PARALLEL_DUMPS = 2
LOG_EXCERPT_LINES = 6  # lines of the tool log kept in report.json

# Vulkan semantics are the Metal translation path: SPIR-V carries explicit
# descriptor bindings and locations, and spirv-cross translates Vulkan SPIR-V
# to MSL.  glslang's Vulkan front end needs:
#   -V                     Vulkan SPIR-V (SPIR-V 1.0 / Vulkan 1.0 semantics)
#   --target-env vulkan1.3 Vulkan 1.3 target (lets SPIR-V 1.6 and the Vulkan
#                          memory model be emitted; still Vulkan semantics)
#   -R                     relaxed Vulkan rules: allows default-block uniforms
#                          and gl_VertexID/gl_InstanceID, which the shipped
#                          ES 300 shaders use
#   --aml --amb            auto-map input/output locations and uniform bindings
#                          (the ES 300 sources declare neither explicitly)
#   --auto-sampled-textures  convert default-block samplers to sampled
#                          textures (the shaders declare bare `uniform sampler2D`)
#   --glsl-version 310es   glslang's SPIR-V front end rejects `#version 300 es`
#                          outright ("ES shaders for SPIR-V require version 310
#                          or higher"); --glsl-version overrides the parsed
#                          version in place without touching the dumped file.
GLSLANG_FLAGS = [
    "-V",
    "--target-env", "vulkan1.3",
    "-R",
    "--aml",
    "--amb",
    "--auto-sampled-textures",
    "--glsl-version", "310es",
]


def which(name: str) -> str | None:
    return shutil.which(name)


def run(cmd: list[str], **kw) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def help_options(engine: Path) -> dict[str, list[str]]:
    """Read the enumerable option values from the shipped binary's --help."""
    res = run([str(engine), "--help"])
    opts: dict[str, list[str]] = {}
    for line in res.stdout.splitlines():
        s = line.strip()
        if s.startswith("--") and "=" in s:
            name, _, rest = s[2:].partition("=")
            rest = rest.split("  ")[0]
            if "," in rest:
                opts[name] = [x for x in rest.split(",") if x]
    return opts


def find_engine() -> Path | None:
    override = os.environ.get("SHADER_XC_ENGINE")
    if override:
        p = Path(override)
        if p.is_file() and os.access(p, os.X_OK):
            return p
        return None
    candidates = []
    build_dir = os.environ.get("MESON_BUILD_DIR")
    if build_dir:
        candidates.append(Path(build_dir) / "blackhole_gles3")
    for p in (REPO_ROOT / "build-xc", REPO_ROOT / "build"):
        candidates.append(p / "blackhole_gles3")
    for c in candidates:
        if c.is_file() and os.access(c, os.X_OK):
            return c
    return None


def work_root(engine: Path) -> Path:
    """Directory the gate writes dumps/SPIR-V/MSL into.

    Prefer the meson build directory (or the directory holding the engine
    binary), so generated output never lands in the source tree.
    """
    override = os.environ.get("SHADER_XC_WORK_ROOT")
    if override:
        p = Path(override)
        p.mkdir(parents=True, exist_ok=True)
        return p
    bd = os.environ.get("MESON_BUILD_DIR")
    if bd and Path(bd).is_dir():
        return Path(bd)
    if engine.parent.is_dir():
        return engine.parent
    return Path(tempfile.gettempdir())


def collect_stages(outdir: Path) -> list[Path]:
    """Every dumped stage file in ``outdir``, sorted; empty when none.

    Used by both the normal and the timeout return path of dump_variant so
    the timeout branch can never reference an unbound name.
    """
    try:
        return sorted(outdir.glob("*.glsl"))
    except OSError:
        return []


def dump_variant(engine: Path, outdir: Path, argv: list[str]) -> dict:
    """Run one headless dump for a variant.

    Returns {"stages": [Path, ...], "timeout": bool, "rc": int}.  A timed-out
    dump is recorded as a failure: a partial dump cannot stand in for the
    variant's full stage set.
    """
    outdir.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    # NCZ_BH_DUMP_SHADERS is the output DIRECTORY, not a boolean.
    env["NCZ_BH_DUMP_SHADERS"] = str(outdir)
    # Headless offscreen run: no compositor, no surface.
    env["NCZ_HARNESS_HEADLESS"] = "32x18"
    env["NCZ_ALLOW_SOFTWARE"] = "1"
    env.setdefault("NCZ_BLACKHOLE_SEED", "7")
    pm = outdir / "frame-%d.png"
    cmd = [str(engine), f"--capture={pm}", "--capture-frames=1",
           "--capture-steps=80", "--capture-size=16x16", *argv]
    try:
        proc = run(cmd, env=env, timeout=VARIANT_TIMEOUT)
    except subprocess.TimeoutExpired:
        # Collect whatever the timed-out dump left behind.  The glob result
        # is defined on every path (a missing/removed directory yields an
        # empty list), so this branch can never raise NameError.
        produced = collect_stages(outdir)
        sys.stderr.write(
            f"[shader-xc] dump TIMEOUT for {' '.join(argv)} "
            f"(>{VARIANT_TIMEOUT}s) produced={len(produced)}\n")
        return {"stages": produced, "timeout": True, "rc": -1}
    produced = collect_stages(outdir)
    if not produced:
        sys.stderr.write(
            f"[shader-xc] dump produced no stages for {' '.join(argv)} "
            f"(rc={proc.returncode})\n{proc.stderr[-800:]}\n")
    return {"stages": produced, "timeout": False, "rc": proc.returncode}


def glslang_stage(src: Path, spv: Path, stage: str) -> dict:
    """glslangValidator -> SPIR-V with Vulkan semantics."""
    res = run([
        "glslangValidator", *GLSLANG_FLAGS, "-S", stage,
        str(src), "-o", str(spv),
    ])
    ok = res.returncode == 0 and spv.is_file() and spv.stat().st_size > 0
    log = (res.stdout or "") + (res.stderr or "")
    return {"ok": ok, "warnings": [ln for ln in log.splitlines()
                                   if "WARNING" in ln],
            "spv": str(spv), "log": log,
            "first_line": first_log_line(log),
            "excerpt": log_excerpt(log)}


def msl_stage(spv: Path, out: Path, ios: bool) -> dict:
    """spirv-cross -> MSL (macOS) or MSL (iOS)."""
    cmd = ["spirv-cross", str(spv), "--msl-ios" if ios else "--msl",
           "--msl-version", MSL_VERSION, "--output", str(out)]
    res = run(cmd)
    ok = res.returncode == 0 and out.is_file() and out.stat().st_size > 0
    size = out.stat().st_size if out.is_file() else 0
    log = (res.stdout or "") + (res.stderr or "")
    return {"ok": ok, "size": size, "log": log,
            "first_line": first_log_line(log),
            "excerpt": log_excerpt(log)}


def first_log_line(log: str) -> str:
    """The first non-empty, non-banner line of a tool log.

    This is the REAL diagnostic line a reader needs to see, not a guessed
    category.  Lines that name the input file (glslangValidator prints the
    path it was handed before the errors) are skipped when an ERROR line is
    present, so the reported line is the first actual error.
    """
    lines = [ln.strip() for ln in (log or "").splitlines()
             if ln.strip() and not ln.startswith("$ ")]
    for ln in lines:
        if "ERROR" in ln or "error" in ln:
            return ln[:400]
    return lines[0][:400] if lines else ""


def log_excerpt(log: str) -> list[str]:
    """Short, real excerpt of a tool log (kept verbatim in report.json)."""
    lines = [ln.rstrip() for ln in (log or "").splitlines() if ln.strip()]
    return [ln[:400] for ln in lines[:LOG_EXCERPT_LINES]]


def classify_failure(log: str) -> str:
    """Map a translation failure to a construct category + suggested fix.

    The first line of the log is always carried separately in report.json as
    `log`; this category is only a hint derived from the real text.
    """
    low = log.lower()
    if "gl_vertexid" in low:
        return "gl_VertexID use -> replace with an explicit vertex attribute"
    if "precision" in low:
        return "precision qualifiers -> add explicit highp/mediump declarations"
    if "dynamic" in low and "index" in low:
        return "dynamic indexing -> use constant index or sampler array"
    if "loop" in low:
        return "loops -> unroll or satisfy ES loop-form constraints"
    if "location" in low:
        return "explicit input/output locations -> add layout(location=N)"
    if "310" in low or "version" in low:
        return "ES 300 version -> shader requires ES 310 for SPIR-V"
    if "non-opaque" in low and "uniform" in low:
        return "default-block uniforms -> wrap in a uniform block"
    return "other -> inspect full glslang/spirv-cross log"


def load_allowlist() -> list:
    if not ALLOWLIST.is_file():
        return []
    try:
        data = json.loads(ALLOWLIST.read_text())
    except json.JSONDecodeError:
        return []
    entries = data.get("allow", [])
    validate_allowlist(entries)
    return entries


WILDCARD_CHARS = ("*", "?")


class WildcardAllowlistEntry(ValueError):
    """Raised when an allowlist entry names a wildcard variant or stage."""


def has_wildcard(value: str) -> bool:
    """True when ``value`` contains a glob wildcard.

    An allowlist entry must name one exact variant and one exact stage, so
    any glob character makes the entry invalid.  (Round 3 shipped variant
    '*' / stage '*' and the gate could never fail; this is the guard that
    turns that back into a hard error.)
    """
    return any(ch in (value or "") for ch in WILDCARD_CHARS)


def validate_allowlist(entries: list) -> None:
    """Reject wildcard entries: an allowlist entry must name an exact
    variant + stage + category, and carry a reason.  A wildcard empties the
    gate (round 3 shipped variant '*', stage '*' and the gate could never
    fail)."""
    if not isinstance(entries, list):
        raise ValueError("allowlist 'allow' must be a list")
    for i, e in enumerate(entries):
        if not isinstance(e, dict):
            raise ValueError(f"allowlist entry {i} is not an object")
        for field in ("variant", "stage", "category"):
            v = e.get(field)
            if not isinstance(v, str) or not v.strip():
                raise ValueError(
                    f"allowlist entry {i}: missing/empty '{field}'")
            # Wildcards are rejected only on the fields that identify the
            # failure (variant, stage, category).  Free-text fields such as
            # 'reason' may legitimately contain '*' or '?'.
            if has_wildcard(v):
                raise WildcardAllowlistEntry(
                    f"allowlist entry {i}: wildcard in '{field}' ({v!r}) is "
                    "not allowed; name the exact variant and stage")
        if not e.get("reason"):
            raise ValueError(f"allowlist entry {i}: missing 'reason'")
        # Canonical form: the report stores the short category key, so the
        # entry is normalised the same way.  A long-form entry
        # ("key -> suggestion") therefore still matches the row it names.
        e["category"] = category_key(e["category"])


def category_key(cat: str) -> str:
    """Short key for the allowlist: the text before ' ->'."""
    return cat.split(" ->")[0].strip()


def is_allowed(variant: str, stage: str, category: str, allow: list) -> bool:
    """True when a reviewed allowlist entry covers this exact
    variant/stage/category.  No wildcard matching: missing fields do not
    match, and any wildcard would already have been rejected by
    validate_allowlist.  Categories are compared as canonical keys on both
    sides so a long-form allowlist entry cannot silently miss a row."""
    want = category_key(category)
    for entry in allow:
        if entry.get("variant") == variant and \
           entry.get("stage") == stage and \
           category_key(entry.get("category", "")) == want:
            return bool(entry.get("reason"))
    return False


def build_variant_space(opts: dict[str, list[str]]):
    """Return list of (id, description, argv) from the real option space."""
    space = []
    for v in opts.get("scene", []):
        space.append((f"scene/{v}", f"scene {v}", [f"--scene={v}"]))
    for v in opts.get("palette", []):
        space.append((f"palette/{v}", f"palette {v}", [f"--palette={v}"]))
    for v in opts.get("quality", []):
        space.append((f"quality/{v}", f"quality tier {v}", [f"--quality={v}"]))
    for v in opts.get("screen-role", []):
        space.append((f"screen-role/{v}", f"screen role {v}",
                      [f"--screen-role={v}"]))
    for v in opts.get("flow", []):
        space.append((f"flow/{v}", f"flow {v}", [f"--flow={v}"]))
    for v in opts.get("style", []):
        space.append((f"style/{v}", f"style {v}", [f"--style={v}"]))
    for v in opts.get("disk-noise-mode", []):
        space.append((f"noise/{v}", f"disk noise mode {v}",
                      [f"--disk-noise-mode={v}"]))
    return space


def dump_job(args) -> tuple[str, Path, dict]:
    """Run one dump job.

    Returns (variant_id, variant_dir, dump_result) where dump_result is the
    dict from dump_variant: {"stages": list[Path], "timeout": bool, "rc": int}.
    Callers unpack it as such; a plain list of paths is never returned.
    """
    engine, work, idx, vid, argv = args
    vdir = work / "dump" / f"{idx:03d}_{vid.replace('/', '_')}"
    res = dump_variant(engine, vdir, argv)
    assert isinstance(res, dict), "dump_variant must return its dict shape"
    return vid, vdir, res


def stage_kind(path: Path) -> str:
    return "vert" if path.name.startswith("vert") else "frag"


def stage_id(variant: str, path: Path) -> str:
    """Globally unique stage id: the engine's dump name is only unique
    within one variant (frag-0-0 repeat across scenes), so prefix it."""
    return f"{variant}#{path.name}"


def translate(work: Path, sid: str, src: Path):
    """Run the glslang -> spirv-cross pipeline for one distinct source."""
    spv = work / "spv" / f"{sid}.spv"
    g = glslang_stage(src, spv, stage_kind(src))
    result = {"glslang": "PASS" if g["ok"] else "FAIL",
              "glslang_log": g["first_line"],
              "glslang_excerpt": g["excerpt"],
              "glslang_category": "" if g["ok"] else classify_failure(g["log"]),
              "msl_macos": "SKIP", "msl_ios": "SKIP",
              "msl_macos_log": "", "msl_ios_log": "",
              "msl_macos_excerpt": [], "msl_ios_excerpt": [],
              "msl_macos_category": "", "msl_ios_category": "",
              "msl_macos_bytes": 0, "msl_ios_bytes": 0}
    if not g["ok"]:
        return result
    mac = msl_stage(Path(g["spv"]),
                    work / "msl" / f"{sid}-macos.msl", ios=False)
    ios = msl_stage(Path(g["spv"]),
                    work / "msl" / f"{sid}-ios.msl", ios=True)
    result.update({
        "msl_macos": "PASS" if mac["ok"] else "FAIL",
        "msl_ios": "PASS" if ios["ok"] else "FAIL",
        "msl_macos_bytes": mac["size"], "msl_ios_bytes": ios["size"],
        "msl_macos_log": mac["first_line"], "msl_ios_log": ios["first_line"],
        "msl_macos_excerpt": mac["excerpt"], "msl_ios_excerpt": ios["excerpt"],
        "msl_macos_category": "" if mac["ok"] else classify_failure(mac["log"]),
        "msl_ios_category": "" if ios["ok"] else classify_failure(ios["log"]),
    })
    return result


def selftest() -> int:
    """Pure-Python policy checks runnable wherever pytest is absent (meson
    runs this via test('shader-xc-selftest')): allowlist wildcard guard,
    exact-match allowlist semantics, and canonical category keys.  Each
    check accumulates into ``ok`` with ``&=`` so a single failure is never
    masked by a later pass."""
    def expect(cond: bool, msg: str) -> bool:
        if cond:
            return True
        sys.stderr.write(f"[shader-xc] SELFTEST FAIL: {msg}\n")
        return False

    ok = True
    good = {"variant": "scene/single", "stage": "frag-0-0.glsl",
            "category": "other", "reason": "reviewed"}
    validate_allowlist([good])
    for field, value in (("variant", "*"), ("stage", "*"),
                         ("variant", "scene/*"), ("stage", "frag-?.glsl"),
                         ("category", "other*")):
        bad = dict(good)
        bad[field] = value
        try:
            validate_allowlist([bad])
            ok &= expect(False, f"{field}={value!r} wildcard accepted")
        except ValueError as exc:
            ok &= expect("wildcard" in str(exc).lower(),
                         f"{field}={value!r} raised without naming wildcard: {exc}")

    # Exact-match allowlist semantics: only an entry naming the same exact
    # variant, stage and canonical category with a reason covers a row.
    wild = {"variant": "*", "stage": "*", "category": "other", "reason": "r"}
    ok &= expect(is_allowed("scene/single", "frag-0-0.glsl", "other", [good]),
                 "exact entry does not cover its own row")
    ok &= expect(not is_allowed("scene/other", "frag-0-0.glsl", "other", [good]),
                 "variant mismatch allowed a row")
    ok &= expect(not is_allowed("scene/single", "frag-1-0.glsl", "other", [good]),
                 "stage mismatch allowed a row")
    ok &= expect(not is_allowed("scene/single", "frag-0-0.glsl", "loop", [good]),
                 "category mismatch allowed a row")
    ok &= expect(not is_allowed("scene/single", "frag-0-0.glsl", "other", [wild]),
                 "wildcard entry allowed a row")
    ok &= expect(not is_allowed("scene/single", "frag-0-0.glsl", "other",
                                [{**good, "reason": ""}]),
                 "reason-less entry allowed a row")
    # Canonical category keys: a long-form entry ("key -> fix") still matches.
    ok &= expect(category_key("other -> review") == category_key("other"),
                 "category_key is not the short key")
    ok &= expect(is_allowed("scene/single", "frag-0-0.glsl", "other",
                            [{**good, "category": "other -> review"}]),
                 "long-form category entry missed its row")
    if not ok:
        return 1
    print("[shader-xc] selftest: OK")
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="F2 shader cross-compile gate")
    ap.add_argument("--allowlist", default=str(ALLOWLIST),
                    help="path to allowlist.json (default: alongside this script)")
    ap.add_argument("--report-dir", default=str(HERE),
                    help="directory to write report.md/report.json into")
    ap.add_argument("--selftest", action="store_true",
                    help="run pure-Python allowlist/dump-contract checks and exit "
                         "0/1 (no glslangValidator, spirv-cross or engine needed)")
    args = ap.parse_args(argv)

    if args.selftest:
        return selftest()

    allowlist_path = Path(args.allowlist)
    report_dir = Path(args.report_dir)

    missing = [t for t in ("glslangValidator", "spirv-cross") if not which(t)]
    if missing:
        sys.stderr.write(
            "[shader-xc] SKIP: missing tool(s): %s\n"
            "  Debian/Ubuntu packages: glslang-tools spirv-cross\n"
            "  Fedora packages: glslang spirv-cross\n" % ", ".join(missing)
        )
        return SKIP_CODE

    engine = find_engine()
    if engine is None:
        sys.stderr.write(
            "[shader-xc] SKIP: blackhole_gles3 binary not found; build the "
            "project first or set MESON_BUILD_DIR.\n"
        )
        return SKIP_CODE

    # Validate the allowlist BEFORE any translation: a wildcard entry is a
    # gate defect, not a tolerated failure.  Exit 1.
    try:
        entries = json.loads(allowlist_path.read_text()).get("allow", []) \
            if allowlist_path.is_file() else []
        validate_allowlist(entries)
    except (ValueError, json.JSONDecodeError) as exc:
        sys.stderr.write(f"[shader-xc] FAIL: invalid allowlist: {exc}\n")
        return 1
    allow = entries

    opts = help_options(engine)
    space = build_variant_space(opts)

    work = Path(tempfile.mkdtemp(prefix="shader-xc-",
                                 dir=work_root(engine)))
    for d in ("dump", "spv", "msl"):
        (work / d).mkdir(parents=True, exist_ok=True)

    # screen-role/data assembles no scene shaders (it draws a CPU panel), so
    # it is a documented non-shader variant: record it without dumping.
    NON_SHADER_VARIANTS = {
        "screen-role/data": "data role assembles no scene shaders; "
                            "draws a CPU panel (bh_data_role)",
    }
    jobs = [(engine, work, i, vid, argv)
            for i, (vid, _d, argv) in enumerate(space)
            if vid not in NON_SHADER_VARIANTS]
    dumps: dict[str, dict] = {}
    workers = max(1, min(MAX_PARALLEL_DUMPS, (os.cpu_count() or 2)))
    with cf.ThreadPoolExecutor(max_workers=workers) as ex:
        for vid, vdir, res in ex.map(dump_job, jobs):
            dumps[vid] = res

    # A variant that produced nothing (or timed out) is retried once with a
    # fresh directory: a timed-out dump is a gate failure, not a pass.
    retry_ids = {vid for vid, _d, _a in space
                 if vid != "screen-role/data"
                 and (not dumps.get(vid, {}).get("stages")
                      or dumps.get(vid, {}).get("timeout"))}
    if retry_ids:
        retry_jobs = [(engine, work, 900 + i, vid, argv)
                      for i, (vid, _d, argv) in enumerate(space)
                      if vid in retry_ids]
        sys.stderr.write(
            f"[shader-xc] retrying {len(retry_jobs)} variant(s) that produced "
            "no stages or timed out\n")
        with cf.ThreadPoolExecutor(max_workers=workers) as ex:
            for vid, vdir, res in ex.map(dump_job, retry_jobs):
                if res.get("stages"):
                    dumps[vid] = res

    # Deduplicate identical sources by content hash.  Every distinct source
    # is translated once; rows for any variant that maps to the same source
    # carry the same result and a dedup_of reference.
    distinct: dict[str, str] = {}   # hash -> first stage id translated
    results: dict[str, dict] = {}   # hash -> translation result
    rows: list[dict] = []
    failures: list[dict] = []

    for vid, _desc, _argv in space:
        dinfo = dumps.get(vid) or {}
        stages = dinfo.get("stages", [])
        if vid not in NON_SHADER_VARIANTS and dinfo.get("timeout") \
                and stages:
            # A timed-out dump is a partial stage set: fail the variant and
            # keep the stages it did produce so the report still shows them.
            failures.append({"variant": vid, "stage": "-", "stage_id": "-",
                             "target": "dump",
                             "category": "dump-timeout -> engine dump timed out",
                             "log": (f"dump exceeded {VARIANT_TIMEOUT}s "
                                     f"with {len(stages)} stage(s)"),
                             "excerpt": [], "allowed": False})
            rows.append({"variant": vid, "stage": "-", "stage_id": "-",
                         "glslang": "FAIL", "msl_macos": "FAIL",
                         "msl_ios": "FAIL", "status": "FAIL",
                         "glslang_log": f"dump timed out after "
                                        f"{VARIANT_TIMEOUT}s"})
            continue
        if not stages:
            if vid in NON_SHADER_VARIANTS:
                rows.append({"variant": vid, "stage": "-", "stage_id": "-",
                             "glslang": "N/A", "msl_macos": "N/A",
                             "msl_ios": "N/A", "status": "N/A",
                             "note": NON_SHADER_VARIANTS[vid]})
                continue
            failures.append({"variant": vid, "stage": "-", "stage_id": "-",
                             "target": "dump", "category": "no-stages -> dump produced no shader stages",
                             "log": "", "excerpt": [], "allowed": False})
            rows.append({"variant": vid, "stage": "-", "stage_id": "-",
                         "glslang": "FAIL", "msl_macos": "FAIL",
                         "msl_ios": "FAIL", "status": "FAIL",
                         "glslang_log": "dump produced no shader stages"})
            continue
        for stage in stages:
            key = hashlib.sha256(stage.read_bytes()).hexdigest()
            sid = stage_id(vid, stage)
            if key not in distinct:
                distinct[key] = sid
                results[key] = translate(work, sid.replace("#", "_")
                                         .replace("/", "_"), stage)
            res = results[key]
            dedup_of = None if distinct[key] == sid else distinct[key]
            row = {
                "variant": vid, "stage": stage.name, "stage_id": sid,
                "source_hash": key[:16],
                "glslang": res["glslang"], "msl_macos": res["msl_macos"],
                "msl_ios": res["msl_ios"],
            }
            if dedup_of:
                row["dedup_of"] = dedup_of
            if res["glslang_log"]:
                row["glslang_log"] = res["glslang_log"]
            if res["glslang_excerpt"]:
                row["glslang_excerpt"] = res["glslang_excerpt"]
            if res["glslang_category"]:
                row["glslang_category"] = res["glslang_category"]
            if res["msl_macos_log"]:
                row["msl_macos_log"] = res["msl_macos_log"]
            if res["msl_ios_log"]:
                row["msl_ios_log"] = res["msl_ios_log"]
            if res["msl_macos_bytes"]:
                row["msl_macos_bytes"] = res["msl_macos_bytes"]
            if res["msl_ios_bytes"]:
                row["msl_ios_bytes"] = res["msl_ios_bytes"]

            if res["glslang"] == "FAIL":
                cat = res["glslang_category"]
                ckey = category_key(cat)
                allowed = is_allowed(vid, stage.name, ckey, allow)
                row["allowed"] = allowed
                row["status"] = "ALLOWED" if allowed else "FAIL"
                f = {"variant": vid, "stage": stage.name, "stage_id": sid,
                     "target": "glslang", "category": ckey,
                     "category_hint": cat,
                     "log": res["glslang_log"],
                     "excerpt": res["glslang_excerpt"],
                     "allowed": allowed}
                if not allowed:
                    failures.append(f)
                else:
                    row["category"] = ckey
            else:
                bad_targets = []
                for tgt in ("msl_macos", "msl_ios"):
                    if res[tgt] == "FAIL":
                        cat = res[f"{tgt}_category"]
                        ckey = category_key(cat)
                        allowed = is_allowed(vid, stage.name, ckey, allow)
                        f = {"variant": vid, "stage": stage.name,
                             "stage_id": sid, "target": tgt,
                             "category": ckey, "category_hint": cat,
                             "log": res[f"{tgt}_log"],
                             "excerpt": res[f"{tgt}_excerpt"],
                             "allowed": allowed}
                        if not allowed:
                            failures.append(f)
                            bad_targets.append(tgt)
                        else:
                            row["allowed"] = True
                            row["category"] = ckey
                row["status"] = "PASS" if not bad_targets else "FAIL"
            rows.append(row)

    n_variants = len(space)
    n_rows = len(rows)
    n_stage_rows = sum(1 for r in rows if r["stage"] != "-")
    n_na = sum(1 for r in rows if r["glslang"] == "N/A")
    n_glslang_all = sum(1 for r in rows if r["glslang"] == "PASS")
    n_glslang_fail = sum(1 for r in rows if r["glslang"] == "FAIL")
    n_mac_pass = sum(1 for r in rows if r["msl_macos"] == "PASS")
    n_mac_fail = sum(1 for r in rows if r["msl_macos"] == "FAIL")
    n_ios_pass = sum(1 for r in rows if r["msl_ios"] == "PASS")
    n_ios_fail = sum(1 for r in rows if r["msl_ios"] == "FAIL")

    report = {
        "variant_space": {
            "spec": [{"id": v[0], "description": v[1]} for v in space],
            "variant_count": n_variants,
            "non_shader_variants": [
                {"id": r["variant"], "note": r.get("note", "")}
                for r in rows if r["glslang"] == "N/A"
            ],
            "excluded": (
                "classics_shader and xshadertoy programmes are separate "
                "binaries (classics_*, xshadertoy_*), not assembled by "
                "gles3_blackhole, so they are not part of the Black Hole "
                "binary's runtime GLSL variant space."
            ),
        },
        "tools": {
            "glslang": run(["glslangValidator", "--version"]).stdout.strip()
            .splitlines()[:1],
            "spirv_cross": "installed",
            "glslang_flags": GLSLANG_FLAGS,
            "msl_version": MSL_VERSION,
            "version_note": (
                "glslang's SPIR-V front end rejects `#version 300 es` outright "
                "('ES shaders for SPIR-V require version 310 or higher'); the "
                "gate passes --glsl-version 310es, which overrides the "
                "parsed version in place. The dumped source on disk stays "
                "byte-identical to what the engine hands glShaderSource. "
                "This is a glslang engine constraint, not a shader defect."
            ),
        },
        "platform_note": (
            "SPIR-V is cross-compiled to MSL for macOS and iOS on Linux. "
            "MSL cannot be compiled to metallib here (no xcrun metal on Linux); "
            "the orchestrator runs xcrun metal on a Mac."
        ),
        "counts": {
            "variants": n_variants,
            "rows": n_rows,
            "stages": n_stage_rows,
            "distinct_sources": len(distinct),
            "non_shader_variants": n_na,
            "glslang_pass": n_glslang_all,
            "glslang_fail": n_glslang_fail,
            "msl_macos_pass": n_mac_pass,
            "msl_macos_fail": n_mac_fail,
            "msl_ios_pass": n_ios_pass,
            "msl_ios_fail": n_ios_fail,
            "failures": len(failures),
            "allowed_failures": sum(1 for r in rows
                                    if r.get("allowed") is True),
        },
        "rows": rows,
        "failures": failures,
        "allowed_failures": [
            {"variant": r["variant"], "stage": r["stage"],
             "category": r.get("category", "")}
            for r in rows if r.get("allowed") is True
        ],
        "allowlist_policy": (
            "A translation failure fails the run unless allowlist.json has an "
            "exact entry (variant/stage/category) with a reason. Wildcard "
            "entries are rejected. Allowed failures are listed above and still "
            "shown as FAIL in the table."
        ),
    }
    report_dir.mkdir(parents=True, exist_ok=True)
    (report_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n")

    lines = [
        "# Shader cross-compile gate (F2)",
        "",
        f"Variants enumerated: **{n_variants}**  ",
        f"Stage rows: **{n_stage_rows}**  ",
        f"Distinct sources: **{len(distinct)}**",
        "",
        f"- glslangValidator (Vulkan SPIR-V): **{n_glslang_all}/{n_stage_rows} "
        "pass**",
        f"- spirv-cross --msl (macOS, MSL {MSL_VERSION}): **{n_mac_pass}/"
        f"{n_stage_rows} pass**",
        f"- spirv-cross --msl-ios (iOS, MSL {MSL_VERSION}): **{n_ios_pass}/"
        f"{n_stage_rows} pass**",
        "",
        "MSL cannot be compiled to metallib on Linux (no `xcrun metal`); "
        "the orchestrator runs that step on a Mac.",
        "",
        "`screen-role/data` is a non-shader variant (the data role builds no "
        "scene shaders; it draws a CPU panel).",
        "",
        "| variant | stage | glslang | msl-macos | msl-ios |",
        "|---|---|---|---|---|",
    ]
    for r in rows:
        lines.append(f"| {r['variant']} | {r['stage']} | {r['glslang']} | "
                     f"{r['msl_macos']} | {r['msl_ios']} |")
    if failures:
        lines += ["", "## Failures", ""]
        for f in failures:
            lines.append(
                f"- `{f['variant']}` / `{f['stage']}` ({f['target']}): "
                f"{f['category']}")
            if f["log"]:
                lines.append(f"  - log: `{f['log']}`")
    allowed_rows = [r for r in rows if r.get("allowed") is True]
    if allowed_rows:
        lines += ["", "## Allowed failures (reviewed, see allowlist.json)", ""]
        for r in allowed_rows:
            lines.append(f"- `{r['variant']}` / `{r['stage']}`: "
                         f"{r.get('category', '')} (allowed)")
    (report_dir / "report.md").write_text("\n".join(lines) + "\n")

    print(f"[shader-xc] variants={n_variants} rows={n_rows} "
          f"stages={n_stage_rows} distinct={len(distinct)} "
          f"glslang={n_glslang_all}/{n_stage_rows} "
          f"msl-macos={n_mac_pass}/{n_stage_rows} "
          f"msl-ios={n_ios_pass}/{n_stage_rows}")
    if failures:
        sys.stderr.write("[shader-xc] FAIL: translation failures:\n")
        for f in failures:
            sys.stderr.write(
                f"  - {f['variant']} / {f['stage']} [{f['target']}]: "
                f"{f['category']} :: {f['log']}\n")
        sys.stderr.write("Add reviewed entries to tools/shader-xc/allowlist.json "
                         "(exact variant+stage+category, with a reason) only "
                         "after inspecting each construct.\n")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
