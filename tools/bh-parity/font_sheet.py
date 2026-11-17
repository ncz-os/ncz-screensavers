#!/usr/bin/env python3
"""Render the compiled telemetry atlases at exact 4x nearest scale (CPU sheet).
Usage: python3 tools/bh-parity/font_sheet.py OUTPUT.png
The real GLES draw-path pixel oracle lives in test_blackhole_overlay_gl.c.
"""
import ctypes
from pathlib import Path
import subprocess
import sys
import tempfile
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]


def main(output):
    with tempfile.TemporaryDirectory() as temp:
        lib = Path(temp) / 'glyphs.so'
        subprocess.run(['cc', '-shared', '-fPIC', '-I' + str(ROOT / 'src'),
                        str(ROOT / 'src/bho_glyphs.c'), '-o', str(lib)], check=True)
        font = ctypes.CDLL(str(lib))
        sheet = Image.new('RGB', (1040, 790), '#10151c')
        draw = ImageDraw.Draw(sheet)
        for face, label in [(0, 'HUD / 7x11 / exact 4x'), (1, 'CLASSIC / 5x8 / exact 4x')]:
            ox = face * 520
            draw.text((ox + 12, 12), label, fill='#ffb040')
            for g in range(96):
                x, y = ox + 12 + (g % 8) * 63, 42 + (g // 8) * 62
                draw.text((x, y), f'{g + 32:02X}', fill='#9da7b1')
                for row in range(font.bho_font_height(face)):
                    for col in range(font.bho_font_width(face)):
                        if font.bho_font_texel(face, g, col, row):
                            draw.rectangle((x + col*4, y+13+row*4,
                                            x+col*4+3, y+13+row*4+3), fill='#ffb040')
        sheet.save(output)


if __name__ == '__main__':
    main(sys.argv[1])
