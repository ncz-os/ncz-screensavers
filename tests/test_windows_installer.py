#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The Windows installers: one NSIS script, two flavors.

ports/windows/installer.nsi builds the machine-wide installer by default and
the per-user one with -DPERUSER (no admin, everything under %LOCALAPPDATA%,
HKCU only). ports/windows/package.sh stages the files and runs makensis once
per flavor.

Checks, none of which needs Windows:

  * the per-user flavor asks for no elevation, installs under
    $LOCALAPPDATA, registers under HKCU and keeps the .scr beside the engine;
  * outside the two flavor blocks the script never names HKLM, System32 or
    $PROGRAMFILES, so the per-user build cannot write machine-wide state;
  * every ${STAGE} path the script packs is staged by package.sh, and the two
    output names package.sh expects are the ones the script writes;
  * the .scr launcher looks beside itself, then HKCU, then HKLM;
  * the packagers take their default version from ports/bh-version.sh, and
    that script reads the newest Black Hole heading of CHANGELOG.md;
  * when makensis is on PATH, both flavors compile against a stand-in stage
    directory (skipped with a notice when it is not installed).

Exit status: 0 when every check passed, 1 on any failure.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
WIN = os.path.join(ROOT, "ports", "windows")
NSI = os.path.join(WIN, "installer.nsi")
PACKAGE = os.path.join(WIN, "package.sh")
STUB = os.path.join(WIN, "saver_stub.c")
VERSION_SH = os.path.join(ROOT, "ports", "bh-version.sh")

fails = []


def check(ok, what):
    if not ok:
        fails.append(what)
        print("FAIL: " + what, file=sys.stderr)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def strip_nsis_comments(text):
    """Drop ; and # comment lines (NSIS comments start a line here)."""
    return "\n".join(
        line for line in text.splitlines() if not line.lstrip().startswith((";", "#"))
    )


def split_flavors(text):
    """Return (peruser, machine, shared) text of the script.

    The script selects a flavor with !ifdef (or !ifndef) PERUSER / !else / !endif
    blocks;
    everything outside those blocks is compiled into both installers."""
    peruser, machine, shared = [], [], []
    state = "shared"
    for line in text.splitlines():
        word = line.strip()
        if word.startswith(("!ifdef PERUSER", "!ifndef PERUSER")):
            check(state == "shared", "nested PERUSER block in installer.nsi")
            state = "peruser" if word.startswith("!ifdef") else "machine"
            other = "machine" if state == "peruser" else "peruser"
        elif word.startswith("!else") and state != "shared":
            state, other = other, state
        elif word.startswith("!endif") and state != "shared":
            state = "shared"
        else:
            {"peruser": peruser, "machine": machine, "shared": shared}[state].append(
                line
            )
    check(state == "shared", "unterminated PERUSER block in installer.nsi")
    return "\n".join(peruser), "\n".join(machine), "\n".join(shared)


