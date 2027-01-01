# Black Hole for SDL3

The SDL backend builds the Black Hole window on macOS and Windows. It needs Meson 1.10 or later, Ninja, pkg-config, SDL3 and a matching ANGLE runtime. The SDK provides the EGL and GLES3 headers. libpng enables PNG frame dumps when available. Audio capture is disabled. On-screen readouts are on by default. Pass `--hud-style=NAME` to pick orbit, rail, chrono, minimal or classic (the four corners), or `--hud-style=off` to hide them. The engine writes the launch seed to stderr. The window opens fullscreen. Pass `--windowed` for a 960 × 540 window and press Escape to quit. Use `--list-options` or `--list-presets` for the engine controls.

Run these commands from the repository root. Use a build directory on disk.

```sh
mkdir -p build-port/tmp build-port/cache
export TMPDIR="$PWD/build-port/tmp" XDG_CACHE_HOME="$PWD/build-port/cache"
export ZIG_GLOBAL_CACHE_DIR="$XDG_CACHE_HOME/zig-global" ZIG_LOCAL_CACHE_DIR="$XDG_CACHE_HOME/zig-local"
export CLANG_MODULE_CACHE_PATH="$XDG_CACHE_HOME/clang" PYTHONDONTWRITEBYTECODE=1
```

## macOS arm64

Set `ANGLE_HEADERS` to the absolute path of the SDK directory containing `EGL/`, `GLES3/` and `KHR/`. The following example uses Homebrew SDL3 and Thunderbird's local ANGLE dylibs for developer testing only. A release needs separately built or licensed redistributable arm64 ANGLE libraries and their dependencies. Thunderbird’s build also needs its own `libmozglue.dylib`.

```sh
ANGLE_MAC=/Applications/Thunderbird.app/Contents/MacOS
cat > build-port/macos-sdk.ini <<EOF_MAC
[properties]
angle_includedir = '$ANGLE_HEADERS'
angle_libraries = ['$ANGLE_MAC/libEGL.dylib', '$ANGLE_MAC/libGLESv2.dylib']
EOF_MAC
CC=clang meson setup build-port/macos --native-file build-port/macos-sdk.ini \
    -Dplatform_backend=sdl -Dbuildtype=release
meson compile -C build-port/macos blackhole_gles3
DYLD_LIBRARY_PATH="$ANGLE_MAC" meson test -C build-port/macos sdl-packaged-config
DYLD_LIBRARY_PATH="$ANGLE_MAC" SDL_EGL_LIBRARY="$ANGLE_MAC/libEGL.dylib" \
    SDL_OPENGL_LIBRARY="$ANGLE_MAC/libGLESv2.dylib" \
    build-port/macos/ports/sdl/blackhole_gles3
```

Use a logged-in graphical session with an active display. The harness reports the renderer and counts nonblack pixels on frame 4. With libpng available, set `NCZ_FRAME_DUMP` to an output directory and `NCZ_FRAME_DUMP_EVERY` to the desired interval in frames.

## Windows x86-64 from macOS

Set `SDL_WIN` to the absolute path of the SDL3 MinGW SDK's `x86_64-w64-mingw32` directory. Set `ANGLE_WIN` to the absolute path of the x64 ANGLE SDK with its `include`, `lib` and `bin` directories. Point `angle_libraries` at the SDK's import libraries if their filenames differ. The cross file selects Zig's x86_64-windows-gnu target and restricts pkg-config to Windows dependencies through the SDK file.

```sh
cat > build-port/windows-sdk.ini <<EOF_WIN
[properties]
pkg_config_libdir = '$SDL_WIN/lib/pkgconfig'
angle_includedir = '$ANGLE_WIN/include'
angle_libraries = ['$ANGLE_WIN/lib/libEGL.dll.lib', '$ANGLE_WIN/lib/libGLESv2.dll.lib']
EOF_WIN
meson setup build-port/windows --cross-file ports/sdl/zig-windows.ini \
    --cross-file build-port/windows-sdk.ini -Dplatform_backend=sdl -Dbuildtype=release
meson compile -C build-port/windows blackhole_gles3 BlackHole
app=build-port/windows/ports/sdl
cp "$SDL_WIN/bin/SDL3.dll" "$ANGLE_WIN/bin/libEGL.dll" "$ANGLE_WIN/bin/libGLESv2.dll" "$app/"
cp "$ANGLE_WIN/bin/d3dcompiler_47.dll" "$app/"
```

Copy `blackhole_gles3.exe`, the runtime DLLs, `shaders/` and `presets/` together to the Windows machine. Launch the executable in a graphical session. Meson places the shader and presets beside the executable in both the build and install trees. `NCZ_ASSET_DIR` and `NCZ_PRESET_DIR` can override their locations.


To configure the collection, add `-Dsdl-collection=true` to the SDL Meson
setup command. The Black Hole executable is in the SDL build directory as
usual. The other executables and their development assets are under
`ports/sdl/collection` within the build directory. Meson installs all
executables into its binary directory and the shaders into family-specific
subdirectories beneath its `shaders` directory.
