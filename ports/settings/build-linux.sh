#!/bin/bash
# usage: ports/settings/build-linux.sh <imgui-dir> <out>
# Needs a C++17 compiler, pkg-config, SDL3 and GLESv2 development files.
set -eu
imgui="$1"; out="$2"
here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck disable=SC2046
"${CXX:-c++}" -std=c++17 -O2 -DIMGUI_IMPL_OPENGL_ES3 -I"$imgui" -I"$imgui/backends" \
  "$here/settings_main.cpp" "$imgui"/imgui.cpp "$imgui"/imgui_draw.cpp "$imgui"/imgui_tables.cpp "$imgui"/imgui_widgets.cpp \
  "$imgui"/backends/imgui_impl_sdl3.cpp "$imgui"/backends/imgui_impl_opengl3.cpp \
  -o "$out" $(pkg-config --cflags --libs sdl3 glesv2) -static-libstdc++ -static-libgcc