def check_script():
    text = strip_nsis_comments(read(NSI))
    peruser, machine, shared = split_flavors(text)
    check(
        re.search(r"^\s*RequestExecutionLevel\s+user\s*$", peruser, re.M),
        "per-user flavor must set RequestExecutionLevel user",
    )
    check(
        re.search(r'^\s*InstallDir\s+"\$LOCALAPPDATA\\', peruser, re.M),
        "per-user flavor must install under $LOCALAPPDATA",
    )
    check(
        re.search(r"^\s*!define\s+ROOT\s+HKCU\s*$", peruser, re.M),
        "per-user flavor must register under HKCU",
    )
    check(
        re.search(
            r'^\s*!define\s+SCRPATH\s+"\$INSTDIR\\NCZ-BlackHole\.scr"', peruser, re.M
        ),
        "per-user flavor must keep the .scr beside the engine",
    )
    check(
        re.search(r"UserSetup-\$\{VERSION\}\.exe", peruser),
        "per-user flavor must write NCZ-BlackHole-UserSetup-<version>.exe",
    )
    for word in (
        "HKLM",
        "System32",
        "$SYSDIR",
        "$PROGRAMFILES",
        "RequestExecutionLevel admin",
    ):
        check(word not in peruser, "per-user flavor names " + word)
        check(
            word not in shared,
            "installer.nsi names %s outside the machine-wide blocks" % word,
        )
    check(
        re.search(r"^\s*RequestExecutionLevel\s+admin\s*$", machine, re.M),
        "machine-wide flavor must set RequestExecutionLevel admin",
    )
    check(
        re.search(r"^\s*!define\s+ROOT\s+HKLM\s*$", machine, re.M),
        "machine-wide flavor must register under HKLM",
    )
    check(
        re.search(r"NCZ-BlackHole-Setup-\$\{VERSION\}\.exe", machine),
        "machine-wide flavor must write NCZ-BlackHole-Setup-<version>.exe",
    )
    check(
        "WriteUninstaller" in shared
        and re.search(r'^Section\s+"Uninstall"', shared, re.M),
        "installer.nsi must write and define the uninstaller",
    )
    check(
        re.search(
            r"WriteRegStr\s+\$\{ROOT\}\s+\"\$\{UNK\}\"\s+\"DisplayVersion\"\s+\"\$\{VERSION\}\"",
            shared,
        ),
        "the uninstall entry must carry the package version",
    )
    return text


def check_uninstall(text):
    """The uninstaller removes named files, never a whole install directory."""
    start = text.index('Section "Uninstall"')
    body = text[start : text.index("SectionEnd", start)]
    for line in body.splitlines():
        words = line.split()
        if words[:2] == ["RMDir", "/r"]:
            check(
                words[2] in ('"$INSTDIR\\shaders"', '"$INSTDIR\\presets"'),
                "uninstaller removes a tree it does not own: " + line.strip(),
            )
        if words[:1] == ["Delete"]:
            check("*" not in line, "uninstaller deletes by wildcard: " + line.strip())


def check_stage(text):
    """Every ${STAGE}\\... path the script packs must be staged by package.sh."""
    package = read(PACKAGE)
    packed = set(re.findall(r"\$\{STAGE\}\\([A-Za-z0-9_.\\*-]+)", text))
    check(packed, "installer.nsi packs nothing from ${STAGE}")
    for path in sorted(packed):
        top = path.split("\\")[0]
        check(
            re.search(r"\$stage/" + re.escape(top) + r"\b", package),
            "installer.nsi packs ${STAGE}\\%s but package.sh does not stage %s"
            % (path, top),
        )
    # What package.sh copies into the app folder is what the uninstaller
    # removes by name: a file added to one and not the other fails here.
    staged = set()
    for line in package.splitlines():
        words = line.split()
        if words[:1] != ["cp"] or "$stage/app" not in words[-1]:
            continue
        for word in words[1:-1]:
            if not word.startswith("-"):
                staged.add(word.strip('"').rsplit("/", 1)[-1])
    staged = {"blackhole-options.tsv" if n == "blackhole.tsv" else n for n in staged}
    check("blackhole_gles3.exe" in staged, "package.sh does not stage the engine")
    start = text.index('Section "Uninstall"')
    body = text[start : text.index("SectionEnd", start)]
    removed = set(re.findall(r'"\$INSTDIR\\([A-Za-z0-9_.-]+)"', body))
    removed -= {"Uninstall.exe", "NCZ-BlackHole.scr", ".."}
    check(
        staged == removed,
        "package.sh stages %s but the uninstaller removes %s"
        % (sorted(staged), sorted(removed)),
    )
    runs = re.findall(r"^makensis\b[^\n]*", package, re.M)
    check(len(runs) == 2, "package.sh must run makensis once per flavor")
    check(
        re.search(r"^zig rc /:auto-includes gnu ", package, re.M) is not None,
        "package.sh must call zig rc with /:auto-includes gnu (zig rc takes no --target)",
    )
    check(
        sum("-DPERUSER" in r for r in runs) == 1,
        "package.sh must build exactly one installer with -DPERUSER",
    )
    for r in runs:
        for flag in ("-DVERSION=", "-DSTAGE=", "-DOUTDIR=", "installer.nsi"):
            check(flag in r, "makensis call lacks %s: %s" % (flag, r))
    for name in ("NCZ-BlackHole-Setup-", "NCZ-BlackHole-UserSetup-"):
        check(name in package, "package.sh does not report " + name)


