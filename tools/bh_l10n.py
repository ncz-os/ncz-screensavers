#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Translations of the Black Hole app for iPhone and iPad.

Two places, both keyed by the English string:
  ports/ios/app/Localizable.xcstrings        the interface
  apple/Resources/l10n/blackhole-text-*.json the sourced text the apps share
                                             (data screens, object facts,
                                             featured views, option values)

Every translation here is a machine draft that a native speaker has not yet
reviewed; the String Catalog marks each one "needs_review". Source citations are
never translated. Digits and object designations must be the same as in the
English; a translation that changes them is refused.

usage:
  bh_l10n.py collect-controls             add tour, audio and control keys offline
  bh_l10n.py check-controls               verify those keys during generation
  bh_l10n.py collect [--stringsdata DIR]  add new interface keys to the catalog
                                          (DIR: a build's derived data)
  bh_l10n.py translate                    fill what is missing
                                          (DEEPSEEK_API_KEY)
  bh_l10n.py check [--stringsdata DIR]    exit 1 when anything is missing or a
                                          number differs
"""

import argparse
import concurrent.futures
import json
import os
import pathlib
import re
import sys
import urllib.request
from collections import Counter

ROOT = pathlib.Path(__file__).resolve().parent.parent
CATALOG = ROOT / "ports" / "ios" / "app" / "Localizable.xcstrings"
APP = ROOT / "ports" / "ios" / "app"
# Info.plist texts: the key is the plist's, the English is its "en" entry.
PLIST = APP / "InfoPlist.xcstrings"
DATA = ROOT / "apple" / "Resources" / "l10n"
SCREENS = ROOT / "apple" / "Resources" / "blackhole-screens.json"
FEATURED = ROOT / "assets" / "screensaver-chooser" / "options" / "featured"
OPTIONS = ROOT / "src" / "blackhole_opts.h"
PICTURES = ROOT / "apple" / "Resources" / "blackhole-illustrations.json"
FACTS = ROOT / "data"
ANSWERS = APP / "Answers.swift"

LANGUAGES = {
    "es": "Spanish",
    "fr": "French",
    "de": "German",
    "it": "Italian",
    "ja": "Japanese",
    "pt-BR": "Brazilian Portuguese",
    "zh-Hans": "Simplified Chinese",
}

NUMBER = re.compile(r"\d+(?:[.,]\d+)*")
MONTHS = [
    "January",
    "February",
    "March",
    "April",
    "May",
    "June",
    "July",
    "August",
    "September",
    "October",
    "November",
    "December",
]
# Chinese and Japanese write a month as its number; only a month used in a date.
_MONTH = r"\b(?:" + "|".join(MONTHS) + r")\b"
MONTH = re.compile(rf"{_MONTH}(?=,? \d)|(?<=\d ){_MONTH}")
# Catalogue names that mix letters and digits (M87*, GW150914, V404, 4U).
DESIGNATION = re.compile(r"[A-Za-z]+\d[A-Za-z0-9]*|\d+[A-Z]+\d*[A-Za-z0-9]*")
SPECIFIER = re.compile(r"%(?:\d+\$)?(?:@|lld|llu|ld|d|u|f|\.\d+f|lf|s)")


def options():
    """(label, detail, group, choices) of every row of the engine's table."""
    text = re.sub(r"/\*.*?\*/", "", OPTIONS.read_text(), flags=re.DOTALL)
    macros = dict(re.findall(r'^#define\s+(\w+)\s+"([^"]*)"', text, re.MULTILINE))
    body = text[text.index("BH_OPTS[] = {") + len("BH_OPTS[] = {") :]
    rows, depth, fields, field = [], 0, [], []
    for token in re.finditer(r'"(?:\\.|[^"\\])*"|[{},]|[^"{},\s]+', body):
        t = token.group()
        if t == "{":
            depth, fields, field = depth + 1, [], []
        elif t == "}":
            if depth == 0:
                break
            depth -= 1
            fields.append("".join(field))
            if len(fields) >= 11:
                rows.append((fields[8], fields[9], fields[10], fields[5]))
            field = []
        elif t == "," and depth:
            fields.append("".join(field))
            field = []
        elif depth:
            if t.startswith('"'):
                field.append(json.loads(t))
            else:
                field.append(macros.get(t, ""))
    return rows


def excluded():
    """The options the app does not offer (SimSettings.excluded)."""
    text = (APP / "SimSettings.swift").read_text()
    block = text[text.index("excluded: [String: String] = [") :]
    return set(re.findall(r'"([\w-]+)": "', block[: block.index("\n    ]")]))


def data_strings():
    """The English sourced text a person reads, in a stable order."""
    out = {}

    def add(*values):
        for v in values:
            if v and re.search(r"[A-Za-z]{2}", v):
                out[v] = None

    screens = json.loads(SCREENS.read_text())
    scene_sheets = set(screens["scenes"].values())
    for entry in screens.get("definitions", []):
        add(entry["term"], *entry["text"], *entry.get("textImperial", []))
    add(screens.get("lookBack", {}).get("text"))
    for key, sheet in screens["sheets"].items():
        # The title of an object's sheet is its name and stays as it is.
        if key in scene_sheets:
            add(sheet["title"])
        add(sheet["subtitle"], sheet.get("host"), sheet["summary"], sheet["confidence"])
        for f in sheet["figures"]:
            add(f["label"], f.get("confidence"))
        for estimate in sheet.get("estimates", []):
            add(estimate.get("kind"), estimate.get("note"))
        add(*(row["label"] for row in sheet["live"]))
        for phase in sheet["phases"]:
            add(phase["title"], *phase["items"])
        for section in sheet["sections"]:
            # Articles and estimates are shown from their records, in the
            # source's own words (DataSheet.hasLinkedRecords).
            records = ("articles" if section["heading"] == "Articles"
                       else "estimates" if section["heading"] in ("Mass estimates", "Distance estimates") else None)
            if records and sheet.get(records):
                add(section["heading"])
                continue
            add(section["heading"], *section["items"])
        add(*sheet["facts"])
        add(*(d["label"] for d in sheet["dates"]))
    for item in json.loads(PICTURES.read_text())["items"]:
        add(item["title"], item["caption"], item["alt"], *(item.get("license") or []))
        add(*(c["text"] for c in item.get("callouts") or []))
        add(*(x.get("text") for x in item.get("shapes") or []))
    catalog = json.loads((FEATURED / "blackhole-catalog.json").read_text())
    add(*(o["fact"] for o in catalog["objects"]))
    add(*(s["name"] for s in catalog["styles"]))
    for item in json.loads((FEATURED / "blackhole.json").read_text())["featured"]:
        add(item["title"], item["detail"])
    # The facts Siri and Ask answer ideas with.
    used = set(
        re.findall(
            r'"([\w-]+)"',
            " ".join(re.findall(r"case \.\w+: \[(\"[^\]]*)\]", ANSWERS.read_text())),
        )
    )
    for path in sorted(FACTS.glob("blackhole-facts-*.tsv")):
        rows = [line.split("\t") for line in path.read_text().splitlines()]
        add(*(row[1] for row in rows if len(row) == 3 and row[0] in used))
    skip = excluded()
    names = re.findall(r'\{\s*"([\w-]+)",\s*NCZ_OPT_', OPTIONS.read_text())
    for name, row in zip(names, options()):
        if name not in skip:
            add(*row[3].split(","))
    return list(out)


def option_keys():
    skip = excluded()
    names = re.findall(r'\{\s*"([\w-]+)",\s*NCZ_OPT_', OPTIONS.read_text())
    out = {}
    for name, (label, detail, group, _) in zip(names, options()):
        if name in skip:
            continue
        for v in (label, detail, group):
            if v:
                out[v] = None
    return list(out)


def literal_keys(files=None):
    """Plain literals the views show; a quick check that needs no build. The
    full list comes from the compiler (--stringsdata)."""
    calls = (
        r"(?:\bText|\bButton|\bToggle|\bLabel|\bLink|\bSection|\bheading|\bopen|\bpill"
        r"|String\(localized:|\.accessibilityLabel|\.accessibilityHint"
        r"|accessibilityAction\(named:)"
    )
    out = {}
    for file in sorted(APP.glob("*.swift") if files is None else files):
        if file.name == "Type.swift":
            continue
        for m in re.finditer(calls + r'\(?\s*"((?:\\.|[^"\\\n])*)"', file.read_text()):
            v = m.group(1)
            if "\\(" not in v and re.search(r"[A-Za-z]{2}", v):
                out[v.replace('\\"', '"')] = None
    return list(out)


def audio_keys():
    files = [APP / f"{name}.swift" for name in ("SoundGuide", "Score", "Feedback", "Ambience")]
    keys = set(literal_keys(files))
    for file in files:
        text = file.read_text()
        keys.update(re.findall(r'dimInstruction: LocalizedStringResource = "([^"]+)"', text))
        # Guide entries and the short and long descriptions of each sound.
        keys.update(re.findall(r'^        "[\w-]+":\s*"([^"]+)"', text, re.M))
        for line in re.findall(r'(?:SettingsHeading\(|group\(|note\(|SoundRow\(name: |line: )"([^"]+)"', text):
            keys.add(re.sub(r'\\\([^)]*\)', '%@', line))
    tutorial = (APP / "HowTo.swift").read_text()
    keys.update(re.findall(r'case \.sound\w*: "([^"]+)"', tutorial))
    keys.update(line for line in literal_keys([APP / "HowTo.swift"]) if "music" in line or "sample" in line)
    score = (ROOT / "src/bh_score_data.h").read_text()
    keys.update(re.findall(r'\{"[\w-]+", "[^"]+", "([^"]+)", "[^"]+\.mp3"', score))
    noise = (ROOT / "src/ncz_noise.c").read_text()
    keys.update(re.findall(r'\{\{"[\w-]+","([^"]+)"', noise))
    keys.update(["Now: %@", "%@ min"])
    return {key for key in keys if worded(key)}


def tour_keys():
    keys = set(literal_keys([APP / "SceneTours.swift"]))
    for table in ("flights", "views"):
        text = (ROOT / f"src/bh_autotour_{table}.h").read_text()
        keys.update(re.findall(r'BHA_\w+\("([^"]+)"', text))
    return keys


def tv_keys():
    """Include TV menu choices and remote instructions passed as resources."""
    files = [APP / name for name in ("TVScreen.swift", "TVCredits.swift", "CompareLabels.swift")]
    if not files[0].exists():
        return set()
    keys = set(literal_keys(files))
    for file in files:
        # TV labels start with a capital letter. Their substitutions are strings.
        for label in re.findall(r'(?<!\[)"([A-Z][^"\n]*)"', file.read_text()):
            if worded(label):
                keys.add(re.sub(r'\\\((?:[^()]|\([^()]*\))*\)', '%@', label))
    return keys


def control_keys():
    return audio_keys() | tour_keys() | tv_keys() | {
        "General illustration", "%@, %lld of %lld", "Reset simulation settings",
        "Preparing your scene…", "Couldn’t capture the scene", "Share my scene",
        "Open a code", "Retry", "Cancel", "Show diagnostics", "Diagnostics", "Copy", "Share",
        "%@ times normal speed", "%@×", "%@°", "%@ s", "%@ Mpc", "%@ µas",
        "%@ black hole radii", "Random", "Clock clearance is available in portrait orientation.",
    }


def compiled_keys(folder):
    out = {}
    for file in pathlib.Path(folder).rglob("*.stringsdata"):
        tables = json.loads(file.read_text()).get("tables", {})
        for row in tables.get("Localizable", []):
            if row["key"]:
                out[row["key"]] = None
    if not out:
        sys.exit(f"no .stringsdata under {folder}")
    return list(out)


def catalog():
    if CATALOG.exists():
        return json.loads(CATALOG.read_text())
    return {"sourceLanguage": "en", "strings": {}, "version": "1.0"}


def plist():
    return json.loads(PLIST.read_text())


def siri():
    return json.loads((APP / "AppShortcuts.xcstrings").read_text())


def phrases(entry, language):
    said = entry.get("localizations", {}).get(language, {})
    return said.get("stringSet", {}).get("values", [])


def save_catalog(cat, path=CATALOG, *, sort=True):
    if sort:
        cat["strings"] = dict(sorted(cat["strings"].items()))
    path.write_text(
        json.dumps(cat, ensure_ascii=False, indent=2, separators=(",", " : ")) + "\n"
    )


def data_table(language):
    path = DATA / f"blackhole-text-{language}.json"
    return json.loads(path.read_text()) if path.exists() else {}


def save_table(language, table):
    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / f"blackhole-text-{language}.json").write_text(
        json.dumps(table, ensure_ascii=False, indent=0, sort_keys=True) + "\n"
    )


