"""The "If it were here" lines of a data sheet, and the C table of luminosities.

The formulas are those of src/bh_ifhere.h; a test compiles both and compares."""

import json
import math
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
DATA = ROOT / "data" / "blackhole-luminosity.json"
HEADER = ROOT / "src" / "blackhole_luminosity_gen.h"

LSUN_ERG_S, MBOL_SUN = 3.828e33, 4.74
AU_M, PC_M = 1.495978707e11, 3.0856775814913673e16
ONE_AU_PC = AU_M / PC_M
ALPHA_CEN_PC = 4.35 * 9.4607304725808e15 / PC_M
GALACTIC_CENTER_PC = 8277.0
# Total quasar light, in sunlights, that endangers human skin cells under
# today's air: at first, and once ozone has thickened (Sippy et al. 2024,
# table 3: 10**4.15 and 10**5.05 erg/s/cm2). Same numbers as wi_light_level.
QUASAR_HARM_SUNS = (0.0104, 0.0824)
LY_PER_PC = 3.261564
EYE_LIMIT = 6.0  # the faintest stars the bare eye sees (OpenStax 17.1)

# Size and pull "if it were put where the Sun is". Orbit radii in AU and the
# Sun's and Earth's figures: NASA planetary fact sheets; non-spinning horizon.
PLANETS = (
    ("Mercury", 0.387), ("Venus", 0.723), ("Earth", 1.0), ("Mars", 1.524),
    ("Jupiter", 5.204), ("Saturn", 9.573), ("Uranus", 19.19), ("Neptune", 30.07),
)
RS_M_PER_MSUN = 2 * 1.32712440018e20 / 299792458.0 ** 2
SUN_RADIUS_AU = 6.957e8 / AU_M
EARTH_RADIUS_AU, SUNS_PER_EARTH = 6.371e6 / AU_M, 332946.0
# Above this many Suns, Earth at its present speed cannot miss the hole
# (angular momentum below 4GM/c, the capture limit of a non-spinning hole).
PLUNGE_MSUN = (1.32712440018e20 * AU_M) ** 0.5 * 299792458.0 / (4 * 1.32712440018e20)
AU_PER_LY = 9.4607304725808e15 / AU_M
# Sunlight, as a part of today's, past which climate models lose Earth's oceans.
WARMING = 0.10
WARMING_SOURCES = ("lum:kopparapu-2013", "lum:leconte-2013")
NEAR_LY = 200.0
PLACES = (
    ("From Alpha Centauri, 4.35 light years", ALPHA_CEN_PC),
    ("From 10 parsecs", 10.0),
    ("From the galactic center", GALACTIC_CENTER_PC),
)


def load():
    return json.loads(DATA.read_text(encoding="utf-8"))


def lsun_of(entry):
    if entry.get("dark"):
        return entry.get("companion_lsun", 0.0)
    return entry["lsun"] if "lsun" in entry else entry["erg_s"] / LSUN_ERG_S


def mbol(lsun):
    return MBOL_SUN - 2.5 * math.log10(lsun)


def apparent(lsun, distance_pc):
    return mbol(lsun) + 5 * math.log10(distance_pc / 10)


def suns_at(lsun, distance_pc):
    au = distance_pc * PC_M / AU_M
    return lsun / (au * au)


def words(value):
    """A count in plain words, two figures."""
    for size, name in ((1e12, "trillion"), (1e9, "billion"), (1e6, "million")):
        if value >= size:
            return f"{float(f'{value / size:.2g}'):,.0f} {name}"
    two = float(f"{value:.2g}")
    return f"{two:,.0f}" if two >= 10 else f"{two:.2g}"


def against(magnitude, references):
    if magnitude > EYE_LIMIT:
        return "too faint to see without a telescope"
    for ref in references:
        if magnitude < ref["v"]:
            return f"brighter than {ref['name']}"
    return f"fainter than {references[-1]['name']}"


def ly_for_suns(lsun, suns):
    return math.sqrt(lsun / suns) * AU_M / (PC_M / LY_PER_PC)


