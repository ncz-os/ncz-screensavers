"""Every option the native Mac Settings window shows must be read somewhere.

A control that changes nothing is a broken feature to a user (and to App
Review). bh_settings_mac.m hides options by name; anything it shows must be
referenced outside the option table and the Settings window itself.
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "src"


def _option_names():
    text = (SRC / "blackhole_opts.h").read_text()
    return re.findall(r'^\s*\{"([a-z0-9-]+)", NCZ_OPT_', text, re.M)


def _hidden():
    text = (SRC / "bh_settings_mac.m").read_text()
    body = text[text.index("static BOOL hidden_option("):]
    body = body[: body.index("\n}\n")]
    return set(re.findall(r'"([a-z0-9-]+)"', body))


def _readers():
    skip = {"blackhole_opts.h", "bh_settings_mac.m"}
    out = []
    for p in sorted(SRC.rglob("*")):
        if p.suffix in {".c", ".h", ".m", ".glsl", ".frag", ".vert"} and p.name not in skip:
            out.append(p.read_text(errors="replace"))
    for p in sorted((ROOT / "ports").rglob("*")):
        if p.is_file() and p.suffix in {".c", ".h", ".m", ".cpp", ".sh", ".py"}:
            out.append(p.read_text(errors="replace"))
    return "\n".join(out)


def test_settings_hides_the_unread_sky_and_debris_options():
    hidden = _hidden()
    for name in ("background-detail", "galaxies", "nebulae", "nebula-kinds", "debris", "debris-infall-rate"):
        assert name in hidden


def test_every_shown_option_is_read_outside_the_table():
    hidden = _hidden()
    readers = _readers()
    unread = [n for n in _option_names()
              if n not in hidden and n != "preset" and f'"{n}"' not in readers]
    assert unread == []