def unit(entry, language):
    return (
        entry.get("localizations", {})
        .get(language, {})
        .get("stringUnit", {})
        .get("value")
    )


def worded(key):
    """Keys that are only symbols and placeholders need no translation."""
    return bool(re.search(r"[A-Za-z]{2}", SPECIFIER.sub("", key)))


# Thousands and decimal marks. Japanese and Chinese write numbers as English does.
MARKS = {
    "de": (".", ","), "es": (".", ","), "it": (".", ","), "pt-BR": (".", ","),
    "fr": ("\u202f", ","),
}
# A number standing on its own: not part of a name, a citation or a version.
PLAIN = r"(?<![\w.,:\-])(?<![^1]/)(?<!arXiv )%s(?![\w/]|[.,]\d)"
ENGLISH_NUMBER = re.compile(PLAIN % r"(\d{1,3}(?:,\d{3})+(?:\.\d+)?|\d+\.\d+)")


def localized(english, other, language):
    """The translation with the English numbers written the way the language
    writes them."""
    if language in ("ja", "zh-Hans"):
        # Numbers these languages write with a digit that English spells out.
        one = "四分の一" if language == "ja" else "四分之一"
        if "quarter" in english:
            for digits in ("4分の1", "4分の一", "4分之1", "1/4"):
                other = other.replace(digits, one)
    if language not in MARKS:
        return other
    group, point = MARKS[language]
    for number in sorted(set(ENGLISH_NUMBER.findall(english)), key=len, reverse=True):
        local = number.translate(str.maketrans({",": group, ".": point}))
        forms = {number}
        whole = number.split(".")[0].split(",")
        if len(whole) > 1:  # other ways a draft writes the thousands
            for mark in (",", " ", "\xa0", "\u202f", "."):
                for dot in (".", ","):
                    tail = number.partition(".")[2]
                    forms.add(mark.join(whole) + (dot + tail if tail else ""))
        for form in sorted(forms, key=len, reverse=True):
            other = re.sub(PLAIN % re.escape(form), lambda m: local, other)
    return other


