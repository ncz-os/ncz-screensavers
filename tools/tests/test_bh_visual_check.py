"""The visualization layer is consistent with the catalog."""

import json
import math
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import bh_visual_check  # noqa: E402


def test_real_data_has_no_problems():
    stats, problems = bh_visual_check.check(ROOT)
    assert problems == []
    assert stats["objects"] >= 30


def test_shadow_formula_on_a_known_case():
    # M87*: 6.5e9 Msun at 16.8 Mpc gives a 39.7 microarcsecond shadow.
    uas = bh_visual_check.shadow_uas(6.5e9, 16.8e6)
    assert math.isclose(uas, 39.7, rel_tol=0.005), uas


def test_reports_uncited_and_underived_values(tmp_path):
    data = tmp_path / "data"
    data.mkdir()
    for name in ("blackhole-objects.tsv", "blackhole-references.tsv"):
        shutil.copy(ROOT / "data" / name, data / name)
    doc = json.loads((ROOT / "data" / "blackhole-visual.json").read_text())
    fields = doc["objects"]["ngc-1600"]["fields"]
    fields["mass_msun"][0].pop("quote")
    fields["shadow_diameter_uas"][0]["value"] *= 2
    (data / "blackhole-visual.json").write_text(json.dumps(doc))
    _, problems = bh_visual_check.check(tmp_path)
    assert any("needs a known ref and a quote" in p for p in problems)
    assert any("does not match its formula" in p for p in problems)


if __name__ == "__main__":
    import tempfile

    test_real_data_has_no_problems()
    test_shadow_formula_on_a_known_case()
    with tempfile.TemporaryDirectory() as directory:
        test_reports_uncited_and_underived_values(Path(directory))
    print("ok")
