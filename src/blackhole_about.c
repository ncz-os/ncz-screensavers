/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_about.c - About and third-party notices text of the Black Hole
 * viewer (F1 in the viewer, --about on the command line). The Mac App Store
 * build shows it in app; full license texts ship in Resources/Licenses.
 * Paragraphs are single logical lines; the viewer wraps them to the screen. */
#include "blackhole_about.h"

#ifndef BLACKHOLE_VERSION
#define BLACKHOLE_VERSION "unknown"
#endif

const char *blackhole_about_text(void)
{
    static const char text[] =
        "NCZ Black Hole\n"
        "Version " BLACKHOLE_VERSION "\n"
        "Copyright (c) 2026 NCZ OS. Licensed under the Apache License 2.0.\n"
        "\n"
        "This app does not collect data and works offline.\n"
        "Privacy policy: https://www.ncz-os.com/privacy/\n"
        "Help and support: https://www.ncz-os.com/black-hole/ (Help menu)\n"
        "Contact: contact@ncz-os.com\n"
        "Settings: Command-comma. Full screen: Control-Command-F; Esc leaves it.\n"
        "\n"
        "THIRD-PARTY NOTICES\n"
        "\n"
        "Black Hole renderer: based on Adriwin06/black-hole, ported and "
        "rewritten by NCZ. The CC-BY-NC Milky Way texture is not used; the sky "
        "is procedural.\n"
        "\n"
        "MIT License\n"
        "\n"
        "Copyright (c) 2015 Otto Seiskari\n"
        "Copyright (c) 2026 Adriwin\n"
        "\n"
        "Permission is hereby granted, free of charge, to any person obtaining "
        "a copy of this software and associated documentation files (the "
        "\"Software\"), to deal in the Software without restriction, including "
        "without limitation the rights to use, copy, modify, merge, publish, "
        "distribute, sublicense, and/or sell copies of the Software, and to "
        "permit persons to whom the Software is furnished to do so, subject to "
        "the following conditions:\n"
        "\n"
        "The above copyright notice and this permission notice shall be "
        "included in all copies or substantial portions of the Software.\n"
        "\n"
        "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, "
        "EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF "
        "MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND "
        "NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS "
        "BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN "
        "ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN "
        "CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE "
        "SOFTWARE.\n"
        "\n"
        "See COPYRIGHT.md for bundled third-party libraries, assets, and "
        "attribution details. This MIT license applies to the first-party "
        "source code, not to every bundled asset in the repository as "
        "distributed.\n"
        "\n"
        "Procedural star and temporal filter design informed by "
        "steeltroops-ai/blackhole-simulation (MIT), Copyright (c) 2026 Mayank.\n"
        "\n"
        "Bundled libraries:\n"
        "- SDL3 3.4: zlib license, Copyright (C) 1997-2026 Sam Lantinga.\n"
#ifndef __APPLE__
        "- ANGLE: BSD-3-Clause, Copyright The ANGLE Project Authors.\n"
#endif
        "- libpng 1.6: PNG Reference Library License version 2.\n"
        "\n"
        "The full license texts are included in the app bundle under "
        "Contents/Resources/Licenses.\n"
        "\n"
        "F1 or Escape closes this screen; Up/Down and PageUp/PageDown scroll.";
    return text;
}
