# SPDX-License-Identifier: Apache-2.0
"""Every sound choice in the apps has a line that says what it is."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / "ports" / "ios" / "app"

# Controls and labels on the sound pages that are not sound choices.
NOT_CHOICES = {
    "mirror-tip",
    "sound-close",
    "sound-airplay",
    "sound-scroll",
    "music-credit",
    "chill-note",
    "chill-method",
    "live-activity",
    "open-sound",
    "audio-button",
    "silent-note",
}


def read(name):
    return (APP / name).read_text()


def block(text, start, end):
    a = text.index(start)
    return text[a : text.index(end, a)]


def guide():
    return set(re.findall(r'^ {8}"([a-z-]+)":', read("SoundGuide.swift"), re.M))


def test_every_control_has_a_line():
    pages = block(read("Score.swift"), "struct SoundControls", "struct SoundRow")
    pages += block(read("Ambience.swift"), "struct AstroChillRows", "struct ChillDimmer")
    if (APP / "TVScreen.swift").exists():  # the Apple TV line
        tv = read("TVScreen.swift")
        pages += block(tv, "case .audio:", "case .colors:")
        pages += block(tv, "private var musicChoices", "private func playTrack")
        pages += block(tv, "private var astroChill", "private func choice")
    ids = set(re.findall(r'(?:id: |accessibilityIdentifier\(|choice\()"([a-z-]+)"', pages))
    assert len(ids) > 10
    assert ids - NOT_CHOICES <= guide(), sorted(ids - NOT_CHOICES - guide())


def test_every_ambience_sound_has_both_lines():
    swift = read("Ambience.swift")
    long = block(swift, "static let text", "\n    ]")
    short = block(swift, "static let short", "\n    ]")
    noise = re.findall(r'^\s*\{\{"([a-z0-9-]+)",', (ROOT / "src" / "ncz_noise.c").read_text(), re.M)
    assert len(noise) > 10
    listed = set(re.findall(r'"([a-z-]+)":', short))
    assert set(noise) <= listed, sorted(set(noise) - listed)
    assert listed == set(re.findall(r'^ {8}"([a-z-]+)":$', long, re.M))


def test_every_scene_has_music():
    cases = block(read("Scenes.swift"), "enum SceneKind:", "var id:")
    scenes = {raw or name for line in re.findall(r"case (.+)", cases)
              for name, raw in re.findall(r'(\w+)(?: = "([\w-]+)")?', line)}
    data = (ROOT / "src" / "bh_score_data.h").read_text()
    table = block(data, "static const BhsScene bhs_scenes", "};")
    programs = set(re.findall(r'\{"([\w-]+)"', table))
    # The Traveler has its own theme. The comparison follows its burst, and the
    # burst seen from afar plays the burst's piece.
    assert scenes - programs == {"traveler", "birth-and-burst", "grb-far"}
    assert 'strcmp(name, "grb-far")) name = "grb"' in (ROOT / "src" / "bh_score.c").read_text()
    assert "SceneKind.birthAndBurst.rawValue ? SceneKind.grb.rawValue" in read("Score.swift")


def test_every_piece_has_a_style():
    data = (ROOT / "src" / "bh_score_data.h").read_text()
    rows = re.findall(r'^ {4}\{"[a-z0-9-]+", "[^"]+", "([^"]*)", "[^"]+\.mp3"', data, re.M)
    assert len(rows) == 8 and all(rows)


def test_noise_families_named_are_generated():
    code = (ROOT / "src" / "ncz_noise.c").read_text()
    assert "xorshift64" in code and "Paul Kellet" in code and "integral of white" in code


def test_no_claim_about_what_a_sound_does_to_the_listener():
    words = read("SoundGuide.swift") + block(read("Ambience.swift"), "enum AmbienceMethod", "private final class Noise")
    words = "\n".join(line for line in words.splitlines() if not line.lstrip().startswith("//"))
    claims = r"(?i)\b(health|helps?|improves?|relaxing|calming|focus better|concentrat\w+|fall asleep|sleep better)\b"
    assert not re.search(claims, words), re.search(claims, words).group(0)
