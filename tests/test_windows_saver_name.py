#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Screen Saver Settings display name for the Windows saver.

Windows lists a screen saver by string resource ID 1 inside the .scr; with no
resource it falls back to the file name, which is how "NCZ-BlackHole.scr"
turned into "Ncz-blackhole" in the list. The saver's resources live in
ports/windows/saver_resources.rc, compiled into the .scr by package.sh with
the same cross toolchain (zig rc) that builds the stub.

Checks, none of which needs Windows:

  * ports/windows/saver_resources.rc maps string ID 1 to "NCZ Black Hole"
    and package.sh compiles that .rc into the .scr;
  * the PE .rsrc string-table reader returns the name for a .scr-shaped PE
    that carries it, and rejects a PE that still has the file-name default;
  * when a built .scr exists (argument, $NCZ_SCR, or <build>/ports/windows/
    NCZ-BlackHole.scr) its real resource table is checked too, and skipped
    with a notice when absent.

Exit status: 0 when every check passed, 1 on any failure.
"""

import os
import re
import struct
import sys

NAME = "NCZ Black Hole"
# winres.h: RT_STRING is resource type 6. Type 3 is RT_ICON; parsing icon data
# as a string table (or ignoring the real string table because it is type 6)
# both break reading a .scr compiled by zig rc, which emits STRINGTABLE as 6.
RT_STRING = 6     # resource type ID of Windows string tables
HERE = os.path.dirname(os.path.abspath(__file__))
WIN = os.path.join(HERE, "..", "ports", "windows")
RC = os.path.join(WIN, "saver_resources.rc")
PACKAGE = os.path.join(WIN, "package.sh")


def strip_comments(text, shell=False):
    """Remove C-style comments; with shell=True also remove # comments.

    .rc sources use # for preprocessor lines (#define, #include), so those
    must survive; shell scripts use # for comments, and a commented-out
    command must not satisfy check_package's regexes."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    if shell:
        text = _strip_shell_comments(text)
    return text


def _strip_shell_comments(text):
    """Drop # comments that start a word outside single/double quotes.

    A shell comment runs to end of line; a # inside quotes, or glued to a
    word (a URL fragment, $VAR#suffix), is literal text."""
    out = []
    i, n = 0, len(text)
    quote = ""
    while i < n:
        c = text[i]
        if quote:
            out.append(c)
            if c == "\\" and quote == '"' and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if c == quote:
                quote = ""
            i += 1
            continue
        if c in "'\"":
            quote = c
            out.append(c)
            i += 1
        elif c == "#" and (i == 0 or text[i - 1] in " \t\n;|&"):
            while i < n and text[i] != "\n":
                i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def check_rc(path):
    """A STRINGTABLE entry with ID 1 and the display name."""
    with open(path, encoding="utf-8") as f:
        src = strip_comments(f.read())
    consts = {}
    for m in re.finditer(r"^\s*#define\s+(\w+)\s+(\d+)\s*$", src, re.M):
        consts[m.group(1)] = m.group(2)

    blocks = re.findall(r"STRINGTABLE\b(.*?)\bEND\b", src, flags=re.S | re.I)
    if not blocks:
        return ["%s: no STRINGTABLE block" % path]
    ids = []
    for body in blocks:
        for m in re.finditer(r'(\w+)\s+"([^"]*)"', body):
            ids.append((consts.get(m.group(1), m.group(1)), m.group(2)))
    if not ids:
        return ["%s: STRINGTABLE block is empty" % path]
    if ("1", NAME) not in ids:
        got = next((v for k, v in ids if k == "1"), None)
        return ["%s: string resource 1 is %r, want %r (all: %r)"
                % (path, got, NAME, ids)]
    return []


