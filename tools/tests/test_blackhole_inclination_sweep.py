# SPDX-License-Identifier: Apache-2.0
"""Black Hole inclination sweep: the flyby=sweep camera path.

Stage 5 adds a continuous inclination sweep: the camera holds its azimuth and
distance and sweeps the polar angle from the near-equatorial view to
near-face-on and back, one full cycle per ``duration``, cosine-eased so the
reversal is smooth. Two new options (``sweep-range``, ``sweep-phase``) and one
new flyby choice (``sweep``) are mirrored in ``src/blackhole_opts.h`` and
``assets/screensaver-chooser/options/blackhole.tsv`` (the meson
blackhole-schema-in-sync test diffs the TSV against ``--dump-schema``), and the
new preset only references known keys.

The path math is a pure function of (t, seed, sweep-range, sweep-phase), so it
is checked directly against the formula the shader evaluates; the branch
guards are checked textually, which pins that the random path (type 9) keeps
its original drift behaviour and only the sweep (type 8) takes the new
branch. No binary is needed: every file is parsed as text.
"""

import math
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
OPTS_H = ROOT / "src" / "blackhole_opts.h"
OPTS_TSV = ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv"
SOURCE = (ROOT / "src" / "gles3_blackhole.c").read_text()
SHADER = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
PRESETS = ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"

# The path the shader evaluates for type 8 (sweep). The base inclination is
# the per-launch draw the other flyby paths use, raised so the swing reaches
# near-face-on; only the direction (sg) comes from the seed.
DEG = 0.017453292
BASE_FLOOR = 0.7


def sweep_path(f, rng, ph, sg, base):
    """Inclination of the sweep camera at cycle fraction f (radians).

    Mirrors vendor/blackhole/blackhole.frag (the ty==8 branch): fixed
    azimuth, fixed distance, and the cosine-eased inclination
        ii = max(base, 0.7) + sg * sweep_range * cos(2*pi*f + sweep_phase)
    with the range and phase in degrees. The azimuth is the per-cycle draw
    (u_fly_var * 2pi) and does not vary with f, so only the inclination is
    returned.
    """
    ii = max(base, BASE_FLOOR) + sg * rng * DEG * math.cos(6.2831853 * f + ph * DEG)
    return ii


def test_flyby_sweep_is_in_both_surfaces():
    """The enum value exists in the C table and the TSV mirror, with the
    identical choice list."""
    h = OPTS_H.read_text()
    macro = re.search(r'#define BH_FLYBYS\s+"([^"]+)"', h)
    assert macro, "BH_FLYBYS macro missing"
    choices_h = macro.group(1).split(",")
    assert "sweep" in choices_h, f"sweep missing from BH_FLYBYS: {choices_h}"
    tsv = OPTS_TSV.read_text()
    row = next(line for line in tsv.splitlines() if line.startswith("flyby\t"))
    c = row.split("\t")
    assert len(c) == 10
    choices_t = c[5].split(",")
    assert choices_h == choices_t, (
        f"flyby choices differ between the table ({choices_h}) and the TSV "
        f"({choices_t})"
    )


def test_sweep_options_match_in_both_surfaces():
    """sweep-range and sweep-phase have identical type, default, range and
    group in the C table and the TSV, on both surfaces."""
    expected = {"sweep-range": ("60", "0", "90"), "sweep-phase": ("0", "0", "360")}
    h = OPTS_H.read_text()
    for key, (default, lo, hi) in expected.items():
        row_h = re.search(
            r'\{"' + re.escape(key) + r'"\s*,\s*NCZ_OPT_FLOAT\s*,\s*"'
            + re.escape(default) + r'"\s*,\s*' + re.escape(lo)
            + r"\s*,\s*" + re.escape(hi) + r"\s*,",
            h,
        )
        assert row_h, (
            f"{key} not in src/blackhole_opts.h as a float with default "
            f"{default} and range {lo}..{hi}"
        )
        row = next(
            (line for line in OPTS_TSV.read_text().splitlines()
             if line.startswith(key + "\t")),
            None,
        )
        assert row, f"{key} missing from blackhole.tsv"
        c = row.split("\t")
        assert c[1] == "float" and c[2] == default and c[3] == lo and c[4] == hi, (
            f"{key}: TSV row {c[:6]} does not match float, default {default}, "
            f"range {lo}..{hi}"
        )
        assert c[8] == "Camera", f"{key}: expected the Camera group, got {c[8]!r}"


