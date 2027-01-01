# Changelog

Release history of `ncz-screensavers` (engine, launcher and lock-hosted feed).
The Debian changelog in `debian/changelog` carries the same entries in package
form, plus every release before 0.8.10.

## Unreleased

## ncz-screensavers 0.8.53 (2026-12-31)

- One Linux version: the NCZ apt package and the Black Hole download from the
  website are built from the same source and carry the same number.
- NCZ Black Hole on Linux: 20 scenes and 279 presets, including colliding
  winds and the two gamma-ray burst views.
- The thermal palette is a color code for temperature (deep red, orange,
  white, blue-white) drawn at the blackbody brightness.
- Hyper and liquid savers start at a random moment on every system.

- polarnight: the aurora is replaced with an original one.

## ncz-screensavers 0.8.51+ncz1 (2026-12-28)

- NCZ Black Hole on Linux: the data page is the apps' Info content in large
  type, turning its own pages, with a term defined on each pass. On two or more
  screens it has its own screen; on one it sits over the picture. It also works
  on the lock screen. `data-screen` turns it off.
- NCZ Black Hole on Linux: the wormhole is offered only once this computer has
  built its ray tracer, and when another scene has to stand in for the one asked
  for, a note on screen says why.
- NCZ Black Hole on Linux: the color choice is called Palette and has a new
  choice, Random; the other appearance options are grouped under Style.

- Black Hole: cell-renderer jets no longer appear to slow or run backward.
  Their length was taken from the camera distance, so zooming in or flying
  closer pulled the knots back toward the hole. Jets now have a fixed length
  by class that reaches far past the frame (marked not to scale), and their
  knots are irregular ejections that differ between the two sides and do not
  repeat. The ray marcher's quasar beams and radio lobes reach past the frame
  too.

- Black Hole: ray-marched jets follow the same irregular ejections. They were
  evenly spaced, repeated every few seconds and matched on both sides; in the
  quasar scene their spacing also changed with the view angle, the straight-ray
  knots stopped moving after about a day, and radio lobes moved with the camera
  distance. Knots now move at the cell renderer's pace (the quasar's feeding
  beams keep the pace of the disk), and the lobes end at a fixed distance.

- Black Hole: the binary, merger and three-body scenes, and the single hole in
  the ray marcher, draw smooth disks with fine spiral streaks after the quasar
  disk, instead of ragged debris. In a pair each disk follows its hole's mass:
  size, turning rate, light, temperature and thickness (Shakura and Sunyaev
  1973), with the difference exaggerated on purpose: the lighter disk is drawn
  smaller still (radius as mass to the 1.4) and the two are colored apart,
  amber and blue-white. The pair also shows the streams that feed each disk
  from the circumbinary gas (Farris et al. 2014) and soft tidal spiral arms
  (Ryan and MacFadyen 2017), brighter than to scale. The three-body holes are
  equal in mass, so only tilt and spin differ. Tilts and spins are
  illustrative.
- Black Hole: a merger with no disk (the gravitational-wave events) bends a
  fine-grained distant galaxy instead of large square blocks and grey
  blotches, and in the ray marcher one with dust lanes instead of a smooth
  fog. The galaxy is put there to show the lensing, and the readout says so.
  Its stars no longer pile into bright closed lines.
- Black Hole: stellar-mass black holes get a streaked, spiralling disk, a
  shaded companion star and a continuous gas stream (a wind for hot, massive
  companions) instead of a smooth glow and a band of dots. An illustration.
- Black Hole: jets are larger, brighter and knotted, sized by the kind of
  object, so a quasar's dwarfs a stellar hole's; radio galaxies end in lobes
  inside the frame. An illustration: jets are not drawn to scale.
- Black Hole: the ray marcher no longer cuts the lensed far side of the disk
  off with a hard notch near edge-on, and a time-averaged disk has a smooth
  rim instead of ragged streaks.
- Black Hole: the long gamma-ray burst holds its cut-open star, at one size,
  until the jets break out at second 26, and the cut stays toward the camera
  through tours and drags.
- Black Hole: the burst scene says whether it shows a long or a short burst,
  names a long burst's supernova and brightens it near day 13 (Cano et al.
  2017), and no longer says "seen from the side" while nearly on the jet axis.


- Black Hole: every scene has named flight tours (the single black hole keeps
  its flight plans). The autotour deals them at random: which tour, where on it
  to start and which way round.

## Windows builds of this line

The sections below, down to 0.1.16, are the Windows test builds and release
candidates.

## Black Hole 0.1.44 (test build, Windows) (2026-12-31)

- The thermal disk keeps the brightness of the blackbody color it replaces; it
  had come out darker in the Ray engine.
