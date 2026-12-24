# SPDX-License-Identifier: Apache-2.0
"""FB1639: the cinematic post path stays opt-in, documented and wired.

The post chain (hdr, bloom-mode=karis, auto-exposure-mode=histogram,
tonemap=agx, grade>0) must be its own render option on every surface the
chooser reads, and must be completely dormant at the defaults so a default
launch renders exactly what it rendered before. These checks pin:

  1. the four new rows and the agx tone-map value in the engine table;
  2. the chooser TSV rows and both option documents, byte for byte on the
     fields the chooser parses (type, default, range, choices, env name);
  3. the `cinematic` preset that turns the chain on together;
  4. the wiring itself: linear scene output through the shader's existing
     dither branch, a float target with the extension/FBO fallback, the
     6-level Karis chain, the composite modes, and the g_b.post gate that
     keeps every one of them off at the defaults.
"""

import importlib.machinery
import importlib.util
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/blackhole_opts.h").read_text()
TSV = (ROOT / "assets/screensaver-chooser/options/blackhole.tsv").read_text()
DOC = (ROOT / "docs/BLACKHOLE_OPTIONS.md").read_text()
DOC_DASH = (ROOT / "docs/BLACKHOLE-OPTIONS.md").read_text()
POST_H = (ROOT / "src/bh_cinematic_post.h").read_text()
ENGINE = (ROOT / "src/gles3_blackhole.c").read_text()
FRAG = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
PRESET = ROOT / "assets/screensaver-chooser/options/presets/blackhole/cinematic.conf"
PRESETS_TSV = (ROOT / "assets/screensaver-chooser/presets.tsv").read_text()

NEW = {
    "hdr": ("enum", "off", "", "", "off,on", "NCZ_BLACKHOLE_HDR"),
    "bloom-mode": ("enum", "legacy", "", "", "legacy,karis", "NCZ_BLACKHOLE_BLOOM_MODE"),
    "auto-exposure-mode": (
        "enum", "flight", "", "", "flight,histogram", "NCZ_BLACKHOLE_AUTO_EXPOSURE_MODE"),
    "grade": ("float", "0", "0", "1", "", "NCZ_BLACKHOLE_GRADE"),
}


def tsv_row(name):
    return next(line.split("\t") for line in TSV.splitlines() if line.startswith(name + "\t"))


def header_row(name):
    """The engine table entry for `name`, as its fields appear in source."""
    m = re.search(r'\{\s*"' + re.escape(name) + r'"\s*,\s*NCZ_OPT_(\w+)\s*,\s*"([^"]*)"\s*,'
                  r'([^,]*),\s*([^,]*),\s*"([^"]*)"', HEADER)
    assert m, f"{name} is not in BH_OPTS"
    return m.group(1).lower(), m.group(2), m.group(3).strip(), m.group(4).strip(), m.group(5)


def doc_rows():
    body = re.search(r"^## Options\n(.*?)(?=^## )", DOC, re.MULTILINE | re.DOTALL).group(1)
    return [line for line in body.splitlines() if line.startswith("| `")]