def as_english(english, other, language):
    """The reverse, so that the two can be compared digit for digit."""
    if language in MARKS:
        group, point = MARKS[language]
        for number in sorted(set(ENGLISH_NUMBER.findall(english)), key=len, reverse=True):
            local = number.translate(str.maketrans({",": group, ".": point}))
            other = re.sub(PLAIN % re.escape(local), lambda m: number, other)
    return other


SCALES = {"thousand": 10**3, "million": 10**6, "billion": 10**9, "trillion": 10**12}
MYRIADS = {"百万": 10**6, "千万": 10**7, "十億": 10**9, "十亿": 10**9, "万": 10**4, "億": 10**8, "亿": 10**8, "兆": 10**12}
NUM = r"\d[\d,]*(?:\.\d+)?"


def amounts(english, other):
    """Both texts with large amounts in figures: Japanese and Chinese count in
    ten thousands, so "36 billion" is rightly written 360億."""

    def value(number, scale):
        return float(number.replace(",", "")) * scale

    def spelled(m):
        scale = SCALES[m[3]]
        first = f"{value(m[1], scale):.0f}{m[2]}" if m[1] else ""
        return first + f"{value(m[4], scale):.0f}"

    units = "|".join(MYRIADS)
    english = re.sub(
        rf"(?:({NUM})(\s*(?:to|and|-|–)\s*))?({NUM})[\s-]+({'|'.join(SCALES)})\b",
        lambda m: spelled({1: m[1], 2: m[2], 3: m[4], 4: m[3]}),
        english,
    )

    def compound(m):
        total = 0.0
        for number, stacked in re.findall(rf"({NUM})\s*((?:{units})*)", m[0]):
            scale = 1
            for unit in re.findall(units, stacked):  # 万亿 is ten thousand hundred millions
                scale *= MYRIADS[unit]
            total += value(number, scale)
        return f"{total:.0f}"

    # "1～1000万": the unit after a range belongs to both ends.
    other = re.sub(rf"({NUM})(\s*[～〜~\-–到至]\s*)({NUM})((?:{units})+)", r"\1\4\2\3\4", other)
    other = re.sub(rf"(?:{NUM}\s*(?:{units})+)+(?:{NUM})?", compound, other)
    return english.replace(",", ""), other.replace(",", "")