def figure(x):
    """A figure of about two or three places, in plain words."""
    if x >= 1e6:
        return words(x)
    if x >= 100:
        return f"{float(f'{x:.3g}'):,.0f}"
    if x >= 10:
        return f"{x:.0f}"
    return f"{x:.2g}"


def far(au):
    """A distance in AU, with light years where they help."""
    text = f"{figure(au)} AU"
    if au >= 0.5 * AU_PER_LY:
        text += f" ({figure(au / AU_PER_LY)} light years)"
    return text


def near(au):
    """A small length: km under a hundredth of an AU."""
    km = au * AU_M / 1000
    return f"{figure(km)} km" if au < 0.01 else f"{figure(au)} AU"


def numbers(row, entry):
    """Every computed figure of one catalog object; None where the catalog has
    no value to compute it from."""
    def value(key):
        return float(row[key]) if row.get(key) else None

    out = {
        "mass": value("mass_best_msun"), "lo": value("mass_lo_msun"),
        "hi": value("mass_hi_msun"), "radius_au": None, "fits": None,
        "lsun": (lsun_of(entry) or None) if entry else None,
        "sunlight_au": None, "plus10_au": None,
        "not_a_hole": row.get("class", "").startswith("NOT a confirmed"),
    }
    if out["mass"] and not out["not_a_hole"]:
        out["radius_au"] = out["mass"] * RS_M_PER_MSUN / AU_M
        out["fits"] = out["radius_au"] < PLANETS[0][1]
    if out["lsun"]:
        out["sunlight_au"] = math.sqrt(out["lsun"])
        out["plus10_au"] = math.sqrt(out["lsun"] / WARMING)
    return out


def size_line(n):
    if n["not_a_hole"]:
        return "It is not confirmed to be a black hole, so no horizon size is given."
    if not n["mass"]:
        return "Its mass is not measured, so its size and pull are unknown."
    r = n["radius_au"]
    span = ""
    if n["lo"] and n["hi"]:
        lo, hi = (m * RS_M_PER_MSUN / AU_M for m in (n["lo"], n["hi"]))
        low, high = near(lo), near(hi)
        unit = high.rsplit(" ", 1)[1]
        if low != high:
            span = f" ({low.removesuffix(' ' + unit)} to {high} over the range of its mass)"
    if n["fits"]:
        than = "bigger than the Sun" if r > SUN_RADIUS_AU else "far smaller than the Sun"
        where = ", well inside Mercury's orbit" if r > SUN_RADIUS_AU else ""
        return (f"Put where the Sun is, it would fit: its horizon (not spinning) would "
                f"be about {near(r)} in radius{span}, {than}{where}.")
    text = (f"It could not be put where the Sun is: its horizon (not spinning) would "
            f"reach about {figure(r)} AU from the center{span}")
    if r >= PLANETS[-1][1]:
        return (f"{text}, about {figure(r / PLANETS[-1][1])} times as far out as "
                "Neptune (30 AU). Earth and every planet would be inside it.")
    if r >= 1:
        return (f"{text}, past Earth's orbit (1 AU). Earth and every planet out to "
                f"{[p for p, a in PLANETS if a <= r][-1]} would be inside it.")
    inside = [p for p, a in PLANETS if a <= r]
    return (f"{text}. The orbit{'s' if len(inside) > 1 else ''} of "
            f"{' and '.join(inside)} would be inside it.")


def pull_line(n):
    """What Earth would do if the object took the Sun's place."""
    if not n["fits"]:
        return ""
    k = n["mass"]
    head = f"Its pull would be {figure(k)} times the Sun's"
    if k <= 1:
        return head + ", so Earth would drift onto a wider orbit."
    if k > PLUNGE_MSUN:
        return head + ": Earth, at its present speed, would fall straight in."
    nearest, days = 1 / (2 * k - 1), 365.25 * math.sqrt((k / (2 * k - 1)) ** 3 / k)
    text = (f"{head}: Earth, at its present speed, would drop into a stretched orbit "
            f"down to {near(nearest)} from the center, going round every "
            f"{figure(days) + ' days' if days >= 1 else figure(days * 24) + ' hours'}")
    if nearest < EARTH_RADIUS_AU * (2 * k * SUNS_PER_EARTH) ** (1 / 3):
        return text + ", and tides there would likely tear it apart."
    return text + "."


