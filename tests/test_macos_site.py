#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# usage: test_macos_site.py <ports/macos>
# The website installer: its scripts parse, the uninstaller takes away what the
# installer puts down, and the uninstaller finds the files it carries.
import os
import plistlib
import re
import subprocess
import sys
import tempfile

MAC = sys.argv[1]


def read(*path):
    with open(os.path.join(MAC, *path), encoding="utf-8") as f:
        return f.read()


def run(*args):
    r = subprocess.run(args, capture_output=True, text=True, check=False)
    if r.returncode:
        sys.exit(f"{args}: rc={r.returncode}\n{r.stdout}{r.stderr}")
    return r.stdout + r.stderr


for script in (
    "make-site.sh",
    "make-uninstaller.sh",
    "site/preinstall",
    "site/postinstall",
):
    run("bash", "-n", os.path.join(MAC, script))
    assert os.access(os.path.join(MAC, script), os.X_OK), script + " is not executable"

make, post, remove = (
    read("make-site.sh"),
    read("site/postinstall"),
    read("uninstall/uninstall.applescript"),
)
store_id = re.search(r"^id=(\S+)$", post, re.MULTILINE).group(1)
helper = store_id + ".idle"
assert f'APP_ID @"{store_id}"' in read("site/settings_app.m")
# An update restarts the helper; a bootout would unregister it.
assert "$uid/$id.idle" in post and "kickstart -k" in post
assert "launchctl bootout" not in read("site/preinstall") + post
for app in ("NCZ Black Hole.app", "NCZ Black Hole Settings.app"):
    assert f'"$root/{app}"' in make, app
    assert f"'/Applications/{app}'" in remove, app
# macOS must not keep the 0.1 app, which has the same name.
assert '"$i.BundleHasStrictIdentifier" -bool false' in make
assert "= com.ncz-os.blackhole ]" in read("site/preinstall")
# A stale backup goes too when the user had already removed the old saver.
assert re.search(r'^\[ -d "\$home" \] && rm -f .*ncz-backup"$', post, re.MULTILINE)
receipt = re.search(r"--identifier (\S+)", make).group(1)
for item in (
    helper,
    f"Library/Containers/{store_id}",
    f"/Library/Preferences/{store_id}.plist",
    f"--forget {receipt}",
):
    assert item in remove, item

# The uninstaller's icon is drawn with Pillow, which macOS does not have.
if subprocess.run(
    ["python3", "-c", "import PIL"], capture_output=True, check=False
).returncode:
    print("ok (no Pillow: the uninstaller was not built)")
    sys.exit(0)

with tempfile.TemporaryDirectory() as tmp:
    app = os.path.join(tmp, "Two Words.app")
    run(
        os.path.join(MAC, "make-uninstaller.sh"),
        app,
        os.path.join(MAC, "../../assets/brand/blackhole-icon-1024.png"),
    )
    with open(os.path.join(app, "Contents/Info.plist"), "rb") as f:
        exe = os.path.join(
            app, "Contents/MacOS", plistlib.load(f)["CFBundleExecutable"]
        )
    # Swap in a script without dialogs: "path to me" must be the uninstaller itself.
    out = os.path.join(tmp, "out")
    with open(
        os.path.join(app, "Contents/Resources/uninstall.applescript"),
        "w",
        encoding="utf-8",
    ) as f:
        f.write(
            'set p to (POSIX path of (path to me)) & "Contents/Resources/set-default.sh"\n'
        )
        f.write(
            f'do shell script "test -f " & quoted form of p & " && touch " & quoted form of "{out}"\n'
        )
    run("codesign", "--force", "--sign", "-", app)
    run(exe)
    assert os.path.exists(out), "the uninstaller does not find its own files"
print("ok")
