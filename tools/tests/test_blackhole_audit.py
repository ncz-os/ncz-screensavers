# SPDX-License-Identifier: Apache-2.0
"""Production-path regressions for the 2026-10-27 audit.

Shader tests inspect active call sites and compile every specialization; they
are not a substitute for GPU image comparisons. Scalar probes evaluate the
expressions read from production, rather than a copy of the intended formula.
"""

import importlib.machinery
import importlib.util
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

ROOT = Path(os.environ.get("BH_AUDIT_ROOT", Path(__file__).resolve().parents[2]))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bh_zoom_variants import ZOOM_VARIANTS  # noqa: E402

FRAG = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
C = (ROOT / "src/gles3_blackhole.c").read_text()


def body(source, signature):
    start = source.index("{", source.index(signature))
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start + 1 : end - 1]


def test_single_hole_flow_is_called_in_the_ray_loop():
    main = body(FRAG, "void main()")
    loop = body(main, "for(int i=0;i<BH_MARCH_CAP;i++)")
    volume = body(loop, "if(u_flow>.5)")
    assert "toDiskLocal(mix(old,pos," in volume
    assert "flow_sample(mid,1.,dl,closeFX)" in volume
    assert "color+=trans*emitted" in volume
    assert "trans*=" in volume
    assert "if(u_flow<.5&&rd>u_isco" in loop
    assert "u_flow<.5&&rd<u_tde3.z" in loop


def test_scene_volume_uses_timeline_and_shared_ring():
    volume = body(FRAG, "vec3 sceneFlow(")
    assert "u_fx.z*flow_sample(" in volume
    assert "u_scn.w*flow_sample(X*k,1.,dt*k,drama)" in volume
    # Both compiled branches of traceMulti must actually call it.
    multi = FRAG[FRAG.index("#if BH_LIGHT") : FRAG.index("#if BH_SCENE==3")]
    assert multi.count("sceneFlow(") == 3
    assert "color+=trans*emitted" in multi


def test_tde_emission_is_not_squared():
    main = body(FRAG, "void main()")
    crossing = body(main, "if(rd>u_isco-.2&&rd<70.)")
    assert "e*=u_disk_emission" not in crossing
    assert "e+=u_disk_emission*sd*tdeStreamColor" in crossing
    assert "disk_color(x,diskN,closeFX)*u_tde3.w" in crossing
    assert "color+=trans*e;" in crossing
    assert "u_disk_emission*(sheet+dsl.y)" in body(FRAG, "vec3 disk_color(")


def test_frequency_extrapolation_cannot_reach_negative_pow_base():
    tint = body(FRAG, "vec3 palTint(")
    assignments = re.findall(r"(?:float )?Dcolor=([^;]+);", tint)
    mix = lambda a, b, k: a * (1 - k) + b * k
    for d in (0.2294, 0.5, 1.0, 2.0):
        for shift in (0, 1, 2):
            env = {
                "D": d,
                "u_doppler_shift": shift,
                "dopplerStrength": lambda: 1.0,
                "mix": mix,
                "max": max,
            }
            for expr in assignments:
                env["Dcolor"] = eval(expr, {"__builtins__": {}}, env)
            assert env["Dcolor"] > 0
            if shift <= 1:
                assert env["Dcolor"] == mix(1, d, shift)


def test_stylized_color_uses_the_doppler_controls():
    disk = body(FRAG, "vec3 disk_color(")
    assert "dopColor=mix(1.,dop,u_doppler_shift*dopplerStrength())" in disk
    assert "heat*dopColor*grav" in disk
    assert "(dopColor-.35)" in disk
    assert "palTint(u_pal_a,hm,dop,grav,r,a,paletteT" in disk


def test_companion_basis_maps_disk_vectors_into_world():
    init = body(FRAG, "void compInit(")
    assert "g_cEx=fromDiskLocal(vec3(1.,0.,0.),diskN)" in init
    assert "g_cEy=fromDiskLocal(vec3(0.,1.,0.),diskN)" in init
    assert "g_cC=R*(cos(g_cTh)*g_cEx+sin(g_cTh)*g_cEy)" in init
    for signature, variable in [
        ("vec3 toDiskLocal(", "p"),
        ("vec3 fromDiskLocal(", "q"),
    ]:
        transform = body(FRAG, signature)
        assert (
            f"n.z<0.?vec3({variable}.x,-{variable}.y,-{variable}.z):{variable}"
            in transform
        )