# The full Moon's mean apparent width, 1896 arcseconds (NASA Moon fact sheet).
MOON_RAD = math.radians(1896 / 3600)
# The dark shadow's width over the horizon's, non-spinning: 3 * sqrt(3) / 2.
SHADOW = 1.5 * math.sqrt(3)
# Narrower than this part of the Moon's width (about an arcminute) is a point.
TOO_SMALL = 1 / 30
def quarter_au(width_au):
    """How far off a width looks a quarter as wide as the full Moon."""
    return width_au / (2 * math.tan(MOON_RAD / 8))


def moons(width_au, distance_au):
    """A width seen from a distance, as a part or a multiple of the Moon's."""
    return 2 * math.atan(width_au / (2 * distance_au)) / MOON_RAD


def beside(part):
    if part >= 1.15:
        return f"{figure(part)} times as wide as the full Moon"
    if part >= 0.85:
        return "about as wide as the full Moon"
    if part >= 0.4:
        return f"{figure(part)} times as wide as the full Moon"
    return f"1/{figure(1 / part)} as wide as the full Moon"


def at_sunlight_lines(n, who, entry):
    """How wide, and how like the Sun, from where it gives the Sun's light."""
    out = []
    if n["radius_au"]:
        across, au = 2 * n["radius_au"], n["sunlight_au"]
        horizon, shadow = moons(across, au), moons(SHADOW * across, au)
        if shadow < TOO_SMALL:
            out.append(
                f"From that distance the hole's dark shadow (about 2.6 times the "
                f"{near(across)} width of its horizon) would be only "
                f"1/{figure(1 / shadow)} as wide as the full Moon: far too small "
                "to see."
            )
        else:
            out.append(
                f"From that distance its horizon ({near(across)} across) would look "
                f"{beside(horizon)}, and its dark shadow, about 2.6 times wider, "
                f"{beside(shadow)}. The Sun looks about as wide as the full Moon."
            )
    out.append(plain_line(n, who, entry))
    return out


def plain_line(n, who, entry):
    """What the Sun's warmth would be like from there: by the size of the hole in
    that sky and by the kind of light the entry says it gives."""
    head = "The warmth matches the Sun by definition."
    if who == "the star":
        return (f"{head} It comes from a star, so as with the Sun, it would not be "
                "safe to look at.")
    part = (moons(2 * n["radius_au"], n["sunlight_au"])
            if n["radius_au"] else None)
    if entry.get("quasar"):
        where = ("from a small spot close to the hole, so it would be painfully "
                 "intense" if part is not None and part < 0.25 else
                 "from the disk around the hole, not from a round sun")
        return (f"{head} But here it comes {where}, and much of it is ultraviolet, "
                "so it would not look the same as sunlight. It would not be safe "
                "to look at.")
    size = ""
    if part is not None and part >= 0.85:
        size = (f" the hole alone would look {beside(part).replace('the full Moon', 'the Sun')},"
                " and")
    elif part is not None and part < 0.25:
        size = " the hole would be only a tiny spot, and"
    if entry.get("waves") == "radio-infrared":
        return (f"{head} But{size} the light is mostly radio and infrared waves that "
                "eyes cannot see, so it would warm like the Sun without looking "
                "like it.")
    if entry.get("waves") == "radio-ultraviolet":
        return (f"{head} But{size} the light is spread from radio waves to "
                "ultraviolet, so it would not look the same as sunlight.")
    return f"{head} How it would look to the eye is not worked out here."


def width_lines(n, lit):
    """Where it would look a quarter as wide as the Moon; small ones never
    do."""
    if n["not_a_hole"]:
        return []
    if not n["mass"]:
        return ["How wide it would look is unknown: its mass is not measured."]
    across = 2 * n["radius_au"]
    if quarter_au(SHADOW * across) > 1:
        return [
            "Its horizon would look a quarter as wide as the full Moon from about "
            f"{far(quarter_au(across))} away, and its dark shadow from about "
            f"{far(quarter_au(SHADOW * across))}."
        ]
    if lit:
        return []
    return [
        f"Even from 1 AU, the distance of the Sun, its dark shadow would be only "
        f"1/{figure(1 / moons(SHADOW * across, 1.0))} as wide as the full Moon: "
        "far too small to see."
    ]