def wrong(english, other, language=None):
    """Why this translation cannot be used, or None."""
    if not isinstance(other, str) or not other.strip():
        return "empty"
    if language:
        if localized(english, other, language) != other:
            return "numbers not written the local way"
        other = as_english(english, other, language)
    # Positional format arguments can change places in a translation.
    def numbers(text):
        return Counter(NUMBER.findall(SPECIFIER.sub("", text)))

    if english.startswith("auto: a random mass from 5 solar masses") and re.search("[億亿]", other):
        # Convert both endpoints to hundreds of millions, keeping their order.
        bounds = [10 * int(n) for n in re.findall(r"(\d+) billion", english)]
        if [int(n) for n in re.findall(r"(\d+)\s*[億亿]", other)] != bounds:
            return "numbers differ in solar mass range"
        english = re.sub(r"(\d+) billion", lambda m: str(int(m[1]) * 10), english)
    # A power written raised, 10¹⁰, is still the number it was.
    other = re.sub("10([⁰¹²³⁴⁵⁶⁷⁸⁹]+)", lambda m: "10 " + m[1].translate(str.maketrans("⁰¹²³⁴⁵⁶⁷⁸⁹", "0123456789")), other)
    a, b = numbers(english), numbers(other)
    if "ten to the" in english and b["10"] > a["10"]:
        a["10"] += 1
    # "36 billion" kept as 36億 has the same figure and a tenth of the amount.
    scaled = re.search(rf"\d[\s-]+(?:{'|'.join(SCALES)})\b", english) and re.search("\\d\\s*(?:%s)" % "|".join(MYRIADS), other)
    if language in ("ja", "zh-Hans") and (a != b or scaled):
        x, y = map(numbers, amounts(english, other))
        if "almost four" in english:
            x["4"] += 1
        if "ten to the" in english and y["10"] > x["10"]:
            x["10"] += 1
        if x == y or scaled:
            a, b = x, y
    # Decimal commas, excluding ambiguous thousands groups.
    for value in a:
        if re.fullmatch(r"\d+\.\d{1,2}", value):
            comma = value.replace(".", ",")
            if comma in b and comma not in a:
                b[value] += b.pop(comma)
    months = Counter(str(MONTHS.index(m.group()) + 1) for m in MONTH.finditer(english))
    if a - b or (b - a) - months:
        return f"numbers differ: {sorted(a.elements())} became {sorted(b.elements())}"
    lost = [
        d
        for d in DESIGNATION.findall(english)
        if d not in other and not re.fullmatch(r"\d+(st|nd|rd|th|s)", d)
    ]
    if lost:
        return f"designations lost: {lost}"
    if Counter(x[-1] for x in SPECIFIER.findall(english)) != Counter(
        x[-1] for x in SPECIFIER.findall(other)
    ):
        return "format specifiers differ"
    return None