def test_capture_fades_after_display_transform():
    raw = body(FRAG, "if(u_dither<-.5)")
    assert "u_fade" not in raw
    capture = body(C, "static int bh_capture_still(State*s){")
    assert "c[j]=v*s->last_fade" in capture
    assert capture.index("powf(") < capture.index("c[j]=v*s->last_fade")


def test_capture_validates_pattern_and_reports_write_errors(tmp_path):
    capture = body(C, "static int bh_capture_still(State*s){")
    assert capture.index("bh_capture_pattern_ok(p)") < capture.index("snprintf(path,")
    failure = body(capture, "if(png16(")
    assert "ncz_harness_die(1)" in failure
    assert (
        "invalid capture size" in capture and "bh_capture_size(ncz_opts_get" in capture
    )
    src = tmp_path / "capture.c"
    src.write_text(
        '#include "blackhole_capture.h"\nint main(int n,char **v){int w,h;return (n==3?bh_capture_size(v[2],&w,&h):(n==2 && bh_capture_pattern_ok(v[1])))?0:1;}\n'
    )
    exe = tmp_path / "capture"
    subprocess.run(
        ["cc", "-I", str(ROOT / "src"), str(src), "-o", str(exe)], check=True
    )
    for pattern in ("a.png", "a-%d.png", "a-%04d.png", "a-%%-%9d.png"):
        assert subprocess.run([str(exe), pattern], check=False).returncode == 0
    for pattern in (
        "a-%s",
        "a-%n",
        "a-%d-%d",
        "a-%ld",
        "a-%",
        "a-%100d",
        "a-%*d",
        "a-%1$d",
    ):
        assert subprocess.run([str(exe), pattern], check=False).returncode != 0

    for size in ("16x16", "1920x1080", "32768x32768"):
        assert subprocess.run([str(exe), "size", size], check=False).returncode == 0
    for size in (
        "15x16",
        "0x0",
        "999999999999999999999999x16",
        "64x64junk",
        "16x",
        "32769x16",
    ):
        assert subprocess.run([str(exe), "size", size], check=False).returncode != 0


@pytest.fixture
def launcher(monkeypatch):
    loader = importlib.machinery.SourceFileLoader(
        "bh_audit_launcher", str(ROOT / "launcher/ncz-screensaver")
    )
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    monkeypatch.setenv(
        "NCZ_SCREENSAVER_OPTIONS", str(ROOT / "assets/screensaver-chooser/options")
    )
    return mod


@pytest.mark.parametrize("value", ["nan", "NaN", "inf", "-inf"])
def test_cli_refuses_nonfinite_blackhole_values(launcher, monkeypatch, value):
    monkeypatch.setattr(
        launcher, "cmd_set", lambda *a: pytest.fail("invalid value persisted")
    )
    with pytest.raises(SystemExit, match="invalid value"):
        launcher.cmd_set_option(
            SimpleNamespace(hack="blackhole_gles3", name="disk-emission", value=value)
        )


@pytest.mark.parametrize("exit_code,write_new", [(0, False), (1, False), (1, True)])
def test_still_cannot_publish_stale_or_failed_capture(
    launcher, monkeypatch, tmp_path, exit_code, write_new
):
    out = tmp_path / "still.png"
    out.write_bytes(b"previous good image")
    part = out.with_name(out.name + ".part.png")
    part.write_bytes(b"stale image")
    monkeypatch.setattr(launcher, "build_child_env", lambda *a, **k: {})

    def run(*a, **k):
        if write_new:
            part.write_bytes(b"incomplete new image")
        return SimpleNamespace(returncode=exit_code, stderr=b"failed")

    monkeypatch.setattr(launcher.subprocess, "run", run)
    code, _ = launcher.render_still(
        "blackhole_gles3", {}, "64x64", out, binary="/unused"
    )
    assert code == 5
    assert out.read_bytes() == b"previous good image"
    assert not part.exists()


