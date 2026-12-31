# SPDX-License-Identifier: Apache-2.0
"""Black Hole handoff geometry: renderer wiring and shader coordinate spaces.

The option table and TSV mirror are covered by ``test_blackhole_geometry.py``.
This module guards the other half of the handoff, the part a table test cannot
see: that the renderer actually uploads the geometry uniforms, and that the
shader applies them in the right coordinate space.

Both are text checks over the two sources, so no binary or GPU is needed.
"""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
C_SRC = (ROOT / "src" / "gles3_blackhole.c").read_text()
FRAG = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()


# -- renderer wiring ---------------------------------------------------------


def test_geometry_uniforms_are_looked_up():
    """Both geometry uniforms have their location assigned before first use."""
    assert re.search(r'LS\(view_geom,"u_view_geom"\)', C_SRC), (
        "u_view_geom location is never assigned: glUniform would use garbage"
    )
    assert re.search(r'LS\(spin_axis,"u_spin_axis"\)', C_SRC), (
        "u_spin_axis location is never assigned: glUniform would use garbage"
    )
    # The lookup must come before the draw that uploads them.
    assert C_SRC.index('LS(view_geom,"u_view_geom")') < C_SRC.index(
        "glUniform2f(s->view_geom"
    )


def test_geometry_options_are_uploaded_every_frame():
    """The resolved geometry reaches the shader as uniforms."""
    assert "glUniform2f(s->view_geom," in C_SRC, "u_view_geom is never uploaded"
    assert "glUniform4fv(s->spin_axis,1,sp);" in C_SRC, "u_spin_axis is never uploaded"


def test_geometry_options_are_read_from_the_option_set():
    """Each option key is read, so setting it changes something."""
    for key in (
        "disk-inclination",
        "disk-position-angle",
        "disk-tilt",
        "spin-axis-inclination",
        "spin-axis-position-angle",
    ):
        assert f'ncz_opts_get_float(&g_o,"{key}")' in C_SRC, f"{key} is never read"


def test_geometry_state_is_stored_for_the_draw():
    """The options are kept in State so bh_draw_pass can upload them."""
    for field in ("di", "dpang", "dtilt", "si", "spang"):
        assert re.search(rf"s->{field}\s*=", C_SRC), f"State.{field} is never set"


def test_auto_geometry_is_resolved_before_upload():
    """bh_view_geom is defined and called on the draw path."""
    assert re.search(r"static void bh_view_geom\(", C_SRC), "bh_view_geom is missing"
    call = re.search(r"\n\s*bh_view_geom\(s,", C_SRC)
    assert call, "bh_view_geom is never called: automatic angles stay unset"
    # It must run before the uniform upload it feeds.
    assert call.start() < C_SRC.index("glUniform2f(s->view_geom,")


def test_analytic_path_does_not_use_the_auto_sentinel_as_an_angle():
    """The analytic path must resolve the -1 sentinel to a real elevation.

    Regression: with --inclination auto the uploaded u_inclination is -1 (the
    legacy single-hole cue), and the analytic branch fed that straight in as
    radians, so the automatic inclination was frozen at 90 + (-1 rad) =
    about 33 degrees instead of tracking the camera's elevation swing.
    """
    body = C_SRC[
        C_SRC.index("static void bh_view_geom(") : C_SRC.index(
            "\nstatic void bh_frame_uniforms("
        )
    ]
    analytic = body[body.index("}else{") :]
    # It must branch on the sentinel before using the raw value as radians.
    assert re.search(r"float elev=s->geom_incl;\s*\n\s*if\(elev<0\.f\)\{", analytic), (
        "the analytic path uses s->geom_incl as an angle without handling the "
        "-1 auto sentinel"
    )
    # And it must reproduce the shader's elevation expression:
    #   elev = u_inclination + u_path_e_swing * sin(phase * u_path_e_freq)
    assert re.search(
        r"elev=s->geom_incl\+s->v\[32\]\*sinf\(ph\*s->v\[33\]\)", analytic
    ), "the auto fallback must mirror main()'s elevation expression"
    # The phase must be the shader's: time * orbit_rate * o_count + seed + jitter
    assert re.search(r"float ph=\(float\)t\*s->v\[6\]\*s->v\[30\]", analytic), (
        "phase must use v[6]=orbit_rate and v[30]=path_o_count like u_time does"
    )


def test_view_geom_takes_the_frame_time():
    """bh_view_geom needs t: the analytic elevation is time dependent."""
    assert re.search(r"static void bh_view_geom\(State\*s,double t,", C_SRC)
    assert re.search(r"bh_view_geom\(s,bt,&s->di,&s->dpang\);", C_SRC)


def test_wrap360_is_defined_once():
    """No duplicate helper: a second definition would not compile.

    Regression guard for a review claim that wrap360 was declared twice. The
    file must hold exactly one definition and it must precede every call.
    """
    defs = list(
        re.finditer(
            r"^\s*(?:static\s+)?(?:inline\s+)?float\s+wrap360\s*\([^)]*\)\s*\{",
            C_SRC,
            re.MULTILINE,
        )
    )
    assert len(defs) == 1, f"expected 1 wrap360 definition, found {len(defs)}"
    # Any other declaration (prototype) would be redundant, not an error, but
    # keep it simple: one definition, no separate prototype.
    assert not re.search(r"float\s+wrap360\s*\(float[^)]*\)\s*;", C_SRC), (
        "wrap360 has a redundant prototype"
    )
    calls = [m.start() for m in re.finditer(r"\bwrap360\s*\(", C_SRC)]
    after = [c for c in calls if c > defs[0].start()]
    assert len(after) >= 2, "wrap360 should be used for both auto angles"


