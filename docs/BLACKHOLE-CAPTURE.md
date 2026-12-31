# Capturing Black Hole screenshots (site and README)

How the stills on the Black Hole page are made. Written after several failed runs; every step below exists because skipping it broke a capture.

## Result

One 1920x1080 JPG per scene, named `black-hole-<scene>.jpg`, for the nine scenes: `single`, `binary`, `merger`, `tidal-disruption`, `three-body`, `quasar`, `galaxy-zoom`, `m87-star`, `sagittarius-a-star`. Clean engine output: no caption overlay, no watermark.

## Host

Use a Linux laptop or desktop with a real Wayland session and a GPU, logged in as the desktop user with the screen unlocked. The engine needs a Wayland socket; there is no usable offscreen path. A headless compositor (cage) also works. Do not use the orchestrator Mac: it takes over the displays and the GPU. The 0.1.10 captures used test laptop B (4K panel, RTX 2060).

## Before you start

1. Drain the host's Hive worker (`touch ~/.config/hive-worker/drain` as the worker user) and remove it afterwards.
2. Stop the idle daemon so nothing locks the screen or launches a competing saver: `systemctl --user stop ncz-screensaver-idled`.
3. Set both idle delays to zero for the run, and note the old values (300 and 300):
   `gsettings set org.gnome.desktop.session idle-delay 0`
   `gsettings set dev.ncz.screensaver hack-idle-delay 86400`
4. The idle daemon and the two settings above were not enough: the desktop locked the screen again about a minute after each unlock. Hold an idle inhibit for the run with a small script that calls `org.freedesktop.ScreenSaver.Inhibit` on the session bus and keeps running (`Gio.bus_get_sync` then `call_sync`, then a main loop), and kill it by PID afterwards.
   The screen must be unlocked before the run. If it locks, frame callbacks stop and the engine renders nothing.
5. Never kill `singularity-lockscreen`. The compositor keeps the session locked and the panel stays blank until reboot.
6. Kill stray engines by exact PID (`pgrep -x blackhole_gles3`, `kill <pid>`). `pgrep -f` also matches the wrapper shell. `pgrep -x` cannot match names over 15 characters.

## The capture command

```
NCZ_FRAME_DUMP=<dir> NCZ_FRAME_DUMP_EVERY=200 NCZ_BLACKHOLE_FIXED_SEED=7 \
timeout -s KILL 75 /usr/lib/ncz-screensavers/blackhole_gles3 \
  --render-scale-mode=fixed --render-scale=1 --adaptive=false \
  --seed=7 --scene=<scene> --preset=<scene>
```

- `NCZ_FRAME_DUMP` writes PNG frames (and `.rgba`, delete those) every `NCZ_FRAME_DUMP_EVERY` frames.
- `--scene=<scene>` pins the scene. `--preset` alone does not: the scene is random on each launch. Pass both (`single` needs only `--scene=single`).
- `--render-scale-mode=fixed --render-scale=1 --adaptive=false` keeps the frame size constant. Without it the adaptive scaler shrinks frames during the run (3840x2160 fell to 2520x1416 in a test).
- Do not set `NCZ_TEST_SURFACE_SIZE`. With a fixed scale it renders at twice that size (2560x1440 became 5120x2880), and without a fixed scale the sizes drift and are not 16:9.
- The frame size is the panel's native size (3840x2160 on test laptop B). The engine needs `timeout -s KILL`: it ignores a plain TERM while stalled.
- Same seed for every scene so the captures can be repeated.
- `--telemetry=false --promo=false --facts=false --caption=off` removes the corner readouts, the `www.ncz-os.com` line and the captions. Without them every frame carries a HUD and a watermark.
- `--randomize=off` stops the look re-rolling. Without it the run also picks up the desktop's saved screensaver options (flight plan, palette).
- `m87-star` and `sagittarius-a-star` are presets of the single-hole scene, not scenes: use `--scene=single --preset=m87-star`. `--scene=m87-star` silently falls back to another scene.
- The two presets are dark (EHT palette, dim red crescent). Left at the preset's own camera they look identical. Use `--scene=single --preset=<name> --distance-min=9 --distance-max=9 --lens=2.5` and take a frame from about 20 s in: M87* then shows its jet and Sgr A* a bare crescent.
- `binary` and `merger` look alike at the default camera. For `binary` use `--scene=binary --preset=binary --lens=0.4`: two separate holes side by side, frame about 0x1f4 at a dump interval of 50.
- `merger` (`--scene=merger --preset=merger --scene-cycle=30 --lens=0.7`) runs: two holes in orbit, a close pair, the merge, a ringdown swirl, then the remnant. The merge falls between frames 0x1d0 (holes touching) and 0x1e0 (remnant already formed) at a dump interval of 16, which is too coarse to catch it. Dump every 2nd frame and take the frames in between, or take it from the demo video (about 170 s into `NCZ-BlackHole-demo-0.1.10.mp4`, cropped to the middle 80% to drop the HUD, scaled to 1920x1080).
- Run one capture at a time on a host. Never start two engines at once.
- Framing: the engine's own cameras swing between too close and too far. Pin the single hole with `--flyby=orbit --inclination=12 --distance-min=12 --distance-max=12`. Widen or tighten the other scenes with `--lens` (below 1 widens, 2 or more tightens). Check each scene on a contact sheet before exporting.
- `tidal-disruption` is empty for its first seconds and its cycle is 110 s: run at least 130 s and take a late frame. `galaxy-zoom` opens on a far view of the galaxy; run about 100 s to reach the close view.

## Panel scale

test laptop B runs its 4K panel (eDP-1) at scale 2. At scale 2 the engine shows only the top-left quarter of the frame. Before capturing: `wlr-randr --output eDP-1 --scale 1`. After: `wlr-randr --output eDP-1 --scale 2`.

## Picking and exporting

1. Frame 4 is the opening frame; later frames show the scene developed. Take one from about 10 to 40 seconds in, after any camera move settles. Look at them; do not pick by number alone.
2. Resize to 1920x1080 and save as JPG:
   `ffmpeg -i frame.png -vf scale=1920:1080:flags=lanczos -q:v 3 black-hole-<scene>.jpg`
3. Check the pixel size is 1920x1080 for all nine before deploying.

## Deploying

Replace the files in `assets/black-hole/` in the site tree and deploy the one site zip to both `ncz-os.com` and `www.ncz-os.com` (see the site deploy notes). The page text says which platform and size the captures come from; keep it true.

## Clean up

Delete the capture directory on the host, kill the inhibit script by PID, restore the panel scale (2) and the idle settings (300 and 300), restart `ncz-screensaver-idled`, remove the drain marker.

## Known stalls

The first full runs hung when the panel was blanked or locked (idle timer) and when the scene was not pinned. Both are covered above.