def check_package(path):
    """package.sh compiles the .rc and links the result into the .scr."""
    with open(path, encoding="utf-8") as f:
        src = strip_comments(f.read(), shell=True)
    problems = []
    if not re.search(r"\brc\b[^\n]*saver_resources\.rc", src):
        problems.append("%s: does not compile saver_resources.rc" % path)
    link = re.search(r"\bcc\b[^\n]*-o\s+\S*NCZ-BlackHole\.scr[^\n]*", src)
    if not link or "saver_resources.res" not in link.group(0):
        problems.append("%s: does not link saver_resources.res into the .scr"
                        % path)
    return problems


def read_pe_strings(data):
    """Return {id: text} from the string tables of a PE .rsrc section."""
    if data[:2] != b"MZ":
        raise ValueError("not a PE: no MZ header")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE: no PE signature")
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    if magic == 0x20B:      # PE32+
        nrva = struct.unpack_from("<I", data, opt + 108)[0]
        dirs = opt + 112
    elif magic == 0x10B:    # PE32
        nrva = struct.unpack_from("<I", data, opt + 92)[0]
        dirs = opt + 96
    else:
        raise ValueError("unknown optional header magic 0x%x" % magic)
    secs = []
    for i in range(nsec):
        off = opt + opt_size + i * 40
        vsize, va, rawsize, rawptr = struct.unpack_from("<IIII", data, off + 8)
        secs.append((va, max(vsize, rawsize), rawptr))

    def offset(rva):
        for va, size, rawptr in secs:
            if va <= rva < va + size:
                return rawptr + (rva - va)
        raise ValueError("RVA 0x%x outside all sections" % rva)

    # Data directory entry i is an (RVA, Size) pair; the directory's type is
    # its index i, not a field. Entry 2 is the resource directory (.rsrc);
    # entry 3 is the exception table (.pdata) on x64 images, so reading it as
    # the resource directory would fail or return bogus data on a real .scr.
    rsrc_rva = None
    if nrva > 2:
        rva, size = struct.unpack_from("<II", data, dirs + 2 * 8)
        if rva:
            rsrc_rva = rva & 0x7FFFFFFF
    if rsrc_rva is None:
        return {}

    base = offset(rsrc_rva)

    def entries(d):
        named = struct.unpack_from("<H", data, d + 12)[0]
        ids = struct.unpack_from("<H", data, d + 14)[0]
        return [struct.unpack_from("<II", data, d + 16 + k * 8)
                for k in range(named + ids)]

    strings = {}
    for _type, type_off in entries(base):
        if not type_off & 0x80000000:
            continue
        # RT_STRING is resource type 6. Only string tables hold display-name
        # strings; other types (RT_ICON = 3, RT_VERSION = 16 among them) carry
        # binary blobs that are not UTF-16LE string tables and must not be
        # parsed as one.
        if _type != RT_STRING:
            continue
        lvl2 = base + (type_off & 0x7FFFFFFF)
        for name_id, name_off in entries(lvl2):
            if not name_off & 0x80000000:
                continue
            lvl3 = base + (name_off & 0x7FFFFFFF)
            for lang, data_off in entries(lvl3):
                if data_off & 0x80000000:
                    continue
                rva, size = struct.unpack_from("<II", data, base + data_off)
                blob = data[offset(rva):offset(rva) + size]
                pos = 0
                for sid in range(16):
                    if pos + 2 > len(blob):
                        break
                    n = struct.unpack_from("<H", blob, pos)[0]
                    text = blob[pos + 2:pos + 2 + n * 2].decode(
                        "utf-16-le", "replace")
                    # The 16 entries of a block are packed consecutively as a
                    # WORD count plus n UTF-16LE bytes, with no padding between
                    # entries (MS PE resource spec, RT_STRING).
                    pos += 2 + n * 2
                    if text:
                        # String table block IDs are 1-based: the subdirectory
                        # under RT_STRING holding string ID n is (n - 1) // 16,
                        # so block k covers string IDs (k - 1) * 16 + 1..16.
                        strings[(name_id - 1) * 16 + sid] = text
    return strings


# --- a minimal PE with one .rsrc section, for exercising the reader ---------

