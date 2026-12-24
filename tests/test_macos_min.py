#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# usage: test_macos_min.py <check-min-macos.sh>
# The packaging gate accepts a bundle whose binaries match its Info.plist and
# rejects a binary, library or nested bundle that needs a newer macOS.
import os
import plistlib
import subprocess
import sys
import tempfile

CHECK = sys.argv[1]


def compile_to(path, minos, *flags):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    subprocess.run(
        ["clang", "-x", "c", "-", "-o", path, "-mmacosx-version-min=" + minos, *flags],
        input=b"int main(void){return 0;}\n",
        check=True,
    )


def plist(bundle, minimum):
    data = {"CFBundleExecutable": "a"}
    if minimum:
        data["LSMinimumSystemVersion"] = minimum
    os.makedirs(os.path.join(bundle, "Contents"), exist_ok=True)
    with open(os.path.join(bundle, "Contents", "Info.plist"), "wb") as f:
        plistlib.dump(data, f)


def expect(ok, what, *args):
    r = subprocess.run([CHECK, *args], capture_output=True, text=True, check=False)
    if (r.returncode == 0) != ok:
        sys.exit(f"{what}: rc={r.returncode}\n{r.stdout}{r.stderr}")


with tempfile.TemporaryDirectory() as tmp:
    app = os.path.join(tmp, "Two Words.app")
    exe = os.path.join(app, "Contents", "MacOS", "a")
    lib = os.path.join(app, "Contents", "Frameworks", "b.dylib")
    plist(app, "26.0")
    expect(False, "empty bundle", app)
    compile_to(exe, "26.0")
    compile_to(lib, "11.0", "-dynamiclib")
    expect(True, "matching bundle", app)
    compile_to(lib, "26.2", "-dynamiclib")
    expect(False, "newer library", app)
    plist(app, "26.10")
    expect(True, "26.2 is older than 26.10", app)
    compile_to(lib, "26.0", "-dynamiclib")
    plist(app, None)
    expect(False, "no minimum in Info.plist", app)
    plist(app, "26.0")
    inner = os.path.join(app, "Contents", "Resources", "Inner.app")
    plist(inner, "27.0")
    compile_to(os.path.join(inner, "Contents", "MacOS", "a"), "27.0")
    expect(False, "nested bundle newer than the outer one", app)
    expect(True, "file against a fixed version", "--min", "26.0", exe, lib)
    expect(False, "file over a fixed version", "--min", "25.4", exe)
print("ok")
