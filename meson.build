# meson.build - native Wayland/EGL GLES3 screensavers.
#
# Most binaries use src/gles3_harness.c (Wayland layer-shell + EGL).
# The ship set
# below is what the ncz-screensavers package installs; the other targets are
# development helpers.

project(
    'ncz-screensavers',
    'c',
    default_options: [
        'c_std=c11',
        'warning_level=2',
        # Default -O0/-g; downstream packagers usually override.
    ],
    version: '0.8.53',
    license: 'Apache-2.0',
)

# Some app-port tests are absent from the published Linux source; their
# registrations are skipped there.
fs = import('fs')

# ---------------------------------------------------------------------------
# Ship set (maintainer-ratified 2026-09-29) — the ONLY executables that are
# installed into the ncz-screensavers package. Everything else in this file
# builds for development/validation only (install: false).
# ---------------------------------------------------------------------------
ncz_libdir = get_option('prefix') / 'lib' / 'ncz-screensavers'
ncz_datadir = get_option('prefix') / 'share' / 'ncz-screensavers'
ncz_docdir = get_option('prefix') / 'share' / 'doc' / 'ncz-screensavers'
ncz_ship_bins = [
    'blackhole_gles3',
    'hive_shm',
    'hyprsaver_attitude_gles3',
    'hyprsaver_aurora_gles3',
    'hyprsaver_bezier_gles3',
    'hyprsaver_blob_gles3',
    'hyprsaver_caustics_gles3',
    'hyprsaver_circuit_gles3',
    'hyprsaver_clouds_gles3',
    'hyprsaver_donut_gles3',
    'hyprsaver_fireflies_gles3',
    'hyprsaver_flames_gles3',
    'hyprsaver_geometry_gles3',
    'hyprsaver_hypercube_gles3',
    'hyprsaver_kaleidoscope_gles3',
    'hyprsaver_lissajous_gles3',
    'hyprsaver_marble_gles3',
    'hyprsaver_digitalrain_gles3',
    'hyprsaver_oscilloscope_gles3',
    'hyprsaver_planet_gles3',
    'hyprsaver_plasma_gles3',
    'hyprsaver_snowfall_gles3',
    'hyprsaver_sonar_gles3',
    'hyprsaver_starfield_gles3',
    'hyprsaver_ticker_gles3',
    'hyprsaver_temple_gles3',
    'hyprsaver_terminal_gles3',
    'hyprsaver_arccoil_gles3',
    'hyprsaver_tunnel_gles3',
    'hyprsaver_voronoi_gles3',
    'hyprsaver_waterfall_gles3',
    'hyprsaver_wormhole_gles3',
    'xshadertoy_alienbeacon_gles3',
    'xshadertoy_batteredplanet_gles3',
    'xshadertoy_bestill0-0_gles3',
    'xshadertoy_bestill1-0_gles3',
    'xshadertoy_bestill2-0_gles3',
    'xshadertoy_bestill3-0_gles3',
    'xshadertoy_bestill4-0_gles3',
    'xshadertoy_bestill5-0_gles3',
    'xshadertoy_darktransit_gles3',
    'xshadertoy_downfall_gles3',
    'xshadertoy_elementalring_gles3',
    'xshadertoy_fluxcore_gles3',
    'xshadertoy_gimbalharmonics_gles3',
    'xshadertoy_goldenapollian_gles3',
    'xshadertoy_hexplasma_gles3',
    'xshadertoy_logarithmiccircles_gles3',
    'xshadertoy_neongravity_gles3',
    'xshadertoy_neontriangulator_gles3',
    'xshadertoy_noxfire_gles3',
    'xshadertoy_polarnight_gles3',
    'xshadertoy_prococean_gles3',
    'xshadertoy_protophore_gles3',
    'xshadertoy_rigrekt_gles3',
    'xshadertoy_skyline_gles3',
    'xshadertoy_starnest_gles3',
    'xshadertoy_neonhorizon_gles3',
    'xshadertoy_topologica_gles3',
    'xshadertoy_trainmandala_gles3',
    'xshadertoy_trizm_gles3',
    'xshadertoy_truchetzoom_gles3',
    'voronoi_gles3',
    'projectiveplane_gles3',
    'klein_gles3',
    'hypertorus_gles3',
    'cubestorm_gles3',
    'hexstrut_gles3',
    'crackberg_gles3',
    'cityflow_gles3',
    'geodesic_gles3',
    'noof_gles3',
    'datatowers_gles3',
    'fractasia_gles3',
    'magmasimplex_gles3',
    'ephemeris_gles3',
    'xshadertoy_leviathan_gles3',
    'neonspacewar_gles3',
    'megacity_gles3',
]

# Driver families shared by the Wayland and SDL build graphs.
magmasimplex_fragments = [
    'goo', 'render', 'sim_zero', 'sim_advect_v', 'sim_advect_t', 'sim_advect_p',
    'sim_advect_h', 'sim_buoyancy', 'sim_project', 'sim_heat',
    'sim_phase', 'sim_init_seed',
    'sim3d_advect_v', 'sim3d_advect_t', 'sim3d_advect_p', 'sim3d_advect_h',
    'sim3d_buoyancy', 'sim3d_project', 'sim3d_heat', 'sim3d_phase',
    'sim3d_init_seed',
]
fractasia_fragments = [
    'escape_time', 'multibrot', 'burning_ship', 'tricorn', 'julia',
    'quaternion', 'newton', 'attractor', 'ifs', 'plasma', 'lsystem',
    'lyapunov', 'cellular', 'julia_glow', 'orbit_trap', 'mobius', 'ship_glow',
]

hyprsaver_shaders = [
    'attitude', 'aurora', 'bezier', 'blob', 'caustics', 'circuit',
    'clouds', 'donut', 'fireflies', 'flames', 'geometry',
    'gridwave', 'hypercube', 'kaleidoscope', 'lissajous',
    'marble', 'matrix', 'oscilloscope', 'planet', 'plasma',
    'snowfall', 'sonar', 'starfield', 'stonks', 'temple',
    'terminal', 'tesla', 'tunnel', 'voronoi', 'waterfall', 'wormhole',
]
hyprsaver_ids = {'matrix': 'digitalrain', 'stonks': 'ticker', 'tesla': 'arccoil'}
hyprsaver_audio_hacks = ['aurora', 'kaleidoscope', 'matrix', 'oscilloscope', 'plasma']
xshadertoy_shaders = [
    'alienbeacon', 'batteredplanet',
    'bestill0-0', 'bestill1-0', 'bestill2-0', 'bestill3-0',
    'bestill4-0', 'bestill5-0',
    'caustictidepool', 'darktransit', 'downfall',
    'elementalring', 'fluxcore', 'gimbalharmonics', 'goldenapollian',
    'hexlattice', 'hexplasma', 'iridescence', 'logarithmiccircles',
    'neongravity', 'neongravity-0', 'neongravity-1', 'neonhorizon', 'neontriangulator',
    'noxfire', 'polarnight', 'prococean', 'protophore',
    'rigrekt', 'selfreflect', 'skyline', 'stardome', 'starnest',
    'stratus', 'stripeytorus', 'topologica', 'trainmandala',
    'trizm', 'truchetzoom', 'universeball',
    'physarum',
    'attractor',
    'caustics',
    'aurora',
    'marble',
    'wellcurve',
    'chitin',
]
xshadertoy_audio_hacks = ['neonhorizon']
classics_shader_ported = ['voronoi', 'gravitywell', 'hexstrut', 'cubestorm', 'crackberg', 'cityflow', 'noof', 'geodesic', 'gibson']
# Extra vendored xscreensaver helper sources a port still needs (rotators, RNG).
classics_shader_extras = {
    'hexstrut': ['src/rotator.c', 'src/yarandom.c'],
    'cubestorm': ['src/rotator.c', 'src/yarandom.c'],
    'geodesic': ['src/rotator.c', 'src/yarandom.c'],
    'gibson': ['src/rotator.c', 'src/yarandom.c'],
}
classics_ids = {'gibson': 'datatowers'}

if get_option('platform_backend') == 'sdl'
    subdir('ports/sdl')
    subdir_done()
endif


# ---------------------------------------------------------------------------
# Build options — see `meson configure` for the full list.
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# Core dependencies — always required.
# ---------------------------------------------------------------------------

# Vala project arguments for the Singularity plugin. Must be set BEFORE
# any target is declared; doing it inside plugin/meson.build (which is
# processed after most targets are declared here) is too late on newer
# meson releases.
if get_option('singularity-plugin').enabled()
    add_languages('vala', required: true)
    add_project_arguments(
        '--pkg=posix',
        '--vapidir=' + get_option('singularity-vapidir'),
        language: 'vala',
    )
endif

dep_wayland_client = dependency('wayland-client', required: true)
dep_wayland_egl    = dependency('wayland-egl',    required: true)
dep_egl            = dependency('egl',            required: true)
dep_glesv2         = dependency('glesv2',         required: true)

# libm — vendored xscreensaver code uses cosf/sinf/sqrtf/etc., and so do
# our own GLES3 helper modules. Neither libGLESv2 nor libwayland-client
# drags libm in transitively, so we declare it explicitly.
cc = meson.get_compiler('c')
dep_m = cc.find_library('m', required: false)
add_project_arguments('-DNCZ_VERSION="@0@"'.format(meson.project_version()), language: 'c')
# wp_fractional_scale_v1 is vendored (protocols/fractional-scale-v1.xml) and its
# client header is generated below, so the harness can use it unconditionally.
# The define lets gles3_harness.c build in trees that omit the protocol.
add_project_arguments('-DHAVE_WP_FRACTIONAL_SCALE', language: 'c')

# libpng — used by the harness frame dump and the smoke testers.
dep_png = dependency('libpng', required: false)


# ---------------------------------------------------------------------------
# wayland-scanner — generates both headers (client-side) and the private
# bindings code (no dlopen, all symbols static). One custom_target per
# protocol so build graphs are clean and incremental.
# ---------------------------------------------------------------------------

wayland_scanner = find_program('wayland-scanner', required: true)

wayland_scanner_client_args  = ['client-header']
wayland_scanner_privcode_args = ['private-code']

protocols = {
    'wayland':           'protocols/wayland.xml',
    'xdg-shell':         'protocols/xdg-shell.xml',
    'wlr-layer-shell-unstable-v1': 'protocols/wlr-layer-shell-unstable-v1.xml',
    'viewporter':        'protocols/viewporter.xml',
    'wp-fractional-scale-v1': 'protocols/fractional-scale-v1.xml',
}

gen_sources = []
foreach name, xml_path : protocols
    base = name + '-client-protocol'
    h_target = custom_target(
        name + '_header',
        input:  xml_path,
        output: base + '.h',
        command: [wayland_scanner, wayland_scanner_client_args,
                  '@INPUT@', '@OUTPUT@'],
        depend_files: files(xml_path),
    )
    c_target = custom_target(
        name + '_private_code',
        input:  xml_path,
        output: base + '.c',
        command: [wayland_scanner, wayland_scanner_privcode_args,
                  '@INPUT@', '@OUTPUT@'],
        depend_files: files(xml_path),
    )
    gen_sources += [h_target, c_target]
endforeach

# Add the build directory to the include path so generated headers are
# reachable via `#include "wayland-client-protocol.h"` etc. The source
# root is added so source files can find them via relative path.
inc = include_directories('.', 'src', 'include')

# Build-wide -Wall -Wextra. All our code (and the shim layer) must stay
# warning-clean under these. Vendored third-party code (xscreensaver
# hacks) is NOT held to this bar — it gets c_args below that suppress
# relevant warnings where unavoidable.
common_c_args = ['-Wall', '-Wextra']

# -------------------------------------------------------------------
# GLES3 harness binaries
# -------------------------------------------------------------------

# --- shared audio layer: capture opt-in (docs/AUDIO-REACTIVITY.md) ----------
# The engine bus in src/ncz_audio_bus.c is linked into every GLES3 saver, but
# real capture (pw-record / parec) is a compile-time feature: -DNCZ_AUDIO_CAPTURE
# under the `magma-audio` build option. Without it the bus still runs the
# virtual beat, and audio-reactive=system/mic silently gives that saver no
# live signal.
#
# A saver that opts in to the shared layer (defines ncz_hack_audio_optin())
# should add ncz_audio_capture_c_args() to its c_args so its executable gets
# capture whenever the build has it. A saver with its own beat engine
# (magmasimplex) must NOT opt in and keeps its existing explicit flag.
ncz_audio_capture_enabled = get_option('magma-audio')
ncz_audio_capture_c_args = ncz_audio_capture_enabled ? ['-DNCZ_AUDIO_CAPTURE'] : []

common_gles3_sources = [
    'src/ncz_hack_shim.c',
    'src/ncz_gl.c',
    'src/ncz_platform.c',
    'src/ncz_gpu_tier.c',
    'src/ncz_options.c',
    'src/ncz_render.c',
    'src/ncz_gpu_guard.c',
    'src/ncz_stats.c',
    'src/ncz_harness_cfg.c',
    # Off-screen frame-source mode (ncz-screensaver-feed). Every hack binary
    # gains it; it is inert unless NCZ_FEED_SOCKET is set. See
    # src/ncz_feed_render.c and include/lock_framesrc_proto.h.
    'src/ncz_feed_render.c',
    # The cadence helper is split out so the unit test can link it without
    # dragging the entire EGL/GLES/GBM stack in.
    'src/ncz_feed_render_fps.c',
    # Shared audio/beat layer for every GLES3 saver (docs/AUDIO-REACTIVITY.md):
    # the engine bus, the mapping table and the GLSL uniform upload. The bus
    # is inert unless the generic audio-reactive option is not off.
    'src/ncz_audio_bus.c',
    'src/ncz_audio_map.c',
    'src/ncz_audio_uniforms.c',
    'src/ncz_audio_layer.c',
]
# GLES3-native pilots need -DNCZ_GLES3_BUILD=1 so that the glu*
# helpers in xscreensaver_compat.c compile to empty stubs (they
# rely on glMultMatrixf/glTranslated which don't exist in GLES3).
# -DUSE_GL is required by the vendored xscreensaver hack sources — most
# of them are wrapped in '#ifdef USE_GL /* whole file */' (see tangram.c,
# glcells.c, etc.). Without it the file compiles to an empty translation
# unit (no errors, no symbols), which surfaces as an "undefined reference
# to <hack>_xscreensaver_function_table" link failure — and crucially
# there are no prior compiler complaints to point at it.
gles3_native_c_args = common_c_args + [
        '-DUSE_GL',
        '-D_GNU_SOURCE',
        '-DGETTIMEOFDAY_TWO_ARGS=1',
        '-DHAVE_UNISTD_H=1',
        '-Wno-unused-parameter',
        '-Wno-unused-but-set-variable',
        '-Wno-unused-variable',
        '-Wno-sign-compare',
        '-Wno-missing-field-initializers',
        '-DNCZ_GLES3_BUILD=1',
    ]

# Shared GLES3-native dependency list: Wayland + EGL + GLESv2 + libpng
# (for image_data_to_ximage on hacks that need texture decoding)
# + libm (vendored xscreensaver code and our GLES3 helpers use
# cosf/sinf/sqrtf etc — neither libGLESv2 nor libwayland-client
# drags libm in transitively on Debian aarch64).
# Off-screen frame-source mode helpers linked into every hack binary:
#   * src/ncz_fbo_redirect.c (--wrap=glBindFramebuffer): there is no window and
#     so no framebuffer 0; a bind of 0 lands on the frame-source FBO;
#   * src/ncz_time_offset.c (--wrap=clock_gettime): time spent suspended behind
#     the unlock prompt is taken out of the monotonic clocks, so a resumed saver
#     continues where it stopped.
# Both pass through unchanged on screen.
dep_fbo_redirect = declare_dependency(
    sources: files('src/ncz_fbo_redirect.c', 'src/ncz_time_offset.c'),
    link_args: ['-Wl,--wrap=glBindFramebuffer', '-Wl,--wrap=clock_gettime'],
)

common_gles3_deps = [
    dep_wayland_client,
    dep_wayland_egl,
    dep_egl,
    dep_glesv2,
    dep_png,
    dep_m,
    dep_fbo_redirect,
]

# --- which hacks consume the shared audio/beat layer ------------------------
# (docs/AUDIO-REACTIVITY.md, "How a saver opts in"). A hack opts in by defining
# the weak hook ncz_hack_audio_optin(); the hook is per translation unit, so a
# driver shared by many binaries (hyprsaver, xshadertoy) reads a per-executable
# -DNCZ_AUDIO_OPTIN=1 instead of a per-hack .c.
#
# The two lists below are the source of truth for the catalog's `audio` column
# (assets/screensaver-chooser/hacks.tsv, generated by tools/generate-catalog.py)
# and for the capture flag each audio hack's executable gets. xshadertoy audio
# hacks also get the 512x2 iChannel0 audio texture (-DNCZ_AUDIO_CHANNEL).
# magmasimplex is deliberately absent: it has its own beat engine and must not
# start a second bus (one engine per process).
# In-house drivers that always opt in (their C defines the hook).
inhouse_audio_hacks = ['blackhole_gles3', 'fractasia_gles3']