def make_pe(string_id=1, text_override=None, nrva=4):
    """x64 PE32+ image with string resource `string_id` set to `text_override`
    (default NAME) and every other ID empty.

    nrva is NumberOfRvaAndSizes: 4 is the usual layout with the resource
    directory in data directory entry 2 (RVA, Size); 0 and 2 exercise a PE
    that carries no or an incomplete data-directory table."""
    # PE32+ optional header: 112 fixed bytes + 16 data directories = 240.
    base_file, base_rva, opt_size = 0x200, 0x1000, 240
    text = text_override if text_override is not None else NAME
    lvl1 = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1) + \
        struct.pack("<II", 6, 0x80000000 | 0x40)          # RT_STRING (winres.h)
    lvl2 = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1) + \
        struct.pack("<II", 1, 0x80000000 | 0x70)         # string table block 1
    lvl3 = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1) + \
        struct.pack("<II", 0x409, 0x90)                   # English
    blob = bytearray()
    for sid in range(16):
        t = text if sid == string_id else ""
        blob += struct.pack("<H", len(t)) + t.encode("utf-16-le")
        # Real RT_STRING blocks pack the 16 entries consecutively with no
        # padding between them; the fixture must match or it hides the very
        # misalignment the reader has to survive.
    data_entry = struct.pack("<IIII", base_rva + 0x100, len(blob), 0, 0)
    sec = bytearray(0x400)
    sec[0x00:0x00 + len(lvl1)] = lvl1
    sec[0x40:0x40 + len(lvl2)] = lvl2
    sec[0x70:0x70 + len(lvl3)] = lvl3
    sec[0x90:0x90 + 16] = data_entry
    sec[0x100:0x100 + len(blob)] = blob

    pe = bytearray(24 + opt_size + 40)
    pe[0:4] = b"PE\0\0"
    struct.pack_into("<HH", pe, 4, 0x8664, 1)   # machine x64, 1 section
    struct.pack_into("<H", pe, 20, opt_size)    # SizeOfOptionalHeader
    opt = 24
    struct.pack_into("<H", pe, opt, 0x20B)      # PE32+
    struct.pack_into("<I", pe, opt + 108, nrva)  # NumberOfRvaAndSizes
    # Data directory 2 is the resource directory (IMAGE_DIRECTORY_ENTRY_RESOURCE
    # in winnt.h): the entry is (RVA, Size) and the first field holds the RVA;
    # entry 3 is the exception table, never the resources.
    if nrva > 2:
        struct.pack_into("<II", pe, opt + 112 + 2 * 8, base_rva, 0x400)
    # Section header: 8-byte name, VirtualSize, VirtualAddress, SizeOfRawData,
    # PointerToRawData.
    sh = opt + opt_size
    pe[sh:sh + 8] = b".rsrc\0\0\0"
    struct.pack_into("<IIII", pe, sh + 8, 0x400, base_rva, 0x400, base_file)
    assert len(pe) == 24 + opt_size + 40
    assert pe[sh:sh + 5] == b".rsrc"

    out = bytearray(base_file)
    out[0:2] = b"MZ"
    struct.pack_into("<I", out, 0x3C, 0x40)
    out[0x40:0x40 + len(pe)] = pe
    assert len(out) == base_file
    return bytes(out + sec)


def check_pe_bytes(label, data, want):
    try:
        strings = read_pe_strings(data)
    except (ValueError, struct.error) as e:
        return ["%s: %s" % (label, e)]
    got = strings.get(1)
    if got != want:
        return ["%s: string resource 1 is %r, want %r (all: %r)"
                % (label, got, want, strings)]
    return []


def find_pe(argv):
    for a in argv[1:]:
        if a != "--":
            return a
    env = os.environ.get("NCZ_SCR")
    if env:
        return env
    probe = os.path.join(HERE, "..", "build", "ports", "windows",
                         "NCZ-BlackHole.scr")
    return probe if os.path.isfile(probe) else None


