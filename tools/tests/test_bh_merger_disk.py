# SPDX-License-Identifier: Apache-2.0
"""What the merger's pages say about a disk matches what is drawn: none."""

import json
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class MergerDisk(unittest.TestCase):
    def test_the_pages_say_no_disk(self):
        sheets = json.loads((ROOT / "data" / "blackhole-screens.json").read_text())
        merger = json.dumps(sheets["sheets"]["scene-merger"])
        self.assertIn("No glowing disk is shown", merger)
        self.assertIn("in a vacuum", merger)
        self.assertNotIn("have none", merger)

    def test_what_the_voxel_view_enlarges_is_called_enlarged(self):
        sheets = (ROOT / "data" / "blackhole-screens.json").read_text()
        self.assertIn("The wobble of the new hole's shadow is enlarged", sheets)
        hud = (ROOT / "src" / "bh_scene_hud.h").read_text()
        self.assertIn('BSH_LIVE("SHADOW WOBBLE","ILLUSTR.","ENLARGED")', hud)

    def test_the_engine_draws_none_and_says_off(self):
        engine = (ROOT / "src" / "gles3_blackhole.c").read_text()
        self.assertIn("b->disk_emission=bh_scene_disk_emission(c->scene,b->disk_emission);", engine)
        self.assertIn("f->flow_on=g_b.disk_emission>0.f;", engine)
        self.assertIn("f->has_disk=f->flow_on&&g_b.flow<.5f;", engine)
        self.assertIn("if(f->has_disk&&s->mass>0", engine)
        self.assertIn("f.flow_on?bhd_rendered_flow_label", engine)

    def test_merger_records_have_no_accretion(self):
        for name in ("blackhole_objects.h", "blackhole_objects_gen.h"):
            for block in (ROOT / "src" / name).read_text().split(".preset = ")[1:]:
                if re.search(r'\.scene = "merger"', block):
                    self.assertIn('.accretion = "none"', block, block[:40])


if __name__ == "__main__":
    unittest.main()
