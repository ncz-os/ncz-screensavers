# SPDX-License-Identifier: Apache-2.0
"""Source checks for the scene fixes: what a scene shows must match its caption."""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
FRAG = (ROOT / "vendor" / "blackhole" / "blackhole.frag").read_text()
SRC = (ROOT / "src" / "gles3_blackhole.c").read_text()


def test_automatic_victim_is_an_ordinary_star():
    table = SRC[SRC.index("static const BhVictim bh_victims[]={") :]
    rows = re.findall(r'\{"([a-z-]+)","[^"]*",(\d)', table[: table.index("};")])
    stars = int(re.search(r"#define BH_VICTIM_STARS (\d+)", SRC).group(1))
    assert [kind for _, kind in rows[:stars]] == ["0"] * stars
    assert "white-dwarf" not in [name for name, _ in rows[:stars]]
    assert 'strcasecmp(e,"random")?n:BH_VICTIM_STARS' in SRC


def test_only_unnamed_systems_get_a_random_companion():
    line = next(x for x in SRC.splitlines() if "infall_companion_parts=" in x)
    assert "!g_b.object&&" in line


def test_exhausted_rays_are_followed_to_their_end():
    at = FRAG.index("bool unfinished=captured&&u<1.&&trans>=.001;")
    loop = FRAG[at : at + 600]
    assert "if(u<=.0005){captured=false;break;}" in loop
    assert at > FRAG.index("captured=true; // until escape is observed")


def test_merger_keeps_the_shared_gas_after_contact():
    assert FRAG.count("remnantGas(") >= 2


def test_every_group_trace_uses_a_static_observer():
    start = FRAG.index("void traceMulti(vec3 cam")
    body = FRAG[start : FRAG.index("for(int i=0;i<BH_MARCH_CAP;i++)", start)]
    assert "vec3 away=cam-u_holes[k].xyz" in body
    assert "(1.-remnant)" in body