@pytest.mark.parametrize("scene", range(7))
@pytest.mark.parametrize("light", range(2))
@pytest.mark.parametrize("thermal", range(2))
def test_every_shader_specialization_compiles(tmp_path, scene, light, thermal):
    compiler = shutil.which("glslangValidator")
    if not compiler:
        pytest.skip("glslangValidator unavailable")
    path = tmp_path / "blackhole.frag"
    first, rest = FRAG.split("\n", 1)
    variants = ZOOM_VARIANTS.values() if scene == 4 else ((),)
    for flags in variants:
        extra = "".join(f"#define {flag} 1\n" for flag in flags)
        path.write_text(
            f"{first}\n#define BH_SCENE {scene}\n#define BH_LIGHT {light}\n"
            f"#define BH_THERMAL {thermal}\n{extra}{rest}"
        )
        subprocess.run(
            [compiler, "-S", "frag", str(path)], check=True, capture_output=True, text=True
        )


@pytest.fixture(scope="module")
def option_binary(tmp_path_factory):
    directory = tmp_path_factory.mktemp("bh-options")
    src = directory / "options.c"
    src.write_text("""#include "blackhole_opts.h"
#include "ncz_harness_cfg.h"
const ncz_opt_def *ncz_hack_options(size_t *n,const char **prefix,const char **group){
*n=BH_NOPTS;*prefix="NCZ_BLACKHOLE_";*group="blackhole";return BH_OPTS;}
int main(int argc,char **argv){return ncz_harness_cfg_init(argc,argv);}
""")
    exe = directory / "options"
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-I",
            str(ROOT / "src"),
            str(src),
            str(ROOT / "src/ncz_options.c"),
            str(ROOT / "src/ncz_harness_cfg.c"),
            "-lm",
            "-o",
            str(exe),
        ],
        check=True,
    )
    return exe


def test_complete_compiled_schema_matches_chooser(option_binary):
    result = subprocess.run(
        [str(option_binary), "--dump-schema"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert (
        result.stdout
        == (ROOT / "assets/screensaver-chooser/options/blackhole.tsv").read_text()
    )
    seed = next(
        l.split("\t") for l in result.stdout.splitlines() if l.startswith("seed\t")
    )
    assert int(seed[4]) == 4294967295


def test_every_preset_key_is_validated_by_real_cli(
    option_binary, monkeypatch, tmp_path
):
    import configparser
    import os

    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path))
    monkeypatch.setenv("NCZ_BLACKHOLE_CONFIG", str(tmp_path / "absent"))
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    for path in sorted(
        (ROOT / "assets/screensaver-chooser/options/presets/blackhole").glob("*.conf")
    ):
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read(path)
        args = [f"--{k}={v}" for k, v in cfg["blackhole"].items()]
        result = subprocess.run(
            [str(option_binary), "--print-config", *args],
            cwd=ROOT,
            env=env,
            check=True,
            capture_output=True,
            text=True,
        )
        assert not result.stderr, (path.name, result.stderr)
        actual = dict(l.split("=", 1) for l in result.stdout.splitlines())
        for key, value in cfg["blackhole"].items():
            try:
                assert float(actual[key]) == pytest.approx(float(value), rel=1e-8)
            except ValueError:
                assert actual[key] == value


@pytest.mark.parametrize(("palette", "preset_options"), [
    ("ember", {"spin": "0.6"}),
    ("frost", {"spin": "0.7", "disk-streaks": "0.6"}),
])
def test_hybrid_palette_cli_env_cycle_and_preset(option_binary, tmp_path, palette, preset_options):
    import configparser
    import os

    preset_dir = ROOT / "assets/screensaver-chooser/options/presets/blackhole"
    env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_BLACKHOLE_")}
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    env.update(NCZ_PRESET_DIR=str(preset_dir), NCZ_BLACKHOLE_CONFIG=str(tmp_path / "absent"))

    def config(*args, **options):
        result = subprocess.run(
            [str(option_binary), "--print-config", *args],
            cwd=ROOT, env={**env, **options}, check=True, capture_output=True, text=True,
        )
        assert not result.stderr
        return dict(line.split("=", 1) for line in result.stdout.splitlines())

    defaults = config()
    assert defaults["cycle-palettes"] == ""
    assert float(defaults["disk-streaks"]) == 0
    assert config(f"--palette={palette}")["palette"] == palette
    assert config(NCZ_BLACKHOLE_COLORS=palette)["palette"] == palette
    cycle = f"kipthorne,{palette}"
    assert config(f"--cycle-palettes={cycle}")["cycle-palettes"] == cycle
    assert float(config("--disk-streaks=1")["disk-streaks"]) == 1
    expected = {
        "palette": palette, "flyby": "sweep", "inclination": "45",
        "sweep-range": "8", "distance-min": "8", "distance-max": "14",
        "exposure": "1.2", **preset_options,
    }
    parser = configparser.ConfigParser(interpolation=None)
    assert parser.read(preset_dir / f"{palette}.conf")
    assert dict(parser["blackhole"]) == expected
    actual = config(f"--preset={palette}")
    assert {key: actual[key] for key in expected} == expected


