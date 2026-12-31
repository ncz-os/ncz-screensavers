# Hive data screen

The Hive screen shows this host's worker state and hardware, fleet counts,
running jobs across the fleet with this host first, the subscription seats
and what each is running, and the 12 most recent outcomes. Both renderers read the same snapshots. `hive_shm` runs under
Wayland. `ncz-hive-console` runs on a Linux virtual console through
`ncz-console-saver.service`.

A job row shows state, short ID, host, repository, branch, model and elapsed time or
time since completion. `*` is active, `+` done, `!` failed, `-` canceled, and
`>` marks a job on this host. Unavailable fields stay blank. Job descriptions
are never shown.

## Seats

A seat is an account with a vendor that one host drives, such as Codex,
Freebuff, Antigravity, Grok, Muse Code or Hanzo. The SEATS section lists
each one in its own cell, two to a row, or three on a screen narrower than
108 columns. A cell keeps its place whatever the seat is doing.

| Marker | State | Ink | Meaning |
| --- | --- | --- | --- |
| `*` | `in use` | yellow | A job or task is running on the seat. `* 2 in use` counts several. |
| | `idle` | green | The seat reports and has nothing to do. |
| `-` | the reason | dim | The seat reports but takes no work: `cooling`, `spent`, `draining`. |
| `!` | `OFFLINE` | red | No online agent reports for the seat and no job runs on it. |

A wide cell also names the host, the short job ID and the model. While a
seat is in use these describe its newest job. Otherwise the host is the one
reporting the seat and the model column lists what the seat offers. A narrow
cell keeps the marker, the name and the job, or the state when there is no
job. The heading counts the seats listed and those in use.

