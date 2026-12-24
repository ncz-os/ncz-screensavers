# SPDX-License-Identifier: Apache-2.0
"""Black Hole handoff geometry: option table, TSV mirror and the new presets.

Stage 1 adds the deterministic viewing-geometry and disk-orientation controls
(disk inclination, disk position angle, disk tilt, spin-axis inclination and
spin-axis position angle). The option table in ``src/blackhole_opts.h`` is the
single source of truth; ``assets/screensaver-chooser/options/blackhole.tsv``
is generated from it and compared by a meson test. This module pins the
invariant the handoff relies on: every new key appears in BOTH files with the
same default and range, and the two new presets only reference known keys and
choices.

No binary is needed: both files are parsed as text.
"""

import csv
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from blackhole_pp_select import select_non_sdl_branches  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
OPTS_H = ROOT / "src" / "blackhole_opts.h"
OPTS_TSV = ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv"
PRESETS = ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"

# The Stage 1 handoff keys. A sentinel default of -1 means "auto": the
# per-launch random orientation the renderer has always drawn.
NEW_KEYS = (
    "disk-inclination",
    "disk-position-angle",
    "disk-tilt",
    "spin-axis-inclination",
    "spin-axis-position-angle",
)

NEW_PRESETS = ("schwarzschild", "thin-disk-relativistic")
FLOW_KEYS = ("flow", "flow-extent")
FLOW_PRESETS = ("thick-torus", "riaf")
STAGE4_KEYS = ("disk-emission", "turbulence")


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", text)


def _unquote(s):
    return s[1:-1] if len(s) >= 2 and s[0] == '"' and s[-1] == '"' else s


def _expanded_choices(raw):
    """Expand a choices field that names an object-like macro (BH_PALETTES).

    The table keeps the long enum lists in ``#define``s above BH_OPTS; the
    presets reference the expanded values, so the test expands them too.
    """
    name = _unquote(raw)
    if not name:
        return ""
    if name.isupper() or "_" in name:
        defines = {
            m.group(1): m.group(2)
            for m in re.finditer(
                r'^#define\s+([A-Za-z_][A-Za-z0-9_]*)\s+"([^"]*)"',
                OPTS_H.read_text() + (ROOT / "src/blackhole_scenes.h").read_text(),
                re.MULTILINE,
            )
        }
        if name in defines:
            return defines[name]
    return name


def parse_opts_h():
    """Return {name: {type, default, min, max, choices}} from BH_OPTS.

    Each row is ``{"name", TYPE, "default", min, max, "choices", "aliases",
    env, "label", "description", "group"}``, possibly wrapped across lines, so
    the braces are matched and the body split on top-level commas.
    """
    # The table has rows split by #ifdef NCZ_SDL (a default that differs on the
    # SDL host); read it as the non-SDL build so every row has one opening.
    src = _strip_comments(select_non_sdl_branches(OPTS_H.read_text()))
    # Skip the array initializer ``= {`` and start at the first row ``{"name"...``.
    start = src.index("BH_OPTS[]")
    rows = {}
    i = src.index('{"', start)
    while True:
        depth = 0
        j = i
        for j in range(i, len(src)):
            if src[j] == "{":
                depth += 1
            elif src[j] == "}":
                depth -= 1
                if depth == 0:
                    break
        else:
            break
        body = src[i + 1 : j]
        fields = [
            v.strip()
            for v in next(csv.reader([body.replace("\n", " ")], skipinitialspace=True))
        ]
        if len(fields) >= 5:
            name = _unquote(fields[0])
            if name and name != "NULL" and fields[1].startswith("NCZ_OPT_"):
                rows[name] = {
                    "type": fields[1],
                    "default": _unquote(fields[2]),
                    "min": fields[3],
                    "max": fields[4],
                    "choices": _expanded_choices(fields[5]) if len(fields) > 5 else "",
                }
        i = src.find('{"', j)
        if i < 0:
            break
    return rows


def parse_opts_tsv():
    """Return {name: row} from the 10-column TSV mirror."""
    rows = {}
    for line in OPTS_TSV.read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        c = line.split("\t")
        if len(c) == 10:
            rows[c[0]] = {
                "type": c[1],
                "default": c[2],
                "min": c[3],
                "max": c[4],
                "choices": c[5],
            }
    return rows