# Shader-engine ports of the xscreensaver classics (src/classics_shader/), built
# by the block at the end of this file.  The GL1 immediate-mode builds of these
# nine hacks (and the -Dlegacy-classics option) were retired; see
# docs/CLASSICS-SHADER-PORT.md.


# -----------------------------------------------------------------------
# Round 13 — Phase 3 — hyprsaver shader port (vendor/hyprsaver/, MIT, Mara Vexa).
# 35 GLSL fragment shaders (all #version 320 es, GLES 3.2-native).
# One .c file (src/gles3_hyprsaver.c) is reused for all 35 targets —
# the foreach picks which .frag to compile and which symbol stem to
# use. License preserved at vendor/hyprsaver/LICENSE; attribution
# in PORTED.md.
# -----------------------------------------------------------------------


# Absolute runtime asset directory matches both loaders, including builds
# configured with the default /usr/local prefix. DESTDIR staging still works.
shader_install_dir = ncz_datadir / 'shaders'
install_data('vendor/blackhole/blackhole.frag', install_dir: shader_install_dir,
             install_tag: 'runtime-shaders')
# Shaders of non-ship hacks are installed only with -Dinstall-extras=true
# (development installs); the ncz-screensavers package ships the ratified set.
# magmasimplex is in ncz_ship_bins as of 0.8.5, so its shaders must be installed
# with the package too: the 0.8.5 build shipped the binary without goo.frag and
# every goo-engine run failed with "magmasimplex: cannot locate goo.frag".
install_extras = get_option('install-extras')
ms_shaders = install_extras or ncz_ship_bins.contains('magmasimplex_gles3')
if ms_shaders
install_data('vendor/magmasimplex/magmasimplex.frag', install_dir: shader_install_dir,
             install_tag: 'runtime-shaders')
endif
foreach ms_shader : ms_shaders ? magmasimplex_fragments : []
    install_data('vendor/magmasimplex/' + ms_shader + '.frag',
                 install_dir: shader_install_dir + '/magmasimplex',
                 install_tag: 'runtime-shaders')
endforeach
# Catalog ids differ from the vendored shader file names for these three.
foreach s : hyprsaver_shaders
    hid = hyprsaver_ids.get(s, s)
    if ncz_ship_bins.contains('hyprsaver_' + hid + '_gles3')
        install_data('vendor/hyprsaver/shaders/' + s + '.frag',
                     install_dir: shader_install_dir, install_tag: 'runtime-shaders')
    endif
    hyprsaver_extra_c_args = []
    if hyprsaver_audio_hacks.contains(s)
        # Opt this one hack in (src/gles3_hyprsaver.c reads the define) and
        # give its executable real capture; the other 30 stay as before.
        hyprsaver_extra_c_args += ['-DNCZ_AUDIO_OPTIN=1'] + ncz_audio_capture_c_args
    endif
    executable(
        'hyprsaver_' + hid + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/gles3_hyprsaver.c',
        ]) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            # Quoted because meson/gcc splits 'tunnel.frag' on the dot.
            '-DSHADER_FILE="@0@.frag"'.format(s),
            '-DHACK_PREFIX=hyprsaver_@0@'.format(hid),
            '-DHACK_TABLE=hyprsaver_@0@_xscreensaver_function_table'.format(hid),
        ] + hyprsaver_extra_c_args,
        install: ncz_ship_bins.contains('hyprsaver_' + hid + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

# -----------------------------------------------------------------------
# Round 16 — xshadertoy shader port (vendor/xshadertoy/glsl/, MIT /
# CC0 / CC BY 3.0 / public domain; per-shader headers preserved; see
# vendor/xshadertoy/PORTED.md).
#
# 38 single-pass Shadertoy-API GLSL fragment shaders vendored from
# upstream xscreensaver 6.16 (commit b99f621, 2026-09-03). One
# generic driver (`src/gles3_xshadertoy.c`) is reused for all 38 via
# -D flags, matching the upstream pattern (one ~20-line bash
# wrapper per shader) and the pattern of this repo's hyprsaver
# shaders (PORTED.md §13.3).
# -----------------------------------------------------------------------


# ridgeline.glsl stays in vendor/xshadertoy/glsl/ but is deliberately NOT
# installed: it is a calibration/stress shader, not catalogue content.
# Measured on an Intel UHD CML GT2 iGPU at 1920x1080 it managed 4 frames
# in 10s where cellmosaic and hexlattice both hit the 600-frame vsync cap,
# so it is useful for GPU-tier benchmarking and unusable as a screensaver.

# Shared include of the xshadertoy_opts savers (#include "xst_common.glsl").
# It must be installed whenever a saver that includes it is in the ship set,
# not only for -Dinstall-extras: the in-house neongravity is the first shipped
# saver that includes it, and without this the installed binary cannot resolve
# the include at runtime.
if install_extras or ncz_ship_bins.contains('xshadertoy_neongravity_gles3')
    install_data('vendor/xshadertoy/glsl/xst_common.glsl',
                 install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif

foreach s : xshadertoy_shaders
    xshadertoy_extra_c_args = []
    if s == 'neongravity-0'
        xshadertoy_extra_c_args += ['-DNCZ_NEONGRAVITY_FXAA']
    endif
    if xshadertoy_audio_hacks.contains(s)
        # Opt in (src/gles3_xshadertoy.c's hook reads the define), bind the
        # shared bus's 512x2 audio texture to iChannel0 and build in capture.
        xshadertoy_extra_c_args += ['-DNCZ_AUDIO_OPTIN=1', '-DNCZ_AUDIO_CHANNEL'] + ncz_audio_capture_c_args
    endif
    if ncz_ship_bins.contains('xshadertoy_' + s + '_gles3')
        install_data('vendor/xshadertoy/glsl/' + s + '.glsl',
                     install_dir: shader_install_dir, install_tag: 'runtime-shaders')
    endif
    # Hyphen-to-underscore substitution for the C identifier stem.
    # The shader basenames `bestill0-0`..`bestill5-0`, `neongravity-0`
    # and `neongravity-1` carry hyphens which are illegal in C
    # identifiers; the driver .c has separate HACK_PREFIX (display)
    # and HACK_PREFIX_ID (C-symbol stem) macros for that reason.
    s_id = s.replace('-', '_')
    executable(
        'xshadertoy_' + s + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/gles3_xshadertoy.c',
            'src/xst_core.c',
        ]) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            '-DSHADER_FILE="@0@.glsl"'.format(s),
            '-DHACK_PREFIX=xshadertoy_@0@'.format(s),
            '-DHACK_PREFIX_ID=xshadertoy_@0@'.format(s_id),
            '-DHACK_TABLE=xshadertoy_@0@_xscreensaver_function_table'.format(s_id),
        ] + xshadertoy_extra_c_args,
        install: ncz_ship_bins.contains('xshadertoy_' + s + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

# -----------------------------------------------------------------------
# Round 20 — wave 2 quiet-materiality shaders. Six original .glsl files
# under vendor/wave2-materia/glsl/. The driver
# (src/gles3_xshadertoy.c) is the same one as above; its shader-search
# prefixes were extended with vendor/wave2-materia/glsl/ entries so the
# binary resolves its .glsl from build tree or repo root. Each shader is
# shipped in two places: the build tree (so dev iteration works) and
# /usr/share/ncz-screensavers/shaders/ on install.
#
# The six are independent GLES3-native fragment shaders, all written
# from scratch (no Shadertoy ports — its default CC BY-NC-SA licence
# is non-commercial and unshippable). Each follows the wave-2 brief:
# light RECEIVED rather than emitted. See
# docs/superpowers/specs/wave2-materia.md for the perceptual brief
# and the per-shader design intent.
# -----------------------------------------------------------------------

wave2_materia_shaders = [
    'caustics-on-stone',
    'satin-wind',
    'foliage-plaster',
    'frosted-glass',
    'thin-film',
]

# -----------------------------------------------------------------------
# JurassicAquarium — procedural prehistoric sea at the waterline.
# Same generic driver as xshadertoy/wave2-materia; only the shader search
# prefix differs (src/gles3_xshadertoy.c was extended for
# vendor/jurassicaquarium/glsl/). Design doc:
# docs/superpowers/specs/2026-09-27-jurassicaquarium-design.md
#
# NOT installed: this is the skeleton build (current field + seaweed +
# waterline), measured on a dGPU only. It stays out of the catalogue until
# it has a real iGPU measurement. Building it is what makes that
# measurement possible at all.
# -----------------------------------------------------------------------

jurassicaquarium_shaders = [
    'jurassicaquarium_skeleton',
]

foreach s : jurassicaquarium_shaders
    s_id = s.replace('-', '_')
    executable(
        'xshadertoy_' + s + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/gles3_xshadertoy.c',
            'src/xst_core.c',
        ]) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            '-DSHADER_FILE="@0@.glsl"'.format(s),
            '-DHACK_PREFIX=xshadertoy_@0@'.format(s),
            '-DHACK_PREFIX_ID=xshadertoy_@0@'.format(s_id),
            '-DHACK_TABLE=xshadertoy_@0@_xscreensaver_function_table'.format(s_id),
        ],
        install: ncz_ship_bins.contains('xshadertoy_' + s + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

foreach s : wave2_materia_shaders
    if install_extras
        install_data('vendor/wave2-materia/glsl/' + s + '.glsl',
                     install_dir: shader_install_dir,
                     install_tag: 'runtime-shaders')
    endif
    s_id = s.replace('-', '_')
    executable(
        'xshadertoy_' + s + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/gles3_xshadertoy.c',
            'src/xst_core.c',
        ]) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            '-DSHADER_FILE="@0@.glsl"'.format(s),
            '-DHACK_PREFIX=xshadertoy_@0@'.format(s),
            '-DHACK_PREFIX_ID=xshadertoy_@0@'.format(s_id),
            '-DHACK_TABLE=xshadertoy_@0@_xscreensaver_function_table'.format(s_id),
        ],
        install: ncz_ship_bins.contains('xshadertoy_' + s + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

# -----------------------------------------------------------------------
# Round 19 — gl-transitions shader port (vendor/gl-transitions/,
# 123 MIT / 1 BSD-3-Clause / 1 BSD-2-Clause; per-file Author +
# License headers preserved; see vendor/gl-transitions-PORTED.md).
#
# 125 transition shaders vendored from gl-transitions/gl-transitions
# upstream commit 902218a (2026-09-25). One generic driver
# (`src/gles3_transitions.c`) is reused for all 125 via -D flags —
# the same shape as the xshadertoy driver above. Each transition
# compiles to one executable `gles3_transition_<name>_gles3`.
# Shaders install to /usr/share/ncz-screensavers/shaders/ alongside
# the other shader resources; the driver resolves them by searching
# build tree, then that absolute path. The "from /" launch path is
# exercised in evidence capture.
#
# Note: a transition is *not* a screensaver — see
# docs/superpowers/specs/2026-09-25-screensaver-family-doctrine.md
# for why. The driver binary is built and shipped as a transition
# infrastructure layer; it is exercised via NCZ_FRAME_DUMP-driven
# evidence captures and integrated with the chooser rotation /
# neonspacewar mode-switch path (separate commits).
# -----------------------------------------------------------------------

gles3_transitions_list = [
    'AdvancedMosaic', 'angular', 'BlockDissolve', 'BookFlip', 'Bounce',
    'BowTieHorizontal', 'BowTieVertical', 'BowTieWithParameter', 'Box',
    'burn', 'burn0', 'ButterflyWaveScrawler', 'cannabisleaf',
    'chessboard', 'circle', 'CircleCrop', 'circleopen', 'colorphase',
    'ColourDistance', 'coord-from-in', 'CrazyParametricFun',
    'crosshatch', 'crosswarp', 'CrossZoom', 'cube', 'DefocusBlur',
    'Directional', 'directional-easing', 'DirectionalScaled',
    'directionalwarp', 'directionalwipe', 'displacement', 'dissolve',
    'DoomScreenTransition', 'doorway', 'Dreamy', 'DreamyZoom',
    'Drop_Zone_Flicker', 'EdgeTransition', 'fade', 'fadecolor',
    'fadegrayscale', 'FilmBurn', 'flyeye', 'Fold', 'fragment',
    'GlitchDisplace', 'GlitchMemories', 'GridFlip', 'heart',
    'hexagonalize', 'HorizontalClose', 'HorizontalOpen', 'HSVfade',
    'InvertedPageCurl', 'kaleidoscope', 'LeftRight', 'LinearBlur',
    'luma', 'luminance_melt', 'morph', 'Mosaic', 'mosaic_transition',
    'multiply_blend', 'old_tv_lost_signal', 'Overexposure',
    'parametric_glitch', 'perlin', 'pinwheel', 'pixelize',
    'polar_function', 'PolkaDotsCurtain', 'powerKaleido', 'PuzzleRight',
    'Radial', 'randomNoisex', 'randomsquares', 'Rectangle',
    'RectangleCrop', 'Revolve_Left', 'ripple', 'Rolls',
    'rotate_scale_fade', 'RotateScaleVanish', 'rotateTransition',
    'scale-in', 'SimpleFlip', 'SimpleZoom', 'SimpleZoomOut', 'Slides',
    'splitSlideInHorizontal', 'splitSlideInOutHorizontal',
    'splitSlideInOutVertical', 'splitSlideInVertical',
    'splitSlideOutHorizontal', 'splitSlideOutVertical', 'squareswire',
    'squeeze', 'StarWipe', 'StaticFade', 'static_wipe', 'StereoViewer',
    'StripDatamoshGlitch', 'swap', 'Swirl', 'tangentMotionBlur',
    'TilesWave', 'TopBottom', 'TVStatic', 'undulatingBurnOut',
    'VerticalClose', 'VerticalOpen', 'WaterDrop', 'wind',
    'windowblinds', 'windowslice', 'wipeDown', 'wipeLeft', 'wipeRight',
    'wipeUp', 'x_axis_translation', 'ZoomInCircles', 'zoomInOut',
    'ZoomLeftWipe', 'ZoomRigthWipe',
]
assert(gles3_transitions_list.length() == 125,
       'gles3_transitions_list must contain exactly 125 transitions')

foreach t : gles3_transitions_list
    if install_extras
        install_data('vendor/gl-transitions/transitions/' + t + '.glsl',
                     install_dir: shader_install_dir,
                     install_tag: 'runtime-shaders')
    endif
    # Hyphens in upstream basenames (`coord-from-in`,
    # `directional-easing`, `scale-in`) break C identifiers — the
    # driver .c uses HACK_PREFIX for the display name and
    # HACK_PREFIX_ID for the C-symbol stem. Same substitution pattern
    # as the xshadertoy foreach above for `bestill0-0` etc.
    t_id = t.replace('-', '_')
    executable(
        'gles3_transition_' + t + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/gles3_transitions.c',
        ]) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            '-DTRANSITION_FILE="@0@.glsl"'.format(t),
            '-DHACK_PREFIX=gles3_transition_@0@'.format(t),
            '-DHACK_PREFIX_ID=gles3_transition_@0@'.format(t_id),
            '-DHACK_TABLE=gles3_transition_@0@_xscreensaver_function_table'.format(t_id),
        ],
        install: ncz_ship_bins.contains('gles3_transition_' + t + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

# Headless smoke tester for the 125 transitions. Reuses the same
# preamble/body-rewrite as the production driver but is a
# self-contained EGL+GLES3 program with no harness dependency.
# See docs/audit/gl-transitions-evidence/ROUNDUP-2026-09-26.md for
# what this is for and how to drive it.
executable(
    'gles3_transitions_smoke',
    files(['src/gles3_transitions_smoke.c']),
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DSTANDALONE',
    ],
    install: ncz_ship_bins.contains('gles3_transitions_smoke'), install_dir: ncz_libdir,
)