def test_disk_streaks_rejects_invalid_values(option_binary, tmp_path, monkeypatch):
    monkeypatch.setenv("NCZ_BLACKHOLE_CONFIG", str(tmp_path / "absent"))
    monkeypatch.setenv("NCZ_BLACKHOLE_DISK_STREAKS", "0.6")
    invalid = ("-1", "2", "1e9", "nan", "abc", "")
    for value in invalid:
        result = subprocess.run(
            [str(option_binary), "--print-config", f"--disk-streaks={value}"],
            cwd=ROOT, check=True, capture_output=True, text=True,
        )
        assert "[opts] command line: invalid value" in result.stderr
        config = dict(line.split("=", 1) for line in result.stdout.splitlines())
        assert float(config["disk-streaks"]) == .6
    print(f"disk-streaks rejected {len(invalid)} invalid values and kept 0.6")


def test_large_integer_is_rejected_without_crashing(launcher, monkeypatch):
    monkeypatch.setattr(
        launcher, "cmd_set", lambda *a: pytest.fail("invalid value persisted")
    )
    with pytest.raises(SystemExit, match="invalid value"):
        launcher.cmd_set_option(
            SimpleNamespace(hack="blackhole_gles3", name="seed", value="9" * 400)
        )


def test_light_flow_samples_the_escaped_leg():
    light = FRAG[FRAG.index("#if BH_LIGHT") : FRAG.index("// Rich mode and light sheets:")]
    tail = body(light, "if(!cap&&u_flow>.5)")
    assert "sceneFlow(x+d*" in tail and "color+=trans*emitted" in tail


def test_spherical_extent_reaches_emission():
    volume = body(FRAG, "vec3 flow_sample(")
    sphere = body(volume, "if(u_flow>2.5)")
    assert "radial=pow(radial,mix(1.5,.5,u_flow_extent))" in sphere
    assert "drama)*radial*dt" in sphere


def test_multihole_lensing_switch_reaches_both_integrators():
    light = FRAG[FRAG.index("#if BH_LIGHT") : FRAG.index("// Rich mode and light sheets:")]
    rich = FRAG[FRAG.index("// Rich mode and light sheets:") : FRAG.index("#if BH_SCENE==3")]
    assert "float al=u_lensing*" in light
    assert "v+=u_lensing*acc*(.5*(dt+prevStep))" in rich
    main = body(FRAG, "void main()")
    assert "!captured&&u_lensing>.5&&u_gw.x>0." in main
    assert "dsky=normalize(dsky+" in main
    assert "gwGlow" not in main


def test_documented_options_cover_the_whole_schema():
    doc = (ROOT / "docs/BLACKHOLE-OPTIONS.md").read_text()
    rows = [
        l.split("\t")
        for l in (ROOT / "assets/screensaver-chooser/options/blackhole.tsv")
        .read_text()
        .splitlines()
        if l and not l.startswith("#")
    ]
    for name, typ, default, lo, hi, choices, label, desc, group, env in rows:
        assert f"| `--{name}` | {typ} | `{default or '(empty)'}` |" in doc
        assert desc in doc
        section = doc.split(f"## {group}\n", 1)[1].split("\n## ", 1)[0]
        assert f"| `--{name}` |" in section
    modes = (ROOT / "docs/blackhole/MODES.md").read_text()
    assert "T_obs = g × T_em" in modes
    assert "Future work (not done): smooth timed transition" not in modes