def expect_empty(label, data):
    """The reader must find no string table in `data` (return {})."""
    try:
        strings = read_pe_strings(data)
    except (ValueError, struct.error) as e:
        return ["%s: raised %s, want an empty result" % (label, e)]
    if strings:
        return ["%s: found %r, want no strings" % (label, strings)]
    return []


def check_rt_version_is_ignored():
    """A PE carrying RT_VERSION (type 16) next to RT_STRING (type 6) must yield
    only the string-table entries: the reader filters on resource type 6, so a
    VERSIONINFO blob is never misparsed as a UTF-16LE string table.

    This is the regression the review caught: saver_resources.rc embeds both a
    STRINGTABLE and a VS_VERSION_INFO block, and zig rc emits RT_VERSION with
    name_id 1. Under a 0-based block scheme RT_VERSION's name_id 1 collided with
    RT_STRING block 1 and could overwrite the display name; the type filter closes
    that path for good."""
    base_file, base_rva, opt_size = 0x200, 0x1000, 240
    # A string blob whose first entry is empty (cch=0, 2 bytes) so a parser that
    # pads entries to 4 bytes desynchronises and misreads the next length word.
    blob = bytearray()
    for sid in range(16):
        t = NAME if sid == 1 else ""
        blob += struct.pack("<H", len(t)) + t.encode("utf-16-le")
    # A VERSIONINFO blob that is NOT clean UTF-16LE: if parsed as a string table
    # it would yield garbage keys that must never appear in the result.
    ver = bytearray(b"\xbb\x44\xee\xfe\x00\x00\x00\x00")
    ver += "FileDescription\x00".encode("utf-16-le")
    ver += struct.pack("<H", len(NAME)) + NAME.encode("utf-16-le")

    rsrc = bytearray(0x400)
    str_blob_rva, ver_blob_rva = base_rva + 0x100, base_rva + 0x200
    # lvl1: two types, RT_STRING(6) -> 0x40, RT_VERSION(16) -> 0x60
    rsrc[0x00:0x10] = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 2)
    rsrc[0x10:0x18] = struct.pack("<II", 6, 0x80000000 | 0x40)
    rsrc[0x18:0x20] = struct.pack("<II", 16, 0x80000000 | 0x60)
    # RT_STRING name dir: 1-based block ID 1
    rsrc[0x40:0x50] = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
    rsrc[0x50:0x58] = struct.pack("<II", 1, 0x80000000 | 0xC0)
    # RT_VERSION name dir: VS_VERSION_INFO has name_id 1
    rsrc[0x60:0x70] = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
    rsrc[0x70:0x78] = struct.pack("<II", 1, 0x80000000 | 0xE0)
    # lang dirs + data entries
    rsrc[0xC0:0xD0] = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
    rsrc[0xD0:0xD8] = struct.pack("<II", 0x409, 0x140)
    rsrc[0xE0:0xF0] = struct.pack("<IIHHHH", 0, 0, 0, 0, 0, 1)
    rsrc[0xF0:0xF8] = struct.pack("<II", 0x409, 0x150)
    struct.pack_into("<IIII", rsrc, 0x140, str_blob_rva, len(blob), 0, 0)
    struct.pack_into("<IIII", rsrc, 0x150, ver_blob_rva, len(ver), 0, 0)
    rsrc[0x100:0x100 + len(blob)] = blob
    rsrc[0x200:0x200 + len(ver)] = ver

    pe = bytearray(24 + opt_size + 40)
    pe[0:4] = b"PE\0\0"
    struct.pack_into("<HH", pe, 4, 0x8664, 1)
    struct.pack_into("<H", pe, 20, opt_size)
    opt = 24
    struct.pack_into("<H", pe, opt, 0x20B)
    struct.pack_into("<I", pe, opt + 108, 4)
    # Resource directory: data directory entry 2 (winnt.h); entry 3 is the
    # exception table, so the fixture must not put .rsrc there.
    struct.pack_into("<II", pe, opt + 112 + 2 * 8, base_rva, 0x400)
    sh = opt + opt_size
    pe[sh:sh + 8] = b".rsrc\0\0\0"
    struct.pack_into("<IIII", pe, sh + 8, 0x400, base_rva, 0x400, base_file)
    out = bytearray(base_file)
    out[0:2] = b"MZ"
    struct.pack_into("<I", out, 0x3C, 0x40)
    out[0x40:0x40 + len(pe)] = pe
    data = bytes(out + rsrc)

    try:
        strings = read_pe_strings(data)
    except (ValueError, struct.error) as e:
        return ["rt_version fixture: raised %s" % e]
    if strings.get(1) != NAME:
        return ["rt_version fixture: string resource 1 is %r, want %r (all: %r)"
                % (strings.get(1), NAME, strings)]
    if set(strings) != {1}:
        return ["rt_version fixture: RT_VERSION leaked into the string table: %r"
                % strings]
    return []


