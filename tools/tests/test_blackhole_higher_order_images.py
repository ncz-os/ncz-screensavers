# SPDX-License-Identifier: Apache-2.0
"""Higher-order images: geometric crossings, opaque surface and option parity.
The former tests required duplicated 1/3.4 emission and an analytic ring.
These assertions now pin the 2026-11-08 shared-trajectory contract.
"""

import math
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
OPTS_H = (ROOT / "src" / "blackhole_opts.h").read_text()
C_SRC = (ROOT / "src" / "gles3_blackhole.c").read_text()
SHADER = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
TSV = (ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv").read_text()
DOCS = (ROOT / "docs" / "BLACKHOLE-OPTIONS.md").read_text()


def _opts_h_row(name):
    m = re.search(r'\{"' + re.escape(name) + r'"\s*,([^}]+)\}', OPTS_H, re.S)
    assert m, f"{name!r} missing from src/blackhole_opts.h"
    return m.group(1)


def _tsv_row(name):
    for line in TSV.splitlines():
        c = line.split("\t")
        if c and c[0] == name:
            assert len(c) == 10, f"{name!r} TSV row must have 10 columns"
            return dict(zip(
                "type default min max choices label desc group env".split(), c[1:]))
    raise AssertionError(f"{name!r} missing from blackhole.tsv")


# -- the option, both surfaces, same range -----------------------------------


def test_images_option_in_both_surfaces_with_the_same_range():
    row = _opts_h_row("images")
    assert "NCZ_OPT_FLOAT" in row
    assert '"0"' in row, "images must default to 0 (today's behaviour)"
    m = re.search(r'NCZ_OPT_FLOAT\s*,\s*"0"\s*,\s*([0-9.]+)\s*,\s*([0-9.]+)', row)
    assert m, "images min/max not 0..3"
    lo, hi = float(m.group(1)), float(m.group(2))
    assert lo == 0.0 and hi == 3.0, f"images range must be 0..3, got {lo}..{hi}"
    assert '"Physics"' in row, "images is a Physics-group option"
    t = _tsv_row("images")
    assert t["type"] == "float"
    assert t["default"] == "0"
    assert float(t["min"]) == 0.0 and float(t["max"]) == 3.0
    assert t["env"] == "NCZ_BLACKHOLE_IMAGES"


# -- the shader: attenuation contract ----------------------------------------


def _order_gain(k, photon_ring, images):
    # Read the coefficients of the shader expression, not a separate model.
    m = re.search(r"float orderGain=k<2\?([\d.]+):([\d.]+)\+u_photon_ring\+([\d.]+)\*u_images;", SHADER)
    assert m, "order gain expression changed"
    primary, base, image_scale = map(float, m.groups())
    return primary if k < 2 else base + photon_ring + image_scale * images


def test_higher_order_gain_is_not_attenuated():
    # Schwarzschild subrings demagnify by about exp(-pi) per successive
    # order (Lyapunov exponent); the current shader does not model this.
    for k in range(2, 12):
        assert _order_gain(k, 0, 0) == 1
        assert _order_gain(k, 1, 3) == 1.75 + 1


def test_primary_gain_is_one():
    assert [_order_gain(k, 1, 3) for k in (0, 1)] == [1, 1]


def test_higher_order_is_bounded_by_the_option():
    # Options scale a physically located image without truncating its path.
    assert "k<2?1.:1.+u_photon_ring+.25*u_images" in SHADER
    assert "for(int k=0;k<12;k++)" in SHADER
    assert "phi>=extent||coplanar||unresolved" in SHADER


def test_shader_shades_the_first_opaque_crossing_with_order_gain():
    assert "uniform float u_images;" in SHADER
    assert "float phi=crossing+float(k)*PI;" in SHADER
    assert "trSample(u_tr_inverse,folded/end.y,row)" in SHADER
    assert "color=orderGain*disk_color(radial*r,diskN,closeFX);" in SHADER
    assert "pow(1./3.4" not in SHADER


def test_shader_does_not_fake_it_with_a_screen_space_ring():
    assert "u_photon_ring" in SHADER
    assert "impact-2.62" not in SHADER
    assert "float ridge=" not in SHADER
    assert "color+=trans*u_photon_ring" not in SHADER


def test_higher_orders_reuse_disk_color_so_emission_and_beaming_apply():
    assert "orderGain*disk_color(radial*r,diskN,closeFX)" in SHADER
    assert "u_density*u_disk_emission*turbulent" in SHADER
    assert "trans=0.;break;" in SHADER  # nearest opaque emitting surface
    assert "transport=sourceFlux*transportG4(dop,max(1.-1./max(r,1.001),.02))" in SHADER
    assert "return qgain*(transport*cA*edge" in SHADER
    assert "vec3 res=qgain*(transport*cA*edge" in SHADER
    assert "float g=doppler*sqrt(max(metric,0.)/g_observer);float g2=g*g;return g2*g2;" in SHADER
    assert "cA*(emittedLuma/observedLuma)" in SHADER


# -- the C host: field, lookup, upload, light-mode cap ------------------------


def test_c_uploads_u_images_every_frame():
    assert re.search(r'LS\(images,"u_images"\)', C_SRC), \
        "u_images location is never assigned"
    assert "glUniform1f(s->images,b->images);" in C_SRC, \
        "u_images is never uploaded"


def test_c_reads_images_from_the_option_set():
    assert 'ncz_opts_get_float(&g_o,"images")' in C_SRC, \
        "the images option is never read"


def test_c_caps_images_at_zero_in_light_mode():
    # The thin-lens light mode has no ray march to count crossings in.
    assert re.search(r'if\(c->light&&c->scene!=BH_SC_SINGLE\)b->images=0\.f;', C_SRC), \
        "images must be capped at 0 in scene-quality=light"
    # ...and the option's own range (0..3) is clamped on the C side too, so a
    # malformed value cannot exceed the step budget.
    assert re.search(r'b->images=fminf\(\(float\)ncz_opts_get_float\(&g_o,"images"\),3\.f\);',
                     C_SRC), "images must be clamped to the 0..3 option range"


# -- the docs ----------------------------------------------------------------


def test_docs_document_images_with_grounded_and_light_cap():
    m = re.search(r'\| `--images` \|.*?\n', DOCS)
    assert m, "--images must be documented in docs/BLACKHOLE-OPTIONS.md"
    line = m.group(0)
    assert "0 to 3" in line, "docs must state the 0..3 range"
    assert "Schwarzschild" in line and "gain" in line.lower(), \
        "docs must carry the Grounded/approximation wording"
    assert "light" in line, "docs must mention the thin-lens light-mode cap"