def test_both_option_docs_state_the_same_option_count():
    """The two option docs must agree on how many runtime options there are.

    `docs/BLACKHOLE-OPTIONS.md` (prose, grouped by option group) and
    `docs/BLACKHOLE_OPTIONS.md` (generated from the chooser TSV, one row per
    option) are read as the same schema by different audiences. Stating
    different totals is a documentation bug even when every individual row is
    right, and neither count gate catches it: the runtime doc's gate compares
    its own claim with its own rows, and the prose doc's gate above only checks
    that every schema row appears. So the totals are pinned against the schema
    and against each other here.
    """
    schema = [
        l.split("\t")
        for l in (ROOT / "assets/screensaver-chooser/options/blackhole.tsv")
        .read_text()
        .splitlines()
        if l and not l.startswith("#")
    ]
    # The chooser TSV carries no header row today (its first line is the
    # `flight-glare` option), but a column-header row would otherwise be read
    # as an option named after the first column and break the equality below
    # with a misleading diff. Drop any such row by shape: a header's cells are
    # column names, never a `NCZ_BLACKHOLE_*` environment name, so a row whose
    # last column does not look like an env name is not an option row.
    schema = [row for row in schema if row[-1].startswith("NCZ_BLACKHOLE_")]
    header = (ROOT / "src/blackhole_opts.h").read_text()
    # BH_OPTS names are quoted C string literals; the identifier alphabet is
    # [A-Za-z0-9_-] (today all lowercase with dashes, but an underscored name
    # must not be silently dropped from the set and hide real drift).
    names = set(re.findall(r'^\s*\{"([A-Za-z0-9_-]+)"', header, re.MULTILINE))
    # Retired options are still read from old settings but offered nowhere.
    retired = set(re.findall(r'"Retired",\s*"[^"]*",\s*"Retired"', header))
    assert len(retired) == 1
    names -= {"seasonal"}
    assert names == {row[0] for row in schema}, (
        "BH_OPTS and the chooser schema disagree; fix the schema first"
    )
    total = len(names)

    prose_doc = (ROOT / "docs/BLACKHOLE-OPTIONS.md").read_text()
    runtime_doc = (ROOT / "docs/BLACKHOLE_OPTIONS.md").read_text()
    prose = re.search(r"all (\d+) Black Hole options", prose_doc)
    assert prose, "docs/BLACKHOLE-OPTIONS.md no longer states its option count"
    runtime = re.search(r"all (\d+) options below", runtime_doc)
    assert runtime, "docs/BLACKHOLE_OPTIONS.md no longer states its option count"

    assert int(prose.group(1)) == total, (
        f"docs/BLACKHOLE-OPTIONS.md says {prose.group(1)} options, "
        f"the schema has {total}"
    )
    assert int(runtime.group(1)) == total, (
        f"docs/BLACKHOLE_OPTIONS.md says {runtime.group(1)} options, "
        f"the schema has {total}"
    )
    assert prose.group(1) == runtime.group(1), (
        f"the two option docs disagree on the count: "
        f"{prose.group(1)} vs {runtime.group(1)}"
    )


def test_palette_holds_every_theme_and_the_holidays():
    """One Palette control: no separate holiday row in the shipped schema."""
    schema = ROOT / "assets/screensaver-chooser/options/blackhole.tsv"
    options = {row.split("\t")[0]: row.split("\t")
               for row in schema.read_text().splitlines() if row and not row.startswith("#")}
    choices = options["palette"][5].split(",")
    assert "seasonal" not in options
    assert "holidays" in choices
    assert choices[-1] == "random"  # a choice, not a palette
    assert options["cycle-palettes"][5].split(",") == [c for c in choices if c not in ("holidays", "random")]


def test_option_test_parser_preserves_literal_choice_lists():
    loader = importlib.machinery.SourceFileLoader(
        "bh_geometry_parser", str(ROOT / "tools/tests/test_blackhole_geometry.py")
    )
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    rows = module.parse_opts_h()
    assert rows["doppler"]["choices"] == "on,off,cinematic"
    assert (
        rows["scene"]["choices"]
        == "single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,xray-binary,precessing-jets,colliding-winds,supernova-remnant,type-ia,wormhole,birth-collapse,birth-neutron,core-collapse,grb,grb-far,random"
    )
    assert ",cygnus,ember,frost,lilac," in rows["palette"]["choices"]


def test_scene_and_flyby_rng_use_the_resolved_integer_seed():
    init = body(C, "static void init_blackhole(")
    assert init.index("uint32_t z=seed()") < init.index("g_b.sc.seed=z")
    assert init.index("g_b.sc.seed=z") < init.index("s->v[0]=(float)z")
    frame = body(C, "static void bh_frame_uniforms(")
    assert "uint32_t sd=s->launch_seed;" in frame
    assert "(uint32_t)s->v[0]" not in frame
    assert "hash32(sd," in frame