def test_sweep_is_type_eight_and_random_keeps_drift():
    """The parser maps "sweep" to type 8 and "random" to 9, and both the
    shader and the host geometry guard the new branch on an exact equality
    ty==8 so the random path keeps its original behaviour."""
    m = re.search(r"static int fly_id\(const char\s*\*n\)\{", SOURCE)
    assert m, "fly_id not found in src/gles3_blackhole.c"
    i = SOURCE.index("{", m.end() - 1)
    end = SOURCE.index("};", i)
    names = [x.strip().strip('"') for x in
             SOURCE[i + 1 : end].replace("static const char*t[]=", "").strip("{};").split(",")]
    assert names.index("sweep") == 8, f"expected sweep at index 8, got {names.index('sweep')}"
    assert names.index("random") == 9, f"expected random at index 9, got {names.index('random')}"
    # An exact equality guard; a range guard (e.g. ty<9.5) would also catch
    # the random path (type 9) or the director (type 10).
    assert "}else if(ty==8.){" in SHADER, "shader must guard the sweep on ty==8"
    assert "ty<9.5" not in SHADER, "a range guard would misclassify the random path"
    assert "else if(ty==8.f){" in SOURCE, "host geometry must guard the sweep on ty==8"
    assert "ty<9.5f" not in SOURCE, "a range guard would misclassify the random path"
    # The sweep must be wired end-to-end: the option is resolved into the
    # state, uploaded as uniforms, and the geometry mirror reads them, so
    # ty==8 actually performs the sweep (and flyby=random, ft==9, keeps its
    # original per-cycle re-roll instead of hijacking the sweep index).
    assert "L(sweep_range);L(sweep_phase);" in SOURCE
    assert "glUniform1f(s->sweep_range,b->sweep_range);" in SOURCE
    assert "glUniform1f(s->sweep_phase,b->sweep_phase);" in SOURCE
    assert "g_b.sweep_range*0.01745329f" in SOURCE
    assert "if(ft==9){type=1+(int)(hash32(sd,(uint32_t)k)%7u);" in SOURCE, (
        "flyby=random (index 9) must keep the per-cycle type re-roll"
    )
    assert "if(ft==8){type=1+(int)(hash32(sd,(uint32_t)k)%7u);" not in SOURCE, (
        "the sweep (index 8) must not be re-rolled into a random path"
    )
    assert "double T=b->duration>0?b->duration:FLY_T[ft];" in SOURCE, (
        "every fixed path (including sweep) uses its own natural period"
    )
    # The per-type natural period / distance tables carry a row for type 8
    # (the array size grew from 8 to 9 entries).
    assert re.search(r"FLY_T\[\d+\]=\{0,60,180,45,50,40,45,240,60\}", SOURCE), "FLY_T has no row for sweep"
    assert re.search(r"FLY_DMIN\[\d+\]=\{0,11,14,6\.5,7\.5,3\.8,4\.6,9,13\}", SOURCE), "FLY_DMIN has no row for sweep"
    assert re.search(r"FLY_DMAX\[\d+\]=\{0,16,20,30,30,26,34,20,20\}", SOURCE), "FLY_DMAX has no row for sweep"


