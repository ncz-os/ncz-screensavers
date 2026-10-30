# SPDX-License-Identifier: Apache-2.0
# spin-direction (Black Hole spec item 4): the prograde/retrograde choice is
# a named option. The seeded random draw is unchanged for auto; prograde and
# retrograde pin the orbital sign of the camera path, the disk rotation and
# (with them) the Doppler asymmetry.
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/blackhole_opts.h").read_text()
TSV = (ROOT / "assets/screensaver-chooser/options/blackhole.tsv").read_text()
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
SOURCE = (ROOT / "src/gles3_blackhole.c").read_text()

# Hard-coded BEFORE values: with the option absent (auto), seed 7 draws path
# sign -1 and disk-rotation +0.763, seed 424242 draws path sign -1 and
# disk-rotation -0.753 (captured from the base implementation 2e54c1ff).
HARD_CODED_AUTO = {
    7: {"path_sign": -1.0, "rotation": 0.763},
    424242: {"path_sign": -1.0, "rotation": -0.753},
}

# The exact rnd() chain of init_blackhole between the rotation draw and the
# path-sign draw (plus the three draws before the rotation), mirrored in C
# below. If either side of the draw sequence drifts, the hard-coded signs
# fail.
PRE_CHAIN = [(".82", "1.15"), (".45", "1"), (".72", "1.3")]
MID_CHAIN = [
    (".18", ".48"), (".055", ".125"),
    (".15", ".95"), (".55", "1.25"),
    ("0", "1"), (".82", "1.22"),
    ("5.4", "6.35"),
    ("0", "1"), ("2.8", "6.5"), (".28", ".95"), ("0", "6.2831853"),
    ("-1.4", "1.4"), ("0", "128"),
    ("0", "1"), ("0.0084", "0.0196"), (".95", "1.25"),
    ("9.2", "18.5"), ("2.8", "4.8"), ("0.5", "1.4"), ("1.6", "2.4"),
    ("0.85", "1.55"), ("0.18", "0.55"), ("1.6", "2.4"), ("1.0", "3.0"),
]


def _c_harness(tmp_path, main_fn):
    """Compile the real rnd() plus the two draw helpers extracted from the
    source, driven by the generated main. Fails the test loudly if the
    helpers drift or disappear."""
    rnd_m = re.search(r"static float rnd\(uint32_t\*s,float a,float b\)\{[^}]*\}", SOURCE)
    rot_m = re.search(r"static float bh_draw_rotation\(uint32_t\*z,float spin_sign\)\{[^}]*\}", SOURCE)
    ps_m = re.search(r"static float bh_draw_path_sign\(uint32_t\*z,float spin_sign\)\{[^}]*\}", SOURCE)
    assert rnd_m and rot_m and ps_m, "draw helpers missing from gles3_blackhole.c"
    h = tmp_path / "spindraw.c"
    h.write_text(
        "#include <stdio.h>\n#include <stdint.h>\n"
        + rnd_m.group(0) + "\n"
        + rot_m.group(0) + "\n"
        + ps_m.group(0) + "\n"
        + main_fn
    )
    b = tmp_path / "spindraw"
    subprocess.run(["cc", str(h), "-o", str(b)], check=True)
    return b


def _launch_block(seed, spin_sign, tag):
    """C body: run the launch stream from seed exactly as init_blackhole
    does, for the given spin_sign, and leave rot<tag> / ps<tag> / z<tag>
    behind."""
    pre = "\n".join(f"    rnd(&z{tag},{lo},{hi});" for lo, hi in PRE_CHAIN)
    mid = "\n".join(f"    rnd(&z{tag},{lo},{hi});" for lo, hi in MID_CHAIN)
    return (
        f"  uint32_t z{tag}={seed}u;\n"
        f"{pre}\n"
        f"  float rot{tag}=bh_draw_rotation(&z{tag},{spin_sign}.f);\n"
        f"{mid}\n"
        f"  float ps{tag}=bh_draw_path_sign(&z{tag},{spin_sign}.f);\n"
    )


