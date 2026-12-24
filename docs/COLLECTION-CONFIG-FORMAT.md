# Collection config format (collection.conf)

This is the plain-text file the generic screensaver hosts read to choose
which saver engine to launch. Every saver ships as its own engine executable
(see `ports/sdl`), so the platform-neutral host code in
`ports/common/ncz_collection_config.*` only has to do three things:

1. parse the collection config,
2. pick the next saver id (sequential order or a seeded shuffle),
3. build the engine path `<install_dir>/engines/<id>[.exe]`.

The Windows `.scr` host (`ports/windows/saver_stub.c`) and the macOS saver
view both link this library; neither re-implements parsing or picking.

## File format

One `key = value` per line. Lines starting with `#` are comments; blank lines
are ignored. Keys:

| key | meaning | default |
| --- | --- | --- |
| `rotation_seconds` | seconds between rotations; must be 5..86400 | 600 |
| `shuffle` | `1` shuffles the pool, `0` walks the list in order | 0 |
| `shuffle_seed` | seed for the shuffle RNG; the host advances it as it picks | none |
| `saver` | exactly one id per line, optional trailing `enabled`/`disabled` token | enabled |

Example:

```
# Ordered pool. Rotation every 10 minutes, no shuffle.
rotation_seconds = 600
shuffle = 0
saver = blackhole_gles3
saver = hyprsaver_arccoil_gles3
saver = hyprsaver_aurora_gles3
saver = xshadertoy_alienbeacon_gles3 disabled
```

Rules the parser enforces (tests in `tests/test_collection_config.c`):

- Saver ids are engine ids: lowercase letters, digits and underscores, at most
  63 characters (`NCZ_COLL_ID_MAX - 1`). Anything else is a malformed line;
  the parser reports the line number and the host falls back.
- Duplicate ids are dropped; the first row wins.
- A `saver` line carries exactly one id plus an optional trailing
  `enabled`/`disabled` token. A second token after it — another id or flag —
  is malformed (`trailing junk after saver id`), never silently ignored.
- `rotation_seconds` outside 5..86400 is rejected as out of range.
- An empty file, or a file with no enabled ids, is the empty case: the host
  launches `blackhole_gles3` (the fallback id).

## Picking the next id

- Sequential (`shuffle = 0`): walk the enabled rows in order and launch the
  next one after the id that ran last; wrap at the end. Disabled rows are
  skipped. Broken/suspect ids are **not** skipped here: the list is explicit,
  and the launcher rule is that a broken saver still runs on request.
- Shuffled (`shuffle = 1`): pick among the enabled ids with a seeded
  xorshift32 RNG, excluding the id that ran last (no immediate repeat) and
  excluding ids listed in `assets/screensaver-chooser/broken.tsv` (status
  `broken` or `suspect`). The same seed and previous id always produce the
  same pick, which is what the determinism test checks. When every candidate
  is excluded, the fallback `blackhole_gles3` launches.

The broken/suspect pool is the first column of `broken.tsv`, tab separated,
`#` comments skipped. The host stages a copy of the file with the collection
(Windows: beside the engines; macOS: `Contents/Resources/broken.tsv`).

## Engine path

`<install_dir>/engines/<id>` on macOS and Linux, `<install_dir>/engines/<id>.exe`
on Windows. The install directory is the directory the `.scr`/bundle was
installed into (Windows: `InstallDir` under the NCZ-OS registry key; macOS:
the `.saver` bundle's `Contents/Resources`). The path builder rejects results
that would not fit the output buffer instead of truncating.

## Where each platform stores the file

| platform | path | why |
| --- | --- | --- |
| Windows | `%APPDATA%\NCZ-OS\collection.conf` | per-user, readable by the `.scr` before any engine starts, writable by the settings program |
| macOS | `~/Library/Application Support/NCZ-OS/collection.conf` | a sandboxed saver cannot read other preference domains, so the list lives in a plain file under Application Support instead of a plist domain |

Both paths are built by `ncz_coll_config_path()`; the platform shell resolves
`%APPDATA%` (`SHGetFolderPath`) or `HOME` and passes it in.

## How the settings panel writes it

The settings program (Windows: `ports/settings/settings_main.cpp`; macOS: the
future chooser UI) writes the whole file in one pass:

1. Build the text in memory: header comment, `rotation_seconds`, `shuffle`,
   `shuffle_seed`, then one `saver = <id> [enabled|disabled]` line per row, in
   the order the user arranged them.
2. Write it to a temp file in the same directory, then rename it over
   `collection.conf` so a half-written file is never seen by the host.
3. The host re-reads the file on the next rotation; no reload signal is
   needed.

Per-saver options stay where they are today (Windows:
`%APPDATA%\ncz-os\blackhole\<group>.conf`, one file per saver family); the
collection file only holds the pool, rotation and shuffle settings.