The list is built from documents the reader already fetches. A running or
claimed job names a seat through `claimed_runtime` (`cli:<seat>` or the
seat's worker), `claimed_provider` or the kind of the agent in `claimed_by`.
In `/v1/agents`, a seat is an online agent of kind `codex` or
`freebuff-worker`, or any agent with `metadata.seat`. Its heartbeat supplies
`current_job`, `current_task`, the state and the models. A job row takes
precedence over the heartbeat.

`NCZ_HIVE_SEATS` is a comma-separated list of the seats to show even when
the bus reports nothing for them, in display order. The default is
`freebuff,codex,agy,grok,muse-code,hanzo`. Any other seat the bus reports
follows in name order. Set it to an empty value to list only reported seats.
At most 12 seats are kept.

## Reading the screen

The transaction line starts with `HIVE`. `APPLID` or `SYSTEM` identifies the
host. The title is centered and the local date and time are at the right.
The default `color` palette uses a black background, turquoise labels, green
values, white headings, blue rules, yellow local rows and warnings, and red
failures. The dotted labels and numbered sections also work in a single hue.

The message area reports the bus state and age. `HIV0001I` means live,
`HIV0002W` marks a stale snapshot, and `HIV0003E` includes the reason no
snapshot is available yet. `HIV0004I` reports the graphics guard in
status-only mode. The last line shows the host and operator status.

`ANY KEY=END` applies to the Wayland saver and the managed console.
The lock feed omits the key hint because the shell handles input.
`AUTO PAGE=15s` means lists turn independently without operator input.
Beside the page number, `MORE: - +` shows a minus when there are earlier
pages and a plus when there are later ones. Narrow panel headings show
only the page number and total.

## Console dashboard

The console has five sections. The summary shows the worker state, fleet
counts and any reported slot, drain and build gate values. WORKING NOW and
RECENTLY FINISHED have fixed columns. SEATS sits between them and has no
column labels at 80×25. The finished table includes the
short job ID, outcome, repository and branch with its prefix. HIVE WORKER
and THIS MACHINE sit side by side. Bracketed panel counts show the number
of readings.

Each list pages independently every 15 seconds when it overflows. The
heading shows the current page and total. The bus reader retains up to 64
local and 64 remote active rows. The heading counts the full fleet and
shows `+N` for jobs beyond the retained rows. A trailing `~` marks a
truncated value. A missing value never shifts the following column. Each
panel reserves space for its readings, including a second line per reading
on narrow screens. An alarm adds `!` in a reserved space. At 80×25 the
blue rule sits beside the column labels and the key hint shares a row with
the operator status. Larger consoles underline each column and use three
separate footer lines.

| Terminal | Running slots | Seats | Finished slots | Slots per panel | Dashboard size |
| --- | ---: | ---: | ---: | ---: | ---: |
| 80×25 | 2 | 3 | 1 | 1 | 74×21 |
| 170×48 | 6 | 6 | 4 | 7 | 146×43 |
| 320×90 | 16 | 6 | 11 | 16 | 196×75 |

### Console burn-in coverage

Every 30 seconds the whole frame steps one cell along each axis and
reverses direction at the margin. Blank lines separate sections and groups
of four rows. Every 75 seconds the headings, labels and decoration change
in their existing slots. Every five minutes the console clears once,
reverses section order and exchanges the two panels. Data refreshes never
move the frame. There is no scrolling, sideways sway or type-in effect.

`hive-console-frame` replays ANSI updates and measures the composed grid
once a second for two hours per case. The busy case fills both active lists,
all 12 outcomes, 12 seats and both panels with long values. The quiet case
has a live worker, empty lists, no seats and no panel readings. A cell counts as lit whenever it
contains a non-space character or has a reverse-video background, even as
the glyph changes. The test checks both heading sets, fixed offsets, margin
travel and a ten-minute ceiling on any continuous run.

| Terminal | Quiet peak share | Quiet longest | Busy peak share | Busy longest |
| --- | ---: | ---: | ---: | ---: |
| 80×25 | 75.00% | 210 s | 92.50% | 450 s |
| 170×48 | 50.42% | 300 s | 76.88% | 450 s |
| 320×90 | 11.67% | 180 s | 69.17% | 390 s |

Peak share is the fraction of the run occupied by the busiest cell.
The longest continuous run can occur in a different cell.

## Graphical dashboard

Wayland shared memory, the GLES overlay and the headless capture use the
same pixel layout and per-character colors. The fleet summary, WORKING
NOW, SEATS, RECENTLY FINISHED, HIVE WORKER and THIS MACHINE stay visible
together. A frame too short for all of them omits the seat list.
Each list advances independently every 15 seconds if it overflows. Its heading shows the page
and total. The finished table includes the short IDs and outcomes previously
shown in the ticker. The active heading shows `+N` for jobs beyond the 64
local and 64 remote rows retained by the reader.

Columns and row budgets depend only on the frame size. Missing fields and short
last pages leave their unused space blank. Long names keep their prefixes, including
branch and model paths. A trailing `~` marks the cut. Worker and machine
readings keep their slots across refreshes when optional readings disappear.
A failed job reads `! FAILED`, and alarms use a reserved `!` marker.

| Frame | Columns | Running | Seats | Finished | Per panel | Horizontal × vertical travel |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1280×720 | 148 | 6 | 6 | 4 | 6 | 84×64 px |
| 1366×768 | 158 | 6 | 6 | 4 | 8 | 90×78 px |
| 1920×1080 | 112 | 5 | 6 | 3 | 5 | 104×98 px |
| 3840×2160 | 112 | 5 | 6 | 3 | 5 | 208×196 px |

The bitmap font doubles in size at 1080p and quadruples at 2160p. The
entire grid rests for 15 seconds, then jumps as one unit to a new place
within the travel above. It does not glide, because moving small text a
pixel at a time makes it shimmer. Successive places follow a fixed
sequence that covers the travel evenly. Lists turn their pages at the same
moment as the jump. Between jumps only the clock, ages, new bus data, the
cursor and the stale warning change. Every 75 seconds the title,
headings and column labels change wording. Every five minutes the body
sections reverse order and the two panels exchange sides. The transaction
and operator lines stay at the top and bottom of the moving frame.
Names never slide and rows appear complete. A preview narrower than 640 pixels or shorter than
270 pixels shows a compact host and status view.

### Graphical burn-in coverage

`hive-burnin` samples each pixel once a second for two hours per case.
It checks for missing sections, overlap and clipping on every sample.
A pixel counts once if any glyph or its one-pixel GL glow touches it,
even at low brightness. Wayland draws only the glyphs. The background
is excluded. The snapshots stay unchanged to avoid relying on bus updates
to clear pixels. The quiet snapshot has no running jobs, one outcome and
six idle seats and one reading per panel. The busy snapshot has 128 active
rows, 12 outcomes, 12 seats and 16 readings per panel.

| Frame | Quiet peak share | Quiet longest | Busy peak share | Busy longest |
| --- | ---: | ---: | ---: | ---: |
| 1280×720 | 25.21% | 90 s | 33.54% | 90 s |
| 1366×768 | 21.25% | 75 s | 32.71% | 90 s |
| 1920×1080 | 33.12% | 165 s | 34.38% | 210 s |
| 3840×2160 | 28.54% | 120 s | 30.42% | 135 s |

Peak share and longest uninterrupted run are independent maxima across
the frame. A pixel stays lit for a whole 15-second rest, and different text
can cover it in several rests in a row. Idle seats do not change, so the
quiet screen holds more still text than before. All cases meet the 36% and
225-second regression limits. The test also checks that the frame is still
between jumps, that each jump changes both axes, and that the places cover
the whole travel. These
measurements describe the fixtures and do not predict OLED lifetime.

## What a worker sees

- The working list shows the local count, including zero when all jobs run
  elsewhere. With none at all, the section says “no jobs running.”
- With no URL configured, the screen says “no bus configured.” Before its first
  response it shows “waiting for Hive bus.” A failed first poll shows which
  endpoint was unreachable or that the response was malformed. After a good
  poll, one failed poll changes nothing on screen. From the second failure
  in a row the last complete snapshot stays on screen, dimmed, with a
  `STALE` indicator and its age. A good poll clears it.

The read-only `/v1/jobs` and `/v1/agents` GETs run in a background thread.
Set `NCZ_HIVE_URL` to the worker's approved HTTP bus URL, including the port
and path prefix if applicable. The reader uses curl with a 0.8 second connect
limit, a 1.5 second total deadline per request, and a 4 MiB response limit.
Set `NCZ_HIVE_HOST` when the bus uses a name different from the OS hostname.
Job details are limited to short ID, host, repository, branch, model, status,
and times. Fleet completion counts reflect the jobs returned by the bus.

## Wayland launchers

The launcher and the lock feed allow GL only after a successful systemd
check reports an inactive or absent `ncz-hive-worker.service` and the worker
markers are clear. An active service, a failed or pending startup check, or
an unreadable marker directory selects a software view. The guard checks
`hive-build-busy`, `hive-claimed-job`, and `hive-worker-busy` under `/run/ncz`,
the session runtime directory, and any directory set by `NCZ_HIVE_RUNTIME_DIR`.
A worker managed outside that service should publish a marker in the shared
directory before it starts a job and remove it after work ends.

The guard applies to explicit `start --hack` and preview requests as well
as idle starts. The launcher and lock feed monitor worker state while
rendering and stop running GL savers when the guard activates. Configure
`SINGULARITY_LOCK_RENDERER` to the packaged `ncz-screensaver-feed` for
shell-owned lock sessions.

The `hive-saver-policy` setting controls the software view. Use `auto` to
show Hive data when the guard activates, `always` to prefer the Hive data
screen, or `off` for a status message without Hive data. The guard applies
under each policy. `NCZ_HIVE_SAVER_POLICY` overrides GSettings.
Existing selections of `hive_gles3` resolve to `hive_shm`.

The alternatives to `color` are green `phosphor`, `amber` for the Black Hole
HUD color and `mono` for white. A valid `NCZ_HIVE_PALETTE` overrides GSettings.
Wayland uses the shared HUD layout and bitmap font in reusable `wl_shm`
buffers. It checks for changes up to ten times a second after a successful
read and twice a second before that or in status-only mode. It skips
unchanged frames and stops while the compositor holds its buffers.

## Workers without a desktop session

Install `ncz-console-saver` and its matching `ncz-bh-console` package. The
system unit starts at boot on a host with `/dev/tty0`. It needs a Linux VT
and a verified-free console to display on. Put `NCZ_HIVE_URL` and the
optional `NCZ_HIVE_HOST` and `NCZ_HIVE_PALETTE` in
`/etc/ncz/console-saver.env`. The service reads this file when it starts.
With the default `scene = blackhole`, auto policy uses Hive when the worker
unit is active or a worker marker exists under `NCZ_HIVE_RUNTIME_DIR` (default
`/run/ncz`). Set `NCZ_HIVE_SAVER_POLICY=always` for dedicated workers with
nonstandard unit names, or `off` to use the normal console scene. An explicit
`scene = hive` selects the Hive screen directly. The ANSI renderer implements
the palettes with the nearest of the 16 console colors and highlights critical
readings and failed job states in reverse video.

A hand-installed unit invoking `/usr/local/bin/ncz-console-saver` is set aside
when it is identified as unowned. The package logs any remaining local unit,
drop-in, or binary that can take precedence. Check `systemctl cat
ncz-console-saver.service` and verify its effective `ExecStart` before rolling
an upgrade out to the fleet.