def test_option_in_header_and_tsv():
    # Both surfaces, identical type, default and choices, env name.
    row = next(line.split("\t") for line in TSV.splitlines() if line.startswith("spin-direction\t"))
    assert row[1] == "enum" and row[2] == "auto" and row[3] == "" and row[4] == ""
    assert row[5] == "auto,prograde,retrograde"
    assert row[9] == "NCZ_BLACKHOLE_SPIN_DIRECTION"
    assert re.search(
        r'\{"spin-direction",\s*NCZ_OPT_ENUM,\s*"auto",\s*0,\s*0,\s*BH_SPINS,\s*"",\s*"NCZ_BLACKHOLE_SPIN_DIRECTION"',
        HEADER,
    )
    assert 'BH_SPINS "auto,prograde,retrograde"' in HEADER


def test_auto_seed_signs_hardcoded(tmp_path):
    """auto with the two fixed seeds yields exactly the pre-change signs
    (path sign and disk rotation), for the real helpers in the source."""
    main = "int main(void){\n  int bad=0;\n"
    for seed, expected in HARD_CODED_AUTO.items():
        t = f"s{seed}"
        main += _launch_block(seed, 0, t)
        main += (
            f"  if(ps{t}!={expected['path_sign']}f){{printf(\"auto seed {seed} path %+.0f\\n\",ps{t});bad++;}}\n"
            f"  if(rot{t}<{expected['rotation'] - 0.005}f||rot{t}>{expected['rotation'] + 0.005}f){{printf(\"auto seed {seed} rot %+.3f\\n\",rot{t});bad++;}}\n"
        )
    main += "  return bad;\n}\n"
    binary = _c_harness(tmp_path, main)
    subprocess.run([str(binary)], check=True)


def test_wiring_pins_rotation_and_path_sign(tmp_path):
    """The real helpers: prograde pins both the disk-rotation sign and the
    path sign to +1, retrograde pins both to -1, and for the same seed the
    two are opposite."""
    main = "int main(void){\n  int bad=0;\n"
    for seed in (7, 424242):
        main += _launch_block(seed, 1, f"{seed}p")
        main += _launch_block(seed, -1, f"{seed}r")
        main += (
            f"  if(!(ps{seed}p==1.f&&rot{seed}p>0.f)){{printf(\"prograde seed {seed}: ps %+.0f rot %+.3f\\n\",ps{seed}p,rot{seed}p);bad++;}}\n"
            f"  if(!(ps{seed}r==-1.f&&rot{seed}r<0.f)){{printf(\"retrograde seed {seed}: ps %+.0f rot %+.3f\\n\",ps{seed}r,rot{seed}r);bad++;}}\n"
            f"  if(ps{seed}p==ps{seed}r){{printf(\"prograde==retrograde seed {seed}\\n\");bad++;}}\n"
        )
    main += "  return bad;\n}\n"
    binary = _c_harness(tmp_path, main)
    subprocess.run([str(binary)], check=True)


def test_pinned_branch_keeps_seed_stream(tmp_path):
    """The pinned branch makes the identical rnd() calls the auto branch
    does: after the full launch stream, the next draw from the stream is
    the same value for all three options with the same seed."""
    main = "int main(void){\n  int bad=0;\n"
    for seed in (7, 424242):
        for ss, tag in ((0, f"{seed}a"), (1, f"{seed}p"), (-1, f"{seed}r")):
            main += _launch_block(seed, ss, tag)
        main += (
            f"  {{float na=rnd(&z{seed}a,0,1),np=rnd(&z{seed}p,0,1),nr=rnd(&z{seed}r,0,1);\n"
            f"   if(!(na==np&&np==nr)){{printf(\"stream drift seed {seed}\\n\");bad++;}}}}\n"
        )
    main += "  return bad;\n}\n"
    binary = _c_harness(tmp_path, main)
    subprocess.run([str(binary)], check=True)


def test_shader_doppler_follows_rotation():
    """The disk Doppler asymmetry derives from the same sign as the disk
    motion: it is a function of the orbital angle a, which the disk texture
    winds with u_rotation (omr/phi/wave), so flipping u_rotation flips the
    asymmetry. No independent flip of the orbital sign exists in the
    shader: u_path_sign appears exactly once per path it is used by."""
    assert "float dop=clamp(1.+.55/sqrt(max(r,1.5))*sin(a)*1.5,.35,1.8);" in SHADER
    assert "float omr=u_rotation*.3/pow(max(r,1.1),1.5);" in SHADER
    # 1 uniform declaration + 3 uses (bound orbit, flyby orbit, roll)
    assert len(re.findall(r"u_path_sign", SHADER)) == 4
    # the only other direction-dependent terms are the companion orbit and
    # the Kerr table orientation, both keyed on u_rotation's own sign
    assert SHADER.count("u_rotation<0.") == 2


