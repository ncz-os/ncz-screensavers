# Capturing Black Hole screenshots (site and README)

How the stills on the Black Hole page are made. Written after several failed runs; every step below exists because skipping it broke a capture.

## Result

One 1920x1080 JPG per scene, named `black-hole-<scene>.jpg`, for the nine scenes: `single`, `binary`, `merger`, `tidal-disruption`, `three-body`, `quasar`, `galaxy-zoom`, `m87-star`, `sagittarius-a-star`. Clean engine output: no caption overlay, no watermark.

## Host

Use a Linux laptop or desktop with a real Wayland session and a GPU, logged in as the desktop user with the screen unlocked. The engine needs a Wayland socket; there is no usable offscreen path. A headless compositor (cage) also works. Do not use the orchestrator Mac: it takes over the displays and the GPU. The 0.1.10 captures used PEGASUS (4K panel, RTX 2060).

## Before you start

1. Drain the host's Hive worker (`touch ~/.config/hive-worker/drain` as the worker user) and remove it afterwards.
2. Stop the idle daemon so nothing locks the screen or launches a competing saver: `systemctl --user stop ncz-screensaver-idled`.
3. Set both idle delays to zero for the run, and note the old values (300 and 300):
   `gsettings set org.gnome.desktop.session idle-delay 0`
   `gsettings set dev.ncz.screensaver hack-idle-delay 86400`
4. The screen must be unlocked before the run. If it locks, frame callbacks stop and the engine renders nothing.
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
- The frame size is the panel's native size (3840x2160 on PEGASUS). The engine needs `timeout -s KILL`: it ignores a plain TERM while stalled.
- Same seed for every scene so the captures can be repeated.

## Picking and exporting

1. Frame 4 is the opening frame; later frames show the scene developed. Take one from about 10 to 40 seconds in, after any camera move settles. Look at them; do not pick by number alone.
2. Resize to 1920x1080 and save as JPG:
   `ffmpeg -i frame.png -vf scale=1920:1080:flags=lanczos -q:v 3 black-hole-<scene>.jpg`
3. Check the pixel size is 1920x1080 for all nine before deploying.

## Deploying

Replace the files in `assets/black-hole/` in the site tree and deploy the one site zip to both `ncz-os.com` and `www.ncz-os.com` (see the site deploy notes). The page text says which platform and size the captures come from; keep it true.

## Clean up

Delete the capture directory on the host, restore the idle settings (300 and 300), restart `ncz-screensaver-idled`, remove the drain marker.

## Known stalls

The first full runs hung when the panel was blanked or locked (idle timer) and when the scene was not pinned. Both are covered above.
