# SPDX-License-Identifier: Apache-2.0
"""Palette color tables and name lists, read from the sources: no build needed.

The voxel engine keeps its own five stops for the palettes the fragment shader
defines in code, and several apps keep their own list of palette names. These
tests catch a palette that borrowed another's colors or is missing from a list.
"""

import itertools
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def names():
    return (
        re.search(r'#define BH_PALETTES "([^"]+)"', read("src/blackhole_opts.h"))
        .group(1)
        .split(",")
    )


def number(text):
    return float(text.rstrip("f"))


def triples(text):
    found = re.findall(r"\{\s*([-\d.f]+)\s*,\s*([-\d.f]+)\s*,\s*([-\d.f]+)\s*\}", text)
    return [tuple(number(v) for v in t) for t in found]


def linear(v):
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def voxel_stops():
    """Linear-light stops of each palette the voxel engine reads from a table.

    The C literals are already linear light and are returned unchanged. The
    header ramps are sRGB, so they get the engine's own 2.2 power.
    """
    source = read("src/bh_voxel_points.c")
    body = source[source.index("static void palette_stops(") :]
    body = body[: body.index("memcpy(stop, table[pick]")]
    declaration = body[body.index("static const float table[]") :]
    colors = triples(declaration[: declaration.index("int pick =")])
    assert len(colors) % 5 == 0, "every table row has five stops"
    table = [colors[i : i + 5] for i in range(0, len(colors), 5)]
    pick = body[body.index("int pick =") :]
    rows = {}
    for condition, row in re.findall(
        r"((?:palette == \d+(?: \|\| )?)+) \? (\d+) :", pick
    ):
        for palette in re.findall(r"palette == (\d+)", condition):
            rows[int(palette)] = int(row)
    order = names()
    lilac = order.index("lilac")
    # thermal (2) is computed from temperatures, not read from the table.
    out = {
        order[i]: table[rows.get(i, 0)] for i in range(lilac) if order[i] != "thermal"
    }
    for name, ramp in re.findall(
        r'\{"(\w+)", \{(\{.*?\})\},', read("src/blackhole_palette.h")
    ):
        out[name] = [tuple(v**2.2 for v in c) for c in triples(ramp)]
    return out


def oklab(rgb):
    r, g, b = rgb
    l = (0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b) ** (1 / 3)
    m = (0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b) ** (1 / 3)
    s = (0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b) ** (1 / 3)
    return (
        0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s,
    )


def distance(a, b):
    total = 0.0
    for x, y in zip(a, b):
        total += sum((p - q) ** 2 for p, q in zip(oklab(x), oklab(y))) ** 0.5
    return total / len(a)


def test_voxel_tables_cover_every_palette():
    stops = voxel_stops()
    assert sorted(stops) == sorted(set(names()) - {"thermal"})
    assert all(len(s) == 5 for s in stops.values())


def test_voxel_palettes_are_not_duplicates():
    """Slingshot and White Hole once shared one table."""
    stops = voxel_stops()
    close = [
        (a, b, round(distance(stops[a], stops[b]), 3))
        for a, b in itertools.combinations(stops, 2)
        if distance(stops[a], stops[b]) < 0.03
    ]
    assert not close


def test_voxel_table_follows_the_shader_ramps():
    shader = read("vendor/blackhole/blackhole.frag")
    body = shader[shader.index("vec3 palTint(") : shader.index("float shearAngle(")]
    ramps = []
    for line in re.findall(r"vec3 c=ramp5\(x,(.*)\);", body):
        stops = []
        for stop in re.findall(r"srgbLin\(vec3\(([^)]*)\)\)|vec3\(1\.\)", line):
            stops.append(
                tuple(linear(float(v)) for v in stop.split(","))
                if stop
                else (1.0, 1.0, 1.0)
            )
        ramps.append(stops)
    assert len(ramps) == 3, "expected the slingshot, synthwave and whitehole ramps"
    slingshot, _synthwave, whitehole = ramps
    # Slingshot's lensed image is half blue-white; the voxel rim carries that.
    limb = re.search(
        r"g_hit>\.5\)c=mix\(c,srgbLin\(vec3\(([^)]*)\)\),\.5\)", body
    ).group(1)
    limb = [linear(float(v)) for v in limb.split(",")]
    slingshot[-1] = tuple((c + w) / 2 for c, w in zip(slingshot[-1], limb))
    for name, ramp in (("slingshot", slingshot), ("whitehole", whitehole)):
        for got, want in zip(voxel_stops()[name], ramp, strict=True):
            assert all(abs(g - w) < 0.002 for g, w in zip(got, want)), name


