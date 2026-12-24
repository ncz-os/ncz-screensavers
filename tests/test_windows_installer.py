#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The Windows installer: one NSIS script, one installer, two install modes.

ports/windows/installer.nsi builds a single NCZ-BlackHole-Setup-<ver>.exe with
NSIS MultiUser: "Just me" (default; no admin, everything under the user's
profile, HKCU only) or "All users" (administrator; .scr in System32, HKLM).
ports/windows/package.sh stages the files and runs makensis once.

Checks, none of which needs Windows:

  * the script uses MultiUser, defaults to the current user, accepts
    /CURRENTUSER and /ALLUSERS, and registers under the chosen mode (SHCTX);
  * machine-wide paths (System32, Program Files, HKLM) appear only where the
    script branches on the all-users mode, so a just-me install never writes
    machine-wide state;
  * every ${STAGE} path the script packs is staged by package.sh, and the one
    output name package.sh expects is the one the script writes;
  * the .scr launcher looks beside itself, then HKCU, then HKLM;
  * the packagers take their default version from ports/bh-version.sh, and
    that script reads the newest Black Hole heading of CHANGELOG.md;
  * when makensis is on PATH, the installer compiles against a stand-in stage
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


def check_script():
    text = strip_nsis_comments(read(NSI))
    for define in (
        "MULTIUSER_INSTALLMODE_COMMANDLINE",
        "MULTIUSER_INSTALLMODE_DEFAULT_CURRENTUSER",
        "MULTIUSER_INSTALLMODE_64_BIT",
    ):
        check(
            re.search(r"^\s*!define\s+" + define + r"\b", text, re.MULTILINE),
            "installer.nsi must define " + define,
        )
    check(
        re.search(r"^\s*!define\s+ROOT\s+SHCTX\s*$", text, re.MULTILINE),
        "the registry root must follow the chosen mode (SHCTX)",
    )
    check("PERUSER" not in text, "installer.nsi must not keep the PERUSER flavor")
    check(
        re.search(
            r"OutFile\s+\"\$\{OUTDIR\}\\NCZ-BlackHole-Setup-\$\{VERSION\}\.exe\"", text
        ),
        "installer.nsi must write NCZ-BlackHole-Setup-<version>.exe",
    )
    check("UserSetup" not in text, "installer.nsi still names the UserSetup installer")
    # Machine-wide locations may only be named inside an all-users branch.
    lines = text.splitlines()
    depth_allusers = 0
    for line in lines:
        word = line.strip()
        if re.match(r'\$\{If\}\s+\$MultiUser\.InstallMode\s+==\s+"AllUsers"', word):
            depth_allusers += 1
            continue
        if depth_allusers and word.startswith("${Else}"):
            depth_allusers = 0
            continue
        if depth_allusers and word.startswith("${EndIf}"):
            depth_allusers = 0
            continue
        for needle in ("System32", "$SYSDIR", "HKLM", "$PROGRAMFILES"):
            if (
                needle in word
                and not depth_allusers
                and not word.startswith(
                    ("!define", "StrCpy", "StrLen", "${If}", "${AndIf}", "${ElseIf}")
                )
            ):
                check(False, "machine-wide path outside an all-users branch: " + word)
    check(
        "WriteUninstaller" in text
        and re.search(r'^Section\s+"Uninstall"', text, re.MULTILINE),
        "installer.nsi must write and define the uninstaller",
    )
    check(
        re.search(
            r"WriteRegStr\s+\$\{ROOT\}\s+\"\$\{UNK\}\"\s+\"DisplayVersion\"\s+\"\$\{VERSION\}\"",
            text,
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
    runs = re.findall(r"^makensis\b[^\n]*", package, re.MULTILINE)
    check(len(runs) == 1, "package.sh must run makensis exactly once")
    check(
        re.search(r"^zig rc /:auto-includes gnu ", package, re.MULTILINE) is not None,
        "package.sh must call zig rc with /:auto-includes gnu (zig rc takes no --target)",
    )
    check("-DPERUSER" not in package, "package.sh must not build a PERUSER flavor")
    for r in runs:
        for flag in ("-DVERSION=", "-DSTAGE=", "-DOUTDIR=", "installer.nsi"):
            check(flag in r, "makensis call lacks %s: %s" % (flag, r))
    check("NCZ-BlackHole-Setup-" in package, "package.sh does not report the installer")
    check("UserSetup" not in package, "package.sh still names the UserSetup installer")


def check_stub():
    stub = read(STUB)
    body = re.search(r"static int install_dir\(.*?\n}\n", stub, re.DOTALL)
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


def check_hooks():
    """The engine's own hook definitions must be strong in a Windows build."""
    engine = read(os.path.join(ROOT, "src/gles3_blackhole.c"))
    define = re.search(r"#ifdef _WIN32\n#define NCZ_HOOK_WEAK\s*(/\*.*\*/)?\n#endif", engine)
    check(define and define.start() < engine.index("#include"),
          "gles3_blackhole.c must empty NCZ_HOOK_WEAK for Windows before its first include")
    for name in ("ncz_harness_cfg.h", "ncz_hack_shim.h", "gles3_harness.h"):
        text = read(os.path.join(ROOT, "src", name))
        bad = re.findall(r"\bncz_hack_\w+\([^;]*__attribute__\(\(weak\)\)", text)
        check(not bad, name + " must declare hooks with NCZ_HOOK_WEAK")


def check_running(text):
    """Nothing is written or removed before the programs in use are closed."""
    for start, call, first in (('" SEC_MAIN', "Call CloseRunning", "File /r"),
                               ('Section "Uninstall"', "Call un.CloseRunning", "Delete ")):
        body = text[text.index(start):]
        check(call in body and body.index(call) < body.index(first),
              call + " must come before the first " + first.strip())
    check("/IM blackhole_settings.exe" not in text, "the settings app may hold unsaved changes")


def check_environment():
    """The engine reads its flags with getenv, which misses SDL's copy on Windows."""
    harness = read(os.path.join(ROOT, "src/gles3_harness_sdl.c"))
    check(harness.count("SDL_setenv_unsafe(") == 1 and "    setenv(name, value, 1);" in harness,
          "gles3_harness_sdl.c must set variables with put_env")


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
        re.MULTILINE,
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
        name = "NCZ-BlackHole-Setup-9.8.7.exe"
        run = subprocess.run(
            [
                exe,
                "-V2",
                "-WX",
                "-DVERSION=9.8.7",
                "-DSTAGE=" + stage,
                "-DOUTDIR=" + tmp,
                NSI,
            ],
            capture_output=True,
            text=True,
        )
        check(run.returncode == 0, "makensis failed:\n%s%s" % (run.stdout, run.stderr))
        check(
            os.path.exists(os.path.join(tmp, name))
            and os.path.getsize(os.path.join(tmp, name)) > 0,
            "makensis did not write " + name,
        )


def main():
    text = check_script()
    check_uninstall(text)
    check_stage(text)
    check_stub()
    check_hooks()
    check_running(text)
    check_environment()
    check_version()
    check_makensis()
    if fails:
        print("%d check(s) failed" % len(fails), file=sys.stderr)
        return 1
    print("windows installer: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
