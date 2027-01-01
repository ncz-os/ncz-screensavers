#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""A "Share my scene" code reads back: from the C writer, from a compressing
writer as the Apple apps are, as people type it, and not when it is damaged."""

import ctypes
import pathlib
import shutil
import subprocess
import zlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parent.parent
ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
OK, EMPTY, UNREADABLE, TYPO, NEWER = range(5)


@pytest.fixture(scope="module")
def lib(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    out = tmp_path_factory.mktemp("share") / "libshare.so"
    subprocess.run(
        [
            cc,
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-O1",
            "-shared",
            "-fPIC",
            "-o",
            str(out),
            str(ROOT / "src/bh_share_code.c"),
            str(ROOT / "src/bh_share_decode.c"),
        ],
        check=True,
    )
    return ctypes.CDLL(str(out))


def decode(lib, text, cap=16001):
    buf = ctypes.create_string_buffer(cap)
    why = lib.bh_share_decode(text.encode(), buf, ctypes.c_size_t(cap))
    return why, buf.value.decode()


def apple(lines):
    """ShareCode.encode: raw deflate (NSData .zlib), base32, FNV-1a."""
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    data = z.compress(lines.encode()) + z.flush()
    bits = "".join(f"{b:08b}" for b in data)
    bits += "0" * (-len(bits) % 5)
    body = "".join(ALPHABET[int(bits[i : i + 5], 2)] for i in range(0, len(bits), 5))
    h = 2166136261
    for ch in body:
        h = ((h ^ ord(ch)) * 16777619) & 0xFFFFFFFF
    return "BH1" + body + "".join(ALPHABET[h >> (5 * i) & 31] for i in range(4))


LINES = "v=1.0\ns=single\nn=12345\nt=42.500000\ne=c\nd=2026-12-30\nc=thermal\no=jet=on\no=spin=0.9\np=m87-star"


def grouped(code):
    return "-".join(code[i : i + 5] for i in range(0, len(code), 5))


def test_round_trip_of_the_c_writer(lib):
    out = ctypes.create_string_buffer(4000)
    assert lib.bh_share_code(LINES.encode(), out, ctypes.c_size_t(4000))
    assert decode(lib, out.value.decode()) == (OK, LINES)


@pytest.mark.parametrize(
    "lines", [LINES, LINES + "\no=x=" + "ab" * 700, "v=1\ns=grb\nn=1\nt=0"]
)
def test_compressed_codes(lib, lines):
    assert decode(lib, apple(lines)) == (OK, lines)


def test_as_typed(lib):
    code = grouped(apple(LINES))
    typed = (
        "look at this: "
        + code.lower().replace("0", "o").replace("1", "l")
        + "\n thanks"
    )
    assert decode(lib, typed) == (OK, LINES)
    assert decode(lib, "https://www.ncz-os.com/blackhole/s#" + apple(LINES)) == (
        OK,
        LINES,
    )


def test_damaged(lib):
    code = apple(LINES)
    wrong = code[:10] + ("7" if code[10] != "7" else "8") + code[11:]
    assert decode(lib, wrong)[0] == TYPO
    assert decode(lib, code[:-6])[0] == TYPO
    assert decode(lib, "")[0] == EMPTY
    assert decode(lib, "hello")[0] == UNREADABLE
    assert decode(lib, "BH2" + "A" * 40)[0] == NEWER


def test_small_buffer_and_noise(lib):
    assert decode(lib, apple(LINES), cap=20)[0] == TYPO
    seed = 1
    for length in (9, 80, 3999, 7000):
        chars = []
        for _ in range(length):
            seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
            chars.append(ALPHABET[seed >> 16 & 31])
        assert decode(lib, "BH1" + "".join(chars))[0] in (TYPO, UNREADABLE)
    # A sound check word over bytes that are no deflate stream.
    body = "Z" * 60
    h = 2166136261
    for ch in body:
        h = ((h ^ ord(ch)) * 16777619) & 0xFFFFFFFF
    assert (
        decode(
            lib, "BH1" + body + "".join(ALPHABET[h >> (5 * i) & 31] for i in range(4))
        )[0]
        == TYPO
    )