def parse_preset(path):
    """Return the [blackhole] key/value pairs of a preset conf."""
    section, out = None, {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if section == "blackhole" and "=" in line:
            k, v = line.split("=", 1)
            out[k.strip()] = v.strip()
    return out


def test_new_options_present_in_both_sources():
    """Each handoff key is in the C table and in the TSV mirror."""
    c_rows, t_rows = parse_opts_h(), parse_opts_tsv()
    for key in NEW_KEYS:
        assert key in c_rows, f"{key} missing from src/blackhole_opts.h"
        assert key in t_rows, f"{key} missing from blackhole.tsv"
    for key in FLOW_KEYS:
        assert key in c_rows, f"{key} missing from src/blackhole_opts.h"
        assert key in t_rows, f"{key} missing from blackhole.tsv"
    for key in STAGE4_KEYS:
        assert key in c_rows, f"{key} missing from src/blackhole_opts.h"
        assert key in t_rows, f"{key} missing from blackhole.tsv"


def _norm_type(t):
    """The TSV spells the C enum without its prefix (NCZ_OPT_FLOAT -> float)."""
    return t[len("NCZ_OPT_") :].lower() if t.startswith("NCZ_OPT_") else t.lower()


def test_new_options_match_defaults_and_ranges():
    """Default, range and type are identical in the table and the TSV."""
    c_rows, t_rows = parse_opts_h(), parse_opts_tsv()
    for key in NEW_KEYS:
        c, t = c_rows[key], t_rows[key]
        assert _norm_type(c["type"]) == _norm_type(t["type"]), (
            f"{key}: type differs between the table ({c['type']!r}) "
            f"and the TSV ({t['type']!r})"
        )
        for field in ("default", "min", "max", "choices"):
            assert c[field] == t[field], (
                f"{key}: {field} differs between the table ({c[field]!r}) "
                f"and the TSV ({t[field]!r})"
            )
    for key in FLOW_KEYS:
        c, t = c_rows[key], t_rows[key]
        assert _norm_type(c["type"]) == _norm_type(t["type"])
        for field in ("default", "min", "max", "choices"):
            # Enum bounds are not applicable and are blank in the TSV schema.
            cv = (
                ""
                if c["type"] == "NCZ_OPT_ENUM" and field in ("min", "max")
                else c[field]
            )
            assert cv == t[field], f"{key}: {field} differs"
    assert c_rows["flow"]["default"] == "disk"
    assert c_rows["flow"]["choices"] == "disk,torus,riaf,spherical"
    assert c_rows["flow-extent"]["default"] == "0.5"
    assert (
        float(c_rows["flow-extent"]["min"]),
        float(c_rows["flow-extent"]["max"]),
    ) == (0.0, 1.0)
    for key in STAGE4_KEYS:
        c, t = c_rows[key], t_rows[key]
        assert _norm_type(c["type"]) == _norm_type(t["type"])
        for field in ("default", "min", "max", "choices"):
            assert c[field] == t[field], f"{key}: {field} differs"
    assert c_rows["disk-emission"]["default"] == "1"
    assert (
        float(c_rows["disk-emission"]["min"]),
        float(c_rows["disk-emission"]["max"]),
    ) == (0.0, 1.0)
    assert c_rows["turbulence"]["default"] == "0"
    assert (float(c_rows["turbulence"]["min"]), float(c_rows["turbulence"]["max"])) == (
        0.0,
        1.0,
    )


def test_new_options_use_the_auto_sentinel():
    """Negative default = auto: the per-launch orientation is preserved."""
    rows = parse_opts_h()
    for key in NEW_KEYS:
        assert rows[key]["type"] == "NCZ_OPT_FLOAT", f"{key} must be a float"
        assert rows[key]["default"] == "-1", f"{key} default must be -1 (auto)"
        assert float(rows[key]["min"]) == -1, f"{key} min must allow -1 (auto)"


def test_new_options_have_sane_ranges():
    """Inclinations are degrees within their physical span, angles within 360."""
    rows = parse_opts_h()
    expected_max = {
        "disk-inclination": 90,
        "disk-position-angle": 360,
        "disk-tilt": 90,
        "spin-axis-inclination": 180,
        "spin-axis-position-angle": 360,
    }
    for key, mx in expected_max.items():
        assert float(rows[key]["max"]) == mx, f"{key} max should be {mx}"


def test_new_presets_reference_only_known_keys_and_choices():
    """The new presets use keys from the table and values inside their ranges."""
    c_rows = parse_opts_h()
    for stem in NEW_PRESETS + FLOW_PRESETS + ("dark-lens",):
        path = PRESETS / f"{stem}.conf"
        assert path.exists(), f"preset {stem}.conf is missing"
        values = parse_preset(path)
        assert values, f"{stem}.conf has no [blackhole] section"
        for key, value in values.items():
            assert key in c_rows, f"{stem}.conf: unknown option {key!r}"
            row = c_rows[key]
            choices = [c for c in row["choices"].split(",") if c]
            if choices:
                assert value in choices, (
                    f"{stem}.conf: {key}={value!r} is not one of {row['choices']!r}"
                )
            elif row["type"] == "NCZ_OPT_FLOAT":
                v = float(value)
                assert float(row["min"]) <= v <= float(row["max"]), (
                    f"{stem}.conf: {key}={v} outside {row['min']}..{row['max']}"
                )


def test_new_presets_are_described():
    """A preset ships the metadata the chooser shows."""
    for stem in NEW_PRESETS + FLOW_PRESETS + ("dark-lens",):
        text = (PRESETS / f"{stem}.conf").read_text()
        for field in ("name=", "description=", "accuracy="):
            assert field in text, f"{stem}.conf is missing {field.rstrip('=')}"


def test_flow_shader_modes_and_legacy_default():
    shader = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
    assert "u_flow<.5" in shader  # disk remains the legacy plane-crossing path
    assert "u_flow>2.5" in shader  # spherical
    assert "u_flow>1.5" in shader  # RIAF
    assert "flow_sample" in shader and "u_flow_extent" in shader  # torus thickness


def test_stage4_emission_gating_and_zero_turbulence_branch():
    shader = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
    assert "streak*turbulent,1.,g_smear" in shader
    assert "u_disk_emission*(sheet+dsl.y)" in shader
    # Both volumetric and plane-crossing disk paths route their color through disk_color.
    assert "disk_color(p,vec3(0.,0.,1.),drama)*vertical*radial" in shader
    assert "shadePlane(x+t*d,drama,slot)" in shader
    assert shader.count("crossSheets(") == 2  # definition and shared march
    assert "trans*=1.-.46*g_cov*u_disk_emission;" in shader
    assert "if(u_turbulence>0.)" in shader
    assert "float turbulent=1.;" in shader
    preset = parse_preset(PRESETS / "dark-lens.conf")
    assert preset["disk-emission"] == "0"
    assert preset["flow"] == "disk"
    assert set(preset) <= set(parse_opts_h())
    assert (
        "u_disk_emission"
        not in shader[shader.index("if(!captured){") : shader.index("}else if(hzM")]
    )
    assert '{"flow", NCZ_OPT_ENUM, "disk"' in OPTS_H.read_text()
    assert "max(u_isco,1e-4)" in shader  # zero-ISCO guard regression
    assert "flow_local_position" in shader
    assert "1./max(r*r,1.)" in shader


def test_new_presets_pin_the_inclination():
    """Both presets set the handoff geometry instead of leaving it random."""
    for stem in NEW_PRESETS:
        values = parse_preset(PRESETS / f"{stem}.conf")
        assert "disk-inclination" in values, (
            f"{stem}.conf should pin disk-inclination, not rely on the auto draw"
        )


def test_quiet_nuclei_use_the_volume_on_table_rays():
    engine = (ROOT / "src/gles3_blackhole.c").read_text()
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    radio = engine.split("static int bh_radio_flow(void){")[1].split("}")[0]
    assert 'ncz_opts_is_set(&g_o,"synchrotron")' in radio
    assert "BH_SC_SINGLE" in radio and "BH_SC_GALAXY" in radio
    assert "g_b.flow==2.f" in radio
    assert "glUniform1f(s->radio,bh_radio_flow())" in engine
    assert '(!strcmp(object,"sgra")||!strcmp(object,"m87"))&&!ncz_opts_is_set(&g_o,"flow")' in engine
    single = shader.split("void traceSingle(")[1].split("void main()")[0]
    assert "if(u_radio>.5||phi>=extent" in single
    assert "radioSegment(density" in single
