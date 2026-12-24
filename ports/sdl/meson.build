cc = meson.get_compiler('c')
deps = [dependency('sdl3', version: '>=3.2.0'), cc.find_library('m', required: false)]
c_flags = [
    '-DNCZ_SDL=1', '-DNCZ_GLES3_BUILD=1', '-DUSE_GL',
    '-DEGL_NO_PLATFORM_SPECIFIC_TYPES',
    '-DNCZ_VERSION="@0@"'.format(meson.project_version()),
]
bh_version = run_command(find_program('../../ports/bh-version.sh'), check: true).stdout().strip()
c_flags += '-DBLACKHOLE_VERSION="' + bh_version + '"'
png = dependency('libpng', method: 'pkg-config', required: false)
if png.found()
    deps += png
else
    c_flags += '-DNCZ_NO_PNG'
endif

angle_includedir = meson.get_external_property('angle_includedir', '')
if angle_includedir != ''
    c_flags += '-I' + angle_includedir
endif
angle_libraries = meson.get_external_property('angle_libraries', [])
if angle_libraries.length() == 0
    deps += [dependency('egl'), dependency('glesv2')]
endif

src = '../../src'
mac_src = []
mac_link = []
mac_min = []
if host_machine.system() == 'darwin'
    add_languages('objc', native: false, required: true)
    mac_src = [src / 'bh_settings_mac.m', src / 'bh_idle_mac.m', src / 'bh_thermal_mac.m']
    # Without it the compiler targets the macOS of the build machine.
    mac_min = ['-mmacosx-version-min=' + import('fs').read('../macos/min-macos').strip()]
    c_flags += mac_min + ['-Werror=unguarded-availability-new']
    mac_link = mac_min + ['-framework', 'Cocoa', '-framework', 'ServiceManagement', '-framework', 'Security']
endif
bh_voxel_density = custom_target('bh-voxel-disk-density',
    input: '../../vendor/blackhole/blackhole.frag',
    output: 'bh_voxel_disk_density.h',
    command: [find_program('python3', native: true), files('../../tools/bh_voxel_density.py'),
              '@INPUT@', '@OUTPUT@'])
sdl_common = files(
    src / 'gles3_harness_sdl.c', src / 'blackhole_about.c',
    src / 'ncz_platform_portable.c', src / 'ncz_hack_shim.c',
    src / 'ncz_gl.c', src / 'ncz_options.c', src / 'ncz_render.c',
    src / 'ncz_harness_cfg.c', src / 'ncz_saver_relay.c', src / 'ncz_gpu_tier.c', src / 'ncz_feed_render_fps.c',
    src / 'ncz_audio_bus.c', src / 'ncz_audio_map.c',
    src / 'ncz_audio_layer.c', src / 'ncz_audio_uniforms.c',
    src / 'blackhole_overlay.c', src / 'bho_glyphs.c',
)
foreach file : mac_src
    sdl_common += files(file)
endforeach
sdl_link = angle_libraries + (host_machine.system() == 'darwin' ?
    ['-lobjc', '-framework', 'ApplicationServices'] + mac_link : [])
blackhole = executable('blackhole_gles3', sdl_common + [
    src / 'gles3_blackhole.c', src / 'bh_infall.c', src / 'bh_noise_bake.c',
    src / 'bh_thermal.c', src / 'bh_voxel_scene.c', src / 'bh_voxel_points.c', src / 'bh_vox.c', src / 'bh_atlas.c',
    src / 'bh_tde_gpu.c', src / 'bh_tde_particles.c',
    src / 'bh_specialize.c', src / 'bh_capture.c', src / 'bh_capture_gl.c',
    src / 'blackhole_randomize.c', src / 'blackhole_splash.c',
    src / 'blackhole_datapanel.c', src / 'blackhole_factengine.c', src / 'blackhole_datapanel_gl.c',
] + [bh_voxel_density], include_directories: include_directories('../../include', src),
   dependencies: deps, c_args: c_flags + ['-DHACK_TABLE=blackhole_xscreensaver_function_table'],
   objc_args: c_flags + ['-fobjc-arc'], link_args: sdl_link,
   win_subsystem: 'windows', install: true)

if meson.version().version_compare('>=1.10.0')
    configure_file(input: '../../vendor/blackhole/blackhole.frag', output: '@PLAINNAME@',
        copy: true, build_subdir: 'shaders', install_dir: get_option('bindir') / 'shaders')

    presets = '../../assets/screensaver-chooser/options/presets/blackhole'
    preset_names = run_command(find_program('python3', native: true), '-c',
        'import pathlib,sys; print("\\n".join(sorted(p.name for p in pathlib.Path(sys.argv[1]).glob("*.conf"))))',
        meson.current_source_dir() / presets, check: true).stdout().strip().split('\n')
    foreach name : preset_names
        configure_file(input: presets / name, output: name, copy: true,
            build_subdir: 'presets/blackhole', install_dir: get_option('bindir') / 'presets/blackhole')
    endforeach
else
    error('The SDL build needs Meson 1.10 or later to place assets beside the executable')
endif

if not meson.is_cross_build()
    test('sdl-packaged-config', find_program('python3'),
         args: [files('../../tests/sdl_config.py'), blackhole])
    if host_machine.system() == 'darwin'
        test('sdl-settings-mac', blackhole,
             args: ['--settings-selftest=' + meson.current_build_dir() / 'settings-selftest.conf'])
        min_check = find_program('../macos/check-min-macos.sh')
        test('sdl-min-macos', min_check, args: ['--min', mac_min[0].split('=')[1], blackhole])
        test('sdl-min-macos-check', find_program('python3'),
             args: [files('../../tests/test_macos_min.py'), min_check])
        test('sdl-macos-site', find_program('python3'),
             args: [files('../../tests/test_macos_site.py'), meson.current_source_dir() / '../macos'])
    endif
    test('sdl-about', find_program('python3'),
         args: [files('../../tests/sdl_about.py'), blackhole,
                files('../../ports/bh-version.sh')])
endif

if get_option('sdl-collection')
    subdir('collection')
endif
