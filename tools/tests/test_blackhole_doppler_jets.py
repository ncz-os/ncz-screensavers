from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/blackhole_opts.h").read_text()
TSV = (ROOT / "assets/screensaver-chooser/options/blackhole.tsv").read_text()
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
SOURCE = (ROOT / "src/gles3_blackhole.c").read_text()

EXPECTED = {
    "doppler": ("enum", "on", "", "", "on,off,cinematic"),
    "doppler-shift": ("float", "1", "0", "2", ""),
    "jet-axis": ("enum", "spin", "", "", "spin,disk"),
    "jet-opening": ("float", "8", "0", "45", ""),
    "jet-asymmetry": ("float", "0.5", "0", "1", ""),
}


def test_new_options_match_header_and_tsv():
    for key, (typ, default, low, high, choices) in EXPECTED.items():
        row = next(line.split("\t") for line in TSV.splitlines() if line.startswith(key + "\t"))
        assert row[1:6] == [typ, default, low, high, choices]
        assert re.search(r'\{"' + re.escape(key) + r'",\s*NCZ_OPT_' + typ.upper() + r',\s*"' + re.escape(default) + r'",\s*' + re.escape(low or "0") + r',\s*' + re.escape(high or "0") + r',\s*"' + re.escape(choices) + r'"', HEADER)


def test_new_presets_use_known_keys_and_values():
    choices = {k: v[4].split(",") for k, v in EXPECTED.items() if v[4]}
    for name in ("m87-jet", "no-doppler"):
        content = (ROOT / "assets/screensaver-chooser/options/presets/blackhole" / f"{name}.conf").read_text()
        section = content.split("[blackhole]", 1)[1]
        for line in section.splitlines():
            line = line.split("#", 1)[0].strip()
            if not line or "=" not in line:
                continue
            key, value = [x.strip() for x in line.split("=", 1)]
            assert any(row.startswith(key + "\t") for row in TSV.splitlines())
            if key in choices:
                assert value in choices[key]


def test_shader_modes_axis_and_default_path():
    assert "if(u_doppler<.5)" in SHADER and "if(u_doppler<1.5)" in SHADER
    assert "return .25;" in SHADER
    assert "u_jet_axis<.5?normalize(u_spin_axis.xyz):diskN" in SHADER
    assert 'NCZ_OPT_ENUM, "on"' in HEADER


def test_doppler_colour_shift_respects_all_modes():
    # The mode function returns 1 for on, 0 for off, and .25 for cinematic.
    # Multiplying the shift amount by it makes off an identity colour path,
    # while retaining the existing quarter-strength cinematic path.
    assert "float Dcolor=mix(1.,D,u_doppler_shift*dopplerStrength());" in SHADER
    assert "if(u_doppler<.5)return 0.;" in SHADER
    assert "if(u_doppler<1.5)return 1.;" in SHADER
    assert "return .25;" in SHADER


def test_doppler_mode_mapping_and_unknown_fallback(tmp_path):
    match = re.search(r"static float bh_doppler_mode\(const char \*mode\)\s*\{.*?\n\}", SOURCE, re.S)
    assert match, "C Doppler resolver missing"
    harness = tmp_path / "doppler_mode.c"
    harness.write_text(
        "#include <string.h>\n" + match.group(0) + "\n"
        "int main(void) {\n"
        '  return bh_doppler_mode("on") == 1.f && '
        'bh_doppler_mode("off") == 0.f && '
        'bh_doppler_mode("cinematic") == 2.f && '
        'bh_doppler_mode("unknown") == 1.f ? 0 : 1;\n'
        "}\n"
    )
    binary = tmp_path / "doppler_mode"
    subprocess.run(["cc", str(harness), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