def light_lines(n, who, entry):
    out = [
        f"For Earth to get today's sunlight from {who}, it would have to be about "
        f"{far(n['sunlight_au'])} away"
        + ("" if who == "the star" else
           "; the same warmth would not make that distance safe")
        + "."
    ]
    out += at_sunlight_lines(n, who, entry)
    extra = n["lsun"] / (NEAR_LY * AU_PER_LY) ** 2
    if extra >= WARMING:
        out.append(
            f"Even {NEAR_LY:.0f} light years away it would add about "
            f"{figure(100 * extra)}% to the sunlight Earth gets: enough to overheat "
            "the planet (rough total light, much of it ultraviolet, no dust)."
        )
    out.append(
        f"It would add 10% to today's sunlight from {far(n['plus10_au'])} away; "
        "climate models put a runaway loss of the oceans at about 6 to 10% more "
        "sunlight than today."
    )
    return out


def lines(entry, references, distance_pc=None, row=None):
    """(sentences, source keys) for one object; entry None means a hole that
    the catalog calls dormant and that has no luminosity entry."""
    n = numbers(row or {}, entry)
    out, cited = [], ["lum:nasa-planets"]
    if row:
        out += [line for line in (size_line(n), pull_line(n)) if line]
    dark = entry is None or entry.get("dark")
    if row:
        lit = bool(entry and lsun_of(entry))
        out += width_lines(n, lit)
        cited.append("lum:nssdc-moon")
    if row and entry is None and not row["class"].startswith(
            ("dormant", "isolated black hole")):
        out.append("Its total light is unknown here, so no sunlight distance is given.")
        return out, cited
    if dark:
        out.append("No light from the hole itself has been detected.")
    lsun = lsun_of(entry) if entry else 0.0
    if entry:
        cited.append(entry["source"])
    if not lsun:
        if row:
            out.append(
                "With no light figure, there is no distance at which it can be "
                "said to give the Sun's light."
            )
        return out, cited
    if dark:
        who = "the star"
        out.append(
            f"Its companion star shines with {words(lsun)} times the Sun's light."
        )
    else:
        who = "it"
        out.append(
            f"Total light: about {words(lsun)} times the Sun's, {entry['basis']} "
            f"from {entry['how']}."
        )
    if not row or n["fits"] is not False:
        at_au = suns_at(lsun, ONE_AU_PC)
        out.append(
            f"Put where the Sun is, {who} would give Earth {words(at_au)} times "
            "the light the Sun does."
        )
    if row:
        out += light_lines(n, who, entry)
        cited += WARMING_SOURCES
        if entry.get("quasar"):
            cited.append("lum:richards-2006")  # much of a quasar's light is UV
    if distance_pc:
        m = apparent(lsun, distance_pc)
        out.append(
            f"From Earth, {words(distance_pc * LY_PER_PC)} light years away, "
            f"{who} would be magnitude {m:.1f} with no dust in the way, "
            f"{against(m, references)}."
        )
    for place, pc in PLACES:
        if distance_pc and math.isclose(pc, distance_pc):
            continue
        m = apparent(lsun, pc)
        out.append(f"{place}: magnitude {m:.1f}, {against(m, references)}.")
    if entry.get("quasar"):
        first, later = (words(ly_for_suns(lsun, s)) for s in QUASAR_HARM_SUNS)
        out.append(
            f"A model of quasar light on today's air: harmful to human skin cells "
            f"within about {first} light years at first, and within {later} once "
            "the ozone layer thickens."
        )
        cited.append("lum:sippy-2024")
    out.append(
        "Rough figures: all wavelengths against visible-light magnitudes, with no "
        "dust, beaming or redshift."
    )
    if not dark:
        out.append(
            "The picture only hints at this: its brightness is squeezed onto a "
            "log scale."
        )
    cited += [r["source"] for r in references]
    cited += ["lum:iau-2015", "lum:imagine-alpha-cen"]
    return out, cited