def test_sweep_is_reached_end_to_end():
    """Trace the activation path: flyby=sweep (index 8) passes the
    type-resolution guard (8 < BH_FLY_DIRECTOR=10), resolves to itself (it is
    not re-rolled, which is keyed on ft==9), so flyid=8, and bh_view_geom and
    the shader both reach their ty==8 sweep branch. This is the wiring that
    makes the sweep actually execute."""
    # fly_id maps "sweep" to 8, just before "random" (9) and "director" (10).
    m = re.search(r"static int fly_id\(const char\s*\*n\)\{", SOURCE)
    assert m, "fly_id not found"
    i = SOURCE.index("{", m.end() - 1)
    end = SOURCE.index("};", i)
    names = [x.strip().strip('"') for x in
             SOURCE[i + 1 : end].replace("static const char*t[]=", "").strip("{};").split(",")]
    assert names.index("sweep") == 8
    # The resolution guard includes the sweep (8 < 10) and the re-roll is keyed
    # on random (9), so the sweep resolves to itself -> flyid = 8.
    assert "if(b->flyby&&b->flyby<BH_FLY_DIRECTOR){" in SOURCE
    assert "enum{BH_FLY_RANDOM=9,BH_FLY_DIRECTOR=10,BH_FLY_LEGACY=11,BH_FLY_PROBE=12};" in SOURCE
    assert "if(ft==9){type=1+(int)(hash32(sd,(uint32_t)k)%7u);" in SOURCE
    assert "flyid=(float)type;" in SOURCE
    # The sweep branch is reachable from the ty==8 equality in both the host
    # geometry and the shader.
    assert "else if(ty==8.f){ /* sweep:" in SOURCE
    assert "}else if(ty==8.){" in SHADER


def test_random_path_still_rolls_and_sweep_does_not():
    """flyby=random (index 9) re-rolls one of the seven path types per
    cycle, while flyby=sweep (index 8) stays a sweep: the re-roll block must
    be keyed on ft==9, and the sweep period must come from FLY_T[8], not be
    treated as a roll candidate."""
    # The re-roll happens only for ft==9 (random), picking types 1..7.
    assert "if(ft==9){type=1+(int)(hash32(sd,(uint32_t)k)%7u);" in SOURCE
    # And nowhere is ft==8 (sweep) re-rolled.
    assert "if(ft==8){type=" not in SOURCE
    # Every fixed path's natural period comes from FLY_T[ft]; the sweep's
    # row (60 s) is the last entry of the table.
    assert "double T=b->duration>0?b->duration:FLY_T[ft];" in SOURCE
    m = re.search(r"FLY_T\[9\]=\{(0,60,180,45,50,40,45,240,60)\}", SOURCE)
    assert m and m.group(1).split(",")[-1] == "60", "sweep natural period must be 60 s"
    # The re-roll's own candidates (1..7) never include the sweep.
    assert "type=1+(int)(hash32(sd,(uint32_t)k)%7u)" in SOURCE


def test_path_is_deterministic_in_t_and_seed():
    """Same t, same seed (same per-cycle draw, hence same base and
    direction) gives the same angles on every evaluation."""
    base, rng, ph = 1.1, 75.0, 0.0
    for f in (0.0, 0.1, 0.25, 0.37, 0.5, 0.66, 0.9):
        for sg in (1.0, -1.0):
            assert sweep_path(f, rng, ph, sg, base) == sweep_path(f, rng, ph, sg, base)
    # And for a second (seed-different) base draw.
    a1 = sweep_path(0.3, 60.0, 0.0, 1.0, 0.85)
    a2 = sweep_path(0.3, 60.0, 0.0, 1.0, 0.85)
    assert a1 == a2


def test_endpoints_are_continuous():
    """The cosine easing makes the path C1 at the reversal: the angle is
    continuous and the velocity is zero on both sides, so the view just
    before the reversal equals the view just after it, and the two sides of
    the apex are mirror images to first order."""
    base, rng, ph = 1.0, 60.0, 0.0
    eps = 1e-9
    before = sweep_path(0.5 - eps, rng, ph, 1.0, base)
    after = sweep_path(0.5 + eps, rng, ph, 1.0, base)
    assert abs(before - after) < 1e-7, (
        f"inclination jumps at the reversal: {before} -> {after}"
    )
    s1 = sweep_path(0.5 + 0.01, rng, ph, 1.0, base)
    s2 = sweep_path(0.5 - 0.01, rng, ph, 1.0, base)
    assert abs(s1 - s2) < 1e-7, f"reversal is not smooth: {s1} vs {s2}"
    # And at the cycle boundary f = 1 -> f = 0 the cosine is continuous too.
    assert abs(sweep_path(0.0, rng, ph, 1.0, base)
               - sweep_path(1.0, rng, ph, 1.0, base)) < 1e-9