def check_stub():
    stub = read(STUB)
    body = re.search(r"static int install_dir\(.*?\n}\n", stub, re.S)
    check(body, "saver_stub.c has no install_dir()")
    if not body:
        return
    code = body.group(0)
    beside, hkcu, hklm = (
        code.find("GetModuleFileNameA"),
        code.find("HKEY_CURRENT_USER"),
        code.find("HKEY_LOCAL_MACHINE"),
    )
    check(
        0 <= beside < hkcu < hklm,
        "the .scr must look beside itself, then HKCU, then HKLM for the engine",
    )


def check_version():
    check(os.access(VERSION_SH, os.X_OK), "ports/bh-version.sh must be executable")
    out = subprocess.run(["sh", VERSION_SH], capture_output=True, text=True)
    check(
        out.returncode == 0 and re.fullmatch(r"\d+\.\d+\.\d+\n", out.stdout),
        "ports/bh-version.sh must print x.y.z (got %r, %r)" % (out.stdout, out.stderr),
    )
    heads = re.findall(
        r"^## Black Hole (\d+\.\d+\.\d+)",
        read(os.path.join(ROOT, "CHANGELOG.md")),
        re.M,
    )
    check(
        heads and out.stdout.strip() == heads[0],
        "ports/bh-version.sh must print the newest Black Hole version of CHANGELOG.md",
    )
    for script in (PACKAGE, os.path.join(ROOT, "ports", "macos", "package.sh")):
        src = read(script)
        check(
            "bh-version.sh" in src and "0.1.0" not in src,
            "%s must default its version to ports/bh-version.sh"
            % os.path.relpath(script, ROOT),
        )


def check_makensis():
    exe = shutil.which("makensis")
    if not exe:
        print("notice: makensis not installed; compile check skipped")
        return
    with tempfile.TemporaryDirectory() as tmp:
        stage = os.path.join(tmp, "stage")
        os.makedirs(os.path.join(stage, "app", "shaders"))
        for name in (
            "LICENSE.txt",
            "NCZ-BlackHole.scr",
            os.path.join("app", "blackhole_gles3.exe"),
            os.path.join("app", "shaders", "blackhole.frag"),
        ):
            with open(os.path.join(stage, name), "w") as f:
                f.write("stand-in\n")
        for flavor, name in (
            ([], "NCZ-BlackHole-Setup-9.8.7.exe"),
            (["-DPERUSER"], "NCZ-BlackHole-UserSetup-9.8.7.exe"),
        ):
            run = subprocess.run(
                [
                    exe,
                    "-V2",
                    "-WX",
                    *flavor,
                    "-DVERSION=9.8.7",
                    "-DSTAGE=" + stage,
                    "-DOUTDIR=" + tmp,
                    NSI,
                ],
                capture_output=True,
                text=True,
            )
            check(
                run.returncode == 0,
                "makensis %s failed:\n%s%s"
                % (" ".join(flavor), run.stdout, run.stderr),
            )
            check(
                os.path.getsize(os.path.join(tmp, name)) > 0
                if os.path.exists(os.path.join(tmp, name))
                else False,
                "makensis did not write " + name,
            )


def main():
    text = check_script()
    check_uninstall(text)
    check_stage(text)
    check_stub()
    check_version()
    check_makensis()
    if fails:
        print("%d check(s) failed" % len(fails), file=sys.stderr)
        return 1
    print("windows installer: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