# Diagrams are drawn by every front end from these circles alone: x and r are
# parts of the canvas width, y too, the canvas being half as high as it is wide.
def circle(x, y, r, kind, label=""):
    return {"x": round(x, 6), "y": round(y, 6), "r": float(f"{r:.6g}"),
            "kind": kind, "label": label}


def sky_diagram(n):
    """The full Moon beside the hole, both as wide as they would look from
    where the hole gives the Sun's light."""
    across, au = 2 * n["radius_au"], n["sunlight_au"]
    horizon, shadow = moons(across, au), moons(SHADOW * across, au)
    moon = 0.19 / max(1.0, shadow)
    tiny = shadow < TOO_SMALL
    wide = ("too small to see" if tiny else
            beside(shadow).replace("the full Moon", "the Moon"))
    # As the text does: small ratios are given until the shadow itself is lost.
    inner = ("too small to see" if tiny else
             beside(horizon).replace("the full Moon", "the Moon"))
    return {
        "id": "sky",
        "caption": f"In the sky from {far(au)}, where it gives the Sun's light. "
                   "Drawn to scale.",
        "circles": [
            circle(0.25, 0.25, moon, "moon", "Full Moon"),
            circle(0.72, 0.25, moon * shadow, "shadow", f"Dark shadow: {wide}"),
            circle(0.72, 0.25, moon * horizon, "horizon", f"Horizon: {inner}"),
        ],
    }


def orbit_diagram(n):
    """The horizon against the orbits of Earth and Neptune, the Sun at the
    middle."""
    r = n["radius_au"]
    neptune = PLANETS[-1][1]
    unit = 0.23 / max(neptune, r)
    return {
        "id": "orbits",
        "caption": "Put at the Sun's place, to scale."
                   if r < neptune else
                   "At the Sun's place it would cover the planets. Drawn to scale.",
        "circles": [
            circle(0.5, 0.25, r * unit, "horizon", f"Horizon, {near(r)} in radius"),
            circle(0.5, 0.25, neptune * unit, "orbit", "Neptune's orbit, 30 AU"),
            circle(0.5, 0.25, unit, "earth", "Earth's orbit, 1 AU"),
            circle(0.5, 0.25, SUN_RADIUS_AU * unit, "sun", "The Sun"),
        ],
    }


def diagrams(n):
    """What can be drawn from the figures there are; nothing made up."""
    if n["not_a_hole"]:
        return []
    if not n["radius_au"]:
        return [{"id": "unknown",
                 "caption": "No drawing: its mass is not measured, so its size "
                            "is unknown.",
                 "circles": []}]
    out = []
    if n["sunlight_au"]:
        out.append(sky_diagram(n))
    # A horizon under the Sun's own size has nothing to show among the orbits.
    if n["radius_au"] >= SUN_RADIUS_AU:
        out.append(orbit_diagram(n))
    return out


# Flat universe, Planck 2018: H0 67.4 km/s/Mpc, matter 0.315.
H0, MATTER = 67.4, 0.315
# Light older than this many billion years: far longer than any quasar shines.
LONG_AGO_GYR = 1.0
AS_IT_WAS = (
    "lum:planck-2018", "lum:martini-2004", "lum:adams-laughlin-1997",
    "lum:king-2016",
)


def lookback_gyr(z, steps=2000):
    """How long ago the light left an object at redshift z, in billions of years."""
    h = z / steps
    total = 0.0
    for i in range(steps):
        a = 1 + (i + 0.5) * h
        total += h / (a * math.sqrt(MATTER * a ** 3 + 1 - MATTER))
    return 977.8 / H0 * total