# Headless renderer and GPU bench for the xshadertoy family: same options,
# seed, palette and director code as the driver (src/xst_core.c). Frames at
# exact times for contact sheets; --bench N for sustained GPU-time gates
# (tools/xshadertoy-perf-gate.py). Development only, never installed.
xshadertoy_render = executable(
    'xshadertoy_render',
    files(['src/xshadertoy_render.c', 'src/xst_core.c', 'src/ncz_options.c',
           'src/ncz_harness_cfg.c', 'src/ncz_render.c', 'src/ncz_gpu_guard.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_egl, dep_glesv2, dep_png, dep_m],
    install: false,
)

# Headless smoke tester for xshadertoy-format fragment shaders under
# vendor/xshadertoy/glsl/. Same pattern as gles3_transitions_smoke
# (EGL_KHR_surfaceless_context, PBuffer destination, real PNG dumps
# via libpng). Validates compile/link/render for individual shaders
# without needing a Wayland compositor or the full gles3_harness.
# Usage: gles3_xshadertoy_smoke <shader.glsl> <out-dir> [t1 t2 ...]
gles3_xshadertoy_smoke = executable(
    'gles3_xshadertoy_smoke',
    files(['src/gles3_xshadertoy_smoke.c']),
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args,
    install: ncz_ship_bins.contains('gles3_xshadertoy_smoke'), install_dir: ncz_libdir,
)

# xshadertoy-gl-clean: render a representative xshadertoy shader through the
# headless smoke tester for several frames and fail if the render path leaves
# glGetError != 0.  A persistent GL error (e.g. the 0x502 from a glUniform
# issued with no program bound, or a 0x500 from a GL1-only glEnable cap) is a
# latent bug that a correct PNG hides.  The smoke tester needs a live GLES3
# driver, so it is skipped in cross builds like megacity-coverage.
if not meson.is_cross_build()
    test('xshadertoy-gl-clean',
         gles3_xshadertoy_smoke,
         args: [
             meson.project_source_root() / 'vendor' / 'xshadertoy' / 'glsl' / 'neonhorizon.glsl',
             meson.current_build_dir() / 'xshadertoy-gl-clean',
             '5', '20',
         ],
         timeout: 300,
         is_parallel: false)
endif

# audio-options: the catalog `audio` column and the two global keys stay in
# sync with the build. Pins the column's shape, the exact audio=1 set against
# the meson audio hack lists (so the catalog cannot drift from what was
# built), and the GSettings schema / launcher / harness option names.
pytest = find_program('pytest', 'py.test', required: false)
if pytest.found()
    test('audio-options',
         pytest,
         args: ['-q', files('tools/tests/test_audio_options.py')],
         timeout: 120,
         is_parallel: false)
    # Doc-drift gates (FB49): docs/BLACKHOLE_OPTIONS.md must stay in sync with
    # the BH_OPTS option table and the bound shader uniforms, and
    # docs/BUILDING.md must stay in sync with the meson options and the
    # launcher / meson test names it cites. Pure source reads; no GPU.
    # The flightplan menu offers exactly the flight plan ids (pure source read).
    # Every sound choice in the apps says what it is (pure source reads).
    if fs.exists('tools/tests/test_bh_sound_guide.py')
        test('bh-sound-guide',
            pytest,
            args: ['-q', files('tools/tests/test_bh_sound_guide.py')],
            timeout: 60,
            is_parallel: false)
    else
        message('not in this tree, test skipped: tools/tests/test_bh_sound_guide.py')
    endif
    test('bh-merger-disk',
        pytest,
        args: ['-q', files('tools/tests/test_bh_merger_disk.py')],
        timeout: 60,
        is_parallel: false)
    test('blackhole-flightplan-choices',
         pytest,
         args: ['-q', files('tools/tests/test_blackhole_flightplan_choices.py')],
         timeout: 60,
         is_parallel: false)
    # What the Screensaver settings page promises (pure source reads and one
    # run of the flight plan rotation against a stand-in for gsettings).
    test('bh-flightplan-rotate',
         pytest,
         args: ['-q', files('tools/tests/test_bh_flightplan_rotate.py')],
         timeout: 60,
         is_parallel: false)
    test('settings-page-contract',
         pytest,
         args: ['-q', files('tools/tests/test_settings_page_contract.py')],
         timeout: 60,
         is_parallel: false)
    test('settings-wheel-randomize',
         pytest,
         args: ['-q', files('tools/tests/test_settings_wheel_randomize.py')],
         timeout: 60,
         is_parallel: false)
    test('blackhole-options-doc',
         pytest,
         args: ['-q', files('tools/tests/test_blackhole_options_doc.py')],
         timeout: 120,
         is_parallel: false)
    # The cinematic post path: options, chooser surface, both docs, the
    # preset and the opt-in wiring (pure source reads; no GPU).
    test('blackhole-cinematic-post',
         pytest,
         args: ['-q', files('tools/tests/test_blackhole_cinematic_post.py')],
         timeout: 120,
         is_parallel: false)
    # The FB1640 disk options: chooser TSV, both option docs, the bundled
    # cinematic-disk preset and the regenerated catalog, plus the shader's
    # guarded wiring; one optional render metric per option.
    test('blackhole-cinematic-disk',
         pytest,
         args: ['-q', files('tools/tests/test_blackhole_cinematic_disk.py')],
         timeout: 600,
         is_parallel: false)
    test('building-doc',
         pytest,
         args: ['-q', files('tools/tests/test_building_doc.py')],
         timeout: 120,
         is_parallel: false)
    # No catalog string that reaches the screen is an authoring note or is
    # clipped, and the data screen wraps on words. Host compiler only; no GPU.
    test('blackhole-public-text',
         pytest,
         args: ['-q', files('tools/tests/test_bh_public_text.py')],
         timeout: 120,
         is_parallel: false)
    # Every catalog object has its own default look and no two look alike.
    test('blackhole-object-looks',
         pytest,
         args: ['-q', files('tools/tests/test_bh_object_looks.py')],
         timeout: 300,
         is_parallel: false)
    # Object-data audit (FB1660): every hand-written preset mass and spin must
    # match the research-derived catalog, and docs/BLACKHOLE-OBJECTS.md must
    # quote the catalog numbers for the six named objects. Pure source reads.
    test('blackhole-object-audit',
         pytest,
         args: ['-q', files('tools/tests/test_bh_object_audit.py')],
         timeout: 120,
         is_parallel: false)
    # tools-catalog (FB151): the ship set, hacks.tsv freshness/determinism,
    # the per-hack options-schema-or-marker rule and the
    # schema-tsv-to-json round trip. Pure source reads; no GPU.
    test('tools-catalog',
         pytest,
         args: ['-q', files('tools/tests/test_tools_catalog_20261103.py')],
         timeout: 120,
         is_parallel: false)
    # sky-catalog: tools/bh_sky_catalog.py must build the notes under
    # docs/research/sky-objects/ it ships with, the "Row:" clause must decide
    # the distance and age columns, and the committed hero table must pass
    # check_heroes. A review caught the generator exiting 2 on its own inputs
    # and the hero table failing its own validator, with no test in the tree
    # running either path. Pure source reads; no GPU, no network.
    test('bh-sky-catalog',
         pytest,
         args: ['-q', files('tools/tests/test_bh_sky_catalog.py')],
         timeout: 120,
         is_parallel: false)
    # The credits the Windows windows draw are generated from the file the
    # Apple apps read. Pure source reads.
    test('bh-credits',
         pytest,
         args: ['-q', files('tools/tests/test_bh_credits.py')],
         timeout: 60)
    # A Metal build's shader library must hold the Credits film's programs:
    # builds the renderer and engine and records a run. Skipped off a Mac.
    if fs.exists('tools/tests/test_bh_metal_film.py')
        test('bh-metal-film',
             pytest,
             args: ['-q', files('tools/tests/test_bh_metal_film.py')],
             timeout: 900,
             is_parallel: false)
    endif
    # The scene-engine design document: its file:line citations must stay
    # true against the tree, and tools/bh-scene-variants.py must keep the
    # design's program-variant counts honest. Pure source reads; no GPU.
    test('blackhole-scene-engine-design',
         pytest,
         args: ['-q', files('tools/tests/test_blackhole_scene_engine_design.py')],
         timeout: 120,
         is_parallel: false)
    # MEMORY BOUND (G2): the savers are children of ncz-screensaver-idled, so the
    # unit MemoryMax is what keeps a saver leak from OOM-killing the session
    # (laptop-a 7.3.0 died that way at 26 h). Pure source read.
    test('screensaver-unit-memory',
         pytest,
         args: ['-q', files('tools/tests/test_screensaver_unit_memory.py')],
         timeout: 60,
         is_parallel: false)
endif

# MIT Schwarzschild raytracer port; see vendor/blackhole-PORTED.md.
bh_voxel_density = custom_target('bh-voxel-disk-density',
    input: 'vendor/blackhole/blackhole.frag',
    output: 'bh_voxel_disk_density.h',
    command: [find_program('python3'), files('tools/bh_voxel_density.py'), '@INPUT@', '@OUTPUT@'])
# The galaxy bake is compiled into the executable. A capture launched from
# another working directory must use the corresponding projection and jets.
bh_zoom_source = custom_target('bh-zoom-shader',
    input: 'vendor/blackhole/blackhole.frag',
    output: 'bh_zoom_shader.h',
    command: [find_program('python3'), files('tools/bh_shader_header.py'), '@INPUT@', '@OUTPUT@'])
# The data page (the apps' Info content in large type) needs Pango, Cairo and
# libjpeg; without them the data screen stays as it was.
dep_pangocairo = dependency('pangocairo', required: false)
dep_libjpeg = dependency('libjpeg', required: false)
bh_info_deps = []
bh_info_sources = []
bh_info_args = []
if dep_pangocairo.found() and dep_libjpeg.found()
    bh_picture_dir = get_option('datadir') / 'ncz-screensavers' / 'blackhole' / 'learn'
    bh_info_deps = [dep_pangocairo, dep_libjpeg]
    bh_info_sources = ['src/blackhole_infopage.c']
    bh_info_args = ['-DNCZ_INFOPAGE', '-DBHI_PICTURE_DIR="' + get_option('prefix') / bh_picture_dir + '"']
    install_subdir('apple/Resources/learn', install_dir: bh_picture_dir, strip_directory: true)
endif
blackhole_exe = executable(
    'blackhole_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_blackhole.c',
        'src/bh_infall.c',
        'src/bh_tde_gpu.c',
        'src/bh_vox.c',
        'src/bh_voxel_scene.c', 'src/bh_voxel_points.c', 'src/bh_voxel_bursts.c',
        'src/bh_traveler.c',
        'src/bh_thermal.c',
        'src/bh_atlas.c',
        'src/bh_tde_particles.c',
        'src/blackhole_randomize.c',
        'src/bh_noise_bake.c',
        'src/bh_warm_variants.c',
        'src/bh_specialize.c',
        'src/bh_bg_build.c',
        'src/bh_capture.c',
        'src/bh_capture_gl.c',
        # The four-corner telemetry overlay the engine draws itself (it
        # replaced the old GTK intro card), and its compiled-in font.
        'src/blackhole_overlay.c',
        'src/bho_glyphs.c',
        # First-run and bake splash (shared with the SDL port).
        'src/blackhole_splash.c',
        # Second screen: the data panel (CPU render + GL presenter).
        'src/blackhole_datapanel.c', 'src/blackhole_factengine.c',
        'src/blackhole_datapanel_gl.c',
    ] + bh_info_sources) + gen_sources + [bh_voxel_density, bh_zoom_source],
    include_directories: inc,
    dependencies: common_gles3_deps + [dependency('threads')] + bh_info_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=blackhole_xscreensaver_function_table', '-DBH_EMBED_ZOOM',
    ] + ncz_audio_capture_c_args + bh_info_args,
    install: ncz_ship_bins.contains('blackhole_gles3'), install_dir: ncz_libdir,
)

# The Hive data screen draws directly into reusable shared-memory buffers.
hive_exe = executable(
    'hive_shm',
    files(['src/hive_shm.c', 'src/hive_hud.c', 'src/hive_bus.c', 'src/bho_glyphs.c'])
        + gen_sources,
    include_directories: inc,
    dependencies: [dep_wayland_client, dep_m, dependency('threads')],
    install: ncz_ship_bins.contains('hive_shm'), install_dir: ncz_libdir,
)

test('hive-shm-dependencies', find_program('python3'),
     args: [files('tests/test_hive_shm.py'), hive_exe, '--ldd'])
test('hive-shm-feed', find_program('python3'),
     args: [files('tests/test_hive_shm.py'), hive_exe], timeout: 60)

test('hive-shm-layer', find_program('python3'),
     args: [files('tests/test_hive_shm.py'), hive_exe,
            '--compositor', files('tests/hive_shm_compositor.py')])

