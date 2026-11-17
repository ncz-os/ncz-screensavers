# SPDX-License-Identifier: Apache-2.0
"""The enhanced default reaches the photographic material path."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOST = (ROOT / "src/gles3_blackhole.c").read_text()
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text()


def test_enhanced_default_selects_faithful_material_and_explicit_palette_wins():
    assert 'b->enh&&!ncz_opts_is_set(&g_o,"palette")' in HOST
    assert "b->pal_seq[0]=2" in HOST
    assert 'b->pal_seq[0]==2&&!ncz_opts_is_set(&g_o,"photon-ring")' in HOST
    assert "u_pal_a>1.5&&u_pal_a<2.5" in SHADER
    assert "vec3 c=ramp5(h," in SHADER


def test_far_side_arc_is_occluded_and_follows_inclination():
    assert "float crossing=atan(-dot(diskN,normal),dot(diskN,tangent));" in SHADER
    assert "float phi=crossing+float(k)*PI;" in SHADER
    assert "trans=0.;break;" in SHADER
    assert "float ridge=" not in SHADER