def test_voxel_eht_follows_the_false_color_map():
    """The voxel EHT disk was once a paler gold than the ray tracer's."""
    shader = read("vendor/blackhole/blackhole.frag")
    body = shader[shader.index("vec3 ehtSrgb(") :]
    body = body[: body.index("float x=255.")]
    four = r"vec4\(([\d.]+),([\d.]+),([\d.]+),([\d.]+)\)"
    three = r"vec3\(\s*(-?[\d.]+),\s*(-?[\d.]+),\s*(-?[\d.]+)\)"
    knots = [tuple(map(float, m)) for m in re.findall(four, body)]
    curve = [tuple(map(float, m)) for m in re.findall(three, body)]
    for level, got in zip(
        (0.2, 0.4, 0.55, 0.7, 0.9), voxel_stops()["eht"], strict=True
    ):
        x = 255 * level
        low = max(i for i in range(len(knots) - 1) if knots[i][0] <= x)
        a, b = knots[low], knots[low + 1]
        t = (x - a[0]) / (b[0] - a[0])
        for j in range(3):
            value = a[1 + j] + (b[1 + j] - a[1 + j]) * t + t * (1 - t) * curve[low][j]
            assert abs(got[j] - linear(min(1.0, max(0.0, value)))) < 0.002


def test_every_surface_lists_every_palette():
    order = names()
    wire = read("ports/watch/shared/LinkState.swift")
    wire = wire[wire.index("static let palettes = [") :]
    assert re.findall(r'"(\w+)"', wire[: wire.index("]")]) == order

    watch = read("ports/watch/core/bhw.c")
    watch = watch[watch.index("PALETTE_NAMES[BHW_PALETTES] = {") :]
    assert len(re.findall(r'"[^"]+"', watch[: watch.index("}")])) == len(order)

    swatches = read("plugin/screensaver/screensaver.vala")
    assert set(order) <= set(re.findall(r'case "(\w+)": return \{ "#', swatches))

    share = read("ports/ios/share-site/blackhole/s/index.html")
    share = re.search(r'"palettes": \{([^}]*)\}', share).group(1)
    assert re.findall(r'"(\w+)":', share) == order

    accents = read("src/blackhole_palette.h")
    accents = accents[accents.index("bh_palette_accent(") :]
    assert set(order[: order.index("lilac")]) <= set(re.findall(r'\{"(\w+)",', accents))


def floats(text):
    return [number(v) for v in re.findall(r"-?\d*\.\d+f?", text)]


def test_stylized_cells_use_the_shader_stops():
    shader = read("vendor/blackhole/blackhole.frag")
    body = shader[
        shader.index("void paletteStops(") : shader.index("vec3 palette(float t)")
    ]
    wanted = []
    for h, sat, lum in re.findall(r"Stop\(([\d.]+),([\d.]+),([\d.]+)\)", body):
        wanted += [float(h), float(sat), float(lum)]
    header = read("src/bh_stylized.h")
    header = header[header.index("bh_stylized_stops[6][4][3]") :]
    assert floats(header[: header.index("};")]) == wanted


def quoted(path, start):
    text = read(path)
    text = text[text.index(start) :]
    return re.findall(r'"(\w+)"', text[text.index("{") : text.index("}")])


def test_random_and_shuffle_offer_every_standard_palette():
    """Ember, Frost and Lilac could never be picked."""
    order = names()
    standard = order[: order.index("halloween")]
    assert quoted("src/blackhole_randomize.c", "*const BH_PALETTES[") == standard
    assert quoted("src/bh_shuffle.h", "*const palettes[") == standard
    draw = re.search(r'"palette"\) % (\d+)u', read("src/blackhole_randomize.c"))
    assert int(draw[1]) == len(standard)


def test_thermal_cells_use_the_ray_marcher_range():
    assert "6500.*hm*Dcolor" in read("vendor/blackhole/blackhole.frag")
    assert "#define BH_THERMAL_STOP_HOT 6500." in read("src/blackhole_thermal.h")
    for path in ("src/bh_voxel_points.c", "ports/watch/core/bhw.c"):
        assert "bh_thermal_stops(stop)" in read(path), path