def problems(stringsdata=None):
    out = []
    cat = catalog()["strings"]
    wanted = option_keys() + literal_keys() + sorted(control_keys())
    if stringsdata:
        wanted += compiled_keys(stringsdata)
    for key in dict.fromkeys(wanted):
        if worded(key) and key not in cat:
            out.append(f"catalog lacks the key {key!r}")
    for language in LANGUAGES:
        for key, entry in cat.items():
            if not worded(key) or entry.get("shouldTranslate") is False:
                continue
            why = wrong(key, unit(entry, language), language)
            if why:
                out.append(f"{language}: {why}: {key[:70]!r}")
        for key, entry in plist()["strings"].items():
            why = wrong(unit(entry, "en"), unit(entry, language), language)
            if why:
                out.append(f"{language}: {why}: {key}")
        for key, entry in siri()["strings"].items():
            english, said = phrases(entry, "en"), phrases(entry, language)
            if len(said) != len(english):
                out.append(f"{language}: Siri phrases missing: {key[:70]!r}")
            for source, phrase in zip(english, said):
                why = wrong(source, phrase, language)
                if why:
                    out.append(f"{language}: {why}: {source[:70]!r}")
        table = data_table(language)
        for key in data_strings():
            why = wrong(key, table.get(key), language)
            if why:
                out.append(f"{language}: {why}: {key[:70]!r}")
    return out


