#!/bin/bash
# usage: ports/settings/build-windows.sh <imgui-dir> <sdl3-win-dir> <angle-dir> <out.exe>
set -eu
imgui="$1"; sdl="$2"; angle="$3"; out="$4"
here="$(cd "$(dirname "$0")" && pwd)"
zig c++ -target x86_64-windows-gnu -std=c++17 -O2 -DIMGUI_IMPL_OPENGL_ES3 \
  -I"$imgui" -I"$imgui/backends" -I"$sdl/include" -I"$angle/include" \
  "$here/settings_main.cpp" "$imgui"/imgui.cpp "$imgui"/imgui_draw.cpp "$imgui"/imgui_tables.cpp "$imgui"/imgui_widgets.cpp \
  "$imgui"/backends/imgui_impl_sdl3.cpp "$imgui"/backends/imgui_impl_opengl3.cpp \
  -o "$out" "$angle/lib/libGLESv2.dll.lib" "$angle/lib/libEGL.dll.lib" "$sdl/lib/libSDL3.dll.a" \
  -Wl,--subsystem,windows -lkernel32 -luser32 -lgdi32 -lshell32 -lole32 -loleaut32 -luuid