def check_shell_comment_stripping():
    """A commented-out zig invocation must not satisfy check_package: the
    shell mode of strip_comments has to drop # lines (and trailing comments)
    while keeping live commands and # inside quotes, and the .rc mode must
    keep preprocessor lines (#define) that check_rc parses."""
    problems = []
    text = ("# zig rc --target=x86_64-windows-gnu -fo x.res saver_resources.rc\n"
            "zig cc -o NCZ-BlackHole.scr saver_stub.c saver_resources.res\n"
            "echo 'a # b' # trailing comment\n")
    got = strip_comments(text, shell=True)
    if "zig rc" in got:
        problems.append("strip_comments(shell=True) kept a commented-out zig rc line")
    if "zig cc" not in got:
        problems.append("strip_comments(shell=True) removed a live zig cc line")
    if "a # b" not in got or "trailing comment" in got:
        problems.append("strip_comments(shell=True) mishandled quotes or a "
                        "trailing comment: %r" % got)
    if "#define IDS 1" not in strip_comments("#define IDS 1\n// c\n"):
        problems.append("strip_comments(shell=False) stripped a preprocessor line")
    return problems


def main(argv):
    problems = []
    problems += check_rc(RC)
    problems += check_package(PACKAGE)
    problems += check_shell_comment_stripping()
    # Positive fixture plus the negatives, expected to fail as marked.
    problems += check_pe_bytes("fixture with the display name", make_pe(1),
                               NAME)
    if not check_pe_bytes("fixture with the old name",
                          make_pe(1, text_override="Ncz-blackhole"), NAME):
        problems.append("fixture with the old name was accepted")
    if not check_pe_bytes("fixture with the name at ID 2", make_pe(2),
                          NAME):
        problems.append("fixture with the name at ID 2 was accepted")
    # The resource directory is data directory entry 2; a PE whose table stops
    # at or below entry 2 (nrva <= 2) has none, so the reader must report no
    # strings instead of failing. nrva=3 already carries entry 2.
    problems += expect_empty("fixture with no data directories", make_pe(1, nrva=0))
    problems += expect_empty("fixture with an incomplete directory table",
                             make_pe(1, nrva=2))
    # A PE carrying RT_VERSION beside RT_STRING must yield only the string table.
    problems += check_rt_version_is_ignored()

    ran_pe = False
    pe = find_pe(argv)
    if pe and os.path.isfile(pe):
        ran_pe = True
        with open(pe, "rb") as f:
            problems += check_pe_bytes(pe, f.read(), NAME)
    elif pe:
        problems.append("%s: file not found" % pe)
    else:
        print("note: no built .scr given or found; checked the .rc, "
              "package.sh and the PE reader on fixtures "
              "(build with ports/windows/package.sh to check a real .scr)")

    if problems:
        for p in problems:
            print("FAIL: " + p, file=sys.stderr)
        return 1
    print("windows saver display name: ok (%s%s)"
          % (NAME, ", built .scr checked" if ran_pe else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
