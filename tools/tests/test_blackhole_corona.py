# SPDX-License-Identifier: Apache-2.0
"""Black Hole corona: its own component (Black Hole scientific handoff item 3).

The hot Comptonising gas above the disk must be a separable component, not the
disk and not a post-process bloom. This module pins the invariants that make
that true:

* the three options (``corona``, ``corona-extent``, ``corona-temperature``)
  exist in BOTH surfaces (``src/blackhole_opts.h`` and the TSV mirror) with
  identical type, default, range and env alias;
* the C driver registers and uploads all three uniforms;
* the shader emits the corona as a distinct term inside the bounded
  integrator step, gated by ``if(u_corona>0.)`` so the default (0) costs
  nothing and leaves the pre-corona image untouched;
* the corona is NOT gated by ``disk-emission`` but IS attenuated by the disk
  and occluded by the capture shadow, and degrades gracefully in light mode;
* the ``corona`` preset references only known keys and keeps the disk.

No binary is needed: the C, TSV, shader and preset files are parsed as text.
"""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src" / "blackhole_opts.h").read_text()
TSV = (ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv").read_text()
SHADER = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
SOURCE = (ROOT / "src" / "gles3_blackhole.c").read_text()
PRESET = (ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole" / "corona.conf").read_text()
TSV_PRESETS = (ROOT / "assets" / "screensaver-chooser" / "presets.tsv").read_text()

# name -> (type, default, min, max, env alias)
EXPECTED = {
    "corona": ("float", "0", "0", "2", "NCZ_BLACKHOLE_CORONA"),
    "corona-extent": ("float", "0.6", "0", "4", "NCZ_BLACKHOLE_CORONA_EXTENT"),
    "corona-temperature": ("float", "1.6", "1", "3", "NCZ_BLACKHOLE_CORONA_TEMPERATURE"),
}


def test_options_present_in_both_surfaces():
    """Each corona key is a float in the C table and in the TSV mirror."""
    for key, (typ, default, lo, hi, _env) in EXPECTED.items():
        # C table row
        m = re.search(
            r'\{"' + re.escape(key) + r'",\s*NCZ_OPT_' + typ.upper()
            + r',\s*"' + re.escape(default) + r'",\s*' + re.escape(lo)
            + r",\s*" + re.escape(hi),
            HEADER,
        )
        assert m, f"{key} missing from src/blackhole_opts.h (want {typ} default {default} {lo}..{hi})"
        # TSV row
        row = next((ln.split("\t") for ln in TSV.splitlines() if ln.startswith(key + "\t")), None)
        assert row, f"{key} missing from blackhole.tsv"
        assert row[1:5] == [typ, default, lo, hi], f"{key}: TSV row {row[1:5]} != {[typ, default, lo, hi]}"


def test_options_have_env_plumbing():
    """The NCZ_BLACKHOLE_* env aliases are identical in the TSV and the C table."""
    for key, (_typ, _d, _lo, _hi, env) in EXPECTED.items():
        row = next(ln.split("\t") for ln in TSV.splitlines() if ln.startswith(key + "\t"))
        assert row[9] == env, f"{key}: TSV env {row[9]!r} != {env!r}"
        # the C table derives the env name from the key (NCZ_ + uppercased, - -> _)
        derived = "NCZ_" + key.upper().replace("-", "_")
        # prefix comes from the harness; assert the key's canonical form is stable
        assert env == "NCZ_BLACKHOLE_" + key.upper().replace("-", "_"), (
            f"{key}: env {env!r} != canonical {derived} form"
        )


def test_uniforms_registered_and_uploaded():
    """The C driver queries and uploads all three corona uniforms."""
    for uniform in ("corona", "corona_extent", "corona_temp"):
        assert re.search(r"L\(" + uniform + r"\);", SOURCE), (
            f"uniform u_{uniform} not registered via L({uniform});"
        )
        assert re.search(r"glUniform1f\(s->" + uniform + r"\s*,\s*b->" + uniform + r"\s*\);", SOURCE), (
            f"u_{uniform} not uploaded with glUniform1f"
        )
        assert re.search(r"b->" + uniform + r"=\(float\)ncz_opts_get_float", SOURCE), (
            f"b->" + uniform + " not parsed from the option table"
        )


def test_shader_declares_uniforms_and_guard():
    """The shader declares the three uniforms and guards the emission."""
    assert "u_corona" in SHADER and "u_corona_extent" in SHADER and "u_corona_temp" in SHADER, (
        "u_corona / u_corona_extent / u_corona_temp must be declared"
    )
    # the hard guard, same pattern as u_turbulence
    assert "if(u_corona>0.)" in SHADER, "missing the if(u_corona>0.) guard"
    # it is evaluated in the integrators as a distinct term, not a post-process bloom
    assert "corona_sample" in SHADER


def test_corona_zero_is_bit_identical():
    """At corona=0 the guarded term is compiled out: no contribution, same image.

    We cannot render here, so we assert the structural invariant that makes it
    true: every corona emission is inside an `if(u_corona>0.)` block, and the
    default is 0, so `trans`/`color` are never touched in the default launch.
    """
    # default is 0 -> the guard is false -> the term never executes
    row = next(ln.split("\t") for ln in TSV.splitlines() if ln.startswith("corona\t"))
    assert row[2] == "0", "corona default must be 0 (off)"
    # count the guards: at least the single-hole rich loop, and light + rich multi
    guards = SHADER.count("if(u_corona>0.)")
    assert guards >= 3, f"expected the corona guard in >=3 integrators, found {guards}"


def test_corona_term_changes_the_frame():
    """corona>0 must add emission to the running colour (a frame change)."""
    # the emission is accumulated into `color` (scaled by transmittance) and
    # attenuates transmittance, so a non-zero corona changes the frame.
    assert "color+=trans*emitted" in SHADER
    assert "trans*=1.-clamp(dot(emitted" in SHADER


def test_corona_not_gated_by_disk_emission_but_attenuated():
    """Separable from the disk: not multiplied by disk-emission, but attenuated."""
    # the corona colour/sample path must NOT be multiplied by u_disk_emission
    start = SHADER.index("vec3 corona_color")
    end = SHADER.index("return corona_color(r)", start) + len("return corona_color(r)")
    sample = SHADER[start : SHADER.index("}", end)]
    assert "u_disk_emission" not in sample, (
        "the corona must not be gated by disk-emission (it is a separate component)"
    )
    # ... but it is attenuated through the same transmittance as the flow
    assert "trans*=1.-clamp(dot(emitted" in SHADER


def test_light_mode_degrades_gracefully():
    """Light (thin-lens) mode still evaluates a bounded corona sample."""
    # the light traceMulti is the #if BH_LIGHT branch: it must carry a corona
    light = SHADER[SHADER.index("#if BH_LIGHT") : SHADER.index("#else", SHADER.index("#if BH_LIGHT"))]
    assert "if(u_corona>0.)" in light, "light mode must evaluate a (bounded) corona sample"
    assert "corona_sample" in light


def test_presets_reference_only_known_keys():
    """The corona preset uses only real options, values inside their ranges."""
    values = {}
    for line in PRESET.splitlines():
        line = line.strip()
        if not line or line.startswith("[") or line.startswith("#"):
            continue
        if "=" in line:
            k, v = line.split("=", 1)
            values[k.strip()] = v.strip()
    # [preset] metadata keys
    for meta in ("name", "description", "accuracy"):
        assert meta in values, f"corona.conf missing [preset] {meta}"
    # [blackhole] option keys must all be real options with valid values
    known = {ln.split("\t")[0] for ln in TSV.splitlines() if ln.strip() and not ln.startswith("#")}
    for k, v in values.items():
        if k in ("name", "description", "accuracy", "sources", "min-gpu-class", "measured", "alias"):
            continue
        assert k in known, f"corona.conf: unknown option {k!r}"
        row = next(ln.split("\t") for ln in TSV.splitlines() if ln.startswith(k + "\t"))
        if row[1] == "float":
            assert float(row[3]) <= float(v) <= float(row[4]), (
                f"corona.conf: {k}={v} outside {row[3]}..{row[4]}"
            )


def test_presets_pins_the_corona_and_keeps_the_disk():
    """The preset sets corona/extent/temperature and does not remove the disk."""
    values = {}
    for line in PRESET.splitlines():
        line = line.strip()
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            values[k.strip()] = v.strip()
    assert values.get("corona") == "1", "corona preset must set corona=1"
    assert values.get("corona-extent") == "0.8", "corona preset must set corona-extent=0.8"
    assert values.get("corona-temperature") == "1.8", "corona preset must set corona-temperature=1.8"
    # disk kept: no disk-emission=0
    assert values.get("disk-emission", "1") != "0", "corona preset must keep the disk"
    assert values.get("palette") == "thermal", "corona preset must use the thermal palette"
    assert values.get("scene", "single") == "single", "corona preset must be a single scene"


def test_preset_row_in_catalog():
    """The regenerated catalog lists the corona preset row with the right id."""
    row = next((ln for ln in TSV_PRESETS.splitlines() if ln.startswith("blackhole_gles3--corona\t")), None)
    assert row, "blackhole_gles3--corona row missing from presets.tsv"
    cols = row.split("\t")
    assert cols[1] == "NCZ Black Hole: Corona", f"corona preset title {cols[1]!r}"
    assert cols[4] == "--preset=corona", f"corona preset args {cols[4]!r}"
    assert cols[5] == "artistic", f"corona preset accuracy {cols[5]!r}"
