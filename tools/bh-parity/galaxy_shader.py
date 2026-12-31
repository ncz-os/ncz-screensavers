"""Extract the production galaxy shader, including its shared C/GLSL model."""

from pathlib import Path
import subprocess
import tempfile
import sys


def galaxy_shader(root):
    # A machine without a C compiler (or without the model's runtime) must skip
    # the desktop-compile gate (SystemExit 77) like the sibling EGL path, not
    # crash with FileNotFoundError.
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work) / "galaxy-shader"
        try:
            subprocess.run(
                ["cc", "-x", "c", "-I", str(root / "src"), "-", "-lm", "-o", str(exe)],
                input='#include <stdio.h>\n#include "blackhole_galaxy.h"\n'
                      'int main(void) { return puts(bh_galaxy_fs) < 0; }\n',
                text=True,
                check=True,
            )
            return subprocess.check_output([str(exe)], text=True)
        except FileNotFoundError:
            print("galaxy shader extractor: no C compiler available")
            # In pytest, raise a skip exception; otherwise exit with 77 for subprocess callers.
            if 'pytest' in sys.modules:
                import pytest
                pytest.skip("no C compiler available for galaxy shader extraction")
            else:
                raise SystemExit(77)