def collect(stringsdata):
    cat = catalog()
    wanted_controls = control_keys()
    wanted = option_keys() + literal_keys() + sorted(wanted_controls)
    if stringsdata:
        compiled = compiled_keys(stringsdata)
        wanted += compiled
        # Keys no source has any more.
        for key in set(cat["strings"]) - set(wanted):
            del cat["strings"][key]
    for key in wanted:
        if worded(key) or key in wanted_controls:
            cat["strings"].setdefault(key, {"extractionState": "manual"})
    save_catalog(cat)
    print(len(cat["strings"]), "interface keys")


PROMPT = """You translate the text of an astronomy education app about black holes from English into {language}.
The reader is a curious adult or a school class. Use natural, precise astronomical terminology.
You get a JSON object {{"id": "English text"}}. Answer with a JSON object with the same ids and the translations, nothing else.
Rules:
- Keep every number exactly as written, with the same digits, decimal point and thousands separators. Never convert a number to another scale (do not turn "6.5 billion" into "65亿"; write 6.5 followed by the word for billion) and never write a number word as digits or digits as a word.
- Where the English spells a number as a word (one, two, twice, half, a tenth, the second), the translation must not contain an Arabic digit for it: use words, or in Japanese and Chinese the numerals 一二三四五六七八九十 (約二倍, 一周, 五年). "%lld" and digits already in the English are unaffected.
- A month in a date may be written as its number in Japanese and Chinese. "17 billion" is 17十億 (Japanese) or 17十亿 (Chinese), and "40 million" is 40百万: never 170亿 or 4000万.
- Keep object names, catalogue designations (M87*, Sgr A*, GW150914, V404 Cygni), telescope and mission names, people's names, paper citations, journal names and unit symbols (kpc, Msun, keV, c) exactly as written.
- Keep placeholders such as %@ and %lld, and keep them in an order that reads well.
- Do not add, remove or strengthen any claim. "probably", "may", "candidate" and "disputed" must stay as cautious.
- Short items are labels in an app interface: keep them short.
"""


def ask(language, batch, notes):
    body = {
        "model": os.environ.get("BH_L10N_MODEL", "deepseek-flash"),
        "messages": [
            {"role": "system", "content": PROMPT.format(language=LANGUAGES[language])},
            {
                "role": "user",
                "content": json.dumps(batch, ensure_ascii=False)
                + (f"\nA previous attempt was refused: {notes}" if notes else ""),
            },
        ],
        "response_format": {"type": "json_object"},
        "thinking": {"type": "disabled"},
        "temperature": 0.2,
        "max_tokens": 16000,
        **json.loads(os.environ.get("BH_L10N_EXTRA", "{}")),
    }
    request = urllib.request.Request(
        os.environ.get("BH_L10N_BASE", "https://api.deepseek.com/v1")
        + "/chat/completions",
        data=json.dumps(body).encode(),
        headers={
            "Authorization": "Bearer " + os.environ.get("DEEPSEEK_API_KEY", "local"),
            "Content-Type": "application/json",
        },
    )
    with urllib.request.urlopen(request, timeout=600) as response:
        reply = json.load(response)
    return json.loads(reply["choices"][0]["message"]["content"]), reply.get("usage", {})


def batches(keys, limit=5000, count=40):
    out, size = [], 0
    for key in keys:
        if not out or size + len(key) > limit or len(out[-1]) >= count:
            out.append([])
            size = 0
        out[-1].append(key)
        size += len(key)
    return out


