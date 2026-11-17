"""Dev only: render one frame of ncz_bh_console to a PNG (monospace font, per-cell colour)."""
import sys, re, importlib.util
from PIL import Image, ImageDraw, ImageFont
spec = importlib.util.spec_from_file_location("bh", "ncz_bh_console.py"); bh = importlib.util.module_from_spec(spec); spec.loader.exec_module(bh)
cols, rows, t = int(sys.argv[1]), int(sys.argv[2]), float(sys.argv[3]); out = sys.argv[4]
scene = bh.Scene(cols, rows, bh.RAMP)
scene.build(*bh.pose(t + 3.0, cols))
grid = scene.frame(t)
bh.overlay_info(grid, bh.system_lines(), bh.ANCHORS[0], (1, 0), cols, rows)
font = ImageFont.truetype("/System/Library/Fonts/Menlo.ttc", 16)
cw, chh = 10, 20
im = Image.new("RGB", (cols * cw, rows * chh), (0, 0, 0)); d = ImageDraw.Draw(im)
for r, row in enumerate(grid):
    for c, (ch, rgb) in enumerate(row):
        if ch != " " and rgb: d.text((c * cw, r * chh), ch, font=font, fill=tuple(int(min(255, v)) for v in rgb))
im.save(out); print("saved", out, im.size)
