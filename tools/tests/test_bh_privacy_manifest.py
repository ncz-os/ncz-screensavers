# SPDX-License-Identifier: Apache-2.0
"""Each bundle that reads UserDefaults declares it in its own privacy manifest."""

import plistlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CATEGORY = "NSPrivacyAccessedAPICategoryUserDefaults"


def declared(manifest: Path) -> dict[str, list[str]]:
    data = plistlib.loads(manifest.read_bytes())
    return {
        item["NSPrivacyAccessedAPIType"]: item["NSPrivacyAccessedAPITypeReasons"]
        for item in data["NSPrivacyAccessedAPITypes"]
    }


def test_widgets_declare_user_defaults():
    # WidgetCards.swift is compiled into the widget extension.
    assert "UserDefaults" in (ROOT / "ports/ios/app/WidgetCards.swift").read_text()
    assert declared(ROOT / "ports/ios/widgets/PrivacyInfo.xcprivacy")[CATEGORY] == [
        "CA92.1"
    ]


def test_apps_declare_user_defaults():
    for app in ("ios", "watch"):
        assert CATEGORY in declared(ROOT / f"ports/{app}/app/PrivacyInfo.xcprivacy")
