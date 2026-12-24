# The Black Hole executable and its package assets are defined by the parent.
# Other drivers use the same SDL harness and their native table symbols.
root = '../../..'
flags = c_flags
if host_machine.system() != 'windows'
    flags += ['-D_GNU_SOURCE', '-DHAVE_UNISTD_H=1', '-DGETTIMEOFDAY_TWO_ARGS=1']
endif
audio_flags = get_option('magma-audio') ? ['-DNCZ_AUDIO_CAPTURE'] : []
rows = []
foreach stem : hyprsaver_shaders
    symbol = 'hyprsaver_' + hyprsaver_ids.get(stem, stem)
    rows += [{
        'bin': symbol + '_gles3', 'symbol': symbol,
        'sources': ['gles3_hyprsaver.c'],
        'flags': ['-DSHADER_FILE="@0@.frag"'.format(stem), '-DHACK_PREFIX=' + symbol] +
                 (hyprsaver_audio_hacks.contains(stem) ? ['-DNCZ_AUDIO_OPTIN=1'] + audio_flags : []),
        'shaders': ['vendor/hyprsaver/shaders/' + stem + '.frag'],
        'shader_dir': 'hyprsaver',
    }]
endforeach
foreach stem : xshadertoy_shaders
    symbol = 'xshadertoy_' + stem.replace('-', '_')
    rows += [{
        'bin': 'xshadertoy_' + stem + '_gles3', 'symbol': symbol,
        'sources': ['gles3_xshadertoy.c', 'xst_core.c'],
        'flags': ['-DSHADER_FILE="@0@.glsl"'.format(stem),
                  '-DHACK_PREFIX=xshadertoy_' + stem, '-DHACK_PREFIX_ID=' + symbol] +
                 (xshadertoy_audio_hacks.contains(stem) ?
                   ['-DNCZ_AUDIO_OPTIN=1', '-DNCZ_AUDIO_CHANNEL'] + audio_flags : []),
        'shaders': ['vendor/xshadertoy/glsl/' + stem + '.glsl'],
        'shader_dir': 'xshadertoy',
    }]
endforeach
foreach stem : classics_shader_ported
    extra = []
    foreach file : classics_shader_extras.get(stem, [])
        extra += [file.substring(4)]
    endforeach
    rows += [{
        'bin': classics_ids.get(stem, stem) + '_gles3', 'symbol': stem,
        'sources': ['classics_shader/cs_' + stem + '.c'] + extra,
    }]
endforeach
foreach stem : ['hypertorus', 'klein', 'projectiveplane']
    rows += [{
        'bin': stem + '_gles3', 'symbol': stem,
        'sources': [stem + '.c', 'glsl-utils.c'],
        'flags': ['-DHAVE_JWZGLES', '-DHAVE_GLSL', '-DSTANDALONE'],
    }]
endforeach

foreach family, item : {
    'fractasia': {
        'sources': ['fractasia/gles3_fractasia.c', 'fractasia/fractasia_data.c'],
        'flags': ['-DFRACTASIA_VERSION="@0@"'.format(meson.project_version())],
        'shader_src': 'vendor/fractasia/glsl',
        'fragments': fractasia_fragments,
    },
    'magmasimplex': {
        'sources': ['gles3_magmasimplex.c', 'bh_atlas.c', 'magmasimplex_goo.c',
                    'magmasimplex_goo_cfg.c', 'magmasimplex_goo_sim.c',
                    'magmasimplex_pattern.c', 'magmasimplex_palettes.c', 'magmasimplex_beat.c'],
        'flags': [],
        'shader_src': 'vendor/magmasimplex',
        'fragments': ['magmasimplex', 'sim3d_atlas'] + magmasimplex_fragments,
    },
}
    shaders = []
    foreach stem : item['fragments']
        shaders += [item['shader_src'] / (stem + '.frag')]
    endforeach
    rows += [{
        'bin': family + '_gles3', 'symbol': family, 'sources': item['sources'],
        'flags': item['flags'] + audio_flags, 'shaders': shaders, 'shader_dir': family,
    }]
endforeach

built = ['blackhole_gles3']
foreach row : rows
    name = row['bin']
    if not ncz_ship_bins.contains(name)
        continue
    endif
    driver_sources = []
    foreach file : row['sources']
        driver_sources += files(root / 'src' / file)
    endforeach
    foreach shader : row.get('shaders', [])
        shader_dir = 'shaders' / row['shader_dir']
        configure_file(input: root / shader, output: '@PLAINNAME@',
            copy: true, build_subdir: shader_dir,
            install_dir: get_option('bindir') / shader_dir)
    endforeach
    target_flags = flags + ['-DHACK_TABLE=' + row['symbol'] + '_xscreensaver_function_table']
    executable(name, sdl_common + driver_sources,
        include_directories: include_directories(root / 'include', root / 'src'),
        dependencies: deps, c_args: target_flags + row.get('flags', []),
        objc_args: flags + ['-fobjc-arc'],
        link_args: sdl_link,
        win_subsystem: 'windows', install: true)
    built += [name]
endforeach
foreach name : ncz_ship_bins
    if not built.contains(name)
        error('Missing SDL collection target ' + name)
    endif
endforeach

configure_file(input: root / 'vendor/xshadertoy/glsl/xst_common.glsl',
    output: '@PLAINNAME@', copy: true, build_subdir: 'shaders/xshadertoy',
    install_dir: get_option('bindir') / 'shaders/xshadertoy')
