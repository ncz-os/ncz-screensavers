"""The flightplan option's choices must be exactly auto, off and the plan ids.

The engine rejects any other value, so the settings menu and the chooser must
offer every plan in src/blackhole_flight_plans.h and nothing else.
"""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]


def test_flightplan_choices_match_the_plan_table():
    plans = (ROOT / "src/blackhole_flight_plans.h").read_text()
    ids = set(re.findall(r'\{\s*"([a-z0-9]+(?:-[a-z0-9]+)+)"', plans))
    assert ids, "no plan ids found in blackhole_flight_plans.h"
    opts = (ROOT / "src/blackhole_opts.h").read_text()
    m = re.search(
        r'\{"flightplan",\s*NCZ_OPT_ENUM,\s*"auto",\s*0,\s*0,\s*"([^"]+)"', opts
    )
    assert m, "flightplan is not an enum defaulting to auto"
    choices = m.group(1).split(",")
    assert choices[:2] == ["auto", "off"]
    assert set(choices[2:]) == ids
    assert len(choices) == len(set(choices))