def one(language, keys):
    done, notes, used = {}, "", Counter()
    left = list(keys)
    for _ in range(4):
        if not left:
            break
        batch = {str(i): k for i, k in enumerate(left)}
        try:
            reply, usage = ask(language, batch, notes)
        except (OSError, ValueError, KeyError) as error:
            notes = ""
            print(language, "request failed:", error, file=sys.stderr)
            continue
        used.update(
            {k: v for k, v in usage.items() if isinstance(v, int)},
        )
        refused = []
        for i, key in batch.items():
            why = wrong(key, localized(key, reply.get(i) or "", language), language)
            if why:
                refused.append(f"id of {key[:40]!r}: {why}")
            else:
                done[key] = localized(key, reply[i], language)
        left = [k for k in left if k not in done]
        notes = "; ".join(refused)[:1500]
    return language, done, used


def translate():
    cat = catalog()
    jobs = []
    tables = {}
    keys = data_strings()
    reformat(cat)
    for language in LANGUAGES:
        # Sentences the English no longer has are dropped.
        tables[language] = {
            k: v for k, v in data_table(language).items() if k in set(keys)
        }
        missing = [k for k in keys if wrong(k, tables[language].get(k), language)]
        missing_ui = [
            k
            for k, e in cat["strings"].items()
            if worded(k)
            and e.get("shouldTranslate") is not False
            and wrong(k, unit(e, language), language)
        ]
        jobs += [(language, b) for b in batches(dict.fromkeys(missing_ui + missing))]
    print(len(jobs), "batches", flush=True)
    total, data = Counter(), set(keys)
    with concurrent.futures.ThreadPoolExecutor(12) as pool:
        futures = [pool.submit(one, *job) for job in jobs]
        for n, future in enumerate(concurrent.futures.as_completed(futures), 1):
            language, done, used = future.result()
            total.update(used)
            for key, value in done.items():
                if key in data:
                    tables[language][key] = value
                if key in cat["strings"]:
                    cat["strings"][key].setdefault("localizations", {})[language] = {
                        "stringUnit": {"state": "needs_review", "value": value}
                    }
            if n % 10 == 0 or n == len(jobs):
                for code, table in tables.items():
                    save_table(code, table)
                save_catalog(cat)
                print(
                    f"{n}/{len(jobs)} tokens in {total['prompt_tokens']} out {total['completion_tokens']}",
                    flush=True,
                )
    for code, table in tables.items():
        save_table(code, table)
    save_catalog(cat)
    translate_plist()


def reformat(cat):
    """Write the numbers of the drafts already there the local way."""
    for language in MARKS:
        table = {k: localized(k, v, language) for k, v in data_table(language).items()}
        save_table(language, table)
        for key, entry in cat["strings"].items():
            said = entry.get("localizations", {}).get(language, {}).get("stringUnit")
            if said:
                said["value"] = localized(key, said["value"], language)
    save_catalog(cat)


def translate_plist():
    info = plist()
    for entry in info["strings"].values():
        english = unit(entry, "en")
        for language in LANGUAGES:
            if not wrong(english, unit(entry, language), language):
                continue
            _, done, _ = one(language, [english])
            if english in done:
                entry["localizations"][language] = {
                    "stringUnit": {"state": "needs_review", "value": done[english]}
                }
    save_catalog(info, PLIST)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("command", choices=["collect", "translate", "check", "collect-controls", "check-controls"])
    parser.add_argument("--stringsdata")
    args = parser.parse_args()
    if args.command in ("collect-controls", "check-controls"):
        cat = catalog()
        missing = control_keys() - cat["strings"].keys()
        if args.command == "check-controls":
            if missing:
                sys.exit(f"Missing interface keys: {sorted(missing)}")
            for key in audio_keys() | tour_keys() | tv_keys():
                for language in LANGUAGES:
                    why = wrong(key, unit(cat["strings"][key], language), language)
                    if why:
                        sys.exit(f"{language}: {why}: {key}")
            return
        for key in sorted(missing):
            cat["strings"][key] = {"extractionState": "manual"}
        save_catalog(cat, sort=False)
    elif args.command == "collect":
        collect(args.stringsdata)
    elif args.command == "translate":
        translate()
    else:
        found = problems(args.stringsdata)
        print("\n".join(found[:80]))
        print(f"{len(found)} problems")
        sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
