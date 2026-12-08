# SPDX-License-Identifier: Apache-2.0
"""Run the Wayland harness diagnostics on a known bottom-up RGBA frame."""
from pathlib import Path
import os
import subprocess


def test_frame_report(tmp_path):
    harness = (Path(__file__).resolve().parents[1] / 'src/gles3_harness.c').read_text()
    report = harness[harness.index('static void report_framebuffer('):harness.index('/* Frame 4 is a one-shot')]
    fixture = r'''
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
typedef unsigned int GLenum, GLboolean;
#define GL_FALSE 0
#define glIsEnabled(x) 0
#define srgb_control_available() 0
#define glGetError() 0
#define ncz_write_png_rgba(...) 0
struct app {int width, height, running;};
static void read_frame(unsigned char *p) {
    memset(p, 128, 400*4);
    memset(p, 0, 4);  /* bottom left; just 0.25% of pixels */
    memset(p + 200*4, 64, 4);  /* top left */
}
#define glReadPixels(x,y,w,h,fmt,type,p) read_frame(p)
'''
    src = tmp_path / 'report.c'
    src.write_text(fixture + report + '\nint main(void){struct app a={20,20,1}; report_framebuffer(&a,4);}')
    exe = tmp_path / 'report'
    subprocess.run(['cc', str(src), '-o', str(exe)], check=True)
    run = subprocess.run([exe], cwd=tmp_path, env={**os.environ, 'NCZ_FRAME_DUMP': '0'},
                         capture_output=True, text=True, check=True)
    assert 'min_dark=(R64,G64,B64) p1=128 p5=128' in run.stderr, run.stderr
    assert not (tmp_path / '0').exists()