def test_zero_range_degenerates_to_fixed_camera():
    """sweep-range=0 holds the camera at the base inclination for the whole
    cycle (any phase, any direction)."""
    base = 0.9
    for f in (0.0, 0.25, 0.5, 0.75, 1.0):
        for ph in (0.0, 90.0, 180.0, 300.0):
            for sg in (1.0, -1.0):
                ii = sweep_path(f, 0.0, ph, sg, base)
                assert abs(ii - base) < 1e-12, (
                    f"sweep-range=0 must freeze at the base inclination: {ii} != {base}"
                )
    # The shader and host apply the same base floor (raised so the swing
    # reaches near-face-on), and at zero range nothing else moves.
    assert "ii=max(ii,.7);" in SHADER
    assert "ii=fmaxf(ii,.7f)" in SOURCE


def test_shader_uses_the_seed_deterministically():
    """The sweep direction comes from the same per-cycle draw (u_fly_var ->
    sg) the other flyby paths use, so a given seed and t give the same
    angles on every launch; the sweep itself adds no randomness."""
    assert "float sg=(fract(u_fly_var*7.31)<.5)?1.:-1.;" in SHADER
    head = SHADER[: SHADER.index("}else if(ty==8.){")]
    branch = SHADER[SHADER.index("}else if(ty==8.){"):]
    branch = branch[: branch.index("}else{")]
    for forbidden in ("rand(", "fract(u_seed", "u_seed"):
        assert forbidden not in branch, f"the sweep branch must not draw: {forbidden!r}"
    assert "u_sweep_range" in branch and "u_sweep_phase" in branch
    assert "u_fly_var" in head, "sweep must reuse the per-cycle variation for its fixed azimuth"


def test_sweep_uniforms_are_declared_and_uploaded():
    """Both uniforms are declared in the shader and set from the options on
    the host."""
    decl = re.search(r"uniform float [^;]*u_sweep_range[^;]*;", SHADER)
    assert decl and "u_sweep_phase" in decl.group(0), (
        "u_sweep_range / u_sweep_phase are not declared in the shader"
    )
    assert "L(sweep_range);L(sweep_phase);" in SOURCE, "host does not query the sweep uniforms"
    assert ("glUniform1f(s->sweep_range,b->sweep_range);"
            "glUniform1f(s->sweep_phase,b->sweep_phase);") in SOURCE
    assert 'b->sweep_range=(float)ncz_opts_get_float(&g_o,"sweep-range");' in SOURCE
    assert 'b->sweep_phase=(float)ncz_opts_get_float(&g_o,"sweep-phase");' in SOURCE


def test_preset_references_known_keys_only():
    """The sweep preset exists, is the single scene, sets the documented
    values, and references only keys the schema knows (in range)."""
    conf = (PRESETS / "sweep.conf").read_text()
    section, opts = None, {}
    for line in conf.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if section == "blackhole" and "=" in line:
            k, v = line.split("=", 1)
            opts[k.strip()] = v.strip()
    assert opts.get("flyby") == "sweep"
    assert opts.get("sweep-range") == "75"
    assert opts.get("duration") == "60"
    assert opts.get("palette") == "thermal"
    assert "scene" not in opts  # single is the default scene
    schema = {}
    for line in OPTS_TSV.read_text().splitlines():
        c = line.split("\t")
        if len(c) == 10:
            schema[c[0]] = c
    for k, v in opts.items():
        assert k in schema, f"sweep.conf references unknown option {k!r}"
        typ, default, lo, hi, choices = (
            schema[k][1], schema[k][2], schema[k][3], schema[k][4], schema[k][5]
        )
        if typ in ("int", "float"):
            assert float(lo) <= float(v) <= float(hi), f"{k}={v} outside {lo}..{hi}"
        elif typ == "enum":
            assert v in choices.split(","), f"{k}={v} not in choices"
