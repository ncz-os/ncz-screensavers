# Platform-neutral collection host support (ports/common/ncz_collection_config.*).
# Parses collection.conf, picks the next saver id (sequential or seeded
# shuffle, broken/suspect ids skipped for random pools) and builds engine
# paths. Used by the generic Windows .scr and macOS saver views; the platform
# shells stay small because every saver is its own engine executable
# (docs/COLLECTION-CONFIG-FORMAT.md). Plain C11, no platform headers.
ncz_collection_config_src = files('ncz_collection_config.c')

ncz_collection_config = static_library(
    'ncz_collection_config',
    ncz_collection_config_src,
    include_directories: include_directories('.'),
    install: false,
)

# Hermetic test: sequence, shuffle determinism with a seed, broken-pool skip
# rules, empty-list fallback to blackhole_gles3, malformed lines, path
# building. No engine, no display, no platform API.
test_collection_config = executable(
    'test_collection_config',
    files('ncz_collection_config.c', '../../tests/test_collection_config.c'),
    install: false,
)
test('collection-config', test_collection_config)