def as_it_was(row):
    """What to say of a quasar seen long ago; nothing for anything else."""
    kind = row.get("class", "")
    if "quasar" not in kind and not kind.startswith("early-universe X-ray AGN"):
        return []
    z = float(row.get("redshift") or 0)
    if not z or lookback_gyr(z) < LONG_AGO_GYR:
        return []
    ago = f"{float(f'{lookback_gyr(z):.2g}'):g}"
    return [
        "You see it as it was. Today it is probably dark.",
        f"The light seen now left it about {ago} billion years ago, worked out "
        f"from its redshift of {z:g} (Planck 2018 cosmology).",
        "A quasar does not shine that long: estimates of its bright time run from "
        "about 1 million to 100 million years in all (Martini 2004). So this is an "
        "inference, not something observed.",
        "It cannot have shrunk to speak of: even a black hole of a million Suns would "
        "take more years to evaporate than 1 followed by 83 zeros, and a heavier one far longer "
        "(Adams and Laughlin 1997). It may have grown since, for example by "
        "merging with others.",
        "The most a black hole can reach while still shining as a quasar is put at "
        "about 50 billion Suns for typical conditions, and 270 billion at the very "
        "most (King 2016).",
    ]


def add(sheets, catalog, aliases):
    """Add the section to every catalog sheet that has something sourced to say;
    returns the sources it cites."""
    data = load()
    for row in catalog:
        entry = data["objects"].get(row["id"])
        pid = aliases.get(row["id"], row["id"])
        if pid not in sheets:
            continue
        distance = float(row.get("distance_pc") or 0) or None
        items, cited = lines(entry, data["references"], distance, row)
        sheet = sheets[pid]
        section = {"heading": "If it were here", "items": items}
        drawn = diagrams(numbers(row, entry))
        if drawn:
            section["diagrams"] = drawn
        sheet["sections"].insert(0, section)
        then = as_it_was(row)
        if then:
            sheet["sections"].insert(0, {"heading": "As it was", "items": then})
            cited = [*cited, *AS_IT_WAS]
        sheet["sources"] = sorted(set(sheet["sources"]) | set(cited))
    for pid, effect in data["effects"].items():
        sheet = sheets[pid]
        # before the artistic license, which stays last
        heads = [s["heading"] for s in sheet["sections"]]
        at = (
            heads.index("Artistic license")
            if "Artistic license" in heads
            else len(heads)
        )
        sheet["sections"].insert(
            at, {"heading": "If it were here", "items": effect["items"]}
        )
        sheet["sources"] = sorted(set(sheet["sources"]) | set(effect["sources"]))
    return data["sources"]


UNMEASURED_SIZE = "Its mass is not measured, so its size and pull are unknown."
UNMEASURED_WIDTH = "How wide it would look is unknown: its mass is not measured."
UNCONFIRMED_SIZE = (
    "It is not confirmed to be a black hole, so no horizon size is given."
)


def reconcile(sheets):
    """The prose must not deny a figure the same sheet shows: a limit, a range,
    a disputed or a total mass is not "not measured"."""
    for sheet in sheets.values():
        keys = {f["key"] for f in sheet.get("figures", ())}
        said = {}
        if "mass" in keys:
            said[UNMEASURED_SIZE] = (
                "Its own mass is not firmly measured, so how it would sit among "
                "the planets and how hard it would pull are not worked out here."
            )
            said[UNMEASURED_WIDTH] = (
                "How wide it would look is not worked out here: its own mass is "
                "not firmly measured."
            )
        if "horizon" in keys:
            said[UNCONFIRMED_SIZE] = (
                "It is not confirmed to be a black hole. The horizon widths on this "
                "sheet assume that it is one."
            )
        for section in sheet.get("sections", ()):
            if section["heading"] == "If it were here":
                section["items"] = [said.get(x, x) for x in section["items"]]


def c_header():
    body = []
    for pid, e in sorted(load()["objects"].items()):
        dark = 1 if e.get("dark") else 0
        body.append(f'    {{"{pid}", {0.0 if dark else lsun_of(e):.6g}, {dark}}},')
    return "\n".join(
        [
            "/* Generated by tools/bh_screens_gen.py. Do not edit. */",
            "#ifndef BLACKHOLE_LUMINOSITY_GEN_H",
            "#define BLACKHOLE_LUMINOSITY_GEN_H",
            "typedef struct { const char *id; double lsun; int dark; } bh_luminosity;",
            "static const bh_luminosity bh_luminosities[] = {",
            *body,
            "};",
            "#endif",
            "",
        ]
    )
