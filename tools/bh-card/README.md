# Probe telemetry intro card

> **DEPRECATED 2026-11-02.** The Black Hole screensaver now draws the four-corner
> telemetry overlay itself (`src/blackhole_overlay.{c,h}`, the `telemetry`
> option), in its own GL context, as the last pass of the frame. This separate
> GTK4 window is a second client fighting the saver for the screen and measured
> on the test host exiting after 0.24 s instead of 6 s (its Gtk.Window was never added
> to the Gtk.Application, so `app.run` returns at once), so it never reliably
> showed. It is left here, unfixed, for reference and is no longer installed or
> enabled. `make-card.py` still renders stills.

A few seconds of type on black before each scene: what object the saver picked,
its class, the geometry of the metric it renders (shadow / photon sphere / ISCO
in Schwarzschild radii), the flyby, palette and seed, plus the re-roll timer.

* `make-card.py` — composes the card. Typeface **VT323** (SIL OFL 1.1, see
  `fonts/OFL.txt`), a DEC VT320 terminal face and the closest legally shippable
  equivalent of the lettering on MU/TH/UR and the Nostromo consoles. The film's
  lettering was CRT-generated, not a typeface, and the fan "MUTHUR" clones carry
  no licence.
* `ncz-bh-card` — the live overlay. Watches
  `$XDG_RUNTIME_DIR/ncz-screensaver/hack.log` for a new
  `[diag] blackhole launch seed=…` line and shows the card for a few seconds on
  a fullscreen GTK4 window. It is **non-focusable** on purpose: a card that takes
  activation makes the compositor hide the saver's surface and the supervisor
  exits (measured). After the card closes it re-checks that the saver is running
  and restarts it if not.

Install on a host:

```
install -m0755 ncz-bh-card ~/.local/bin/
install -m0644 fonts/VT323-Regular.ttf ~/.local/share/fonts/
# user unit: ncz-bh-card --watch --seconds 6
```

Values shown are only ones the engine resolves. Normalised art knobs
(`radius`, `temp`, `density`) are deliberately omitted — they are not kelvin or
solar masses. `spin a/M`, `mass ratio` and `separation` are engine options that
the engine does not currently report in its diagnostics, so the card omits them
rather than guessing; adding them to the `[diag] blackhole scene=…` line is the
one-line engine change that would let the card show them honestly.