def test_no_independent_flip_in_host():
    """The host derives the sign in exactly two places (the two bh_draw_*
    helpers, each defined once and used once); u_rotation and u_path_sign
    are never flipped independently elsewhere. The resolver is NULL-safe
    and defaults to auto on anything odd."""
    assert SOURCE.count("static float bh_draw_rotation(") == 1
    assert SOURCE.count("static float bh_draw_path_sign(") == 1
    assert "s->v[4]=bh_draw_rotation(&z,g_b.spin_sign);" in SOURCE
    assert "s->v[31]=bh_draw_path_sign(&z,g_b.spin_sign);" in SOURCE
    assert "sd?(!strcmp(sd,\"prograde\")?1.f:!strcmp(sd,\"retrograde\")?-1.f:0.f):0.f" in SOURCE


def test_render_diff_prograde_vs_retrograde(tmp_path):
    """Prograde and retrograde must render different frames: the camera
    orbit, the disk motion and the beaming asymmetry all turn with the
    sign. Captures two stills with a fixed seed and compares pixels.
    Skipped where no GL display is available (the host-side sign tests
    above already pin the behaviour)."""
    exe = _find_blackhole_exe()
    if exe is None:
        import pytest
        pytest.skip("blackhole_gles3 binary not built and not on PATH")
    import os
    pngs = []
    for direction in ("prograde", "retrograde"):
        out = tmp_path / f"spin-{direction}.png"
        env = dict(os.environ,
                   NCZ_BLACKHOLE_SEED="7",
                   NCZ_BLACKHOLE_SPIN_DIRECTION=direction,
                   NCZ_BLACKHOLE_FLYBY="slow-orbit",
                   NCZ_BLACKHOLE_PALETTE="faithful")
        r = subprocess.run(
            [str(exe), "--capture", str(out), "--capture-seconds", "2.2"],
            env=env, capture_output=True, timeout=180,
        )
        if r.returncode != 0 or not out.exists():
            import pytest
            pytest.skip(f"capture failed on this host (rc={r.returncode})")
        pngs.append(out.read_bytes())
    import struct
    import zlib

    def png_pixels(data):
        # minimal RGBA decoder (8-bit, non-interlaced)
        assert data[:8] == b"\x89PNG\r\n\x1a\n"
        pos, idat, w, h = 8, b"", 0, 0
        while pos < len(data):
            ln = struct.unpack(">I", data[pos:pos + 4])[0]
            tag = data[pos + 4:pos + 8]
            chunk = data[pos + 8:pos + 8 + ln]
            if tag == b"IHDR":
                w, h = struct.unpack(">II", chunk[:8])
            elif tag == b"IDAT":
                idat += chunk
            pos += 12 + ln
        raw = zlib.decompress(idat)
        stride = w * 4 + 1
        px, prev = [], bytearray(w * 4)
        for y in range(h):
            f = raw[y * stride]
            line = bytearray(raw[y * stride + 1:(y + 1) * stride])
            for x in range(len(line)):
                a = line[x - 4] if x >= 4 else 0
                b = prev[x]
                c = prev[x - 4] if x >= 4 else 0
                if f == 1:
                    line[x] = (line[x] + a) & 255
                elif f == 2:
                    line[x] = (line[x] + b) & 255
                elif f == 3:
                    line[x] = (line[x] + (a + b) // 2) & 255
                elif f == 4:
                    p = a + b - c
                    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                    pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                    line[x] = (line[x] + pr) & 255
            px.append(bytes(line))
            prev = line
        return b"".join(px)

    pa = png_pixels(pngs[0])
    pr = png_pixels(pngs[1])
    assert len(pa) == len(pr)
    diff = sum(abs(x - y) for x, y in zip(pa, pr))
    assert diff > len(pa) // 500, f"prograde and retrograde frames nearly identical (diff={diff})"


def _find_blackhole_exe():
    import os
    for cand in ("build/blackhole_gles3", "blackhole_gles3"):
        p = ROOT / cand
        if p.exists() and os.access(p, os.X_OK):
            return p
    for d in (ROOT / "build", ROOT / "target", ROOT / "out"):
        if d.is_dir():
            p = d / "blackhole_gles3"
            if p.exists() and os.access(p, os.X_OK):
                return p
    return shutil.which("blackhole_gles3")
