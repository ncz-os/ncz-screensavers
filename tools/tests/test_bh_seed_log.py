"""The screensaver logs the seeds it uses: system log plus a bounded file the user owns."""

import os
import shutil
import stat
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
C_SOURCE = (ROOT / "src/gles3_blackhole.c").read_text()

DRIVER = r"""
#include "bh_seed_log.h"
int main(int argc, char **argv)
{
    char path[1024];
    if (bh_seed_log_path(path, sizeof path) != 0) { puts("off"); return 0; }
    puts(path);
    long max = argc > 2 ? atol(argv[2]) : BH_SEED_LOG_MAX;
    int count = argc > 1 ? atoi(argv[1]) : 1;
    for (int i = 0; i < count; i++) {
        char line[128];
        snprintf(line, sizeof line, "launch seed=%d cycle=0 re-roll=0 scene=single", 1000 + i);
        if (bh_seed_log_append(path, line, max) != 0) return 1;
    }
    return 0;
}
"""


@pytest.fixture(scope="module")
def driver(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    work = tmp_path_factory.mktemp("seed-log")
    (work / "driver.c").write_text(DRIVER)
    exe = work / "driver"
    subprocess.run(
        [
            cc,
            "-O1",
            "-Wall",
            "-Werror",
            "-I",
            str(ROOT / "src"),
            "-o",
            str(exe),
            str(work / "driver.c"),
        ],
        check=True,
    )
    return exe


def run(driver, env, *args):
    base = {"PATH": os.environ["PATH"], "TZ": "UTC"}
    return subprocess.run(
        [str(driver), *args],
        env={**base, **env},
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


def test_default_file_is_under_the_users_state_dir(driver, tmp_path):
    out = run(driver, {"HOME": str(tmp_path)})
    log = tmp_path / ".local/state/ncz-screensavers/blackhole-seeds.log"
    assert out == str(log)
    line = log.read_text().splitlines()[0]
    stamp, rest = line.split(" ", 1)
    assert rest == "launch seed=1000 cycle=0 re-roll=0 scene=single"
    assert stamp[4] == "-" and "T" in stamp and stamp.endswith("+0000")
    assert stat.S_IMODE(log.stat().st_mode) == 0o600
    assert stat.S_IMODE(log.parent.stat().st_mode) == 0o700
    assert log.parent.stat().st_uid == os.getuid()


def test_xdg_state_home_is_used_when_set(driver, tmp_path):
    out = run(
        driver,
        {"HOME": str(tmp_path / "home"), "XDG_STATE_HOME": str(tmp_path / "state")},
    )
    assert out == str(tmp_path / "state/ncz-screensavers/blackhole-seeds.log")
    assert Path(out).exists()


def test_lines_are_appended_not_truncated(driver, tmp_path):
    run(driver, {"HOME": str(tmp_path)}, "2")
    run(driver, {"HOME": str(tmp_path)}, "3")
    log = tmp_path / ".local/state/ncz-screensavers/blackhole-seeds.log"
    assert len(log.read_text().splitlines()) == 5


def test_file_rotates_once_and_never_grows_past_the_cap(driver, tmp_path):
    log = tmp_path / "seeds.log"
    run(driver, {"NCZ_BLACKHOLE_SEED_LOG": str(log)}, "400", "4096")
    rotated = tmp_path / "seeds.log.1"
    assert rotated.exists()
    assert log.stat().st_size <= 4096 and rotated.stat().st_size <= 4096
    assert sorted(p.name for p in tmp_path.iterdir()) == ["seeds.log", "seeds.log.1"]
    assert (
        log.read_text()
        .splitlines()[-1]
        .endswith("launch seed=1399 cycle=0 re-roll=0 scene=single")
    )


def test_off_disables_the_file(driver, tmp_path):
    assert (
        run(driver, {"HOME": str(tmp_path), "NCZ_BLACKHOLE_SEED_LOG": "off"}) == "off"
    )
    assert not (tmp_path / ".local").exists()


def test_default_cap_is_two_megabytes():
    assert (
        "#define BH_SEED_LOG_MAX (2 * 1024 * 1024)"
        in (ROOT / "src/bh_seed_log.h").read_text()
    )


def test_saver_logs_every_launch_and_every_cycle_reroll():
    assert 'openlog("ncz-screensaver-blackhole",LOG_PID,LOG_USER)' in C_SOURCE
    assert 'syslog(LOG_INFO,"%s",line);' in C_SOURCE
    assert "bh_seed_log_append(path,line,BH_SEED_LOG_MAX)" in C_SOURCE
    assert '"launch seed=%u cycle=%ld re-roll=0 scene=%s' in C_SOURCE
    assert '"cycle seed=%u cycle=%ld re-roll=1 scene=%s' in C_SOURCE
    assert C_SOURCE.count("bh_seed_note(line);") == 2
    assert "reproduce with NCZ_BLACKHOLE_SEED=%u" in C_SOURCE