- The distant gamma-ray burst scene is named Burst from Afar (it read "Grb
  far"), with corrected translations of that name.
- The three black holes sheet says that their paths are a fitted curve.

## Black Hole 0.1.43 (test build, Windows) (2026-12-31)

- Manual flight: W A S D, Q and E, the arrow keys, a game controller or two
  sticks on screen, with flight speed and Back to the start. Roll is now [ and ].
- Ask (Info, or Ctrl+K): typed questions answered from the app's own sourced
  sentences, on this computer. No model is used and nothing is sent.
- Settings, Soundtrack: listen to the eight finished pieces.
- As on the Mac, the object name, facts and web address start off.
- Tour captions are translated, and more of the wording matches the Mac app.
- A scale tour goes to the destination chosen (it went to Sagittarius A*).
- The picture no longer stops on a computer that has built Ray once.

## Black Hole 0.1.42 (test build, Windows) (2026-12-31)

- The galaxy zoom has its two kinds of dive under its tile: Fast zoom and Scale
  tour, with the places the tour can go.
- The window speaks Spanish, French, German, Italian, Japanese, Brazilian
  Portuguese and Simplified Chinese, following Windows. Machine drafts.
- Info shows a dot while there are articles not yet seen.
- "Open a code" (Ctrl+O, and under Featured) opens a share card's code.
- Settings, Flight: change the scene by itself, and keep the screen on.

## Black Hole 0.1.41 (test build, Windows) (2026-12-30)

- A Gyroscope button on computers with a motion sensor: tilting turns the view.
- Info shows recent news about the object and all news, downloaded at most once
  a day. A switch under Settings turns the download off.
- About says why the app was built and how the pictures are made.
- Every view axis moves the picture, as on iPhone and iPad.

## Black Hole 0.1.40 (test build, Windows) (2026-12-27)

- On graphics chips without ray tracing the wormhole is no longer listed anywhere. A saved wormhole choice is changed to the scene rotation, and the app says so.
- Settings lists scenes by the names the Scenes panel uses.
- Space pauses after a panel or the Info page is closed.
- A narrow window leaves the readouts off so they do not run under the controls.
- Full-screen data pages leave out the Articles section some data sheets carry.

## Black Hole 0.1.39 (test build, Windows) (2026-12-27)

- The product is now NCZ Black Hole: an exotic astronomical object simulator and educational software toy with screen saver capabilities.
- One window. The data page takes a second display in full screen, or lies over the picture with one; the separate data screen window is gone.
- Data pages: large type, pages that turn by themselves, a definition on each pass, no sources or articles.
- The Info page and the data pages show a still of the picture as it is.
- Appearance: Theme (with Random) and Style. Voxel or Ray at the top of the Scenes panel. The dice always changes the scene.

## Black Hole 0.1.38 (test build) (2026-12-27)

- Windows: the zoom, turn and reset buttons are on their own curved row just inside the Scenes, Appearance and Settings arc, as on the iPad. The top left has the speaker, Autopilot and Manual, the tour card with its Choose tour list, then Info, Randomize, Take a picture and Share. An open panel takes these off the picture.
- The readout spacing changes made for the Windows arc now apply to Windows only.

## Black Hole 0.1.37 (test build) (2026-12-27)

- Windows: the main window is laid out as on the iPad and Mac: a row at the top
  left, the tour bar under it, and Scenes, Appearance and Settings on a dock at
  the right edge, in place of the two rows of buttons.
- Windows: Info is a page over the picture with a labeled picture, figures and
  sections.
- Windows: the readouts keep clear of the controls.
- Windows: flying by hand is not available yet.

## Black Hole 0.1.36 (release candidate) (2026-12-26)

- Windows: the data screen has tabs: the live screen, About (with "If it were
  here"), Other estimates, Articles and Sources with their links.
- Windows: How to use opens a help window with About, How to use, What RS means
  and Privacy.
- Windows: a card says which Farsail Tour is flying and what the camera is
  doing, with Choose tour, Pause and the flight speed.
- Windows: this test build reads its update feed from www.ncz-os.com.
- Shared data and tables brought up to date; the desktop versions show the
  contact address.

## Black Hole 0.1.35 (release candidate) (2026-12-26)

- Windows: no change in behavior; the first version offered as an update.

## Black Hole 0.1.34 (release candidate) (2026-12-26)

- Windows: Settings has "Play sound in screen saver", off by default. One screen plays, and mute is respected.
- Windows: the app can update itself. It reads a signed manifest, asks before
  installing, checks the download's size and SHA-256, closes, installs and
  opens again. Update checks can be turned off in Settings
  (docs/WINDOWS-UPDATES.md).

## Black Hole 0.1.33 (release candidate) (2026-12-26)

- Windows: Preview shows the settings being tried, also after the picture
  restarts. Revert, Cancel and closing the panel bring back what was on screen.
- Windows: the app keeps the engine and spinning-hole choices of Settings.
- Windows: spin 0 stays 0. A black hole mass is checked before it is saved.
- Windows: lists such as the readouts take more than one choice. A typed preset
  name counts, and an empty box means none. Capture and screen-role settings
  are no longer in Settings.
- Windows: button sound and update check change on Save.
- Windows: a shared code carries the view's turn and the colors.
- Windows: "Single screen" uses the chosen display, and a chosen layout is not
  changed by an older data screen setting. The Start menu preview runs the
  installed screen saver.
- Windows: the object search, mute with a sleep timer, standing credits music
  and photo capture during a scene change behave as shown.
- The data screen shows no one event's figures for a generic scene.
- Corrected figures on the data screens and scene captions: horizon width,
  shadow ratio, Crab nebula and neutron star size, flare energy, an exponent
  and a binary's total mass.

## Black Hole 0.1.32 (release candidate) (2026-12-26)

- Windows: with a second monitor, the app's data screen opens on the monitor
  the app is not on, and fills it. Move or resize it and it opens there again.
- Windows: on graphics that are offered no ray marcher, the app's Settings no
  longer lists ray march engines.

## Black Hole 0.1.31 (release candidate) (2026-12-26)

- The Windows installer now requires Windows 10 version 22H2 (build 19045) or
  Windows 11, and says so on anything older.
- Windows: the screen saver covers every monitor unless you pick otherwise,
  including a monitor attached after the install. A one-monitor machine no
  longer stores "single screen" for good.
- Windows: Preview in the screen saver's settings runs the screen saver with
  the screen layout shown, so it matches what the screen saver will do.
- Windows: Settings shows the version of the app.

## Black Hole 0.1.30 (release candidate) (2026-12-26)

- Windows: the Sound button opens a panel laid out as on Apple: Music, Astro
  Chill or Off, one volume, the sounds with how each is made, a sleep timer,
  Dim screen and "No slow movement". M still mutes.

## Black Hole 0.1.29 (release candidate) (2026-12-26)

- Windows: a Diagnostics box (Views menu, Ctrl+Shift+D): frame rate and times,
  memory, power and GPU, to photograph when something is slow.

## Black Hole 0.1.28 (release candidate) (2026-12-25)

- Windows: "Why two engines?" (in the Views menu), and game controllers: sticks
  turn and move, triggers zoom, shoulders change the scene, A pauses.

## Black Hole 0.1.27 (release candidate) (2026-12-25)

- Windows: the object list shows the articles about the object picked; one
  opens in the browser.

## Black Hole 0.1.26 (release candidate) (2026-12-25)

- Windows: a Share button (Ctrl+Shift+S) makes the Apple apps' share card: the
  picture, the scene, its code and a QR code of the link.

## Black Hole 0.1.25 (release candidate) (2026-12-25)

- Windows: "How to use", a short walk past the controls on the first launch and
  on F1 or the question-mark button.

## Black Hole 0.1.24 (release candidate) (2026-12-25)

- Windows: a Tour button picks the camera flight: each scene's named tours, or
  the single black hole's flight plans, or the scene's own camera.

## Black Hole 0.1.23 (release candidate) (2026-12-25)

- Windows: a Views button with the featured views, and a searchable list of all
  objects (Ctrl+F).

## Black Hole 0.1.22 (release candidate) (2026-12-25)

- Windows: the data screen on one monitor too, as a window beside the picture
  (Data button, Ctrl+D). It follows the viewer's scene.

## Black Hole 0.1.21 (release candidate) (2026-12-25)

- Windows can look for updates (WinSparkle), if you say yes when it asks or
  press "Check now" in Settings. An installer is run only if it carries our
  Ed25519 signature.

## Black Hole 0.1.20 (release candidate) (2026-12-25)

- Windows: a Photo button (Ctrl+S) saves the picture, with the website line and
  no menus or readouts, to Pictures\Black Hole and to the clipboard.

## Black Hole 0.1.19 (release candidate) (2026-12-25)

- Windows has sound, as the Apple apps do: the soundtrack follows the scene,
  Astro Chill (nine loops and live noise colors), a mute button (M), volumes,
  a track and sound choice, a sleep timer and the sources' credits. The
  screensaver stays quiet unless "Sound in the screensaver" is on. Windows N
  editions need the Media Feature Pack for sound.

## Black Hole 0.1.18 (release candidate) / ncz-screensavers 0.8.51 (2026-12-25)

- Windows: on Intel, NVIDIA and AMD graphics the engine draws with the graphics
  maker's own OpenGL, so the ray marcher can be prepared (about a minute and a
  half for one scene on an Iris Xe). A driver that fails twice goes back to
  Direct3D. NVIDIA and AMD are not yet tested on this path.
- Windows: Settings has a "Graphics path" choice and a "Copy report" button.

## Black Hole 0.1.17 (release candidate) / ncz-screensavers 0.8.51 (2026-12-25)

- Windows: the settings are a Settings button and panel in the Black Hole window,
  with native controls on one scrolling page; "Settings..." in Windows opens the
  same panel. The separate settings program and its shortcut are removed.
- Windows, Intel graphics other than Arc: the ray marcher is no longer offered or
  compiled; the voxel engine draws.

## Black Hole 0.1.16 (release candidate) / ncz-screensavers 0.8.51 (2026-12-25)

- Black Hole on Windows: an interactive window ("Black Hole" in the Start menu),
  in a window or full screen, that stays open on input. Turn, pan and zoom with
  mouse, keyboard, touch or pen; on-screen controls for scene, engine, view,
  speed and readouts. The screen saver is unchanged.

## Black Hole 0.1.15 (release candidate) / ncz-screensavers 0.8.50 (2026-12-25)

- Black Hole: more variety between visits. The wormhole has four invented
  far-side skies and three camera paths; the pulsar and magnetar have new
  camera paths, color sets and axis angles, and the magnetar may show short
  bursts before the flare; the binaries and both explosions have three camera
  paths each.
- No invented masses: a mass nobody published is never shown, and no width in km,
  time or size comparison is worked out from it. An object with only a range
  shows the range; one with nothing says the mass is not measured.

- Black Hole: a Randomize button in the settings (Linux, Windows, Mac) picks a
  new scene, colors and view. Settings you chose yourself stay.
- Black Hole: every catalog object has its own default look in both engines:
  palette, view, disk, jet, companion star and sky, the same every time. A
  palette or look you set still wins. The looks are illustrations.
- Black Hole: where both engines draw a scene, the voxel view flies the same
  camera as the ray-marched one, so the distance, inclination, redshift and
  path figures agree. Not yet matched: the lensing boost and infall figures,
  the galaxy scene's camera and the X-ray binary.
- Black Hole: the picture follows the record. A jet in the record is drawn for
  a lone hole too (M87* among them), a dormant hole has no gas falling in, and
  an object's data sheet says what its picture leaves out.

## Black Hole 0.1.15 (release candidate) / ncz-screensavers 0.8.49 (2026-12-25)

- Black Hole: the quasar always has jets, with both ends in frame, so it no
  longer looks like the plain black hole.
- Black Hole: the autotour visibly moves. Event timing and Reduce Motion are
  unchanged.
- Black Hole: on the far side of the wormhole the view turns back sooner, and
  the status line says which stage it is.
- Black Hole: voxel and ray views state the same spin, inner disk edge and
  disk clock. Camera figures still differ: the two fly different cameras.
- Black Hole: a host can ask where the scene's event cycle stands.

## Black Hole 0.1.15 (release candidate) / ncz-screensavers 0.8.48 (2026-12-25)

- Black Hole: in a long gamma-ray burst the camera no longer goes inside the
  star, where one flat haze filled the screen. Its status line names it a
  collapsar.
- Black Hole: the burst gas is rebuilt when the kind of star or burst changes
  within one run.

## Black Hole 0.1.15 (release candidate) / ncz-screensavers 0.8.47 (2026-12-24)

- Black Hole: where the voxel engine cannot draw and the ray marcher is still
  being built, a star field and a short note are shown, and the view switches
  to the ray marcher when it is ready. The older cube view appears only with
  the voxel setting.
- Black Hole: captions, facts, scale labels and the web address use the same
  stroke type as the title, without the dark box behind labels. A caption no
  longer repeats a name the title already shows. The classic readout
  style keeps its bitmap corners, and telemetry-font=classic keeps the bitmap
  font for captions and scale labels.
- Black Hole: the data screen is drawn with the readouts' own type, line
  weights, colors and anti-aliasing, at the display's own resolution.
- Black Hole on macOS: after Settings restarts the view, the data screen comes
  back in front of other windows on its display.
- Black Hole: a hot machine is held to 15 frames a second (8 when critical)
  with the voxel renderer too, including on the lock screen; it could run at up
  to 30.
- Black Hole Birth: the collapse takes longer and each stage eases into the
  next, and the readout says it is slowed down.
- Black Hole: the gamma-ray burst scene no longer opens like the core collapse
  scene. Its jets start within seconds, inside a plain cut-open star.
- Black Hole: the distance readout says it is measured from the center, and
  the hole's width (horizon diameter, 2 r_s) is shown beside it in km and miles.
- Black Hole: the data screen keeps its 15 frames a second at the display's
  full size. It was drawn at about a third of the size and 9 frames a second.
- Black Hole: text no longer says the same thing twice. The data screen ticker
  carries a general fact instead of the text already shown above it, and the
  object record on the scene screen drops restated type, mass and environment.
- Black Hole: the voxel engine is the default on every GPU, on Linux, Windows
  and macOS, and draws from the first frame.
- Black Hole: the ray marcher is compiled only by a separate low priority
  process, never in the running saver. Until it is ready a saved ray march
  choice draws with voxels and the wormhole stays out of the rotation. Settings
  shows whether it is ready. The builder waits to start while the machine is
  hot, busy or low on battery.
- Black Hole on Windows: the new scenes build again.
- Mac: new app icon.
- Mac: Apply and Restart in a data screen's Settings window restarts the whole
  view, not only that screen.
- Mac: a scene change no longer closes a data screen whose Settings window is
  open.
- Mac: start as a screen saver also works while the view or Settings is open in
  a window.
- Settings page: a wheel turn over a slider or a number box scrolls the page
  and leaves the value alone.
- Settings page: Randomize is a choice of Off, Look only, and Look and scene;
  switching it off and on no longer loses "Look only".
- Black Hole: the words of the scale reference move below the readouts instead
  of crossing them.
- Black Hole: the flash of the supernova and burst scenes is left out when the
  system asks to reduce motion (macOS, Windows, Linux) or to dim flashing
  lights (macOS). The Type Ia ignition then comes up slowly and dimmer, and the
  core collapse stays dimmer. "Birth flash: off" does the same.
- Black Hole: a Readout style setting. Orbit (the new default), Rail, Chrono,
  Minimal, Classic (the four corners of earlier releases) and Off.
- Black Hole: a ship clock and a far-away clock, computed from the camera's
  distance, with the readouts marked as true of the view, of a model or
  illustrative.
- Black Hole: settings for which readouts are shown, units, position, size,
  opacity, color, tag length and an "If you were closer" figure (off by
  default).
- Black Hole: the two birth scenes are titled "Black Hole Birth: Collapse" and
  "Black Hole Birth: Neutron Collision".
- Black Hole: autotour. The camera moves through named views of the object in
  every scene on both engines, with options `autotour`, `autotour-pace`,
  `autotour-objects` and `reduce-motion`.
- `pulsar`: a dive through the filaments of a Crab-like nebula, past the ring,
  torus and jets of its wind, to a spinning neutron star with two beams, and
  back out.
- `magnetar`: the field lines of the star twist, snap and reconnect in a giant
  flare, and a trapped fireball fades while it turns with the star.
- `xray-binary`: a hole like Cygnus X-1 and its companion star, with the stream
  of gas between them.
- `precessing-jets`: a microquasar like SS 433, whose jets trace a corkscrew.
- `colliding-winds`: two massive stars whose winds meet in a dust spiral.
- `supernova-remnant`: a flight through the shell of a remnant like
  Cassiopeia A, threads and knots of gas colored by element inside a broken
  outer shock.
- `type-ia`: a white dwarf draws gas from a companion until it detonates; the
  companion is stripped and survives.
- `wormhole`, labeled hypothetical: another sky through the throat of an Ellis
  wormhole, traced along its light paths.
- `birth-collapse`: a massive star with a convecting surface collapses. The
  shock lights the surface from below, twin jets break out, filaments of
  ejecta expand and thin, and the new hole is left with its shadow, lensing
  and a disk of gas that fell back.
- `birth-neutron`: two spinning neutron stars with magnetic loops and polar
  beams spiral together, are drawn out by tides, shed spiral tails and merge
  into a short-lived star that collapses. A jet pair, a kilonova (blue toward
  the poles, red in the orbital plane) and a disk follow.
- `core-collapse`: a massive star is cut open to its shells and iron core. The
  core falls in and bounces, the shock stalls until neutrinos revive it, and
  the star flies apart. `supernova-type` picks Type II, Ib or Ic.
- `grb`: a gamma-ray burst from a collapsing star or from two merging neutron
  stars (`grb-kind`), with a kilonova and an afterglow that cools from blue to
  red. `grb-view` is `random` (any direction; the beam nearly always misses us)
  or `aimed-at-us`. Presets for GRB 221009A and GRB 170817A.
- Engines: pulsar, magnetar, the three binaries, the two supernovae and the
  burst are drawn by the voxel engine only; the wormhole by the ray marcher
  only; the two birth scenes by either. A GPU that cannot draw a scene shows
  the single black hole or the block view.
- No strobe and no white screen: flashes rise and fade over seconds, and
  `grb-burst` sets them to off, low (default) or on.
- The scene rotation includes all of them. With a look preset (ember, christmas
  and so on) it stays with the seven scenes that can wear the look.

- Black Hole: the galaxy-zoom camera starts its logarithmic dive sooner and
  lingers at the hole after the dive.
- Black Hole: `--warm-cache=all`, `--warm-cache=light`, `--warm-cache=lite` and
  `--warm-cache=<scene list>` prepare every shipped scene variant in a hidden
  window with the splash off. `--warm-cache` keeps its single-program meaning,
  and the Windows installer uses it. A malformed scene list or a name the saver
  does not ship is refused with exit 2.

## Black Hole 0.1.14 (Windows installer, Linux download, macOS) / ncz-screensavers 0.8.44 (2026-12-24)

- Black Hole: several errors in the models and the on-screen wording are
  corrected.
- macOS, Linux and Windows: the screen shown while graphics are prepared is
  titled Scene Compiler.
- Black Hole: the ten flight plans have their own names (Long Swing, Ring
  Crossing, Over the Pole, Deep Dive, Grand Arrival, High Pass, Fast and Far,
  Slow Capture, Polar Skim, Sun Diver) with a one line description each. Saved
  settings and presets with the earlier values still work.
- Black Hole on Windows and Linux: when the ray marcher is not built yet, the
  voxel engine draws at once, for every GPU and every engine setting, without a
  compile screen. The ray marcher is built by a separate low priority process
  that keeps running after the saver is dismissed; a later start uses it.
- Black Hole on Windows: the installer no longer compiles shaders.
  `/WARMCACHE` is accepted and does nothing.
- Black Hole: the Linux packages keep the built ray marcher per user instead of
  relying on the graphics driver's cache alone.
- Console screen saver: the saver now uses the same font as the console it
  replaces. On a high-density screen it no longer covers only about half of
  the width in a small font.
- Black Hole: `--warm-cache=all`, `--warm-cache=light`, `--warm-cache=lite` and
  `--warm-cache=<scene list>` prepare every shipped scene variant in a hidden
  window with the splash off. `--warm-cache` keeps its single-program meaning.
  A malformed scene list or a name the saver
  does not ship is refused with exit 2.

## ncz-screensavers 0.8.42 (2026-12-24)

- Black Hole: the text on screen is finished public text, lines break between
  words, and several statements about published work are corrected.

## Black Hole 0.1.13 (Windows installer, Linux download) / ncz-screensavers 0.8.41 (2026-12-23)

- Linux download that needs no package manager: the engine, the settings app,
  looks and libraries in one folder, for 64-bit PCs and Arm.
- The Windows installer always carries the settings app. The build stops when it
  is missing.
- Windows: turning off the data screen in the settings app now also applies when
  Windows starts the screensaver.
- Windows: preparing the graphics during installation now ends by itself. It ran
  until a time limit, and a silent install left it running.
- Windows: installing or removing Black Hole while it runs no longer leaves a mix
  of old and new files. The installer closes the saver first.
- When the ray marcher cannot be built, the voxel engine takes over for that
  session instead of ending the saver. On Windows this also happens when the
  build takes longer than 30 seconds; it then goes on in the background for a
  later start.
- Windows: a dismissed saver ends at once, also while it prepares its graphics.
- Windows: with the ray marcher the picture no longer stands still for half a
  minute, 20 seconds after the start.
- The voxel engine holds a steady 60 frames per second, or 30 where 60 would
  cost too much of the picture. It draws fewer cells first and lowers the
  resolution second. New options `voxel-quality`, `voxel-fps` and
  `voxel-resolution` pin each part; all are `auto` by default.
- On weak integrated graphics (Intel except Arc, small Radeon, Apple A-series,
  most phone-class GPUs) the engine setting `auto` always uses the voxel
  engine. The ray marcher is too slow there, and is no longer compiled at start
  or by the installer, which took minutes. A named engine still wins.
  `docs/BLACKHOLE-ENGINE-DEFAULTS.md` lists the rules.
- With `kerr=on` (ray-traced spin) `auto` stays on the ray marcher.
- Text keeps its normal size when the picture is drawn at a lower resolution. At
  a quarter of the resolution an object's name used to cover the hole.
- Two merging black holes without gas show against a brighter sky. The picture
  was almost black.
- Data screen: a spin drawn against the disk keeps its minus sign, as in the
  corner text, and is marked illustrative.
- Data screen: the time rate is no longer cut off, and long labels no longer run
  into their values.
- Every palette draws its whole disk in both engines. The voxel engine showed no
  disk with `lilac`, and the ray marcher left out the part of the disk in front
  of the hole with `lilac` and the 12 holiday palettes.
- Data screen: the line about an object's home is a plain sentence, and the
  catalog text uses US spelling.
- macOS: a website installer with the menu bar helper, the settings app and an
  uninstaller.

## Black Hole: corner readouts

- The scrolling line and the facts keep two characters of space to the bottom
  corner readouts at every resolution and scale. The gap was a fixed number of
  pixels, too small from 1440p up, and the clip of the scrolling line had no
  effect, so its text came out over the clock and the object's name.
- The GPU readout shows only the name of the GPU: "AMD Radeon 780M", not
  "AMD Radeon 780M (radeonsi,".
- The size reference (San Francisco, the Sun, Neptune's orbit and so on) is a
  thin ring of its true size with a dimension line, and the label gives the size
  in kilometers and miles. A reference of a few pixels is not enlarged; an arrow
  points at it.
- Quasars without known jets (J0529-4351, J2157-3602, ULAS J1120+0641,
  APM 08279+5255, CID-947, Poniuaena) have a bright disk and a wind blowing off it. The
  galaxy zoom gave them two jets. H1821+643 has a faint radio jet and keeps it.
  TON 618 is radio-loud: its jets are a model, no large ones have been imaged.
  A saved jet setting no longer adds jets to an object that has none.
- A galaxy zoom started from an object's preset ends on that object's own hole.
- `render=auto` lets the ray marcher and the voxel engine take turns on a fast
  system, one scene each. `render=alternate` does so on every system. Heat and
  slow frames still move a system to the voxel engine.
- The flight plan timer is gone. The package enabled it by mistake; every five
  minutes it replaced the Black Hole look, scene and camera and erased the options
  of all other savers. An upgrade stops it, and the next login removes the values
  it left. Options of other savers that it erased cannot be brought back.
  `ncz-bh-flightplan-rotate` can still be run by hand and keeps every choice.
- Settings page: "Reset all" returns to the shipped options and colors, and every
  look has its own swatch.
- A preview ends on mouse movement, a click or the wheel, not only on a key.

## Black Hole: detailed voxel view

- The voxel view draws fine lensed cells in place of blocks, in all seven
  scenes, with the jets, companion star, galaxy shapes and radio hosts of the
  ray marcher and the same corner readouts and scale reference. It is what a
  16-inch 2019 MacBook Pro starts on and what heat switches any machine to.
- New engine setting: auto (default), raymarch, voxel. Auto also moves to the
  cells where the ray marcher cannot hold 20 frames a second and the cells are
  faster, and goes back when the machine is cool.
- The old blocks remain only under the voxel setting, on a GPU that cannot
  build the cells. Auto and heat keep the ray marcher there.

## Black Hole: 30 frames a second on the Mac

- The picture goes below half the display's resolution when a scene would
  otherwise miss 30 frames a second, down to about 1300x740 on a 4K display.
  Half resolution is kept where it can hold 30, and sharpness comes back when
  there is room.
- A warm Mac no longer keeps the slow form of a scene's shader. The faster form
  is built and used, and the resolution is still adjusted, at every heat level.
- A scene starts small and smooth, and sharpens after a few seconds when its
  faster shader is ready.
- One hitch while the faster shader is tried no longer drops it for the scene.
- Auto moves to the cells below 27 frames a second, once resolution and detail
  have nothing left to give.

## Black Hole: the Mac idle helper has a menu bar icon

- The helper that starts the view after a time without input shows an icon in
  the menu bar. Its menu starts the view at once, opens the Black Hole
  settings, pauses the idle start, or quits the helper until the next login.
- The view it starts covers the Dock and the menu bar on every display and in
  every Space, takes the focus and hides the pointer.
- That view runs at full speed. macOS treated it as background work, which took
  a scene from 60 frames a second to 6 and its start to 14 seconds.

## All savers: right size on scaled displays

- A full-resolution picture on a scaled (HiDPI) output is shown at the right
  size. On a 2x display it was drawn twice too large, with the center off to
  one corner. Without the compositor's viewporter, whole scales use the buffer
  scale and fractional ones the logical size.

## Black Hole: sizes against the horizon

- The scale reference says what it measures. The count is across the event
  horizon; the dark disk on screen is the shadow, 2.6 times as wide, and a new
  label line says so. The drawn ring was already the right size against the
  shadow at every distance, lens and frame shape checked.
- With two or three holes the corner readout calls the mass a total and gives
  the Schwarzschild radius of one hole ("each", or "largest"), the hole the
  scale reference marks. It gave the radius of the total mass before.
- The tidal disruption scene no longer tears a Sun-like star apart at a hole
  above about 100 million solar masses, where the star is swallowed whole. It
  did when a mass or a preset such as TON 618 was set with `tidal` off.
- The spin readout keeps the value and unit of the disk's inner edge on a long
  line ("edge 4.3" was 4.36 Rs with the unit cut off), shows a retrograde disk
  as a negative spin with the Kerr image too, and prints a radius above
  1,000 AU as "1.3K AU".
- Catalog: 4U 1543-47 mass range 8.4 to 10.4 solar masses; MWC 656 marked as
  disputed with no mass (newer spectra find no black hole); GW231123 component
  masses 137 and 101; M33 X-7 range includes the 11.4 of its caption; NGC 6240
  mass marked model-dependent; TON 618 note on the lower published value.
- Galaxy zoom: the 200 pc ring is the dense ring inside the Central Molecular
  Zone, not the whole zone. TON 618 preset text no longer says it tears stars
  apart.

## Black Hole: the galaxy zoom moves at once

- The dive starts with the first frame and the galaxy turns from the first frame,
  in the sense in which its arms trail. The zoom used to hold the wide view still
  for 12.8 seconds and to turn only near the hole.
- The picture appears sooner. The table of light paths is computed on all cores,
  the zoom no longer waits for a specialized shader on macOS, and the remaining
  shader work happens before the first picture instead of freezing it later.
  The scene clock starts with the first visible picture.

## Black Hole: the galaxy zoom ends at a real quasar

- The black hole at the end of the galaxy zoom is drawn like the one in the
  quasar scene: a thin ragged disk of infalling gas, white-hot inside, with its
  far side bent over a black shadow. It was a smooth ring before. The zoom takes
  the settings from the preset of the object it flies to (TON 618, 3C 273, M87*,
  Sagittarius A*) or from the Quasar preset, and draws with the same code.
- The jets of that hole start at its poles and are bent and hidden by the same
  laws as in the quasar scene. The long jet of Cygnus A and others has smooth
  edges, and its knots are brighter instead of wider.
- A flow setting saved for the single black hole no longer changes the zoom.

## Black Hole: the scene you pick is the scene you get

- A saved preset such as TON 618 no longer replaces the scene picked in
  Settings. Picking a scene turns a preset with another scene off, and picking a
  preset brings its scene. This holds in the macOS window, the Settings app for
  Windows and macOS, the Singularity page and the launcher; older settings files
  that hold both start the chosen scene.
- The settings windows show what is in effect. Settings that a preset decides
  show the preset's value and are gray.
- The random scene stays random on a GPU where every scene was once marked as
  too slow. It always showed the single black hole before.
- Saving in the macOS window no longer adds a blank line to the file each time.

## Black Hole: macOS 26 and screen saver mode

- The macOS app, its libraries and the screen saver are built for macOS 26.0.
  The app needed the macOS of the build machine before. `build-deps.sh` builds
  the bundled libraries, and packaging stops when a file needs a newer macOS
  than the Info.plist says (`ports/macos/check-min-macos.sh`).
- "Start as a screen saver after" works again after the app was replaced by a
  copy with another kind of signature, such as TestFlight by a direct download.
  The app checks its background helper at launch and when the setting is
  applied, and registers it again when it is out of date or does not start.
- The screen saver no longer drops to about half its frame rate on 4K displays.
  Each frame is submitted to the GPU before the one before it is read back; the
  binary, merger, three-body and tidal scenes were slow on most launches.

## Black Hole: voxel view fixes

- A capture of the voxel view in the single scene ran the flight optics pass
  without a vertex buffer, which crashed some drivers. The voxel path no longer
  runs it (the live voxel view never did).
- Tidal disruption: the cube view now models a body wide enough for its debris
  stream to stay in frame and return (an artistic mass ratio), shows the debris
  in color instead of black and clipped white, and a still advances to its own
  time.
- The HUD no longer prints "pace 0.00" in the voxel view.
- A still reads the object ticker at the capture time.

## Black Hole: temperature sensors on CIX Sky1

- Thermal protection now finds the CPU and GPU sensors on Sky1 boards. It
  reported "sensor unavailable" there before and never slowed down.

## Black Hole: NVIDIA GPU temperature

- With the NVIDIA proprietary driver the GPU temperature was invisible to
  thermal protection. It is now read through NVML, loaded at run time, and
  only when the NVIDIA GPU is the one drawing.

## Lock screen: thermal limits

- A lock-renderer policy that set any `NCZ_FEED_*` thermal value switched Black
  Hole's own limits off, so a hot machine kept drawing at 30 fps. Both now
  apply and the stricter wins.
- Back-off points: CIX Sky1 warm at 78 C and hot at 85 C; NVIDIA warm at 80 C
  and hot at 87 C. Other CPU and AMD sensors keep their own limits.

## Black Hole: sizes against the horizon

- The scale reference, mass and radius readouts, tidal disruption and several
  catalog entries are corrected so that sizes against the horizon are accurate.

## Lock screen: mode "off"

- With the saver mode set to "off" the lock-screen feed now starts nothing. It
  used to pick a random saver.

## Black Hole: M87* and Sagittarius A* framing

- The two presets open on a long lens with more exposure, so the ring fills the
  frame. The camera distance and light paths are unchanged.
- Both pin a prograde flow. A random direction used to move the bright side
  from launch to launch and could leave the ring small and faint.
- M87* keeps its jet.

## Black Hole: feeding quasar

- The quasar scene and TON 618 show a hole that is feeding. Filaments and
  clumps spiral in from a wide reservoir, heat from dull red to white and
  vanish at the shadow. Six bodies are always on their way in at different
  stages: giants and gas clouds are drawn out into streams that flare in the
  disk, small stars disappear whole. The queue does not repeat.
- Two bright, narrow, straight jets after images of Cygnus A, M87 and 3C 273:
  a white spine in a blue sheath, compact knots moving outward, and hot spots
  with lobes at the ends (`docs/BLACKHOLE-FIDELITY.md`).
- New framing, low over the disk through a long lens, for the quasar presets
  and for quasars chosen by scene rotation.
- New option `scale-reference`, on by default, in every scene: something
  familiar at its true size against the hole, from a city to Neptune's orbit
  by mass. About 43 Solar Systems fit across the horizon of TON 618.
- The feeding quasar is paced at an even 30 frames a second (24 at the least)
  and uses the time for resolution. Other scenes keep 60.
- The brown dust wall behind the quasar is much thinner. `torus-density`
  restores it, and `folded-disk=off` keeps the plain disk.

## Hive worker screensaver

- The Hive screen lists the subscription seats (Codex, Freebuff,
  Antigravity, Grok, Muse Code, Hanzo and any other the bus reports) between
  the running and finished jobs: state, host, job and model for each.
  Freebuff and the other expected seats stay listed, as `! OFFLINE`, when
  nothing reports for them. `NCZ_HIVE_SEATS` sets the expected list. The
  data comes from the job and agent documents the screen already reads.
- One failed bus poll no longer dims the screen or raises the `STALE`
  warning. That takes two failures in a row.
- `hive_gles3`: a light Hive data screen in the Black Hole HUD's own style
  (the same yellow pixel font and corner/marquee layout), showing this host's
  worker state, fleet counts, running jobs and a ticker of recent completions
  and failures. It reads the Hive bus with two read-only GETs (`/v1/jobs`,
  `/v1/agents`) on a background thread, keeps the last good snapshot and marks
  it STALE with its age when the bus fails, and redraws one to two times a
  second.
- The launchers prefer `hive_gles3` while this host has an active Hive worker
  (build-busy marker, claimed job, or the worker unit), so hosts running
  workers skip the heavy GL savers; `dev.ncz.screensaver` `hive-saver-policy`
  (`auto`, `always`, `off`) controls the rule.
- `hive_gles3`: the data screen now keeps moving and uses a green phosphor
  look. The ticker scrolls at a steady rate, the job list scrolls as a marquee
  or drifts in a slow wobble when it fits, all text orbits a few pixels every
  60 seconds for burn-in protection, a block cursor blinks after the host
  name, new rows type in and finished rows fade out. A slight glow and faint
  scanlines are on by default. `dev.ncz.screensaver` `hive-saver-palette`
  selects `phosphor` (default), `amber` (the Black Hole yellow) or `mono`
  (white). Scroll and cursor are redrawn at a 10 fps cap (2 fps on battery or
  a weak GPU class); the data itself refreshes at 1-2 fps.

## Black Hole 0.1.12 (macOS and Windows installers, Linux package, Mac App Store) / ncz-screensavers 0.8.31 (2026-12-20)

- Every option has a plain-English label and description, grouped into
  Scene, Camera, Look, Jets, Sky, Image, Physics, Geometry, Overlay and
  System. The settings windows on every platform read them.
- New option `data-screen` (default on) turns the data screen on other
  displays off. `flightplan` is a list of the real encounters.
- macOS: one native Settings window (Command-comma in the app; Options... >
  Open Settings in System Settings > Screen Saver), with Reset to Defaults.
  It replaces the separate NCZ Black Hole Settings app, which the installer
  now removes. Settings refuses mass and nebula values the renderer would
  not start with.
- macOS app: full screen and window (Control-Command-F, View menu); Esc
  leaves full screen and no longer quits; data screens follow full screen;
  restarts keep the window mode; Help menu with support and privacy links.
- Mac App Store edition (NCZ Black Hole): the same app, sandboxed, with its
  own screen saver mode that starts it after an idle time you choose.
- Minimum hardware is a mid-range GPU or iGPU (maintainer decision, 2026-12-13).
  Low-end integrated graphics such as Intel Iris Xe can render it but are
  slow and are not a supported target.
- Windows: the first run of each scene compiles shaders for about 10 to 14
  minutes. The result is cached afterwards, per scene.
- Lock-screen saver: when no `NCZ_SAVER_RENDER_DIV` or `lock-render-divisor` is
  set, the feed picks the smallest render divisor (1-8) that keeps heavy scenes
  under a per-scene pixel budget (1080 lines at the panel aspect, the Black
  Hole scene cap for the GPU score, or 1.3 megapixels for the four heaviest
  scenes on GPUs that are not strong), never below 960x540. When no scene
  is pinned the rotation is active and the budget follows the heaviest scene
  the rotation can show instead of the plain default. The startup log
  names the divisor, render size, and why. Explicit settings still win.
- Known issue: the 0.8.31 Linux packages were built without running the
  test suite. One test (`blackhole-round2-capture`) needs re-measured
  reference values; all other tests pass.

## Black Hole 0.1.11 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.30 (2026-12-18)

- During a flight encounter the disk is drawn in the camera's frame in every
  style. The classic style kept the seeded spin axis, so the lensed disk
  could show flat and edge-on while the enhanced style showed it correctly.
- Scene rotation keeps going when the GPU allows only two scenes: the two now
  alternate instead of rotation stopping after the first pick.
- macOS: the saver keeps its renderer when a scene rotation restarts it in
  place (the relay file is reopened instead of recreated).

## Black Hole 0.1.10 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.29 (2026-12-13)

- With two or more screens, one screen draws the black hole and the others show
  a live data screen about the same object: its name and type, the system and
  companion star, where it is and how long its light takes to reach Earth,
  distance, mass, spin and viewing angle with how each was established, live
  telemetry and a scrolling description. During a flight encounter it also
  states the camera's trajectory: the Kepler hyperbola's eccentricity and
  closest approach, the speeds and the bend of the path. The whole sheet
  drifts slowly so no text stays on the same pixels. On macOS the second
  display shows it by default; set `NCZ_BH_SECOND_SCREEN=mirror` to mirror the
  scene instead. New options `screen-role`, `session`, `data-fps`; see
  `docs/BLACKHOLE-DATA-SCREEN.md`.
- One fact engine for single and dual displays (new `fact-layout` option);
  seeded no-repeat, shot-aware scheduler, confidence-tagged values on the data
  screen.
- The top-left readout labels a flight as `traj <plan>` with its eccentricity
  and closest approach instead of the plan name alone.
- Linux: the data screen is in the `ncz-screensavers` 0.8.29 package; the
  launcher shows it on the second output.

## Black Hole 0.1.9 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.28 (2026-12-13)

- macOS: the screen saver now draws inside the saver itself, through a frame
  relay, so it no longer renders black on the lock and idle screens. It stops
  its helper processes when it is dismissed.
- One engine for Linux, macOS and Windows: the same shader, options, presets
  and catalog build every platform's package, so a scene looks the same
  everywhere. The default scene is random, picked from the catalog, and the
  opening shot lasts 12 to 20 seconds.
- Windows: the installer comes in two flavors, `NCZ-BlackHole-Setup` (machine
  wide, needs admin) and `NCZ-BlackHole-UserSetup` (current user only, no
  admin). The screen saver starts one engine per monitor and shows up in
  Screen Saver Settings as "NCZ Black Hole". Uninstall removes only the files
  the installer wrote.
- Capture runs (`--capture`) no longer read or change the remembered scene
  list, so a capture depends only on its seed.
- The catalog grows to 193 objects (Gaia DR4 dormant black holes including
  BH27, BlackCAT and merged WATCHDOG and XRBCat candidates), with companion
  star classes, orbital periods and confidence labels. Companion stars render
  by class with limb darkening, granulation and a corona.
- Seeded fast-spinning single holes on mid and strong GPUs are shown ray-traced
  (Kerr) with the flattened shadow. Spin and color variety, a physical color
  mode and new palettes.
- Linux: the screen saver is updated by this package alone; engine, shader,
  schema, presets and catalog all come from the deb. The optional probe
  flight-plan script and its (disabled by default) rotation timer ship in the
  package.
- Known limits: the macOS and Windows installers are not code-signed or
  notarized (the macOS package is ad-hoc signed, so Gatekeeper asks once). The
  macOS saver shows the same picture on every display and does not rotate
  scenes while it runs; Windows keeps its first scene until restart. On Intel
  Iris Xe and similar GPUs the first start on Windows can take several minutes
  while the driver compiles the shader.

## Black Hole 0.1.8 (macOS and Windows installers) / ncz-screensavers 0.8.26 (2026-12-08)

- Black Hole: each launch shows a real object from the catalog, picked at
  random. Its measured mass, spin, viewing angle, accretion state and jets set
  the scene wherever the option is left on automatic: quiet nuclei such as
  Sagittarius A* get a hot, faint flow instead of a bright disk, dormant black
  holes have no disk, and jets appear only where one is observed. `catalog-
  object=off` keeps the procedural scenes.
- Black Hole: a marquee along the bottom names the object and scrolls everything
  the catalog records about it: description, type, host, distance and how it was
  measured, mass with its range, method and confidence, spin, inclination,
  science notes and sources.
- Black Hole: time compression: the telemetry shows how much physical time the
  disk motion has covered and how much faster or slower than real time the scene
  runs, from the object's mass.
- Black Hole: masses come from the published value, or are drawn inside the
  published range; where the catalog has no mass, a value for the object's class
  is used and labeled illustrative. Large numbers use K, M, B and T.
- Black Hole: runtime shader specialization is on by default (`NCZ_BH_SPEC=0`
  turns it off). Drivers without parallel shader compile, such as Mali, bake
  once at start (`NCZ_BH_SPEC_SYNC=0` turns that off).
- Black Hole: laptops with NVIDIA hybrid graphics render on the NVIDIA GPU on
  Linux (`NCZ_GPU=integrated` keeps the integrated one); the Windows build asks
  for the discrete GPU.
- Black Hole: catalog: Phoenix A is named; the TON 618 preset is marked disputed
  like its catalog row.
- Black Hole: the result of each scene's shader specialization is saved, so
  later runs of that scene skip the observation window. The first time a scene
  runs on a GPU, a short "optimizing" screen explains the wait.
- Black Hole: in the tidal-disruption scene the star reaches its closest
  approach about 5 seconds in, already in frame, instead of crossing empty sky
  first.
- Black Hole: macOS: a very heavy frame no longer keeps the GPU busy back to
  back, which could make the whole display look frozen.
- Known issue: on Intel Iris Xe and similar mobile GPUs, mainly on Windows, the
  first start can take several minutes while the driver compiles the ray tracer
  (about 6 minutes measured on a Surface with Iris Xe). The screen shows a
  "first run" message meanwhile. The driver saves the result, so later starts
  take seconds.

## Black Hole 0.1.7 (macOS and Windows installers) / ncz-screensavers 0.8.25 (2026-12-08)

- Black Hole: optional runtime shader specialization, `NCZ_BH_SPEC=1`, off by
  default. After a short observation window the engine bakes the values that do
  not change into the shader, checks the result against the generic shader with
  a speed trial, and keeps it only if it is at least 15 percent faster. Measured
  on Linux and macOS: the tidal-disruption scene went from 83 to 23 ms per frame
  on an Intel iGPU and from 109 to 25 ms on an Apple GPU. Software renderers
  always run the generic shader. Drivers without parallel shader compile can opt
  in with `NCZ_BH_SPEC_SYNC=1`. Windows (Direct3D 11 through ANGLE) measured
  181 to 52 ms per frame on one Intel Iris Xe laptop, after a first-launch
  shader compile that can take minutes.
- Black Hole: the plunge flyby starts mid-dive instead of at rest.
- Black Hole: quasar jets sweep with the observed precession cone.
- Black Hole: telemetry gives mass, horizon size and light-crossing time in
  plain units; the render readout shows only the GPU name.
- Black Hole: the telemetry corners no longer run into the project link on
  portrait displays.
- Black Hole: scenes rotate under the lock feed.
- Black Hole: Linux platform and performance fixes (relaunch environment, GL
  state restore, TAA history, frame governor, noise and sky caches).

## Black Hole 0.1.5 (macOS and Windows installers)

- First public installers: `NCZ-BlackHole-0.1.5.dmg` (app, settings app, screen saver) and
  `NCZ-BlackHole-Setup-0.1.5.exe`. Builds are not notarized or code-signed; see docs/BLACKHOLE-INSTALL.md.
- Default scene is `random`, rotating every 5 minutes; scenes the GPU cannot hold are dropped and remembered.
- macOS: the saver is dismissed by input polling; the Dock and menu bar hide in fullscreen; one engine per display.
- Render scale starts from a 1080p pixel budget on large panels.
- Settings read presets from flat or grouped folders.
- Known issues with measurements: docs/KNOWN-ISSUES.md.

## Unreleased

- Refresh: the hermetic pytest coverage for `tools/bh-body-volumes.py`
  (`tools/tests/test_bh_body_volumes.py`) and its review verdict were refreshed
  onto `master` at edf6c7a5. The branch keeps its coverage and incorporates the
  target's newer code. The `tools/tests/` suite shows the same pre-existing
  failures before and after; failures did not grow versus the target.
- Black Hole: restore the telemetry overlay pieces a stacked-line carry had
  dropped from `src/blackhole_overlay.c`: the ANGLE device-name parser, the
  plain-unit readout formatters, the scene-size glyph scaling, the marquee and
  the caption layout above the promo/fact stack (with its accuracy tag), the
  promo-collision guard on the bottom corners, and the lifted-promo fit check.
  The header still declared them and the engine's tests still called them, so
  the carry broke the link and reverted the caption and marquee behaviour. The
  instanced glyph pass and the R8 `.r` sampling the carry was meant to bring
  are already in the restored file.
- bh-verify: restore the repository check to `git rev-parse --resolve-git-dir`
  (a linked worktree or submodule has `.git` as a file, which `[ ! -d ]`
  refuses), the compare rule that excuses a test only when EVERY base round
  failed it, the `setups_count_ok`/`setups_all_zero` guards on `verified`, and
  globbing-safe word splitting in `normalize_path`. Four regression tests pin
  each.

- Black Hole: the EHT telescope blur is off by default for Sagittarius A* and
  M87* (both presets now ship `eht-beam=0`, keeping their palette and physics
  values). A new `eht-look` on/off toggle in the Look group turns the 20 µas
  Event Horizon Telescope look back on, from the Linux/Singularity settings
  pane, the Windows settings app and the Mac saver; the advanced `eht-beam`
  value still wins when set. Scenes without a known mass and distance keep the
  sharp image. It shows as a checkbox beside the palette controls in the
  Windows Settings dialog (the widget sits on the same option row as every
  other Look entry and the file it saves to is shown in the Settings dialog;
  the value round-trips through that file on save and reload) and in the
  Linux pane's Look section. The repo has no macOS settings UI; the Mac saver
  runs the same engine, which reads the option from the same config file.

- Black Hole starts at native resolution, capped at 1080p on Mali and on Intel
  above 1440 lines, instead of starting at half resolution on a weak GPU class.
  The render-scale controller still steps down only when frames miss the 40 ms
  target. Every other shader screensaver keeps its current default.

- Add Screensaver and Wallpaper quick settings tiles, visible by default. The
  Screensaver tile opens the plugin's settings page; the Wallpaper tile opens a
  self-contained detail page that shows the current picture and offers a
  "Choose picture" button that writes the chosen file to the desktop wallpaper
  setting (`dev.sinty.desktop` `background-picture-uri`), disabled when the
  desktop schema or key is missing. Both can be hidden or reordered in the
  Quick Settings editor.

- Add opt-in mass-dependent tidal stretching, capture and debris in Black Hole.
  Use `--tidal=auto` or `--tidal=strong` to enable the model.
- Add six named Black Hole objects with sourced estimates and optional captions.
- Make the sky-object catalog generator build the notes it ships with.
  `tools/bh_sky_catalog.py --check` exited 2 on eight of the thirty object
  blocks: five on the Sources lines that say "Identifier not located in this
  session" (now kept under a `not-located-` key, which states exactly what the
  line is), two on caption numbers the notes state in their own prose but no
  emitted column carries (the Crab's explosion year, the Vela remnant's age),
  and one because the Coalsack is a dark nebula filed with the star clusters.
  The two generated tables, `data/blackhole-sky-objects.tsv` and
  `data/blackhole-sky-sources.tsv`, are now committed and the build writes
  them.
- Stop publishing a distance a note says must stay blank. The not-published
  guard only fired when a bullet had no digits at all, so a bullet that said
  "the row leaves distance blank" after mentioning a measurement still
  published one: the Trifid got 0.24 pc, which is the SDSS-V paper's angular
  *resolution*, and Centaurus A got 3,800,000 pc. The bullet's "Row:" clause
  now decides the column, as the notes intend, so those rows and the Wild
  Duck, Coalsack and G1 rows are empty and say why.
- Let the "Row:" clause decide the angular-size and physical-size columns too,
  the way it already decided the distance. The clause text lost its "Row:"
  prefix before the value regex saw it, so the regex never matched and the
  prose's first measurement won: the Veil published its 90-arcmin radius and
  18-pc radius instead of the 180 arcmin and 36 pc its clause settles, Orion
  published 85 arcmin instead of the 60 its bullet records, and Tycho's
  distance ignored its "Row: 3600 pc" clause. The committed rows now carry
  the clause's values, and `tools/tests/test_bh_sky_catalog.py` pins them.
- Correct the Omega Centauri and Veil hero `caption_note`s: both outputs are
  centre crops taken to the output's own aspect (2:1 and 1.5:1), not "square
  centre crops". The crop and the downscale are stated separately so they are
  not conflated: Omega Centauri's native 6310x3225 is already ~1.96:1, so the
  2:1 crop trims only ~2% of the frame, and the Veil's 10681x7121 is already
  ~1.5:1, so its 1.5:1 crop trims almost nothing; the large pixel reductions
  (about 81% and 89% per axis) are the DOWNSCALE to 1200x600 and 1200x800, not
  the crop. The provenance note in
  `docs/research/sky-objects/hero-provenance.md` says the same.
- Read an age from the value the note leads with, error term included.
  "222 (+2/-3) +/- 15 Myr" is 222 Myr; the old rule read the systematic error
  term's unit and published 15 Myr for the Wild Duck Cluster. The Butterfly
  Nebula's age note is corrected from "0.0022 kyr" to "0.0022 Myr", which is
  the 2,200-year event the same bullet describes.
- Stop publishing a physical size or an age a note refuses to publish. The
  physical-size and age parsers only skipped bullets matching "not published",
  so a bullet that said "not derived", "the row does not derive it", "rather
  than pretending it is a nebula size", or "so blank" still published the
  prose's first measurement: the Helix, Pleiades and Vela got their DISTANCE
  as a size, the Galactic Centre and Crab published numbers their notes call
  "not read from a primary source" or "so blank", Carina published a half-mass
  radius, and ten rows published a derived size despite "not derived". Five
  rows published an age their notes mark blank (47 Tucanae, Cygnus X, G1, the
  Galactic Centre field, the Pleiades). A bullet that refuses to publish now
  stays blank, while a "Row:" clause that settles the column still publishes.
- Keep a distance method's citation whole and consistent with its distance.
  The method cell split at the period in "et al. <year>", truncating 19 of 30
  cells mid-citation with an unclosed parenthesis ("(Woodley et al"); the
  sentence split now ignores a ". " inside an open parenthesis. Tycho's method
  also led with "4.0 kpc" while the row keeps 3600 pc; when a bullet designates
  its method outright (`method "..."`) and the prose measurement contradicts the
  settled distance, that designation is published instead.
- Round 2 of the same review: no cell is ever cut mid-word, no column ever
  shifts, and the two placeholder citations are completed. The 160-character
  cap on a method cell was a hard slice, which cut the Rho Ophiuchi cell to
  "a 4% measurem"; the cap now ends at the last word boundary at or before it.
  The "Row:" clause scanner split at any "." or ";", which cut the Rosette
  clause mid-word ("(Zhao et al. as read)"); the clause now ends only at a
  sentence-ending ". " outside any open parenthesis. The Rosette and Carina
  distance notes carry the placeholder "et al. as read" for a paper whose year
  the sources line states; both now carry the year (Zhao et al. 2018, from
  arXiv:1802.01069). A new test pins the committed table's shape: every row
  has exactly the header's 20 tab-separated fields, so an edit that drops or
  shifts a field (as round 1 did to tycho-snr, helix-nebula, g1-m31 and
  galactic-centre-field) fails the suite instead of shipping.
- Round 2 (second review): numeric cells are plain decimal, never scientific
  notation. The Virgo cluster core's distance shipped as "1.607e+07", which
  reads as a removed or corrupted value to anyone skimming the table; the
  value was present all along (16.07 Mpc = 16,070,000 pc, the note's own Row
  clause) and now ships as "16070000". `_fmt_num()` emits plain decimal for
  every numeric cell, a test rejects an exponent in any committed cell, and a
  per-row test pins the five rows the review named: Tycho's 3600 pc, the
  Virgo core's 16,070,000 pc, and the Veil's 725 pc distance / 180 arcmin /
  36 pc are all in their own columns. No column was ever deleted: the schema
  is a fixed 20 columns, and a value a note refuses to publish is an empty
  cell in that value's own column, with the distance_method column carrying
  "not published in the sources read" so the emptiness is explained. The
  g1-m31 star count was never 45 and its distance never 12000 in any shipped
  version of the table (45 is the refused physical size, 12000 the refused
  age in Myr); both are pinned empty with the note wording that refuses them.
- Round 2 (third review): the numeric formatter and the cap are hardened, and
  the schema test distinguishes a refused empty from a shift. `_fmt_num()`
  keeps the catalog's 6 significant digits at every magnitude and falls back
  to more fixed decimals for a value below the fixed-decimal range instead of
  stripping it to "0". `cap_method()` documents and pins the rfind boundary:
  a space exactly at the cap is not a cut point, and a phrase with no space
  within the cap falls back to the hard slice. `_method_contradicts_distance`
  catches IndexError as well, so a future regex-group edit cannot crash the
  build. The Pleiades caption's "about 390 light-years" is the rounded
  light-year equivalent of the 120.3 pc column (392.4 ly), which
  `check_caption` allows by design; the row is pinned as consistent. The
  schema test now allowlists the value columns whose emptiness is legitimate
  (a refused value) and fails on an empty identity/morphology/confidence/
  sources/caption cell or a value column holding the wrong kind of content,
  so a shift cannot pass and a valid refusal cannot fail.
- Round 2 (fourth review): the parenthesis fix closes every open parenthesis,
  and the schema test has one source of truth. The dangling-parenthesis fix
  appended a single ")" when a cut left a "(" open, which left a nested
  citation like "(Woodley (2007)" with its inner parenthesis dangling; it now
  appends one ")" per open parenthesis, so the cell is balanced at any depth.
  The schema test now fails a blank line with a clear message instead of a
  confusing identity-shift error, and cross-checks the committed file against
  the generator's own rendered text (render_objects), so the row count and
  the fields are validated against the build rather than two different reads.
- Round 2 (fifth review): the Pillars' quoted agency distance is reconciled
  with the precise value in a test. The review read distance_pc 2146.21 and
  the method text "7,000 light-years, that is 2,150 pc" as a discrepancy;
  they are the same distance two ways -- 2146.21 is 7,000 light-years
  converted at 0.306601 pc/ly (the precise value the row records), "2,150 pc"
  is the agency page's own rounded figure quoted verbatim, and the caveats
  carry the reconciliation ("the agency page rounding, not a parallax"). A
  new test pins that 2146.21 equals 7000 ly in pc, that the method quotes the
  agency's 2,150 pc, and that the caveats explain the rounding, so the two
  figures cannot drift apart silently. The other data-integrity claims
  (g1-m31, galactic-centre-field, helix-nebula, tycho-snr, virgo-cluster-core
  "removed values") were re-verified: every row carries 20 fields, tycho-snr
  keeps 3600 in distance_pc with the designated method in distance_method,
  and virgo-cluster-core is present with 16070000 in plain decimal. No TSV
  change was needed.
- bh-verify: match the unpadded tmpfs magic again. A rewrite dropped
  `0x1021994` and `01021994` from the `stat -f -c %T` tmpfs case, so a system
  whose stat prints `%#x` without leading zero-padding would miss the tmpfs
  scratch guard. All four spellings of TMPFS_MAGIC map to tmpfs again, and a
  regression test pins each.
- Validate the hero table the way its own rows are built. A centre crop only
  removes pixels, so it cannot stretch an image: the rule that rejected a 1:1
  trim of a 0.96:1 native was wrong, and the schema's fixed 1:1/2:1 aspect
  labels could not describe the committed table at all. The aspect column now
  states the aspect the output really has (Carina 2.06:1, Veil 1.5:1), a crop
  that removes most of the frame must say so in `caption_note`, and
  `data/blackhole-sky-hero.tsv` passes `check_heroes` for all six rows.
- Add `tools/tests/test_bh_sky_catalog.py`, registered as the `bh-sky-catalog`
  meson test when `pytest` is on PATH. Nothing in the tree ran the generator,
  which is how a tool that exits 2 on its own inputs and a hero table that
  fails its own validator both shipped green. The test builds every block in
  the research notes, pins the blank-distance and age rules, and validates the
  committed hero table.

- Add a CPU-baked Kerr shadow and thin-disk lensing for spinning single black holes.
  The new `--kerr=off|auto|on` option (default `auto`) ray-traces the shadow and
  disk crossings on mid- and strong-class GPUs when the orbit is stable and the
  thin disk is unpopulated; `on` forces it even on weak-class GPUs, `off` keeps
  the Schwarzschild image. **INTENDED look change:** the `kerr` preset now shows
  the spin-displaced Kerr shadow with the approaching disk half Doppler-brightened
  at flyby inclinations. The bake is load-independent: captures and tests run
  without a wall-clock budget, the interactive budget is calibrated from measured
  row timing (a four-second floor, capped at sixteen so load cannot extend it
  without bound), dismissal cancels the bake at the next row boundary, and two
  failed bakes fall back to the Schwarzschild image for the launch.

Default Black Hole scenes now have nearly aligned disks and jets. Pinned equatorial plans may be exactly aligned because plan jitter no longer imposes a minimum tilt.

- **INTENDED look change.** With infall enabled, every supermassive single-hole
  run adds a dusty torus, ionised line clouds and a nuclear star cluster. This
  affects about half of auto-mass launches. Use `--environment=off` to disable
  the environment or `--torus=off --clouds=off` to keep the cluster without dust
  or line clouds.

- Add the Black Hole lilac palette, eleven holiday palettes, and seeded seasonal cycling.
- Add the Black Hole frost palette and preset and an artistic disk streaks option.
- Add the Black Hole ember palette and preset with a warm blackbody ramp and reduced relativistic transport.
- Add seeded mass-dependent infall, rename the thermal palette and add an EHT telescope beam.
  Single-hole presets default to normal infall, with exceptions such as the EHT presets.
  The stellar environment suppresses the torus and nebula by default and preserves explicit settings.
- Normalize faithful disk exposure with an unshifted, spin-aware reference annulus.
- Correct Black Hole preset descriptions, option groups and uniform documentation.
- Check disk beaming and Planck transport in software-rendered frames.
- Floor spectral hardening at one in the renderer and shader.
- Verify light-travel delay moves primary and secondary disk hot spots.
- Check the radio shader’s emissivity and absorption across optical depths.
- Wrap turbulence shear phases on the CPU to retain precision at long scene times.
- Read exposure from one clipped 4×4 sample and meter captures on scene time.
- Guard telemetry readbacks, clear failed observer results and clamp LUT texture edges.
- Skip the thermal bake and shader branch when no active palette uses faithful.
- Give ring-position tests tolerance above the measured atlas error.

- A1. Corrected Black Hole option descriptions, preset accuracy labels and geometry readouts.
- A2. Spin sets the disk ISCO with a Schwarzschild horizon floor and a circular shadow.
- A3. Added CPU checks for the capture boundary, ISCO, beaming and zero-spin defaults.
- A4. The thermal palette now uses visible Planck radiance. Unshifted colours change because the old colour ramp was artistic.
- A5. Added optional light-travel delay for disk patterns on single-hole trajectories.
- A6. Added thermal hardening and a false-colour radio flow with approximate absorption.
- A7. Added turbulence shear and documented the flat-disk geometry limit.
- A8. Identified thin-lens and summed-field approximations in multi-hole preset descriptions.
- A9. Added a temporal-AA shutter and optional metered exposure adaptation.
- A10. Documented the absence of polarized emission and transport.
- A11. Measured single-hole shadow and ring-position errors across tier budgets.
- A12. Added a physics status table with CPU measurements and rendering costs.
- B. Fixed telemetry pixel-pack handling, framebuffer selection, contrast sampling and long clock gaps.

## 0.8.23 (2026-11-23)

- Black Hole: supermassive environment (dusty torus, line clouds, nuclear star
  cluster), seeded automatic disk tilt capped at 15 degrees, seeded infall
  bodies with mass-aware environments, and an EHT-style beam.
- Black Hole: ember and frost palettes; Kerr shadow with a load-independent
  bake, cancel and ring state; mass-dependent tidal disruption and debris.
- Idle-aware Black Hole console saver daemon.
- Fixed stale test expectations on master (exposure, xshadertoy sync,
  magmasimplex options).

## 0.8.22 (2026-11-18)

- Lock-hosted saver: fixed the picture showing one magnified corner (the black
  hole off in a corner, one telemetry block) when the GPU got warm. The thermal
  resize recreated the feed's off-screen buffer without updating the hack's
  window size, so the hack kept drawing at the old size.

## 0.8.21 (2026-11-17)

* Platform GPU class: a SoC GPU such as the Sky1 Mali-G720 is no longer classed weak only because the GPU topology calls it integrated; the class follows the measured cache, then the renderer table, then the SoC hint. The lock-screen saver is no longer capped to 15 fps at half resolution on Sky1 before the calibration has run. The large-display render cap for integrated GPUs follows the same rule.

## 0.8.20 (2026-11-14)

* Black Hole: four-corner telemetry overlay on by default; Settings toggle can turn it off; composition envelope keeps the singularity centred in the random look (quasar stays in). Release branch content missing from the Oct 29 0.8.19 packages is now packaged.

## Unreleased

* ncz-console-saver: fix the evdev busy-loop on removed input devices (drop
  fds on POLLERR/POLLHUP/POLLNVAL or ENODEV/EBADF, hotplug rescan, spin
  backstop) and wire in the verified-free-VT selection (utmp + TIOCSCTTY
  probe, immediate failover, automatic re-arm with doubling back-off).

* Black Hole: `flyby=sweep`, a continuous inclination sweep (Black Hole spec
  item 11). The camera holds its azimuth and distance and sweeps the viewing
  inclination from near-equatorial to near-face-on and back, one full cycle
  per `duration`, cosine-eased (zero speed at the reversal, no jump) and
  deterministic for a given seed. Two new options: `sweep-range` (0 to 90,
  default 60, the half-amplitude in degrees) and `sweep-phase` (0 to 360,
  default 0, the starting phase). `distance-min`, `distance-max`, `speed`,
  `duration`, `frame-x` and `frame-y` apply as for the other paths.
  `flyby=random` re-rolls among the seven motion paths as before; the sweep
  is a distinct, opt-in path, not part of the random pool. With
  `disk-inclination=auto` the disk follows the camera as it always has; pin
  `disk-inclination` to sweep the camera around a fixed disk instead. New
  preset `sweep` (faithful palette, sweep-range 75, duration 60).
## render-scale controller (unreleased, feat/render-continuous-scale-20261029)

`--render-scale-mode=auto` now moves the render scale continuously instead of
walking the 1.0/0.75/0.5/0.35 ladder.

* Every presented frame feeds its measured frame time into an EMA (alpha 0.25)
  and the scale steps towards the 40 ms pacer target, only outside the
  [0.85, 1.10] dead band (2 slow samples to shrink, 30 fast samples to grow).
* Step size `sqrt(target / frame_time)` (the render target is scale^2 pixels),
  quantised onto the 1/32 grid; a single shrink is capped at 1/8 and a single
  grow at 1/32, and the render target is reallocated at most once per 30
  frames.
* The scale never goes above the configured `--render-scale` and never below
  11/32; `--max-render-height` is applied after the scale, unchanged.
* New unit test `tests/test_render_scale.c` (meson `render_scale_controller`);
  design note in `docs/RENDER-SCALE-CONTINUOUS.md`.

## 0.8.16 - 2026-10-14

Tag `v0.8.16`. Package `ncz-screensavers 0.8.16` (amd64, arm64); settings
plugin `ncz-screensavers-plugin 0.3.23`.

* The saver behind the lock runs at 30 fps and full resolution by default
  (display refresh cap; 15 fps on battery; 15 fps at half resolution on a weak
  GPU). Settings: Frame rate and Render resolution on the Screensaver and Lock
  page (keys `lock-fps`, `lock-render-divisor`).
* The CPU no longer touches pixels: GPU flip/scale/swizzle into reused shared
  buffers (3072x1920 on AMD: 39 ms CPU per frame at about 10 fps before, 2 ms
  at 30 fps now).
* The unlock prompt suspends the saver (no rendering) and it continues from the
  same frame when the prompt is dismissed.
* `NCZ_FEED_RENDER_DRIVER` / `NCZ_FEED_RENDER_NODE` pin the saver's GPU;
  `NCZ_SAVER_AUTO_FPS` lowers Auto on hot-running hardware.
* Thermal warm band 15 fps (was 10); the feed logs its frame cadence and the
  renderer its cost per frame.

## 0.8.15 - 2026-10-13

Tag `v0.8.15`. Package `ncz-screensavers 0.8.15` (amd64, arm64); the settings
plugin stays `ncz-screensavers-plugin 0.3.21`.

* `ncz-screensaver-idled` honours the Singularity "Lock on Suspend" setting
  and leaves the lock before sleep to a shell that does it itself, so resume
  shows one lock screen.

## 0.8.14 - 2026-10-13

Tag `v0.8.14`. Package `ncz-screensavers 0.8.14` (amd64, arm64); the settings
plugin shipped alongside stays `ncz-screensavers-plugin 0.3.21`.

* Savers that draw their final pass to the window (Cubestorm, Noof and the
  other classics with post-processing, Magmasimplex) render behind the lock
  instead of showing a black screen.
* Magmasimplex renders on Arm Mali (Sky1).

* Lock-hosted saver: no timer freeze by default. The new default freeze mode
  `prompt` keeps the saver animating for as long as nobody touches the
  machine; it freezes on a frame only when input raises the unlock prompt (the
  lock client freezes it and draws the prompt over that frame). Before this,
  the idle saver stopped on a frame 15 seconds after it started on every
  system, because on NCZ-OS the idle saver is hosted by the lock.
* `NCZ_SAVER_FREEZE=always` keeps the old intro-then-freeze behaviour as an
  opt-in; `auto` does that on Apple T2 Macs only; an unknown value means
  `prompt`. `--print-policy` now reports `freeze=prompt`.
* The thermal governor is unchanged and remains the protection for a saver
  that animates indefinitely.

## 0.8.12 - 2026-10-12 (shipped in NCZ-OS 26.10 Preview 1)

Tag `v0.8.12`. Package `ncz-screensavers 0.8.12` (amd64, arm64); the settings
plugin shipped alongside is `ncz-screensavers-plugin 0.3.20`.

* Lock-hosted saver (`ncz-screensaver-feed`) runs cool by default. While the
  session is locked the saver renders a short intro at a capped 8 fps and half
  render resolution, then freezes after 15 seconds and hands the lock its last
  frame to keep. The freeze applies on every system.
* The freeze is negotiated: the feed sends HOLD only to a lock that announces
  HOLD support. Against an older lock it keeps the low frame rate and never
  sends HOLD, so it degrades quietly instead of faulting.
* Thermal governor: rendering pauses when a thermal sensor approaches about
  85 C and resumes once it cools. Battery-powered systems use a lower frame
  rate.
* Off-screen renderer: a GBM EGL platform fallback lets the lock-hosted saver
  animate on GPUs whose drivers lack the surfaceless platform (Arm Mali
  proprietary driver). Mesa drivers keep the surfaceless path.
* The off-screen renderer validates thermal readings and readback sizes and
  bounds resource use on resize and teardown.
* `ncz-screensaver-feed --print-policy` prints the compiled-in policy
  (`lock_fps=8 render_div=2 freeze=always freeze_after_s=15` plus the battery
  frame rate) so an installed system can be verified.
* Catalog: 74 screensavers (Black Hole, 30 hyprsaver shaders, 30 xshadertoy
  shaders, 11 classics, Fractasia, Magmasimplex). Each has a minimum GPU class
  (weak, mid, strong) in `assets/screensaver-chooser/tiers.tsv`, measured with
  `tools/measure-tiers.py`; the launcher uses it to pick savers a GPU can run.

## 0.8.11 - 2026-10-11

* `ncz-screensaver-feed`: the producer half of the lock-hosted screensaver.
  A lock client built with an out-of-process frame source presents saver frames
  instead of a static prompt; every hack gained an off-screen FBO mode.
* `ncz-screensaver-idled` delegated mode: with a lock renderer configured the
  daemon asks the shell to lock at the saver delay and the lock hosts the saver.

## 0.8.10 and earlier

See `debian/changelog`.

## Next release (not shipped)

Work on branches, not yet on `master`:

* `feat/saver-tier-manifest-20261012` - a generated saver manifest and a
  measured first-boot saver pool per GPU.
* `fix/saver-kickin-20261013` - in delegated mode the idle daemon arms no
  idle lock of its own, so the shell is the single idle-lock owner.
* `fix/plugin-settings-pane-20261012` - the settings plugin is declared
  app-shipped so its settings page is populated however late it is enabled.
* `docs/unshipped-savers-catalog-20261012` - catalog of buildable savers that
  are not in the shipped set.