# Linux VT renderer, with no EGL or Wayland dependency. The Debian rules
# stage it alongside the console daemon.
hive_console = executable(
    'ncz-hive-console',
    files(['src/hive_console.c', 'src/hive_bus.c', 'src/hive_hud.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    dependencies: [dep_m, dependency('threads')],
    install: false,
)

test('hive-console-pty', find_program('python3'),
     args: [files('tests/test_hive_console.py'), hive_console])

# Round 18 — magmasimplex: rename + full rewrite of the lavafield
# prototype. Same line of work as lavafield (rising buoyant blobs in a
# coloured field, palette + blob count + viscosity + scale randomised
# per-launch) but:
#
#   - The "field" is now a real coloured transmissive liquid that fills
#     the frame, not blobs on black. Coverage target: >90% non-black.
#   - The blobs are translucent wax viewed THROUGH the liquid, so the
#     perceived hue is a product of the wax colour and the liquid hue
#     (Beer-Lambert-style transmission), not the wax composited over a
#     background. Yellow wax in blue liquid reads green on screen as
#     an emergent result of the optics, not by hardcoding green.
#   - Different blobs carry different hues simultaneously — the field
#     is multicoloured in a single frame, not monochrome.
#   - Lighting is a hot emitter low in frame with vertical luminance
#     falloff, not a uniform backlight. Wax pooled near the base is
#     the brightest thing on screen, frequently blown out.
#   - ~30 historical colourways (liquid / wax pairings) are randomised
#     per-launch from /dev/urandom. Internal names: ember, orchid,
#     ultraviolet, sunflower, opal. No manufacturer / brand / product
#     references in code, comments, docs, or commit messages.
#
# Replaces lavafield_gles3 (which measured 5% non-black and rendered
# monochrome on a mostly black field). Old src/lavalite.c and the
# lavalite_gles3 binary are dropped from the catalogue in this change —
# the legacy 1990s framing (small object on black) is now fully
# superseded. See docs/superpowers/rounds/2026-09-25-magmasimplex.md.
magmasimplex_exe = executable(
    'magmasimplex_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_magmasimplex.c',
        'src/bh_atlas.c',
        'src/magmasimplex_goo.c',
        'src/magmasimplex_goo_cfg.c',
        'src/magmasimplex_goo_sim.c',
        'src/magmasimplex_pattern.c',
        'src/magmasimplex_palettes.c',
        'src/magmasimplex_beat.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=magmasimplex_xscreensaver_function_table',
    ] + ncz_audio_capture_c_args,
    install: ncz_ship_bins.contains('magmasimplex_gles3'), install_dir: ncz_libdir,
)

# Round 19 — genxvectorcade: psychedelic vector-arcade journey. The
# second piece of the GenX vision: a non-interactive, ever-evolving
# visual that blends vector tunnel / grid horizon / starfield warp /
# kaleidoscope bloom / lattice canyon into one continuous trip with
# persistent feedback trails as the through-line. Differs from the
# neonspacewar piece (Round 18) in that there is no game and no
# geometry to model — the journey IS the artwork. See
# docs/superpowers/specs/2026-09-25-genxvectorcade-vision.md for the
# shared creative spine.
#
# Architecture: one driver .c (src/gles3_genxvectorcade.c) +
# one fragment shader (vendor/genxvectorcade/genxvectorcade.frag)
# loaded at runtime from the source tree or from
# /usr/share/ncz-screensavers/shaders/. The host owns a half-
# resolution RGBA8 ping-pong FBO for the feedback trail buffer (the
# feature that separates this from a generic tunnel shader) plus a
# tiny "fade + rotate" pass that spirals the wakes each frame. Trail
# buffer is intentionally half-resolution: full-resolution on Intel
# UHD nearly doubled per-frame cost (measured on laptop-b 2026-09-25)
# and trails are intentionally soft.
if install_extras
install_data('vendor/genxvectorcade/genxvectorcade.frag',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif
executable(
    'genxvectorcade_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_genxvectorcade.c',
        'src/ncz_platform.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=genxvectorcade_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('genxvectorcade_gles3'), install_dir: ncz_libdir,
)

# Ephemeris (docs/EPHEMERIS.md). Matte surface,
# short-lived CPU workers that see only an asynchronously read-back 32x32
# mip of it, and a GPU evaluator they cannot see. One driver plus one GLSL
# file holding every pass. Shipped.
if install_extras or ncz_ship_bins.contains('ephemeris_gles3')
install_data('vendor/ephemeris/ephemeris.glsl',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif
ephemeris_exe = executable(
    'ephemeris_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_ephemeris.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=ephemeris_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('ephemeris_gles3'), install_dir: ncz_libdir,
)


# Megacity: a flight through an endless future city. oscura (dark, neon, rain) and
# luminox (bright, high-key) lightings joined by a stateless sunrise and sunset,
# seeded weather regimes, lightning within the photosensitivity caps, and paperback
# cover-art ships. One driver, one GLSL file, one stateless logic header
# (src/megacity_logic.h, unit-tested). Shipped.
if install_extras or ncz_ship_bins.contains('megacity_gles3')
install_data('vendor/megacity/megacity.glsl',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif
megacity_exe = executable(
    'megacity_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_megacity.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=megacity_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('megacity_gles3'), install_dir: ncz_libdir,
)

# Headless smoke tester for the megacity screensaver. The harness driver
# requires a Wayland compositor with layer-shell/xdg_shell; this smoke tester
# runs the same scene logic (megacity_logic.h + megacity_opts.h) against a
# surfaceless EGL PBuffer context and dumps real PNGs. Used to capture
# evidence on hosts that have an AMD GPU but no live Wayland session.
# See src/gles3_megacity_smoke.c for usage.
gles3_megacity_smoke = executable(
    'gles3_megacity_smoke',
    files([
        'src/gles3_megacity_smoke.c',
        'src/ncz_options.c',
    ]),
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + ['-DSTANDALONE'],
    install: false,
)
# megacity-coverage: the GPU-rendered visual gate. Renders every brief-mandated
# preset at small resolution, reads back the framebuffer, asserts per-preset
# dark/bright/neon coverage floors and ceilings. Skipped in cross builds
# (the smoke tester needs a live GLES3 driver on the build host). Runs the
# gles3_megacity_smoke binary with --coverage-audit so a regression in the
# paperback look or the rain-soaked neon palette trips the gate in CI rather
# than slipping through to the contact sheet review.
if not meson.is_cross_build()
    # The audit dump goes under the meson build dir (a real-fs sibling of the
    # workspace), never /tmp: the fleet rule forbids tmpfs paths for test
    # artifacts. The smoke tester creates the directory if it is missing.
    megacity_audit_dir = meson.current_build_dir() / 'megacity-coverage-audit'
    test('megacity-coverage',
         gles3_megacity_smoke,
         args: ['night', 'audit', megacity_audit_dir, '--coverage-audit'],
         env: ['NCZ_SOURCE_ROOT=' + meson.project_source_root()],
         timeout: 600,
         is_parallel: false)
endif


# Leviathan: a chaptered flight to, across and into a vast vessel, through a
# gate, to a quiet room (docs/LEVIATHAN.md). Its own driver so the arc has an
# option table (src/leviathan_opts.h); the shader stays in vendor/xshadertoy/glsl
# and still renders in the headless smoke tester with default options. The
# binary keeps its xshadertoy_ name so the launcher and measure-tiers.py treat
# it as a shader hack (weak-class render scale 0.5, common render options); its
# schema is options/xshadertoy_leviathan.tsv (the launcher's short name). 
# Shipped.
if ncz_ship_bins.contains('xshadertoy_leviathan_gles3')
install_data('vendor/xshadertoy/glsl/leviathan.glsl',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif
if ncz_ship_bins.contains('xshadertoy_leviathan_gles3')
install_subdir('assets/screensaver-chooser/options/presets/xshadertoy_leviathan',
               install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'presets')
endif
leviathan_exe = executable(
    'xshadertoy_leviathan_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_leviathan.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=leviathan_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('xshadertoy_leviathan_gles3'), install_dir: ncz_libdir,
)
# Round 18 — neonspacewar (working name: GenXRockCade, placeholder
# rename at the top of src/gles3_neonspacewar.c).
#
# Self-playing neon vector rock-shooter: ship in a wrapping playfield,
# drifting rocks that split when shot, all rendered as glowing neon
# vector lines with bloom + chromatic aberration + palette cycling +
# shockwave warps. AI plays the game; nobody touches the keyboard.
#
# Pattern matches the blackhole / lavafield GLES3-native targets:
# one driver .c, three vendor shaders (lines / trail-fade / composite),
# loaded at runtime from the source tree or from
# /usr/share/ncz-screensavers/shaders/neonspacewar/ (the
# install_data rule below ensures the binary works when launched
# from / — the cwd-relative-only path was a real ship-blocker on
# the flagship blackhole hack).
if install_extras or ncz_ship_bins.contains('neonspacewar_gles3')
install_data('vendor/neonspacewar/composite.frag',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
install_data('vendor/neonspacewar/lines.frag',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
install_data('vendor/neonspacewar/melee.glsl', rename: 'neonspacewar-melee.glsl',
             install_dir: shader_install_dir, install_tag: 'runtime-shaders')
endif
neonspacewar_exe = executable(
    'neonspacewar_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/gles3_neonspacewar.c',
        'src/nsw_melee_sim.c',
        'src/nsw_melee_render.c',
        'src/nsw_melee_camera.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=neonspacewar_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('neonspacewar_gles3'), install_dir: ncz_libdir,
)


# rss-sdl2 family REMOVED 2026-09-26 -- all 13 targets cut after user
# visual judgement on real hardware: 1 of 5 reviewed was worth keeping, and
# that one (fireworks) is better rebuilt as a shader. See
# docs/superpowers/specs/2026-09-26-afterimage-design.md.


# -----------------------------------------------------------------------
# Phase 1+ — upstream xscreensaver 6.00+ GLES3 rewrites (5 Carsten Steger
# Klein-bottle-cluster hacks + sphereeversion). These already use real
 # GLSL/GLES3 shaders upstream — they call glCreateShader /
 # glCompileShader / glLinkProgram directly via the shared
 # hacks/glx/glsl-utils.{c,h} utility. Vendor the hack source + the
 # shared utility + any per-hack model data, and build against system
 # libGLESv2 / libEGL with -DHAVE_GLSL so the GLSL path compiles in.
 #
 # See UPSTREAM-GLES3-HACKS-2026-08-20.md for the per-hack verification
 # and which hacks needed foundation extensions.
 # -----------------------------------------------------------------------

# Shared utility: glsl-utils.{c,h} + the GLSL helper functions used by
# every upstream GLES3 hack (glsl_CompileAndLinkShaders,
# glsl_Perspective, glsl_LookAt, glsl_GetGLSLVersionString, ...).
upstream_gles3_common_sources = [
    'src/glsl-utils.c',
]

# Helper macro: every upstream GLES3 hack needs -DHAVE_GLSL (so the
# shader paths compile) plus -DSTANDALONE (so #include "xlockmore.h"
# fires inside the file's #ifdef STANDALONE block). The HACK_TABLE
# override routes gles3_harness.c at the right
# xscreensaver_function_table symbol.
upstream_gles3_c_args = gles3_native_c_args + [
    '-DHAVE_JWZGLES',   # ES-only build: no desktop profile queries
    '-DHAVE_GLSL',
    '-DSTANDALONE',
]

# The 6 per-hack executable() targets are added individually by the
# per-hack commits that vendor each hack's source. See
# UPSTREAM-GLES3-HACKS-2026-08-20.md.

# Hypertorus — thickened torus surface with Phong shading
executable(
    'hypertorus_gles3',
    files(common_gles3_sources + upstream_gles3_common_sources + [
        'src/gles3_harness.c',
        'src/hypertorus.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: upstream_gles3_c_args + [
        '-DHACK_TABLE=hypertorus_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('hypertorus_gles3'), install_dir: ncz_libdir,
)

# Klein — Klein bottle immersion
executable(
    'klein_gles3',
    files(common_gles3_sources + upstream_gles3_common_sources + [
        'src/gles3_harness.c',
        'src/klein.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: upstream_gles3_c_args + [
        '-DHACK_TABLE=klein_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('klein_gles3'), install_dir: ncz_libdir,
)

# Projectiveplane — real projective plane immersion
executable(
    'projectiveplane_gles3',
    files(common_gles3_sources + upstream_gles3_common_sources + [
        'src/gles3_harness.c',
        'src/projectiveplane.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: upstream_gles3_c_args + [
        '-DHACK_TABLE=projectiveplane_xscreensaver_function_table',
    ],
    install: ncz_ship_bins.contains('projectiveplane_gles3'), install_dir: ncz_libdir,
)

# ---------------------------------------------------------------------------
# Chooser catalogue + GSettings schema (dev.ncz.screensaver).
# hacks.tsv is generated from ncz_ship_bins by tools/generate-catalog.py.
# ---------------------------------------------------------------------------
install_data('assets/screensaver-chooser/hacks.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
# Shipped to both directories, like hacks.tsv: the launcher reads share/ncz-screensavers,
# the chooser plugin reads share/ncz-screensaver-chooser. Do not de-duplicate.
install_subdir('assets/screensaver-chooser/options/presets/blackhole',
               install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'presets')
# Candidate hacks install their schema and scenes only once they ship.
if ncz_ship_bins.contains('megacity_gles3')
    install_data('assets/screensaver-chooser/options/megacity.tsv',
                 install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'options')
endif
foreach h : ['neonspacewar', 'ephemeris', 'magmasimplex']
    if ncz_ship_bins.contains(h + '_gles3')
        install_subdir('assets/screensaver-chooser/options/presets/' + h,
                       install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'presets')
        install_data(['assets/screensaver-chooser/options/' + h + '.tsv', 'assets/screensaver-chooser/options/' + h + '.json'],
                     install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'options')
    endif
endforeach
install_data('assets/screensaver-chooser/render-hints.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/render-hints.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
install_data('assets/screensaver-chooser/presets.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/presets.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
install_data(['assets/screensaver-chooser/options/blackhole.tsv', 'assets/screensaver-chooser/options/_render.tsv'],
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'options')
install_data('assets/screensaver-chooser/sparse.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/ground.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/sparse.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
# GPU tiers (see docs/LAUNCHER-DESIGN.md): the launcher and both settings UIs read them.
install_data('assets/screensaver-chooser/broken.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/broken.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
install_data('assets/screensaver-chooser/tiers.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data('assets/screensaver-chooser/tiers.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensaver-chooser')
install_data('assets/screensaver-chooser/render-defaults.tsv',
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
# Project licence, NOTICE and third-party licence notices ship with the docs.
install_data('LICENSE', 'NOTICE', 'NOTICES.md',
             install_dir: ncz_docdir, install_tag: 'docs')
install_data('docs/PROVENANCE.tsv', 'docs/SHADER-LEDGER.md',
             install_dir: ncz_docdir, install_tag: 'docs')
# Chooser grouping (style categories, validated by tools/generate-catalog.py) and the simple
# option views (Black Hole sliders, per-hack simple sets); see docs/CHOOSER-TAXONOMY.md.
install_data(['assets/screensaver-chooser/category-list.tsv', 'assets/screensaver-chooser/categories.tsv'],
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers')
install_data(['assets/screensaver-chooser/options/blackhole-simple.tsv', 'assets/screensaver-chooser/options/simple.tsv'],
             install_dir: get_option('prefix') / 'share' / 'ncz-screensavers' / 'options')
install_data('config/dev.ncz.screensaver.gschema.xml',
             install_dir: get_option('prefix') / 'share' / 'glib-2.0' / 'schemas')

# Launcher, idle timer and settings glue live in launcher/ (own meson.build,
# maintained separately); pull them into the same install when present.
fs = import('fs')
if fs.is_dir('launcher') and fs.exists('launcher/meson.build')
    subdir('launcher')
endif

if get_option('singularity-plugin').enabled()
    subdir('plugin')
endif

if get_option('gtk4-reference-app')
    subdir('contrib/gtk4-reference-app')
endif

# ---------------------------------------------------------------------------
# Option parser unit test and blackhole schema sync test.
# ---------------------------------------------------------------------------
test_ncz_options = executable(
    'test_ncz_options',
    files(['tests/test_ncz_options.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('ncz_options', test_ncz_options)
# Regression guard for the cadence helper in ncz_feed_render_main(): the
# per-frame budget divides by the effective frame rate, so fps_eff must
# always be >= 1. The test pins the clamp and the per-level selector.
test_feed_render_fps = executable(
    'test_feed_render_fps',
    files(['tests/test_feed_render_fps.c', 'src/ncz_feed_render_fps.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('feed-render-fps-safety', test_feed_render_fps)
test_harness_cfg = executable(
    'test_harness_cfg',
    files(['tests/test_harness_cfg.c', 'src/ncz_render.c', 'src/ncz_gpu_guard.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('harness_cfg', test_harness_cfg)
test_display_map = executable(
    'test_display_map',
    files(['tests/test_display_map.c']),
    include_directories: inc,
    install: false,
)
test('display_map', test_display_map)
test_harness_presets = executable(
    'test_harness_presets',
    files(['tests/test_harness_presets.c', 'src/ncz_harness_cfg.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('harness-list-presets', test_harness_presets)
test_harness_scene_preset = executable(
    'test_harness_scene_preset',
    files(['tests/test_harness_scene_preset.c', 'src/ncz_harness_cfg.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('harness-scene-preset', test_harness_scene_preset)
test_bh_scene_pool = executable(
    'test_bh_scene_pool',
    files(['tests/test_bh_scene_pool.c']),
    include_directories: inc,
    install: false,
)
test('bh-scene-pool', test_bh_scene_pool)
# Core collapse and gamma-ray burst: timelines, directions, one slow swell of light.
test('bh-exotic-collapse', executable('test_bh_exotic_collapse', files(['tests/test_bh_exotic_collapse.c']),
     include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false))
# The collapse scenes' star stays whole in the picture: every time, tour and screen shape.
test('bh-collapse-framing', executable('test_bh_collapse_framing',
     files(['tests/test_bh_collapse_framing.c', 'src/bh_voxel_bursts.c']),
     include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_egl, dep_glesv2, dep_m],
     install: false), timeout: 180)
# The Credits film: cue order, continuity and the craft's passes.
test('bh-traveler', executable('test_bh_traveler', files(['tests/test_bh_traveler.c']),
     include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false))
# The Black Hole Birth timelines: phase order, one slow flash, its off switch.
test('bh-birth', executable('test_bh_birth', files(['tests/test_bh_birth.c']),
     include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false))
# Continuous render-scale controller (replaces the old 1.0/0.75/0.5/0.35
# ladder): convergence, no oscillation under noisy frame times, clamping at
# the minimum and the maximum, and the render-height cap.
test_render_scale = executable(
    'test_render_scale',
    files(['tests/test_render_scale.c', 'src/ncz_render.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('render_scale_controller', test_render_scale)
# Wayland scale maths (src/ncz_render.c): the effective-scale precedence chain
# (fractional > preferred_buffer_scale > output_scale) and the logical->physical
# render sizing whose cap/ladder act in logical space so a scaled output keeps
# its extra pixels. Links the real functions the harness calls.
test_wayland_scale = executable(
    'test_wayland_scale',
    files(['tests/test_wayland_scale.c', 'src/ncz_render.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('wayland_scale', test_wayland_scale)
# Start scale on a weak GPU class: a hack whose ncz_hack_native_scale() hook
# returns 1 (Black Hole) starts at 1.0; a hack without the hook keeps the 0.5
# start. A copy of tests/test_native_scale_hook.c.in defines the hook for the
# first kind.
configure_file(
    input: files('tests/test_native_scale_hook.c.in'),
    output: 'test_native_scale_hook.c',
    copy: true,
)
test_render_start_native = executable(
    'test_render_start_native',
    ['tests/test_render_start_scale.c', 'src/ncz_render.c',
     meson.current_build_dir() / 'test_native_scale_hook.c'],
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DNCZ_EXPECT_NATIVE'],
    dependencies: [dep_m],
    install: false,
)
test('render_start_scale_native', test_render_start_native)
test_render_start_default = executable(
    'test_render_start_default',
    ['tests/test_render_start_scale.c', 'src/ncz_render.c'],
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DNCZ_NO_HOOK'],
    dependencies: [dep_m],
    install: false,
)
test('render_start_scale_default', test_render_start_default)
# Uniform-location cache (src/ncz_render.c): one glGetUniformLocation per
# (program, name) pair instead of one per draw, keyed by program AND name,
# invalidated on relink and on context loss. The GL query is a hook, so the
# test drives the cache with a counting fake and needs no context.
test_uniform_cache = executable(
    'test_uniform_cache',
    files(['tests/test_uniform_cache.c', 'src/ncz_render.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('uniform_location_cache', test_uniform_cache)
# Round-21 (BLACKHOLE-FP32): deterministic CPU-side precision gate for the
# fp32 linear sample accumulator that bh_capture_still picks when the FBO
# accepts GL_RGBA32F. The on-device fp32 selection itself is asserted at
# runtime via glCheckFramebufferStatus in gles3_blackhole.c.
test_blackhole_fp32_accum = executable(
    'test_blackhole_fp32_accum',
    files(['tests/test_blackhole_fp32_accum.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-fp32-accum-precision', test_blackhole_fp32_accum)
# blackhole randomize: seeded, in-envelope, class-gated rolls (10 000 each).
test_blackhole_randomize = executable(
    'test_blackhole_randomize',
    files(['tests/test_blackhole_randomize.c', 'src/blackhole_randomize.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-randomize-roll', test_blackhole_randomize)
test_bh_shuffle = executable('test_bh_shuffle', files('tests/test_bh_shuffle.c'))
test('blackhole-shuffle', test_bh_shuffle)
# Baked noise field (src/bh_noise_bake.c): the Black Hole shader's four-octave
# value-noise fbm is now baked once on the CPU into a tileable RGBA8 texture
# instead of being hashed per pixel. The test pins the properties the shader
# and the upload path depend on: determinism from the seed, exact tileability
# (GL_REPEAT must not show a seam), the fbm sum's mean and spread against the
# shader's gains, and argument validation.
test_bh_noise_bake = executable(
    'test_bh_noise_bake',
    files(['tests/test_bh_noise_bake.c', 'src/bh_noise_bake.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('bh-noise-bake', test_bh_noise_bake)

# Warm shader variant enumeration: the table of distinct fragment-source
# specializations and the define block generator that must match load().
test_bh_warm_variants = executable(
    'test_bh_warm_variants',
    files(['tests/test_bh_warm_variants.c', 'src/bh_warm_variants.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('bh-warm-variants', test_bh_warm_variants)

# The warm-cache command-line modes of the SDL harness (src/ncz_sdl_warm.h):
# --warm-cache keeps its old single-program meaning, and --warm-cache=all,
# =light, =lite and a scene list select the variants a warm-up pass compiles.
# Pure source reads of the variant table; no GPU and no window.
test_sdl_warm_args = executable(
    'test_sdl_warm_args',
    files(['tests/test_sdl_warm_args.c', 'src/bh_warm_variants.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('sdl-warm-args', test_sdl_warm_args)

# The warm-up fragment source (src/bh_warm_source.h): the defines block of a
# variant spliced in after the #version line of the shipped blackhole.frag. The
# bounds the splice depends on -- the line ends inside the file, the allocation
# cannot overflow -- and the splice itself, proved without a GPU. The shipped
# shader is read from the source tree, so the check also proves the file the
# saver ships.
test_bh_warm_source = executable(
    'test_bh_warm_source',
    files(['tests/test_bh_warm_source.c', 'src/bh_warm_variants.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('bh-warm-source', test_bh_warm_source,
     env: ['NCZ_SOURCE_ROOT=' + meson.project_source_root()])

# Async program state machine: the pending / ready / swap transitions the
# draw loop uses while a program compiles asynchronously, including the
# handle tracking and the failed-start / failed-link paths.
test_bh_async_program = executable(
    'test_bh_async_program',
    files(['tests/test_bh_async_program.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('bh-async-program', test_bh_async_program)

# blackhole bipolar jets: the four new jet options and the two new rolled
# fields (jet-beaming, jet-width) inside their envelope, over 5000 seeds.
test_blackhole_bipolar = executable(
    'test_blackhole_bipolar',
    files(['tests/test_blackhole_bipolar.c', 'src/blackhole_randomize.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test_blackhole_season = executable(
    'test_blackhole_season',
    files(['tests/test_blackhole_season.c', 'src/ncz_options.c']),
    include_directories: inc, c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m], install: false,
)
test('blackhole-season', test_blackhole_season,
    env: ['NCZ_BLACKHOLE_DATE=2026-10-31'])
test('blackhole-baked-noise', test_bh_noise_bake)
# Black Hole uniform specialization (src/bh_specialize.c) and capture layer
# (src/bh_capture.c + src/bh_capture_gl.c): pure logic plus counting-stub GL,
# no GPU needed.
test_bh_specialize = executable(
    'test_bh_specialize',
    files(['tests/test_bh_specialize.c', 'src/bh_specialize.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-specialize', test_bh_specialize)
test_bh_capture = executable(
    'test_bh_capture',
    files(['tests/test_bh_capture.c', 'src/bh_capture.c',
           'src/bh_capture_gl.c', 'src/bh_specialize.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-capture', test_bh_capture)
# Saver frame relay across a scene-rotation re-exec: ncz_relay_open() must
# reopen the same file (same pid) instead of replacing the inode the viewer
# already mapped. Plain POSIX (fork/execv/mmap); libGLESv2 is linked only to
# resolve the capture symbols, which this test never calls.
test_relay_reexec = executable(
    'relay_reexec_test',
    files(['tests/relay_reexec_test.c', 'src/ncz_saver_relay.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_glesv2, dep_m],
    install: false,
)
test('relay-reexec', test_relay_reexec, timeout: 30)
# blackhole cadence predicate / transition: the adaptive-quality controller
# must classify a frame's inter-draw dt against the ACTIVE feed budget
# (warm-15, capped-30, capped-60), not just the panel refresh. This test
# exercises the production predicate ncz_feed_adapt_classify() (in
# ncz_feed_render_fps.c) and the budget accessor / change flag in
# ncz_time_offset.c, plus the warm-transition rebase the BH saver applies in
# bh_pace(). The test stub for __real_clock_gettime is local to the test
# source (the host-side --wrap is in scope for the on-host harness, not here).
test_blackhole_cadence = executable(
    'test_blackhole_cadence',
    files(['tests/test_blackhole_cadence.c',
           'src/ncz_feed_render_fps.c',
           'src/ncz_time_offset.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-cadence', test_blackhole_cadence)
# The tidal-disruption body path chosen per GPU class: Mali keeps the ellipsoids.
test_bh_tde_quality = executable(
    'test_bh_tde_quality',
    files(['tests/test_bh_tde_quality.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    install: false,
)
test('bh-tde-quality', test_bh_tde_quality)
if host_machine.system() != 'windows'
    test('bh-bg-build', executable('test_bh_bg_build',
         ['tests/test_bh_bg_build.c', 'src/bh_bg_build.c'], include_directories: inc,
         c_args: ['-UNDEBUG']), timeout: 120)
endif
if host_machine.system() == 'linux'
    test('bh-background-build', find_program('python3'),
         args: ['-m', 'pytest', '-q', files('tools/tests/test_bh_background_build.py')],
         env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()], depends: blackhole_exe,
         is_parallel: false, timeout: 600)
endif
test('bh-flight-names', executable('test_bh_flight_names',
     ['tests/test_bh_flight_names.c', 'src/ncz_options.c'], include_directories: inc, dependencies: dep_m,
     c_args: ['-UNDEBUG', '-D_GNU_SOURCE']))
test('bh-gpu-class', executable('test_bh_gpu_class', ['tests/test_bh_gpu_class.c'], include_directories: inc))
test('bh-engine', executable('test_bh_engine',
     ['tests/test_bh_engine.c'], include_directories: inc,
     c_args: ['-UNDEBUG']))
test('bh-voxel-pace', executable('test_bh_voxel_pace',
     ['tests/test_bh_voxel_pace.c'], include_directories: inc,
     dependencies: [dep_m], c_args: ['-UNDEBUG']))
test('bh-thermal-control', executable('test_bh_thermal_control',
     ['tests/test_bh_thermal_control.c', 'src/bh_thermal.c'], include_directories: inc,
     c_args: ['-UNDEBUG']))
if host_machine.system() == 'linux'
    subdir('tests/nvml-stub')
    test_bh_nvml = executable('test_bh_nvml',
        ['tests/test_bh_nvml.c', 'src/bh_thermal.c'], include_directories: inc,
        c_args: ['-UNDEBUG'],
        dependencies: meson.get_compiler('c').find_library('dl', required: false))
    nvml_env = ['LD_LIBRARY_PATH=' + meson.current_build_dir() / 'tests' / 'nvml-stub']
    test('bh-nvml', test_bh_nvml, env: nvml_env, depends: nvml_stub)
    test('bh-nvml-no-driver', test_bh_nvml, args: ['init-fails'], env: nvml_env, depends: nvml_stub)
endif
# The tidal-disruption particle model (design step A4.1): Lane-Emden body,
# Paczynski-Wiita precession, bound/unbound split, fallback index. This is the
# headless reference; bh-tde-gpu-gl below holds the vertex shader to it.
test_bh_tde_gpu = executable(
    'test_bh_tde_gpu',
    files(['tests/test_bh_tde_gpu.c', 'src/bh_tde_gpu.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DNCZ_TDE_GPU_NO_GL'],
    dependencies: [dep_m],
    install: false,
)
test('bh-tde-gpu', test_bh_tde_gpu, timeout: 180)
# The engine-facing wrapper (src/bh_tde_particles.c): the render=voxel scene's
# entry builds the prototype's default body, packs telemetry unchanged, and is
# a no-op without a GL program, so the default path renders as the base does.
test_bh_tde_particles = executable(
    'test_bh_tde_particles',
    files(['tests/test_bh_tde_particles.c', 'src/bh_tde_particles.c', 'src/bh_tde_gpu.c', 'src/bh_vox.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DNCZ_TDE_GPU_NO_GL', '-DNCZ_VOX_NO_GL'],
    dependencies: [dep_m],
    install: false,
)
test('bh-tde-particles', test_bh_tde_particles, timeout: 180)
# The transform-feedback pass: one GPU step against the CPU, 300 ping-pong
# passes, and one frame of the points program. Skips without EGL/GLES3.
test_bh_tde_gpu_gl = executable(
    'test_bh_tde_gpu_gl',
    files(['tests/test_bh_tde_gpu_gl.c', 'src/bh_tde_gpu.c',
           'src/bh_tde_particles.c', 'src/bh_voxel_scene.c', 'src/bh_voxel_points.c', 'src/bh_voxel_bursts.c',
           'src/bh_vox.c', 'src/bh_atlas.c']) + [bh_voxel_density],
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    link_args: ['-Wl,--wrap=malloc'],
    dependencies: [dep_egl, dep_glesv2, dep_m],
    install: false,
)
test('bh-tde-gpu-gl', test_bh_tde_gpu_gl, timeout: 180)
# The geodesic tables the cell renderer lenses with, against known light paths.
test('bh-voxel-lens', executable('test_bh_voxel_lens',
     files(['tests/test_bh_voxel_lens.c', 'src/bh_voxel_points.c', 'src/bh_voxel_bursts.c']),
     include_directories: inc, c_args: ['-D_GNU_SOURCE'],
     dependencies: [dep_egl, dep_glesv2, dep_m], install: false), timeout: 180)
# The cell renderer's jets, measured from rendered frames.
test('bh-voxel-jets', executable('test_bh_voxel_jets',
     files(['tests/test_bh_voxel_jets.c', 'src/bh_voxel_points.c', 'src/bh_voxel_bursts.c']) + [bh_voxel_density],
     include_directories: inc, c_args: ['-D_GNU_SOURCE'],
     dependencies: [dep_egl, dep_glesv2, dep_m], install: false), timeout: 600)
# The ray renderer's jets, measured from its own shader functions.
test('bh-ray-jets', executable('test_bh_ray_jets', files('tests/test_bh_ray_jets.c'),
     dependencies: [dep_egl, dep_glesv2, dep_m], install: false),
     args: [files('vendor/blackhole/blackhole.frag')], timeout: 600)
# The exotic binary scenes: orbits, camera, catalog entries, status line.
test('bh-exotic-binaries', executable('test_bh_exotic_binaries',
     files('tests/test_bh_exotic_binaries.c'), include_directories: inc,
     c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false))
test('bh-voxel-density', find_program('python3'),
     args: [files('tools/tests/test_bh_voxel_density.py')])
# The shared voxel grid (design step A4.2): bin, occupied cells, instance
# packing. The tidal-disruption debris is the first source.
test_bh_vox = executable(
    'test_bh_vox',
    files(['tests/test_bh_vox.c', 'src/bh_vox.c', 'src/bh_tde_gpu.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DNCZ_VOX_NO_GL', '-DNCZ_TDE_GPU_NO_GL'],
    dependencies: [dep_m],
    install: false,
)
test('bh-vox', test_bh_vox, timeout: 180)
# The instanced-cube draw: a packed grid into a depth-buffered framebuffer,
# plus the occlusion the flat squares did not have.
test_bh_vox_gl = executable(
    'test_bh_vox_gl',
    files(['tests/test_bh_vox_gl.c', 'src/bh_vox.c', 'src/bh_atlas.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_egl, dep_glesv2, dep_m],
    install: false,
)
test('bh-vox-gl', test_bh_vox_gl, timeout: 180)
# The shared tiled 2D atlas helper (src/bh_atlas.[ch]): the tile maths the
# magmasimplex 3D tier and the voxel splat fill both use.
test_bh_atlas = executable(
    'test_bh_atlas',
    files(['tests/test_bh_atlas.c', 'src/bh_atlas.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_egl, dep_glesv2, dep_m],
    install: false,
)
test('bh-atlas', test_bh_atlas, timeout: 180)
test('linux-relaunch-env', executable('test_linux_relaunch', 'tests/test_linux_relaunch.c',
     include_directories: inc))
# The probe camera: Kepler solve, periapsis timing, frame-rate independence.
test_blackhole_probe = executable(
    'test_blackhole_probe',
    files(['tests/test_blackhole_probe.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-probe', test_blackhole_probe)

# The opening camera (src/bh_framing.h, src/blackhole_director.h,
# src/gles3_harness.h): the shipped preset table, the shadow geometry against
# the telemetry formula, the furthest-ok solver, the live director camera over
# the approach window, and the harness floor. Pure C over the headers (no GL),
# so it runs as a host gate.
test_bh_framing = executable(
    'test_bh_framing',
    files(['tests/test_bh_framing.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-framing', test_bh_framing)
# The true-size galaxy dive: its path, units and words (src/bh_truescale.h).
test('blackhole-truescale', executable(
    'test_bh_truescale',
    files(['tests/test_bh_truescale.c']),
    include_directories: inc, dependencies: [dep_m], install: false))
# Its table of targets is generated; the header must match the data.
test('blackhole-dive-table', find_program('python3'),
    args: [files('tools/bh_dive_table.py'), '--check'])
# Light at a distance (src/bh_skyview.h) and the what-if rules of each object
# scene (src/bh_whatif.h, data/bh-whatif.tsv).
foreach name : ['skyview', 'whatif']
    test('bh-' + name, executable(
        'test_bh_' + name,
        files(['tests/test_bh_' + name + '.c']),
        include_directories: inc,
        dependencies: [dep_m],
        install: false,
    ))
endforeach
# The pulsar and magnetar scenes: clock, camera, flare and texts (no GL).
test_bh_compact = executable('test_bh_compact', files(['tests/test_bh_compact.c']),
    include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false)
test('blackhole-compact', test_bh_compact)
# The harness opening judge with the saver hook DEFINED (the companion to
# test_bh_framing.c, which runs with no hook): frame 1 is judged against the
# floor, a negative readout is neutral, and only frame 1 is judged.
test_bh_framing_hook = executable(
    'test_bh_framing_hook',
    files(['tests/test_bh_framing_hook.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-framing-hook', test_bh_framing_hook)

# Black Hole telemetry overlay: the layout and the text composition are pure C
# over floats and strings (no GL), so the corner anchors, the minimum glyph
# size at 720p/1080p/4K/render-scale 0.5, the omitted fields, the truncation
# and the hex seed are all covered here.
test_blackhole_overlay = executable(
    'test_blackhole_overlay',
    files(['tests/test_blackhole_overlay.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-telemetry-layout', test_blackhole_overlay)
# The selectable readout styles: formulas, clocks and layout, no GL.
test_bh_hud = executable(
    'test_bh_hud',
    files(['tests/test_bh_hud.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-hud', test_bh_hud)

# The black hole catalog export: the C tool writes catalog.json and
# strings.json from the compiled-in tables; tools tests check the counts,
# the fact links, null for unknown values, the C-string round trip, the
# byte-identical rerun and the orphan variant (exit 2). No GPU.
bh_catalog_export = executable(
    'bh_catalog_export',
    files('tools/bh_catalog_export.c'),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
bh_catalog_export_orphan = executable(
    'bh_catalog_export_orphan',
    files('tools/bh_catalog_export.c'),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-DBH_EXPORT_TEST_ORPHAN'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-catalog-export', find_program('python3'),
     args: [files('tests/test_bh_catalog_export.py'),
            bh_catalog_export, bh_catalog_export_orphan],
     env: ['NCZ_BH_CATALOG_EXPORT=' + bh_catalog_export.full_path(),
           'NCZ_BH_CATALOG_EXPORT_ORPHAN=' + bh_catalog_export_orphan.full_path()],
     timeout: 120,
     is_parallel: false)

# The Xcode String Catalog generator: merges the export's strings.json with
# the UI chrome keys into Localizable.xcstrings (sorted keys, sourceLanguage
# en, version 1.0); a key in both inputs exits 2.
if fs.exists('tools/tests/test_bh_xcstrings_gen.py')
    test('blackhole-xcstrings', find_program('python3'),
         args: [files('tools/tests/test_bh_xcstrings_gen.py')],
         env: ['NCZ_BH_CATALOG_EXPORT=' + bh_catalog_export.full_path()],
         timeout: 120,
         is_parallel: false)
else
    message('not in this tree, test skipped: tools/tests/test_bh_xcstrings_gen.py')
endif

# Graphical Hive dashboard geometry, paging and motion without a GL context.
test_hive_hud = executable(
    'test_hive_hud',
    files(['tests/test_hive_hud.c', 'src/hive_hud.c', 'src/blackhole_overlay.c',
           'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('hive-hud-layout', test_hive_hud)

# Measure graphical pixel occupancy for two hours at four resolutions.
test_hive_burnin = executable(
    'test_hive_burnin',
    files(['tests/test_hive_burnin.c', 'src/hive_hud.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE', '-O3'],
    dependencies: [dep_m],
    install: false,
)
test('hive-burnin', test_hive_burnin, timeout: 300)

# Replay console updates and measure cell occupancy over two hours per fixture.
test_hive_console_frame = executable(
    'test_hive_console_frame',
    files(['tests/test_hive_console_frame.c', 'src/hive_bus.c', 'src/hive_hud.c',
           'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-O3'],
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
test('hive-console-frame', test_hive_console_frame)

# The hive data screen's read of the bus: field extraction, the host filter,
# the recent outcomes, no description ever surfaced, and clean
# failure on a malformed document or a dead bus.
test_hive_bus = executable(
    'test_hive_bus',
    files(['tests/test_hive_bus.c', 'src/hive_bus.c', 'src/hive_hud.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
test('hive-bus-parse', test_hive_bus)

# The headless capture: the same layout and the same compiled-in font the
# saver draws with, rasterized on the CPU with fixture data and written as a
# PNG. Runs with no GPU.
test_hive_capture = executable(
    'test_hive_capture',
    files(['tests/test_hive_capture.c', 'src/hive_hud.c', 'src/blackhole_overlay.c',
           'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('hive-frame-capture', test_hive_capture,
     args: [join_paths(meson.current_build_dir(), 'hive-capture-1920x1080.png'),
            '1920', '1080'])
test('hive-frame-capture-small', test_hive_capture,
     args: [join_paths(meson.current_build_dir(), 'hive-capture-1366x768.png'),
            '1366', '768'])

# The overlay's pixels: toggle off reproduces the engine's frame byte for byte,
# toggle on may differ only inside the four corner rectangles the layout
# reserves (so the scene is provably untouched). CPU-side: it drives the
# shipped layout and the same rectangle test the GL pass is built on, so it
# runs on a machine with no GLES3 driver.
test_blackhole_overlay_render = executable(
    'test_blackhole_overlay_render',
    files(['tests/test_blackhole_overlay_render.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-telemetry-render', test_blackhole_overlay_render)

# Second screen data panel (docs/BLACKHOLE-DATA-SCREEN.md): the state file, the
# text composition and the CPU renderer are pure C, so five catalog objects, a
# portrait canvas, the standby sheet and a stale link are rendered headless.
test_blackhole_datapanel = executable(
    'test_blackhole_datapanel',
    files(['tests/test_blackhole_datapanel.c', 'src/blackhole_datapanel.c', 'src/blackhole_factengine.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-datapanel', test_blackhole_datapanel)

test_blackhole_factengine = executable(
    'test_blackhole_factengine',
    files(['tests/test_blackhole_factengine.c', 'src/blackhole_factengine.c', 'src/blackhole_datapanel.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-factengine', test_blackhole_factengine)
test('bh-mass-source', executable('test_bh_mass_source', 'tests/test_bh_mass_source.c',
     include_directories: inc, c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false))
test('blackhole-enrichment-generated', find_program('python3'),
     args: [files('tools/bh_enrichment_gen.py'), '--check'])
test('blackhole-enrichment-provenance', find_program('python3'),
     args: [files('tools/bh_catalog_validate.py')])
if pytest.found()
    test('blackhole-enrichment-validator', pytest,
         args: ['-q', files('tools/tests/test_bh_catalog_validate.py')])
endif
bh_datapanel_cli = executable(
    'bh_datapanel_cli',
    files(['tools/bh_datapanel_cli.c', 'src/blackhole_datapanel.c', 'src/blackhole_factengine.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-visual-data', find_program('python3'),
     args: [files('tools/bh_visual_check.py')])
if pytest.found()
    test('blackhole-visual-checker', pytest,
         args: ['-q', files('tools/tests/test_bh_visual_check.py')])
endif
test('blackhole-screens-generated', find_program('python3'),
     args: [files('tools/bh_screens_gen.py'), '--check'])
if pytest.found()
    test('blackhole-screens', pytest,
         args: ['-q', files('tools/tests/test_bh_screens_gen.py')])
endif
test('blackhole-illustrations-generated', find_program('python3'),
    args: [files('tools/bh_learn_gen.py'), '--check'])
if pytest.found()
    test('blackhole-illustrations', pytest,
        args: ['-q', files('tools/tests/test_bh_learn_gen.py')])
endif
if pytest.found()
    test('blackhole-cards', pytest,
        args: ['-q', files('tools/tests/test_bh_cards.py')])
endif
test('blackhole-datapanel-generated', find_program('python3'),
     args: [files('tools/bh_object_data_gen.py'), '--check'])

# The `telemetry` option itself: default on, CLI (--telemetry /
# --no-telemetry), environment, key file, precedence, and the two presets that
# turn it on. Drives the REAL option table through the shared parser on a
# temporary tree.
test_blackhole_telemetry_opt = executable(
    'test_blackhole_telemetry_opt',
    files(['tests/test_blackhole_telemetry_opt.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-telemetry-option', test_blackhole_telemetry_opt,
     args: [meson.project_source_root()])

test_blackhole_galaxy_stages = executable(
    'test_blackhole_galaxy_stages',
    files(['tests/test_blackhole_galaxy_stages.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-galaxy-stages', test_blackhole_galaxy_stages)

# The .scr display name ("NCZ Black Hole") that Screen Saver Settings shows
# comes from string resource 1; checks the .rc, package.sh and the PE reader
# without Windows or the cross toolchain.
if fs.exists('tests/test_windows_saver_name.py')
    test('windows-saver-name', find_program('python3'),
         args: [files('tests/test_windows_saver_name.py')])
endif

# The seed log header must compile with mingw (open() flags it lacks).
test('seed-log-portable', find_program('python3'),
     args: [files('tests/test_seed_log_portable.py')])

# The cinematic post options (hdr, bloom-mode, auto-exposure-mode, grade) and
# the agx tone-map value: all default to the pre-option path, four channels,
# and the `cinematic` preset that turns the chain on together.
test_blackhole_cinematic_post_opt = executable(
    'test_blackhole_cinematic_post_opt',
    files(['tests/test_blackhole_cinematic_post_opt.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-cinematic-post-option', test_blackhole_cinematic_post_opt,
     args: [meson.project_source_root()])

# The FB1640 cinematic-disk options: disk-blackbody, disk-core,
# photon-ring-glow, disk-noise-mode and disk-thickness-floor. All five default
# to the pre-option disk; the test drives the REAL table through the shared
# parser (default, key file, environment, command line) and the preset.
test_blackhole_disk_cine_opt = executable(
    'test_blackhole_disk_cine_opt',
    files(['tests/test_blackhole_disk_cine_opt.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('launcher-unlisted-scenes', find_program('python3'),
     args: [meson.project_source_root() / 'launcher/tests/test_unlisted_scenes.py'])
test('blackhole-disk-cine-option', test_blackhole_disk_cine_opt,
     args: [meson.project_source_root()])

# The `eht-look` option: off by default, the effective-beam precedence
# (explicit eht-beam > eht-look > sharp), the CSV/env/CLI channels, and the
# two named-hole presets shipping eht-beam=0. Drives the REAL option table
# and the pure bh_beam header.
test_blackhole_eht_look = executable(
    'test_blackhole_eht_look',
    files(['tests/test_blackhole_eht_look.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-eht-look-option', test_blackhole_eht_look,
     args: [meson.project_source_root()])

test_blackhole_objects = executable(
    'test_blackhole_objects',
    files(['tests/test_blackhole_objects.c', 'src/ncz_options.c',
           'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-named-objects', test_blackhole_objects,
     args: [meson.project_source_root()])

test_blackhole_caption_stack = executable(
    'test_blackhole_caption_stack',
    files(['tests/test_blackhole_caption_stack.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-caption-stack', test_blackhole_caption_stack)

if fs.exists('tests/test_windows_saver_plan.c')
    test_windows_saver_plan = executable(
        'test_windows_saver_plan',
        files(['tests/test_windows_saver_plan.c']),
        install: false,
    )
    test('windows-saver-plan', test_windows_saver_plan)
endif
test_update_manifest = executable('test_update_manifest',
    files('tests/test_update_manifest.c', 'src/bh_update_manifest.c', 'src/third_party/tweetnacl/tweetnacl.c'),
    include_directories: include_directories('src'), install: false)
test('update-manifest', find_program('python3'),
    args: [files('tests/test_update_manifest.py'), test_update_manifest])
if fs.exists('tests/test_windows_conf_rules.c')
    test('windows-conf-rules', executable('test_windows_conf_rules',
        files('tests/test_windows_conf_rules.c'), install: false,
        dependencies: meson.get_compiler('c').find_library('m', required: false)))
endif
if fs.exists('tests/test_windows_data_place.c')
    test('windows-data-place', executable('test_windows_data_place',
        files('tests/test_windows_data_place.c'), install: false))
endif

# The interactive window's view, gestures and controls (src/bh_app.h).
if fs.exists('src/bh_app.h') and fs.exists('tests/test_bh_app.c')
    test('bh-app', executable('test_bh_app', files('tests/test_bh_app.c'),
        include_directories: include_directories('src'),
        dependencies: meson.get_compiler('c').find_library('m', required: false), install: false))
endif

# Platform-neutral collection host library (ports/common): parses
# collection.conf, picks the next saver id, builds engine paths. Used by the
# generic Windows .scr and macOS saver views (docs/COLLECTION-CONFIG-FORMAT.md).
if fs.exists('ports/common/meson.build')
    subdir('ports/common')
endif

# The collection format doc must only cite repo paths that exist; the macOS
# port plan it once cited was withdrawn, so pin the citations.
if fs.exists('tools/tests/test_collection_format_doc.py')
    test('collection-format-doc', find_program('python3'),
         args: [files('tools/tests/test_collection_format_doc.py')])
endif

# The two Windows installers (machine-wide and per-user) come from one NSIS
# script; checks the flavors, the staged files, the launcher lookup order and
# the shared version, and compiles both when makensis is installed.
if fs.exists('tests/test_windows_installer.py')
    test('windows-installer', find_program('python3'),
         args: [files('tests/test_windows_installer.py')])
endif

# The Black Hole render-budget tables in src/gles3_blackhole.c, the shared
# data/blackhole-scene-cost.tsv table and the feed's fallback literals must
# agree; fails on any missing, extra or changed entry.
test('blackhole-render-budget-tables', find_program('python3'),
     args: [files('tests/test_blackhole_render_budget_tables.py')])

test('wayland-listener-slots', find_program('python3'),
     args: [files('tests/check_wl_listeners.py'), files('src/gles3_harness.c')])

test_blackhole_objects_gen = executable(
    'test_blackhole_objects_gen',
    files(['tests/test_blackhole_objects_gen.c', 'src/ncz_options.c',
           'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-generated-objects', test_blackhole_objects_gen,
     args: [meson.project_source_root()])

test_blackhole_facts = executable(
    'test_blackhole_facts',
    files(['tests/test_blackhole_facts.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-facts', test_blackhole_facts)

# The overlay drawn at drawable size after the harness upscales the scene:
# ownership state (drawn exactly once), text size set by the
# drawable and not by the render size, no overlaps at drawable size.
test_blackhole_overlay_native = executable(
    'test_blackhole_overlay_native',
    files(['tests/test_blackhole_overlay_native.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('blackhole-native-overlay', test_blackhole_overlay_native)

test('blackhole-bipolar-opts', test_blackhole_bipolar)
# magmasimplex goo: several distinct wax masses at 20/60/120/300 s and never
# fewer than two, over 240 seeded runs (the maintainer's blob gate).
test_magmasimplex_goo = executable(
    'test_magmasimplex_goo',
    files(['tests/test_magmasimplex_goo.c', 'src/magmasimplex_goo_sim.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('magmasimplex-goo-blob-gate', test_magmasimplex_goo, timeout: 120)
# magmasimplex randomize: 1000 seeded draws are reproducible, in range, use
# readable palettes and keep the blob gate at the drawn physics and speed.
test_magmasimplex_randomize = executable(
    'test_magmasimplex_randomize',
    files(['tests/test_magmasimplex_randomize.c', 'src/magmasimplex_goo_cfg.c', 'src/magmasimplex_goo_sim.c',
           'src/magmasimplex_palettes.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('magmasimplex-randomize', test_magmasimplex_randomize, timeout: 300)
# ncz_audio_bus: deterministic virtual beat, BPM range/drift, onset detector on
# synthetic kicks (within 40 ms, few false positives on noise), AGC, and the
# photosensitive limiter at 180 BPM full dynamics. Capture is a no-op here
# (built without NCZ_AUDIO_CAPTURE).
test_ncz_audio_bus = executable(
    'test_ncz_audio_bus',
    files(['tests/test_ncz_audio_bus.c', 'src/ncz_audio_bus.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
# magmasimplex variety: the light-show pattern parameters and the initial
# wax-body layout are reproducible for one seed and clearly different across
# seeds (the maintainer's repeat-layout complaint, 2026-10-05).
test_magmasimplex_variety = executable(
    'test_magmasimplex_variety',
    files(['tests/test_magmasimplex_variety.c', 'src/magmasimplex_goo_sim.c', 'src/magmasimplex_pattern.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
# magmasimplex opts: the refraction optics options (refraction bool / ior
# float) are exposed in the schema, out-of-range ior is rejected like any
# other float, and the clear-glass preset parses.
test_magmasimplex_opts = executable(
    'test_magmasimplex_opts',
    files(['tests/test_magmasimplex_opts.c',
           'src/gles3_magmasimplex.c',
           'src/bh_atlas.c',
           'src/ncz_options.c',
           'src/ncz_render.c',
           'src/magmasimplex_goo_cfg.c',
           'src/magmasimplex_goo_sim.c',
           'src/magmasimplex_pattern.c',
           'src/magmasimplex_palettes.c']),
    include_directories: inc,
    c_args: gles3_native_c_args + ['-DHACK_TABLE=magmasimplex_xscreensaver_function_table'],
    dependencies: [dep_m],
    install: false,
)
# magmasimplex dendrites: the dendrite option, the projector-mask-size mapping
# (0 = the new large default, clamping, the legacy small dish exact) and the
# resolve defaults, so no existing lamp preset changes.
test_magmasimplex_dendrites = executable(
    'test_magmasimplex_dendrites',
    files(['tests/test_magmasimplex_dendrites.c', 'src/magmasimplex_goo_cfg.c', 'src/magmasimplex_palettes.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('ncz-audio-bus', test_ncz_audio_bus, timeout: 180)
# audio map: every mapping stays inside [neutral, hi] over the whole signal x
# intensity space, intensity 0 and audio_on=0 give exactly neutral, monotone in
# the drive, and the 120 BPM motion gate (a synthetic half-second kick shows up
# in every mapping; with the layer off the same mapping is constant).
test_audio_map = executable(
    'test_audio_map',
    files(['tests/test_audio_map.c', 'src/ncz_audio_map.c', 'src/ncz_audio_bus.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('audio-map', test_audio_map, timeout: 120)
# audio layer: the no-audio fallback. audio-reactive=off creates no engine and
# uploads neutral values; audio-reactive=system without capture falls back
# quietly (one log line) and still reacts off the virtual beat.
test_audio_layer = executable(
    'test_audio_layer',
    files(['tests/test_audio_layer.c', 'tests/audio_gl_stubs.c',
           'src/ncz_audio_layer.c', 'src/ncz_audio_map.c',
           'src/ncz_audio_uniforms.c', 'src/ncz_audio_bus.c',
           'src/ncz_options.c', 'src/ncz_render.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
# The audio-layer test reads src/gles3_harness.c, the schema and the launcher
# from the tree. It is also spawned as `test_audio_layer child-off|child-system`
# in section 4, so the source root cannot ride in as argv[1] (the child would
# take it for a mode name and run the whole parent suite recursively). The test
# finds the tree itself, from the build dir and from NCZ_SOURCE_ROOT.
test('audio-layer', test_audio_layer,
     env: ['NCZ_SOURCE_ROOT=' + meson.project_source_root()],
     timeout: 120)
# audio-neutral: the audio-off proof for the eight opted-in savers. With the
# layer off (the default) and with intensity 0 every mapped factor is exactly
# its neutral value, through the same ncz_audio_map_value() path the savers
# use, while full depth does move it; and every shader that reads a bus signal
# gates it on u_ncz_audio_on. The shaders and drivers are read from the source
# tree, so a new audio term that forgets the gate fails here.
test_audio_neutral = executable(
    'test_audio_neutral',
    files(['tests/test_audio_neutral.c',
           'src/ncz_audio_layer.c', 'src/ncz_audio_map.c',
           'src/ncz_audio_bus.c', 'src/ncz_options.c']),
    include_directories: inc,
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
test('audio-neutral',
     test_audio_neutral,
     args: [meson.project_source_root()],
     timeout: 120)
# audio-phase: the speed mappings advance a phase, they never rescale
# absolute time. Ten simulated minutes at 60 Hz and at 144 Hz on the synthetic
# 120 BPM beat: the per-frame phase increment of every speed mapping stays in
# [0, (hi-1)*dt] and the effective animation time moves by [dt, hi*dt], while
# the old product form is shown to violate that bound at t = 600 s. Audio off,
# intensity 0 and a saver that does not opt in keep the phase at exactly 0.0,
# and the three shaders that read u_ncz_audio_phase gate it on
# u_ncz_audio_on.
test_audio_phase = executable(
    'test_audio_phase',
    files(['tests/test_audio_phase.c',
           'src/ncz_audio_layer.c', 'src/ncz_audio_map.c',
           'src/ncz_audio_bus.c', 'src/ncz_options.c']),
    include_directories: inc,
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
test('audio-phase',
     test_audio_phase,
     args: [meson.project_source_root()],
     timeout: 300)
# audio uniforms: the per-program location cache. A lookup for a program that
# does not fit may evict the oldest entry, but it must never hand back another
# program's locations: the upload always targets the program it was given
# (the recording GL stubs encode the program in the location).
test_audio_uniforms = executable(
    'test_audio_uniforms',
    files(['tests/test_audio_uniforms.c', 'tests/audio_gl_rec.c',
           'src/ncz_audio_layer.c', 'src/ncz_audio_map.c',
           'src/ncz_audio_uniforms.c', 'src/ncz_audio_bus.c',
           'src/ncz_options.c', 'src/ncz_render.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m, dependency('threads')],
    install: false,
)
test('audio-uniforms', test_audio_uniforms, timeout: 120)
# magmasimplex_beat: the per-mode adapter mapping is bounded (property test),
# dynamics=0 gives exactly zero drives, and the adapter is deterministic.
test_magmasimplex_beat = executable(
    'test_magmasimplex_beat',
    files(['tests/test_magmasimplex_beat.c', 'src/magmasimplex_beat.c', 'src/ncz_audio_bus.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('magmasimplex-beat-adapter', test_magmasimplex_beat, timeout: 180)
test('magmasimplex-dendrites', test_magmasimplex_dendrites, timeout: 60)
test('magmasimplex-variety', test_magmasimplex_variety, timeout: 120)
test('magmasimplex-opts', test_magmasimplex_opts,
     env: ['NCZ_SOURCE_ROOT=' + meson.project_source_root()],
     timeout: 60)
# Not a test: prints the simulation motion statistics for the real-lamp
# calibration table in docs/MAGMASIMPLEX-60S.md.
magmasimplex_calib = executable(
    'magmasimplex_calib',
    files(['tests/magmasimplex_calib.c', 'src/magmasimplex_goo_sim.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
# neonspacewar Melee: every ordered race pair resolves without NaN, each
# race wins a sane share, battles last 30-80 s on average, and 1000 director
# battles run with no back-to-back repeat.
test_nsw_melee = executable(
    'test_nsw_melee',
    files(['tests/test_nsw_melee.c', 'src/nsw_melee_sim.c', 'src/nsw_melee_camera.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('neonspacewar-melee-battles', test_nsw_melee, timeout: 300)
# megacity: the stateless logic (sun, weather, lightning caps, ships) over hours of scene time.
test_megacity = executable(
    'test_megacity',
    files(['tests/test_megacity.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('megacity-logic', test_megacity, timeout: 300)

# xshadertoy_opts: option parsing, randomize ranges, reproducibility,
# director continuity and phase integration; palette contrast constraints.
test_xst_core = executable(
    'test_xst_core',
    files(['tests/test_xst_core.c', 'src/xst_core.c', 'src/ncz_options.c']),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('xst-core', test_xst_core, timeout: 120)
test_xst_palettes = executable(
    'test_xst_palettes',
    files(['tests/test_xst_palettes.c']),
    include_directories: inc,
    dependencies: [dep_m],
    install: false,
)
test('xst-palettes', test_xst_palettes)
if not meson.is_cross_build()
    # options/xshadertoy_<id>.{tsv,json} and presets/*.json match the //@
    # directives and .conf scenes (tools/xshadertoy-gen-options.py writes them).
    test('xshadertoy-options-in-sync',
         find_program('python3'),
         args: [files('tools/xshadertoy-gen-options.py'), '--check',
                '--render', xshadertoy_render.full_path(), '--root', meson.project_source_root()],
         depends: xshadertoy_render, timeout: 120)
endif

# Leviathan randomize gate: many random (seed, option) draws render non-flat
# and keep the gate inside its luminance caps. Needs a GPU: exits 77 (skip)
# without one and on a software renderer.
test_leviathan_randomize = executable(
    'test_leviathan_randomize',
    files(['tests/test_leviathan_randomize.c']),
    dependencies: [dep_egl, dep_glesv2, dep_m],
    install: false,
)
test('leviathan-randomize', test_leviathan_randomize,
     args: [files('vendor/xshadertoy/glsl/leviathan.glsl'), '48', '0'], timeout: 120)
test('leviathan-randomize-rich', test_leviathan_randomize,
            args: [files('vendor/xshadertoy/glsl/leviathan.glsl'), '24', '2'], timeout: 120)

# Colour-surface contract: the harness must request a LINEAR (non-sRGB)
# window surface because the vendored shaders emit display-referred sRGB
# themselves.  See src/ncz_gl.h and tests/test_egl_colorspace.c.
test_egl_colorspace = executable(
    'test_egl_colorspace',
    files(['tests/test_egl_colorspace.c', 'src/ncz_gl.c']),
    include_directories: inc,
    dependencies: [dep_egl],
    install: false,
)
test('egl-colorspace', test_egl_colorspace)

# Blank-saver gate: the nine xshadertoy ports whose shaders leave .a at 0
# (bestill0-0..5-0, darktransit, noxfire, rigrekt) looked blank on a real
# layer-shell surface even though their RGB was correct, and noxfire also
# collapsed to near-black when its tunnel pinched shut.  Render them through
# the production wrapper (xshadertoy_render uses the same src/xst_core.c
# assembly as the screensaver) and assert opaque output (mean alpha 1.0) and
# a non-black frame (mean luma > 0.05) at t = 2/12/25 s.  The tool exits 77
# on a software renderer, so this is skipped where there is no GPU.
blank_savers = [
    'bestill0-0', 'bestill1-0', 'bestill2-0',
    'bestill3-0', 'bestill4-0', 'bestill5-0',
    'darktransit', 'noxfire', 'rigrekt',
]
foreach b : blank_savers
    test('blank-saver-' + b,
         xshadertoy_render,
         args: [
             meson.project_source_root() / 'vendor' / 'xshadertoy' / 'glsl' / (b + '.glsl'),
             '--out', meson.current_build_dir() / ('blank-' + b),
             '--size', '320x180',
             '--times', '2,12,25',
             '--gate',
         ],
         timeout: 300,
         is_parallel: false)
endforeach

if not meson.is_cross_build()
    # Smoke the in-house neongravity scene through the production render wrapper
    # (same src/xst_core.c assembly as the driver). It must compile, link and
    # render non-black with full alpha at early and steady-state times, without
    # a GL error -- the engine-level smoke for the neongravity supersession.
    # The tool exits 77 on a software renderer, so it is skipped where there is
    # no GPU; the cross-build guard keeps it off non-native build machines.
    test('neongravity-inhouse-smoke',
         xshadertoy_render,
         args: [
             meson.project_source_root() / 'vendor' / 'xshadertoy' / 'glsl' / 'neongravity.glsl',
             '--out', meson.current_build_dir() / 'neongravity-inhouse-smoke',
             '--size', '320x180',
             '--times', '2,20,60',
             '--gate',
         ],
         timeout: 300,
         is_parallel: false)
    test('blackhole-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                blackhole_exe, files('assets/screensaver-chooser/options/blackhole.tsv')])
    test('blackhole-preset-precedence',
         find_program('sh'),
         args: ['-c', 'cd "$1" && test "$($0 --preset=kerr --print-config | grep ^spin=)" = "spin=0.998" && test "$(NCZ_BLACKHOLE_SPIN=0.5 $0 --preset=kerr --print-config | grep ^spin=)" = "spin=0.5" && test "$(NCZ_BLACKHOLE_SPIN=0.5 $0 --preset=kerr --spin=0.7 --print-config | grep ^spin=)" = "spin=0.7" && test "$($0 --preset=nope --print-config 2>/dev/null | grep ^spin=)" = "spin=0"',
                blackhole_exe.full_path(), meson.project_source_root()])
    # Capture-vs-live parity (2026-11-14 investigation): SKIPs cleanly without
    # a display/GL, so it is green everywhere and proves parity where a session
    # exists (the NCZ_BLACKHOLE_T0/LONGCAP test hooks do the rest).
    test('blackhole-capture-live-parity',
         find_program('tests/test_bh_capture_live_parity.sh'),
         args: [blackhole_exe.full_path(), '1536x960'],
         timeout: 120,
         is_parallel: false)
    test('magmasimplex-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                magmasimplex_exe, files('assets/screensaver-chooser/options/magmasimplex.tsv')])
    # The JSON schema and the scenes (.json for the launcher, .conf for
    # --preset) are generated from the binary by one tool; they must match.
    test('magmasimplex-json-in-sync',
         find_program('python3'),
         args: [files('tools/magmasimplex-schema.py'), magmasimplex_exe.full_path(), '--check'],
         depends: magmasimplex_exe)
    test('magmasimplex-preset-precedence',
         find_program('sh'),
         args: ['-c', 'cd "$1" && test "$($0 --preset=classic-lamp --print-config | grep ^view=)" = "view=field" && test "$(NCZ_MAGMASIMPLEX_VIEW=show $0 --preset=classic-lamp --print-config | grep ^view=)" = "view=show" && test "$(NCZ_MAGMASIMPLEX_VIEW=show $0 --preset=classic-lamp --view=glass --print-config | grep ^view=)" = "view=glass"',
                magmasimplex_exe.full_path(), meson.project_source_root()])
    # The Flowerchild scenes were renamed on 2026-10-05; the old butterfly-* ids
    # are .conf aliases and must keep resolving (saved settings).
    test('magmasimplex-preset-aliases',
         find_program('sh'),
         args: ['-c', 'cd "$1" && test "$($0 --preset=butterfly-sunburst --print-config | grep ^palette=)" = "palette=show-yellow-red" && test "$($0 --preset=butterfly-sunburst --print-config | grep ^projector-mask=)" = "projector-mask=soft" && test "$($0 --preset=haight --print-config | grep ^palette=)" = "palette=show-yellow-red" && test "$($0 --preset=butterfly-fillmore --print-config | grep ^projector-mask=)" = "projector-mask=dish" && test "$($0 --preset=elevator --print-config | grep ^overlay=)" = "overlay=both"',
                magmasimplex_exe.full_path(), meson.project_source_root()])
    # Dendrites and projector-mask-size: parsing, precedence (preset < env <
    # CLI), a bad enum ignored, and the sentinel 0 kept raw for resolve.
    test('magmasimplex-dendrite-options',
         find_program('sh'),
         args: ['-c', 'cd "$1" && test "$($0 --preset=inkwell --print-config | grep ^dendrites=)" = "dendrites=ink" && test "$($0 --preset=veins --print-config | grep ^dendrites=)" = "dendrites=veins" && test "$($0 --preset=fillmore-small --print-config | grep ^projector-mask-size=)" = "projector-mask-size=0.47" && test "$($0 --preset=roundhouse --print-config | grep ^projector-mask-size=)" = "projector-mask-size=0.8" && test "$(NCZ_MAGMASIMPLEX_DENDRITES=veins $0 --preset=inkwell --print-config | grep ^dendrites=)" = "dendrites=veins" && test "$(NCZ_MAGMASIMPLEX_DENDRITES=veins $0 --preset=inkwell --dendrites=off --print-config | grep ^dendrites=)" = "dendrites=off" && test "$($0 --dendrites=bogus --print-config | grep ^dendrites=)" = "dendrites=off" && test "$($0 --projector-mask-size=1.5 --print-config | grep ^projector-mask-size=)" = "projector-mask-size=0"',
                magmasimplex_exe.full_path(), meson.project_source_root()])
    test('ephemeris-json-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema-json | diff -u "$1" -',
                ephemeris_exe, files('assets/screensaver-chooser/options/ephemeris.json')])
    test('ephemeris-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                ephemeris_exe, files('assets/screensaver-chooser/options/ephemeris.tsv')])
    test('megacity-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                megacity_exe, files('assets/screensaver-chooser/options/megacity.tsv')])
    test('neonspacewar-json-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema-json | diff -u "$1" -',
                neonspacewar_exe, files('assets/screensaver-chooser/options/neonspacewar.json')])
    test('neonspacewar-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                neonspacewar_exe, files('assets/screensaver-chooser/options/neonspacewar.tsv')])
    test('leviathan-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                leviathan_exe, files('assets/screensaver-chooser/options/xshadertoy_leviathan.tsv')])
    test('leviathan-schema-json-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | python3 "$1" xshadertoy_leviathan | diff -u "$2" -',
                leviathan_exe, files('tools/schema-tsv-to-json.py', 'assets/screensaver-chooser/options/xshadertoy_leviathan.json')])
    test('leviathan-preset-precedence',
         find_program('sh'),
         args: ['-c', 'cd "$1" && test "$($0 --preset=night-liner --print-config | grep ^palette=)" = "palette=sodium" && test "$(NCZ_LEVIATHAN_PALETTE=cool $0 --preset=night-liner --print-config | grep ^palette=)" = "palette=cool" && test "$(NCZ_LEVIATHAN_PALETTE=cool $0 --preset=night-liner --palette=white --print-config | grep ^palette=)" = "palette=white"',
                leviathan_exe.full_path(), meson.project_source_root()])
    test('common-render-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema-common | diff -u "$1" -',
                blackhole_exe, files('assets/screensaver-chooser/options/_render.tsv')])
    # cross-platform build-artifact gate. Validates the linkable shape (the
    # hack binaries, calibrator, idled, and libscreensaver.so when the plugin
    # is enabled) and the installable shape (the meson install tree).
    # Run-time is a couple of seconds; no live Wayland session required.
    # The gate takes the machine it should expect and whether the plugin was
    # asked for, so the same test is meaningful on the x86 tree and on the
    # arm64 packaging run.
    _bag_plugin = get_option('singularity-plugin').enabled() ? 'required' : 'skipped'
    test('build-artifact-gate',
         find_program('sh'),
         args: [files('tools/build-artifact-gate.sh'),
                meson.project_build_root(),
                '',
                _bag_plugin])
endif

# -----------------------------------------------------------------------
# Round 21 — fractasia: GPU fragment-shader screensaver implementing
# the Fractint catalogue coverage described in docs/fractasia/.
#
# One binary (`fractasia_gles3`), seven algorithm families
# (escape-time polynomial, Newton-Raphson, quaternion escape-time,
# strange-attractor basin, IFS/plasma/L-system, Lyapunov, Wolfram CA).
# Thirteen `--family` labels map onto the seven families. Driver
# compiles every family at init, picks one per cycle deterministically
# from --seed, and pushes the per-shader uniforms every frame.
#
# No Fractint source code, formulae, or assets are used. All algorithm
# implementations are textbook; see docs/fractasia/LICENSE-ANALYSIS.md.
# The .frag files are original to ncz-screensavers (Apache-2.0)
# and live under vendor/fractasia/glsl/.
# -----------------------------------------------------------------------

fractasia_exe = executable(
    'fractasia_gles3',
    files(common_gles3_sources + [
        'src/gles3_harness.c',
        'src/fractasia/gles3_fractasia.c',
        'src/fractasia/fractasia_data.c',
    ]) + gen_sources,
    include_directories: inc,
    dependencies: common_gles3_deps,
    c_args: gles3_native_c_args + [
        '-DHACK_TABLE=fractasia_xscreensaver_function_table',
        '-DFRACTASIA_VERSION="@0@"'.format(meson.project_version()),
    ] + ncz_audio_capture_c_args,
    install: ncz_ship_bins.contains('fractasia_gles3'),
    install_dir: ncz_libdir,
)

# Install the .frag files alongside the other shader resources when
# the binary is shipped (the shader loader resolves from
# /usr/share/ncz-screensavers/shaders/fractasia/ on install).
foreach fs_shader : fractasia_fragments
    if ncz_ship_bins.contains('fractasia_gles3')
        install_data(
            'vendor/fractasia/glsl/@0@.frag'.format(fs_shader),
            install_dir: shader_install_dir / 'fractasia',
            install_tag: 'runtime-shaders',
        )
    endif
endforeach

# Unit tests for the deterministic picker + RNG reproducibility are
# built against the data table (no GL needed).
test_fractasia_picker = executable(
    'test_fractasia_picker',
    files([
        'tests/fractasia/test_fractasia_picker.c',
        'src/fractasia/fractasia_data.c',
    ]),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('fractasia-picker-determinism', test_fractasia_picker)

# Palette generator: quality gate, determinism and diversity (no GL needed).
test_fractasia_palette = executable(
    'test_fractasia_palette',
    files([
        'tests/fractasia/test_fractasia_palette.c',
        'src/fractasia/fractasia_data.c',
    ]),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('fractasia-palette-generator', test_fractasia_palette)

# Cellular automaton stepping (no GL needed).
test_fractasia_ca = executable(
    'test_fractasia_ca',
    files([
        'tests/fractasia/test_fractasia_ca.c',
        'src/fractasia/fractasia_data.c',
    ]),
    include_directories: inc,
    c_args: ['-D_GNU_SOURCE'],
    dependencies: [dep_m],
    install: false,
)
test('fractasia-cellular-automaton', test_fractasia_ca)

# Smoke tester for the GPU path: opens surfaceless EGL, compiles each
# shader at a deterministic time, renders one frame, and dumps it as
# a PNG. The test asserts non-black coverage and non-NaN colours.
test_fractasia_smoke = executable(
    'test_fractasia_smoke',
    files([
        'tests/fractasia/test_fractasia_smoke.c',
        'src/fractasia/fractasia_data.c',
    ]),
    include_directories: inc,
    dependencies: common_gles3_deps + [dep_png],
    c_args: gles3_native_c_args + ['-D_GNU_SOURCE'],
    install: false,
)
test('fractasia-gpu-smoke',
     test_fractasia_smoke,
     timeout: 90,
     is_parallel: false,
     env: {
         'NCZ_FRACTASIA_GL': meson.project_source_root() /
                                   'vendor' / 'fractasia' / 'glsl',
         'NCZ_FRACTASIA_OUT': meson.project_build_root() /
                                   'fractasia-smoke',
     })
if not meson.is_cross_build()
    test('fractasia-schema-in-sync',
         find_program('sh'),
         args: ['-c', '"$0" --dump-schema | diff -u "$1" -',
                fractasia_exe, files('assets/screensaver-chooser/options/fractasia.tsv')])
endif

# -----------------------------------------------------------------------
# Shader-engine ports of the xscreensaver classics.  One source file per
# hack in src/classics_shader/, same xscreensaver_function_table symbol as
# the GL1 version exported.
# -----------------------------------------------------------------------
# gibson ships as datatowers (neutral catalog id); source and symbols keep the upstream name.
foreach cname : classics_shader_ported
    executable(
        classics_ids.get(cname, cname) + '_gles3',
        files(common_gles3_sources + [
            'src/gles3_harness.c',
            'src/classics_shader/cs_' + cname + '.c',
        ] + classics_shader_extras.get(cname, [])) + gen_sources,
        include_directories: inc,
        dependencies: common_gles3_deps,
        c_args: gles3_native_c_args + [
            '-DHACK_TABLE=@0@_xscreensaver_function_table'.format(cname),
        ],
        install: ncz_ship_bins.contains(classics_ids.get(cname, cname) + '_gles3'), install_dir: ncz_libdir,
    )
endforeach

infall_test = executable('test_bh_infall',
    ['tests/test_bh_infall.c', 'src/bh_infall.c', 'tests/legacy/bh_infall_legacy.c'],
    include_directories: include_directories('src', 'tests/legacy'), dependencies: dep_m)
test('blackhole-infall-physics', infall_test, timeout: 120)

feeding_test = executable('test_bh_feeding', 'tests/test_bh_feeding.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-feeding', feeding_test, timeout: 60)

scale_test = executable('test_bh_scale', 'tests/test_bh_scale.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-scale-reference', scale_test, timeout: 60)

jet_class_test = executable('test_bh_jet_class', 'tests/test_bh_jet_class.c',
    include_directories: include_directories('src'))
test('blackhole-jet-class', jet_class_test, timeout: 60)
companion_test = executable('test_bh_companion', 'tests/test_bh_companion.c',
    include_directories: include_directories('src'))
test('blackhole-companion', companion_test, timeout: 30)

infall_images_test = executable('test_bh_infall_images',
    ['tests/test_bh_infall_images.c', 'src/bh_infall.c'],
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-infall-images', infall_images_test, timeout: 120)

# take-home codes: base32 text with a GF(32) check symbol and the place and
# moment payloads.
bh_code_test = executable('test_bh_code',
    files(['tests/test_bh_code.c', 'src/bh_code.c']),
    include_directories: include_directories('src', 'tests'),
    dependencies: dep_m,
    c_args: ['-ffp-contract=off'])
test('blackhole-code', bh_code_test, timeout: 120)

# The scene registry: names, indexes and per-scene tables.
test('blackhole-scene-table', executable('test_bh_scene_table',
    files('tests/test_bh_scene_table.c'),
    include_directories: include_directories('src', 'tests'),
    dependencies: dep_m))

# Schwarzschild free-fall integrator and probe paths.
bh_geodesic_test = executable('test_bh_geodesic',
    files(['tests/test_bh_geodesic.c', 'src/bh_geodesic.c', 'src/bh_code.c']),
    include_directories: include_directories('src', 'tests'),
    dependencies: dep_m,
    c_args: ['-ffp-contract=off'])
test('blackhole-geodesic', bh_geodesic_test, timeout: 300)

bh_probe_golden_test = executable('test_bh_probe_golden',
    files(['tests/test_bh_probe_golden.c', 'src/bh_geodesic.c', 'src/bh_code.c']),
    include_directories: include_directories('src', 'tests'),
    dependencies: dep_m,
    c_args: ['-ffp-contract=off'])
test('blackhole-probe-golden', bh_probe_golden_test, timeout: 300,
     workdir: meson.project_source_root())

trajectory_test = executable('test_bh_trajectory', 'tests/test_bh_trajectory.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-trajectory', trajectory_test, timeout: 120)
flyphase_test = executable('test_bh_flyphase', 'tests/test_bh_flyphase.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-flyphase', flyphase_test, timeout: 30)
autotour_test = executable('test_bh_autotour', 'tests/test_bh_autotour.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-autotour', autotour_test, timeout: 180)
test('blackhole-maneuver', executable('test_bh_maneuver', 'tests/test_bh_maneuver.c',
  include_directories: include_directories('src'), dependencies: meson.get_compiler('c').find_library('m', required: false)))
kerr_test = executable('test_bh_kerr', 'tests/test_bh_kerr.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-kerr', kerr_test, timeout: 120)
kerr_auto_test = executable('test_bh_kerr_auto', 'tests/test_bh_kerr_auto.c',
    include_directories: include_directories('src'), dependencies: dep_m)
test('blackhole-kerr-auto', kerr_auto_test, timeout: 180)
test('blackhole-kerr-render', find_program('python3'),
    args: [files('tests/blackhole_kerr_render.py'), blackhole_exe, meson.current_build_dir()],
    timeout: 600)
# The flight camera pins the disk to +Z; the shader reads the normal from
# u_spin_axis, so classic and enhanced must see the disk in the same plane.
test('blackhole-flight-disk-frame', find_program('python3'),
    args: [files('tests/blackhole_flight_disk_frame.py'), blackhole_exe, meson.current_build_dir()],
    timeout: 600)


overlay_gl_test = executable('test_blackhole_overlay_gl',
    ['tests/test_blackhole_overlay_gl.c', 'src/blackhole_overlay.c', 'src/bho_glyphs.c'],
    include_directories: include_directories('src'),
    c_args: ['-DNCZ_GLES3_BUILD=1'], dependencies: [dep_egl, dep_glesv2, dep_m])
test('blackhole-overlay-gl', overlay_gl_test, timeout: 60,
    env: ['MESA_SHADER_CACHE_DISABLE=true'])
if bh_info_sources != []
    bh_infopage_test = executable('test_blackhole_infopage',
        files(['tests/test_blackhole_infopage.c', 'src/blackhole_infopage.c', 'src/blackhole_datapanel.c',
               'src/blackhole_factengine.c', 'src/bho_glyphs.c']),
        include_directories: inc,
        dependencies: [dep_m, dependency('threads')] + bh_info_deps,
    )
    test('blackhole-infopage', bh_infopage_test,
         env: ['NCZ_BLACKHOLE_LEARN_DIR=' + meson.project_source_root() / 'apple/Resources/learn'],
         timeout: 600)
endif
test('blackhole-info-generated', find_program('python3'),
     args: [files('tools/bh_info_gen.py'), '--check'])

datapanel_gl_test = executable('test_blackhole_datapanel_gl',
    ['tests/test_blackhole_datapanel_gl.c', 'src/blackhole_datapanel.c', 'src/blackhole_factengine.c', 'src/blackhole_datapanel_gl.c', 'src/bho_glyphs.c'],
    include_directories: include_directories('src'),
    c_args: ['-DNCZ_GLES3_BUILD=1', '-D_GNU_SOURCE'], dependencies: [dep_egl, dep_glesv2, dep_m])
test('blackhole-datapanel-gl', datapanel_gl_test, timeout: 60,
    env: ['MESA_SHADER_CACHE_DISABLE=true'])
# Every shipped hyprsaver shader compiles as the savers prepare it.
hyprsaver_shader_args = []
foreach s : hyprsaver_shaders
    hyprsaver_shader_args += [hyprsaver_audio_hacks.contains(s) ? s + ':audio' : s]
endforeach
test('hyprsaver-shaders',
    executable('test_hyprsaver_shaders', 'tests/test_hyprsaver_shaders.c',
        include_directories: include_directories('src'), dependencies: [dep_egl, dep_glesv2]),
    args: [meson.project_source_root() / 'vendor/hyprsaver/shaders'] + hyprsaver_shader_args,
    env: ['LIBGL_ALWAYS_SOFTWARE=1'], timeout: 300)

framebuffer_test = executable('test_bh_framebuffer', 'tests/test_bh_framebuffer.c',
    include_directories: include_directories('src'), dependencies: [dep_egl, dep_glesv2, dep_m])
test('blackhole-framebuffer', framebuffer_test,
    args: [meson.project_source_root() / 'vendor/blackhole/blackhole.frag'],
    env: ['LIBGL_ALWAYS_SOFTWARE=1'], timeout: 900)
if pytest.found()
    test('blackhole-shader-egl', pytest,
        args: ['-q', files('tools/tests/test_blackhole_shader_egl.py')],
        env: ['MESA_SHADER_CACHE_DISABLE=true', 'LIBGL_ALWAYS_SOFTWARE=1'], timeout: 180)
    test('blackhole-round2-capture', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-round2-captures',
               files('tools/tests/test_blackhole_round2_capture.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path(),
              'NCZ_PRESET_DIR=' + meson.project_source_root() / 'assets/screensaver-chooser/options/presets/blackhole'],
        depends: blackhole_exe, timeout: 600)
    test('blackhole-readout-parity', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-parity',
               files('tools/tests/test_blackhole_readout_parity.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 1500)
    bh_draw_guard = shared_library('bh_draw_guard', 'tests/bh_draw_guard.c',
        dependencies: [dep_glesv2, meson.get_compiler('c').find_library('dl', required: false)])
    test('blackhole-voxel', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-voxel-captures',
               files('tools/tests/test_blackhole_voxel.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path(),
              'NCZ_BH_DRAW_GUARD=' + bh_draw_guard.full_path()],
        depends: [blackhole_exe, bh_draw_guard], timeout: 900, is_parallel: false)
    test('blackhole-scene-fixes', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-scene-fixes',
               files('tools/tests/test_bh_scene_fixes.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 900, is_parallel: false)
    # Auto on weak integrated graphics: cells only, no ray marcher build, named engines win.
    # No path compiles the ray marcher in the process that draws.
    test('blackhole-ray-gate', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-ray-gate',
               files('tools/tests/test_bh_ray_gate.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 900, is_parallel: false)
    test('blackhole-shuffle-engine', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-shuffle',
               files('tools/tests/test_bh_shuffle.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 400)
    test('blackhole-weak-igpu', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-weak-igpu',
               files('tools/tests/test_bh_weak_igpu.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 300, is_parallel: false)
    # Every palette draws its disk in both engines, also in front of the hole.
    test('blackhole-palettes', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-palettes',
               files('tools/tests/test_bh_palettes.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 900, is_parallel: false)
    test('blackhole-lock-limits', pytest,
        args: ['-q', '--basetemp', meson.current_build_dir() / 'bh-lock-limits',
               files('tools/tests/test_blackhole_lock_limits.py')],
        env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
        depends: blackhole_exe, timeout: 300, is_parallel: false)
endif

if pytest.found()
  test('blackhole-pass2-glsl', pytest,
       args: ['-q', files('tools/tests/test_blackhole_pass2.py')], timeout: 120)
endif
test('blackhole-flyby-captures', find_program('python3'),
     args: [files('tools/bh-parity/render.py'), '--binary', blackhole_exe.full_path(),
            '--out', meson.current_build_dir() / 'bh-parity-regression', '--flybys-only'],
     timeout: 600, is_parallel: false)

if pytest.found()
  test('blackhole-shutdown', pytest,
       args: ['-q', files('tools/tests/test_blackhole_shutdown.py')], timeout: 60)
endif

if pytest.found()
  test('blackhole-pass3-fixtures', pytest,
       args: ['-q', '-s', files('tools/tests/test_blackhole_pass3.py'), files('tools/tests/test_blackhole_capture_ramp.py')],
       env: ['MESA_SHADER_CACHE_DISABLE=true'], timeout: 120)
endif

# Integrated camera bounds, deterministic stepping, aberration and iris.
test_blackhole_flight = executable('test_blackhole_flight',
  'tests/test_blackhole_flight.c', include_directories: include_directories('src'),
  dependencies: [cc.find_library('m', required: true)])
test('blackhole-flight', test_blackhole_flight, timeout: 120)

if pytest.found()
  test('blackhole-flight-glsl', pytest, args: ['-q', files('tools/tests/test_blackhole_flight.py')],
       env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()], timeout: 120)
endif

# PASS 6: shared mass/galaxy laws and production sky bake readbacks.
test_blackhole_pass6 = executable('test_blackhole_pass6',
    files('tests/test_blackhole_pass6.c'), include_directories: inc,
    c_args: ['-D_GNU_SOURCE'], dependencies: [dep_m], install: false)
test('blackhole-pass6-laws', test_blackhole_pass6)
if pytest.found()
  test('blackhole-pass6-glsl', pytest,
    args: ['-q', '-s', files('tools/tests/test_blackhole_pass6.py')], timeout: 120)
  test('blackhole-galaxy-slab', pytest,
    args: ['-q', files('tools/tests/test_blackhole_galaxy_slab.py')])
  test('blackhole-zoom-nucleus', pytest,
    args: ['-q', files('tools/tests/test_blackhole_zoom_nucleus.py')],
    env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
    depends: [blackhole_exe], timeout: 900, is_parallel: false)
  test('blackhole-record-picture', pytest,
    args: ['-q', files('tools/tests/test_blackhole_record_picture.py')],
    env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
    depends: [blackhole_exe], timeout: 900, is_parallel: false)
  test('blackhole-zoom-mode', find_program('python3'),
    args: ['-m', 'pytest', '-q', files('tools/tests/test_blackhole_zoom_mode.py')],
    env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
    depends: blackhole_exe,
    timeout: 600)
test('blackhole-zoom-motion', pytest,
    args: ['-q', '-s', files('tools/tests/test_blackhole_zoom_motion.py')],
    env: ['NCZ_BH_TEST_BINARY=' + blackhole_exe.full_path()],
    depends: [blackhole_exe], timeout: 900, is_parallel: false)
endif

if pytest.found()
  test('blackhole-pass7-glsl', pytest,
    args: ['-q', '-s', files('tools/tests/test_blackhole_pass7.py')], timeout: 120)
endif

foreach name : ['blackhole_physics', 'blackhole_readback']
  test(name, executable('test_' + name, 'tests/test_' + name + '.c',
       include_directories: inc, dependencies: [dep_m]))
endforeach

test('blackhole-flyby-axis', executable('test_blackhole_axis',
  'tests/test_blackhole_axis.c', include_directories: include_directories('src')))

# F2 shader cross-compile gate: enumerates the Black Hole runtime GLSL variant
# space, dumps every assembled stage headless, cross-compiles each stage
# glslangValidator -> SPIR-V -> spirv-cross -> MSL for macOS and iOS, and fails
# on any translation failure.  Skips (exit 77) when glslangValidator or
# spirv-cross is not installed; Debian packages: glslang-tools spirv-cross.
# Generated dumps/SPIR-V/MSL go to a temp dir created by the gate, never to
# the source tree.
shader_xc_test = find_program('python3')
test('shader-xc', shader_xc_test,
     args: [files('tools/shader-xc/xc_gate.py')],
     env: ['MESON_BUILD_DIR=' + meson.current_build_dir()],
     timeout: 900, is_parallel: false)

if pytest.found()
  test('shader-xc-gate', pytest,
       args: ['-q', files('tools/tests/test_shader_xc_gate.py')], timeout: 120)
else
  # Where pytest is absent, run the gate's pure-Python policy selftest so
  # the allowlist contract stays checked even without the pytest suite.
  test('shader-xc-selftest', shader_xc_test,
       args: [files('tools/shader-xc/xc_gate.py'), '--selftest'],
       timeout: 60, is_parallel: false)
endif

if pytest.found()
    test('blackhole-disk-structure-fixes', pytest,
         args: ['-q', files('tools/tests/test_blackhole_disk_structure_fixes.py')],
         timeout: 120)
    test('blackhole-folded-disks', pytest,
         args: ['-q', files('tools/tests/test_blackhole_folded_disks.py')],
         env: ['LIBGL_ALWAYS_SOFTWARE=1'], timeout: 180)
endif

# Tests draw the ray marcher they compile themselves; the builder process is
# covered by bh-bg-build and blackhole-ray-gate, which switch this back on.
add_test_setup('default', env: ['NCZ_BLACKHOLE_BACKGROUND=off'], is_default: true)