def load_generate_catalog():
    path = (ROOT / "tools/generate-catalog.py").resolve()
    loader = importlib.machinery.SourceFileLoader("generate_catalog_post", str(path))
    spec = importlib.util.spec_from_loader("generate_catalog_post", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def test_engine_rows_default_to_the_pre_option_path():
    for name, (typ, default, lo, hi, choices, _env) in NEW.items():
        got_type, got_default, got_lo, got_hi, got_choices = header_row(name)
        assert got_type == typ, f"{name}: type"
        assert got_default == default, f"{name}: default must stay off/legacy/flight/0"
        if choices:
            assert got_choices == choices, f"{name}: choices"
    # grade is bounded, and 0 (the default) is inside the range.
    assert header_row("grade")[2] == "0" and header_row("grade")[3] == "1"


def test_tonemap_gained_agx_without_touching_the_existing_values():
    got = header_row("tonemap")[4].split(",")
    assert got[:3] == ["classic", "luminance", "aces"], "existing values keep their order"
    assert got[3:] == ["agx"]


def test_tsv_rows_match_the_engine_table():
    for name, (typ, default, lo, hi, choices, env) in NEW.items():
        row = tsv_row(name)
        assert row[0] == name
        assert row[1] == typ, f"{name}: tsv type"
        assert row[2] == default, f"{name}: tsv default"
        assert row[3] == lo and row[4] == hi, f"{name}: tsv range"
        assert row[5] == choices, f"{name}: tsv choices"
        assert row[-1] == env, f"{name}: tsv env column"
    assert tsv_row("tonemap")[5] == "classic,luminance,aces,agx"


def test_options_doc_lists_the_rows_and_counts_them():
    rows = doc_rows()
    assert len(rows) == int(re.search(r"all (\d+) options below", DOC).group(1))
    for name, (typ, default, _lo, _hi, _choices, env) in NEW.items():
        row = next(r for r in rows if r.startswith(f"| `{name}` |"))
        assert f"| `{default}` |" in row, f"{name}: doc default"
        assert f"`{env}`" in row, f"{name}: doc env"
    assert "## Cinematic post" in DOC
    assert "bit-identical" in DOC


def test_prose_options_doc_covers_the_rows():
    for name, (typ, default, _lo, _hi, _choices, _env) in NEW.items():
        assert f"| `--{name}` | {typ} | `{default}` |" in DOC_DASH, f"{name}: row"
    image = DOC_DASH.split("## Image\n", 1)[1].split("\n## ", 1)[0]
    for name in NEW:
        assert f"| `--{name}` |" in image, f"{name}: must be in the Image section"


def test_cinematic_preset_turns_the_chain_on_together():
    text = PRESET.read_text()
    assert text.startswith("[preset]\n")
    body = text.split("[blackhole]\n", 1)[1]
    values = dict(
        line.split("=", 1) for line in body.splitlines() if "=" in line and not line.startswith("#")
    )
    assert values["hdr"] == "on"
    assert values["bloom-mode"] == "karis"
    assert values["auto-exposure-mode"] == "histogram"
    assert values["tonemap"] == "agx"
    assert float(values["grade"]) > 0
    assert "blackhole_gles3--cinematic\t" in PRESETS_TSV
    assert "--preset=cinematic" in PRESETS_TSV


def test_presets_tsv_matches_the_generator():
    generate = load_generate_catalog()
    rows = generate.build_presets(ROOT, generate.ship_list((ROOT / "meson.build").read_text()))
    committed = [line for line in PRESETS_TSV.splitlines() if line and not line.startswith("#")]
    assert committed == rows, "presets.tsv drifted from the generator"


def test_post_shader_has_the_documented_chain():
    assert "#define BH_POST_LEVELS 6" in POST_H
    assert "1./(1.+luma(c))" in POST_H, "Karis luma weighting"
    assert "max(col-vec3(.55),vec3(0.))" in POST_H, "bright-pass threshold on the first downsample"
    assert "agx(vec3 c)" in POST_H
    assert "min(13,1)" not in POST_H
    for mode in ("c/(1.+c)", "aces(c)", "agx(c)", "c/(1.+L)"):
        assert mode in POST_H, f"composite lost a tone-map mode: {mode}"
    assert "if(grade>0.)" in POST_H and "hash(gl_FragCoord.xy+vec2(frame*13.17" in POST_H
    assert "smoothstep(.5,1.,l)" in POST_H, "hot-highlight desaturation"


def test_engine_wires_it_opt_in_only():
    # The gate: nothing runs, and nothing compiles, unless an option is set.
    assert ("b->post=b->hdr_mode||b->bloom_mode||b->ae_mode||b->grade>0.f||b->tm_mode==3;"
            in ENGINE)
    assert "if(!g_b.post)return 0;" in ENGINE, "post ready must refuse at the defaults"
    assert 'strstr(e,"EXT_color_buffer_float")' in ENGINE
    assert 'strstr(e,"EXT_color_buffer_half_float")' in ENGINE
    assert "p->refused=1" in ENGINE, "capability fallback"
    # The scene writes linear radiance through the existing capture branch,
    # and the default draw still passes dither=1 (the in-shader transform).
    assert "if(u_dither<-.5){fragColor=vec4(max(color,0.),1.);return;}" in FRAG
    assert "bh_draw_pass(s,rw,rh,bt,now()-s->started,steps,jx,jy,post?-1.f:1.f);" in ENGINE
    # TAA runs on the float target when the post chain is active.
    assert "int taa=bh_taa_begin(s,rw,rh,post);" in ENGINE
    assert "if(fp)glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F" in ENGINE
    # Capture uses the same programs.
    assert "bh_post_capture(s,g_cap.acc,g_cap.W,g_cap.H,g_cap.fbo,g_cap.fl" in ENGINE


def test_composite_is_the_final_pass_over_the_scene():
    # The composite binds the finished target (film optics apply after it,
    # because they are a display-space pass) and never the scene target.
    assert "if(post)bh_post_frame(s,rw,rh,display_target,bt);" in ENGINE
    assert "if(film)bh_film_end(s,finished);" in ENGINE
    # Grade is the only grain source and it is deterministic per frame.
    assert 'glUniform1f(glGetUniformLocation(p->program,"frame"),(float)frame);' in ENGINE