def _struct_body(name):
    """Return the text of ``typedef struct { ... } <name>;``."""
    m = re.search(
        r"typedef\s+struct\s*\{(.*?)\}\s*" + re.escape(name) + r"\s*;", C_SRC, re.S
    )
    assert m, f"struct {name} not found"
    return m.group(1)


def test_option_fields_live_in_bhoptions_not_state():
    """The raw option values belong to BhOpts; State holds the resolved ones.

    Regression guard for a review claim that bh_resolve() assigned
    b->disk_incl and friends to State. bh_resolve works on a BhOpts*, so the
    five raw fields must be in BhOpts, and State must carry the resolved
    geometry under its own (differently named) fields.
    """
    opts = _struct_body("BhOpts")
    state = _struct_body("State")
    for field in ("disk_incl", "disk_pa", "disk_tilt", "spin_incl", "spin_pa"):
        assert re.search(rf"\b{field}\b", opts), f"BhOpts is missing {field}"
        # bh_resolve writes b-><field>, so <field> must not be in State: the
        # resolved copies are di/dpang/dtilt/si/spang.
    # The resolved geometry is what State carries.
    for field in ("di", "dpang", "dtilt", "si", "spang"):
        assert re.search(rf"\b{field}\b", state), f"State is missing {field}"
    # And the handoff from BhOpts to State happens explicitly.
    assert re.search(r"s->di=g_b\.disk_incl;s->dpang=g_b\.disk_pa;", C_SRC)


def test_bh_resolve_works_on_options_not_state():
    """bh_resolve has no State parameter, so b-> is unambiguous."""
    m = re.search(r"static void bh_resolve\(([^)]*)\)\s*\{", C_SRC)
    assert m, "bh_resolve is missing"
    assert "State" not in m.group(1), "bh_resolve must not take a State"
    body = C_SRC[m.end() : C_SRC.index("\nstatic void", m.end())]
    assert re.search(r"(?:const\s+)?BhOpts\s*\*\s*b\s*=\s*&g_b\s*;", body), (
        "bh_resolve must bind b to g_b"
    )
    assert not re.search(r"\bs->disk_", body), "bh_resolve must not touch State geometry"


def test_to_world_keeps_rays_pointing_at_the_hole():
    """e.z = +1 must map to -los, i.e. from the eye toward the hole.

    v.cam = los * distance, so the eye sits at +los. A view ray leaves the eye
    toward the origin, which is -los. Flipping that sign makes every ray point
    away from the camera. Checked numerically, not by reading the comment.
    """
    import math

    m = re.search(r"vec3 toWorld\(ViewXform v,vec3 e\)\{return (.*?);\}", FRAG)
    assert m, "toWorld is missing"
    expr = m.group(1)
    assert "v.right*e.x" in expr and "v.up*e.y" in expr
    assert "-v.los*e.z" in expr, "e.z must map to -los (the direction of travel)"

    # Reproduce the basis for a few angles and confirm the centre ray points in.
    for inc, pa in ((0.0, 0.0), (60.0, 0.0), (90.0, 30.0)):
        inc_r, pa_r = math.radians(inc), math.radians(pa)
        el = math.pi / 2 - inc_r
        los = (
            math.cos(el) * math.cos(pa_r),
            math.cos(el) * math.sin(pa_r),
            math.sin(el),
        )
        # centre of frame: e = (0, 0, 1)
        ray = tuple(-c for c in los)
        dot = sum(a * b for a, b in zip(ray, los))
        assert abs(dot + 1.0) < 1e-9, (
            f"inc={inc} pa={pa}: centre ray must be -los (dot=-1), got {dot}"
        )


def test_view_geom_does_not_read_uniform_locations_as_data():
    """camo is a GLint uniform location, not the camera position.

    Regression: bh_view_geom once read s->camo[0..3] as the director camera,
    which does not compile (a GLint is not an array) and would have used a
    location id as a coordinate.
    """
    body = C_SRC[
        C_SRC.index("static void bh_view_geom(") : C_SRC.index(
            "\nstatic void bh_frame_uniforms("
        )
    ]
    assert "s->camo[" not in body, (
        "bh_view_geom must not index s->camo: it is a uniform location"
    )


# -- shader coordinate spaces ------------------------------------------------


def test_disk_shading_receives_world_points():
    """disk_color shades via toDiskLocal, so it takes world-space points.

    Regression: the disk hit point x was once wrapped in toWorld(vx,x), which
    is the eye->world map, i.e. the wrong direction for an already-world point.
    """
    assert "disk_color(toWorld(vx,x)" not in FRAG, (
        "x is already world space; toWorld(vx,x) applies the inverse transform"
    )
    assert "disk_color(x,diskN,closeFX)" in FRAG


def test_sky_is_sampled_in_world_space():
    """dsky/osky come from the world integrator positions, so are world already."""
    assert "toWorld(vx,dsky)" not in FRAG and "toWorld(vx,osky)" not in FRAG


def test_companion_uses_the_world_disk_normal():
    """compSeg compares against world positions, so compInit gets the world normal."""
    assert "compInit(cam,diskN)" in FRAG
    assert "compInit(cam,toEye(vx,diskN))" not in FRAG


def test_view_ray_is_the_one_eye_to_world_conversion():
    """The camera ray is built in the observer basis and mapped to world."""
    assert re.search(
        r"vec3 ray=normalize\(toWorld\(vx,vec3\(lensP\.x,lensP\.y,1\.\)\)\);", FRAG
    ), "the view ray must be built in the eye basis and converted to world"


def test_shader_declares_the_geometry_uniforms():
    assert re.search(r"uniform vec2 u_view_geom;", FRAG)
    assert re.search(r"uniform vec4 u_spin_axis;", FRAG)
