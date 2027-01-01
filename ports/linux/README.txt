NCZ Black Hole for Linux
========================

Needs a 64-bit Linux with glibc 2.36 or later (Debian 12, Ubuntu 23.04, Fedora 37 or
newer), a Wayland or X11 desktop, and a graphics driver with OpenGL ES 3.0.

Try it without installing:

    ./blackhole_gles3              full screen, Esc quits
    ./blackhole_gles3 --windowed   in a window
    ./blackhole_settings           settings

Install for your user, with entries in the application menu:

    ./install.sh

Remove it again with ./uninstall.sh.

Starting when the computer is idle
----------------------------------
GNOME and KDE Plasma do not run other screensavers, so there Black Hole starts from
the application menu. On desktops that support swayidle (Sway, Hyprland, labwc and
similar) this starts it after five minutes:

    swayidle -w timeout 300 "$HOME/.local/share/ncz-blackhole/blackhole_gles3 --saver"

It does not lock the screen.

Settings are saved in ~/.config/ncz-screensavers/blackhole.conf and used the next time
Black Hole starts.

https://www.ncz-os.com/black-hole/
Contact: contact@ncz-os.com
