#!/usr/bin/env python3
"""ncz-bh-console: a colour ASCII black hole for text consoles (burn-in screensaver).

Pure Python 3 standard library, tuned to cost almost no CPU (see "CPU budget").

Each character cell is one light ray traced through a Schwarzschild black hole (r_s = 1).
The photon orbit  u'' + u = 1.5 u^2  is integrated once into a table r(phi; b) (cached on
disk), so the picture is physics drawn with characters:

  * the shadow (b < 3*sqrt(3)/2) is black, ringed by a thin photon-ring halo
  * a thin Keplerian accretion disk, Doppler-beamed: the side moving towards you is brighter
    and bluer, plus the arching image of its far side and the underside image below the hole
  * a procedural star field bent by the hole into arcs and echoes
  * blackbody colour from the disk temperature, shaded with an ASCII density ramp
  * an information panel (host, IP, OS, kernel, uptime, load, memory, disk, time) that
    drifts between the corners so the text itself never sits still

Colour follows the terminal: 24-bit when COLORTERM says so, 256 colours on xterm-256, and a
16-colour fallback for the Linux virtual console. Any key exits.

CPU budget: the ray geometry (shadow, ring, stars, disk radius/Doppler per cell) is computed
once per camera pose and reused; the pose changes slowly (a few seconds of work per ~half
minute). Per frame only the rotating disk texture is updated (two sine lookups per disk cell),
at 2 frames per second, and only cells that changed are written to the terminal. The process
renices itself to 19. Typical cost: well under 1 percent of one core (measure with --bench).

  ncz_bh_console.py                 run until a key is pressed
  ncz_bh_console.py --idle SECONDS  exit after SECONDS (for a service)
  ncz_bh_console.py --frame         print one frame as ANSI and exit (preview / test)
  ncz_bh_console.py --bench         report CPU seconds per simulated minute and exit
  options: --fps N (default 2)  --depth 16|256|24  --blocks  --size COLSxROWS  --no-info
"""

import array
import math
import os
import select
import shutil
import socket
import subprocess
import sys
import time

B_CRIT = 1.5 * math.sqrt(3.0)           # photon-capture impact parameter, r_s = 1
R_ISCO = 3.0
R_OUT = 11.0
PHI_MAX = 4.0 * math.pi
DPHI = 0.025
NPHI = int(PHI_MAX / DPHI) + 2
NB = 200
B_MAX = 30.0
INF = 1.0e30

RAMP = " .'`,:;-~=+*x%#@"
RAMP_BLOCKS = " .:-=+*#%@"
SIN_N = 1024
SIN_LUT = [math.sin(2.0 * math.pi * i / SIN_N) for i in range(SIN_N)]


# ---------------------------------------------------------------- orbit table
def _cache_path():
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return os.path.join(base, "ncz-bh-console", "orbit-v2-%d-%d.bin" % (NB, NPHI))


def build_orbit_table():
    """radii[i*NPHI + k] = r at phi = k*DPHI for impact parameter b_i; sweep[i] = total angle."""
    path = _cache_path()
    try:
        with open(path, "rb") as f:
            radii = array.array("f")
            radii.frombytes(f.read(NB * NPHI * 4))
            sweep = array.array("f")
            sweep.frombytes(f.read(NB * 4))
        if len(radii) == NB * NPHI and len(sweep) == NB:
            return radii, sweep
    except (OSError, ValueError):
        pass
    radii = array.array("f", [INF]) * (NB * NPHI)
    sweep = array.array("f", [PHI_MAX]) * NB
    for i in range(NB):
        b = B_CRIT + (((i + 0.5) / NB) ** 2) * (B_MAX - B_CRIT) + 1e-4
        u, du, phi = 0.0, 1.0 / b, 0.0
        base = i * NPHI
        for k in range(1, NPHI - 1):
            # RK4 on u'' = -u + 1.5 u^2
            a1 = -u + 1.5 * u * u
            u2, d2 = u + 0.5 * DPHI * du, du + 0.5 * DPHI * a1
            a2 = -u2 + 1.5 * u2 * u2
            u3, d3 = u + 0.5 * DPHI * d2, du + 0.5 * DPHI * a2
            a3 = -u3 + 1.5 * u3 * u3
            u4, d4 = u + DPHI * d3, du + DPHI * a3
            a4 = -u4 + 1.5 * u4 * u4
            u += DPHI * (du + 2 * d2 + 2 * d3 + d4) / 6.0
            du += DPHI * (a1 + 2 * a2 + 2 * a3 + a4) / 6.0
            phi += DPHI
            if u <= 0.0 and phi > 0.5:
                sweep[i] = phi
                break
            radii[base + k] = 1.0 / u if u > 1e-9 else INF
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        tmp = path + ".tmp%d" % os.getpid()
        with open(tmp, "wb") as f:
            f.write(radii.tobytes())
            f.write(sweep.tobytes())
        os.replace(tmp, path)
    except OSError:
        pass
    return radii, sweep


# ---------------------------------------------------------------- colour
def blackbody_rgb(kelvin):
    """Approximate Planckian colour (Tanner Helland fit)."""
    t = max(1000.0, min(40000.0, kelvin)) / 100.0
    if t <= 66:
        r, g = 255.0, 99.4708025861 * math.log(t) - 161.1195681661
    else:
        r = 329.698727446 * ((t - 60) ** -0.1332047592)
        g = 288.1221695283 * ((t - 60) ** -0.0755148492)
    if t >= 66:
        b = 255.0
    elif t <= 19:
        b = 0.0
    else:
        b = 138.5177312231 * math.log(t - 10) - 305.0447927307
    return (max(0.0, min(255.0, r)), max(0.0, min(255.0, g)), max(0.0, min(255.0, b)))


def vivid(rgb, gamma=1.55):
    """Pull a pale blackbody tint towards its hue so colour survives on a 16/256-colour console."""
    return tuple(255.0 * (min(255.0, c) / 255.0) ** gamma for c in rgb)


def hash2(a, b):
    n = (a * 374761393 + b * 668265263) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / 16777216.0


def star_at(dx, dy, dz, seed):
    """Procedural sky: (brightness 0..1, kelvin) for a unit direction, or (0, 0)."""
    lon = math.atan2(dy, dx)
    lat = math.asin(max(-1.0, min(1.0, dz)))
    cx = int((lon + math.pi) / (2 * math.pi) * 360)
    cy = int((lat + math.pi / 2) / math.pi * 180)
    band = math.exp(-((dz * 0.8 + dx * 0.35) / 0.35) ** 2)      # faint galactic band
    if hash2(cx + seed, cy) > 0.011 + 0.03 * band:
        return 0.0, 0.0
    return hash2(cx, cy + 977 + seed) ** 3.0, 3000.0 + 22000.0 * hash2(cx + 31, cy + seed)


# ---------------------------------------------------------------- system information
def _read(path, default=""):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return default


def local_ips():
    ips = []
    try:
        out = subprocess.run(["ip", "-o", "-4", "addr", "show", "scope", "global"],
                             capture_output=True, text=True, timeout=3).stdout
        for line in out.splitlines():
            parts = line.split()
            if "inet" in parts:
                ips.append(parts[parts.index("inet") + 1].split("/")[0])
    except (OSError, subprocess.SubprocessError):
        pass
    if not ips:
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.connect(("192.0.2.1", 9))
            ips.append(s.getsockname()[0])
            s.close()
        except OSError:
            pass
    return ips[:3]


def system_lines():
    """(text, kind) lines; kind 'h' heading, 'ip' address, 'n' normal."""
    host = socket.gethostname()
    pretty = ""
    for line in _read("/etc/os-release").splitlines():
        if line.startswith("PRETTY_NAME="):
            pretty = line.split("=", 1)[1].strip().strip('"')
    un = os.uname()
    try:
        up = float(_read("/proc/uptime", "0 0").split()[0])
    except ValueError:
        up = 0.0
    d, h, m = int(up // 86400), int(up % 86400 // 3600), int(up % 3600 // 60)
    upt = ("%dd %dh" % (d, h)) if d else ("%dh %dm" % (h, m))
    load = "%.2f %.2f %.2f" % os.getloadavg()
    mem = {}
    for line in _read("/proc/meminfo").splitlines():
        k, _, v = line.partition(":")
        mem[k] = int(v.split()[0]) if v.strip() else 0
    mt, ma = mem.get("MemTotal", 0) / 1048576.0, mem.get("MemAvailable", 0) / 1048576.0
    try:
        st = os.statvfs("/")
        dt = st.f_blocks * st.f_frsize / 1e9
        du = (st.f_blocks - st.f_bfree) * st.f_frsize / 1e9
        disk = "root %.0f/%.0f GB" % (du, dt)
    except OSError:
        disk = ""
    temp = ""
    for z in range(4):
        v = _read("/sys/class/thermal/thermal_zone%d/temp" % z).strip()
        if v.isdigit() and int(v) > 1000:
            temp = "  %dC" % (int(v) // 1000)
            break
    lines = [(host, "h")]
    if pretty:
        lines.append((pretty, "n"))
    for ip in local_ips() or ["no address"]:
        lines.append(("IP  " + ip, "ip"))
    lines.append(("kernel %s   up %s" % (un.release, upt), "n"))
    lines.append(("load %s   mem %.1f/%.1f GB" % (load, mt - ma, mt), "n"))
    lines.append(((disk + temp).strip(), "n"))
    lines.append((time.strftime("%a %d %b %H:%M"), "n"))
    return [l for l in lines if l[0]]


# ---------------------------------------------------------------- renderer
class Scene:
    """Static geometry for one camera pose, plus the cheap per-frame disk update."""

    def __init__(self, cols, rows, ramp, seed=7):
        self.cols, self.rows, self.ramp, self.seed = cols, rows, ramp, seed
        self.view_rows = max(6, rows)
        self.scale = 7.2 / (self.view_rows / 2.0)
        self.radii, self.sweep = ORBIT

    # -- pose (heavy, once per ~30 s)
    def build(self, theta_deg, off_c, off_r):
        th = math.radians(theta_deg)
        ct, st = math.cos(th), math.sin(th)
        cols, vr, sc = self.cols, self.view_rows, self.scale
        cx, cy = (cols - 1) / 2.0 + off_c, (vr - 1) / 2.0 + off_r
        static = [[None] * cols for _ in range(vr)]     # (ch, rgb) fixed cells
        disk = []                                       # (r, c, a1, w1, a2, w2, base, rgb)
        radii, sweep = self.radii, self.sweep
        for r in range(vr):
            y = (cy - r) * sc
            for c in range(cols):
                x = (c - cx) * sc * 0.5
                b = math.hypot(x, y)
                if b <= B_CRIT:
                    static[r][c] = (" ", None)
                    continue
                q = y / b
                if b >= B_MAX:
                    static[r][c] = self._sky(x, y, b, ct, st, math.pi)
                    continue
                t = math.sqrt((b - B_CRIT) / (B_MAX - B_CRIT))
                i = min(NB - 1, max(0, int(t * NB)))
                sw = sweep[i]
                base_i = i * NPHI
                phi1 = math.atan2(ct, -q * st)
                hit = None
                for k in (0, 1):
                    phi = phi1 + k * math.pi
                    if phi >= sw:
                        break
                    kk = phi / DPHI
                    k0 = int(kk)
                    ra, rb = radii[base_i + k0], radii[base_i + k0 + 1]
                    if ra >= INF or rb >= INF:
                        break
                    rr = ra + (rb - ra) * (kk - k0)
                    if R_ISCO <= rr <= R_OUT:
                        hit = (rr, phi, k)
                        break
                if hit is not None:
                    rr, phi, k = hit
                    p_x, p_y = -ct * q, x / b
                    X = rr * (math.cos(phi) * st + math.sin(phi) * p_x)
                    Y = rr * (math.sin(phi) * p_y)
                    ang = math.atan2(Y, X)
                    v = math.sqrt(0.5 / rr)
                    beta = -v * math.sin(ang) * st          # velocity component towards us
                    g = 1.0 / ((1.0 / math.sqrt(1.0 - v * v)) * (1.0 - beta))
                    shift = g * math.sqrt(max(0.05, 1.0 - 1.0 / rr))
                    t_eff = 16500.0 * (R_ISCO / rr) ** 0.75 * (1.0 - math.sqrt(R_ISCO / rr)) ** 0.25
                    t_obs = t_eff * shift
                    om = 0.09 * rr ** -1.5 * 6.0
                    base = min(1.3, (t_obs / 7200.0) ** 2.2) * (0.9 if k else 1.0)
                    a1 = 7.0 * ang + 9.0 * math.log(rr)
                    a2 = 19.0 * ang - 5.0 * rr
                    disk.append((r, c, a1, 7.0 * om, a2, 19.0 * om, base, vivid(blackbody_rgb(t_obs))))
                    static[r][c] = (" ", None)
                else:
                    ring = math.exp(-((b - B_CRIT * 1.012) / (0.07 * B_CRIT)) ** 2)
                    if ring > 0.14:
                        rgb = blackbody_rgb(5200.0 + 3200.0 * ring)
                        static[r][c] = self._shade(0.30 + 0.70 * ring, rgb)
                    else:
                        static[r][c] = self._sky(x, y, b, ct, st, sw)
        self.static, self.disk = static, disk

    def _shade(self, inten, rgb):
        v = max(0.0, min(1.0, inten)) ** 0.8
        ch = self.ramp[int(v * (len(self.ramp) - 1) + 0.5)]
        if ch == " ":
            return (" ", None)
        s = 0.35 + 0.65 * v
        return (ch, (rgb[0] * s, rgb[1] * s, rgb[2] * s))

    def _sky(self, x, y, b, ct, st, sweep):
        px, py, pz = -ct * (y / b), x / b, st * (y / b)
        cphi, sphi = math.cos(sweep), math.sin(sweep)
        br, kelvin = star_at(cphi * st + sphi * px, sphi * py, cphi * ct + sphi * pz, self.seed)
        if br <= 0.0:
            return (" ", None)
        ch = "." if br < 0.15 else (":" if br < 0.3 else ("+" if br < 0.4 else ("*" if br < 0.7 else ("#" if br < 0.9 else "@"))))
        rgb = vivid(blackbody_rgb(kelvin), 1.25)
        k = 0.35 + 0.65 * min(1.0, br * 1.6)
        return (ch, (rgb[0] * k, rgb[1] * k, rgb[2] * k))

    # -- per frame (cheap)
    def frame(self, t):
        grid = [row[:] for row in self.static]
        ramp, nr = self.ramp, len(self.ramp) - 1
        lut, n = SIN_LUT, SIN_N
        k = n / (2.0 * math.pi)
        for (r, c, a1, w1, a2, w2, base, rgb) in self.disk:
            s1 = lut[int((a1 - w1 * t) * k) % n]
            s2 = lut[int((a2 - w2 * t) * k) % n]
            inten = base * (0.62 + 0.14 * (1.0 + s1) + 0.05 * (1.0 + s2))
            v = 1.0 if inten >= 1.0 else (inten if inten > 0.0 else 0.0)
            v = v ** 0.75
            idx = int(v * nr + 0.5)
            ch = ramp[idx if idx > 3 else 3]
            sc = 0.6 + 0.4 * v
            grid[r][c] = (ch, (rgb[0] * sc, rgb[1] * sc, rgb[2] * sc))
        return grid


# ---------------------------------------------------------------- terminal output
def nearest16(rgb):
    """Map a colour to a Linux-console colour by hue (orange->yellow, blue->cyan) and brightness."""
    r, g, b = rgb
    mx, mn = max(r, g, b), min(r, g, b)
    v = mx / 255.0
    if v < 0.18:
        return 0, False
    sat = (mx - mn) / mx if mx else 0.0
    if sat < 0.20:
        return 7, v > 0.55
    d = mx - mn
    if mx == r:
        h = ((g - b) / d) % 6.0
    elif mx == g:
        h = (b - r) / d + 2.0
    else:
        h = (r - g) / d + 4.0
    h *= 60.0
    bright = v > 0.62
    if h < 22 or h >= 330:
        return 1, bright                    # red
    if h < 75:
        return 3, bright                    # orange/yellow (brown dim, yellow bright)
    if h < 165:
        return 2, bright                    # green
    if h < 205:
        return 6, bright                    # cyan
    if h < 262:
        return 4, bright or v > 0.5         # blue
    return 5, bright                        # magenta


_SGR = {}


def sgr(rgb, depth):
    if rgb is None:
        return "\x1b[0m"
    r, g, b = int(rgb[0]) >> 2, int(rgb[1]) >> 2, int(rgb[2]) >> 2
    key = (r, g, b, depth)
    s = _SGR.get(key)
    if s is None:
        r, g, b = r << 2, g << 2, b << 2
        if depth == 24:
            s = "\x1b[38;2;%d;%d;%dm" % (r, g, b)
        elif depth == 256:
            s = "\x1b[38;5;%dm" % (16 + 36 * ((r * 5 + 127) // 255) + 6 * ((g * 5 + 127) // 255) + (b * 5 + 127) // 255)
        else:
            code, bright = nearest16((r, g, b))
            s = "\x1b[%d;%dm" % (1 if bright else 22, 30 + code)
        _SGR[key] = s
    return s


def detect_depth():
    ct = os.environ.get("COLORTERM", "").lower()
    if "truecolor" in ct or "24bit" in ct:
        return 24
    return 256 if "256" in os.environ.get("TERM", "") else 16


def overlay_info(grid, lines, anchor, jitter, cols, rows):
    """Write the info panel into the grid (dim grey, IP in bright cyan)."""
    if not lines:
        return
    width = min(cols - 2, max(len(t) for t, _ in lines) + 2)
    h = len(lines)
    ac, ar = anchor
    c0 = 1 + jitter[0] if ac == 0 else cols - width - 1 - jitter[0]
    r0 = 1 + jitter[1] if ar == 0 else rows - h - 1 - jitter[1]
    c0, r0 = max(0, c0), max(0, r0)
    for i, (text, kind) in enumerate(lines):
        rgb = (120.0, 225.0, 255.0) if kind == "ip" else ((235.0, 235.0, 235.0) if kind == "h" else (140.0, 140.0, 150.0))
        for j in range(width - 1):
            if r0 + i < rows and c0 + 1 + j < cols:
                ch = text[j] if j < len(text) else " "
                grid[r0 + i][c0 + 1 + j] = (ch, rgb) if ch != " " else (" ", None)


class Output:
    """Writes only the cells that changed since the last frame."""

    def __init__(self, depth):
        self.depth = depth
        self.prev = None

    def draw(self, grid):
        d = self.depth
        prev = self.prev
        out = []
        if prev is None or len(prev) != len(grid) or len(prev[0]) != len(grid[0]):
            out.append("\x1b[2J")
            prev = None
        for r, row in enumerate(grid):
            prow = prev[r] if prev else None
            c, n = 0, len(row)
            while c < n:
                cell = row[c]
                if prow is not None and (prow[c] is cell or prow[c] == cell):
                    c += 1
                    continue
                out.append("\x1b[%d;%dH" % (r + 1, c + 1))
                last = None
                while c < n:
                    cell = row[c]
                    if prow is not None and (prow[c] is cell or prow[c] == cell):
                        break
                    ch, rgb = cell
                    if ch == " ":
                        if last != "":
                            out.append("\x1b[0m")
                            last = ""
                    else:
                        code = sgr(rgb, d)
                        if code != last:
                            out.append(code)
                            last = code
                    out.append(ch)
                    c += 1
                out.append("\x1b[0m")
        self.prev = grid
        return "".join(out)


def to_ansi(grid, depth):
    lines = []
    for row in grid:
        parts, last = [], ""
        for ch, rgb in row:
            if ch == " ":
                if last:
                    parts.append("\x1b[0m")
                    last = ""
                parts.append(" ")
                continue
            code = sgr(rgb, depth)
            if code != last:
                parts.append(code)
                last = code
            parts.append(ch)
        parts.append("\x1b[0m")
        lines.append("".join(parts))
    return "\n".join(lines)


# ---------------------------------------------------------------- main
ANCHORS = [(0, 1), (1, 1), (1, 0), (0, 0)]          # bottom-left, bottom-right, top-right, top-left


def pose(t, cols_view):
    """Slowly wandering camera: inclination and centre offset, quantised so it rebuilds rarely."""
    theta = 76.0 + 9.0 * math.sin(t * 0.021) + 3.0 * math.sin(t * 0.057)
    off_c = round(5.0 * math.sin(t * 0.011))
    off_r = round(2.0 * math.sin(t * 0.0137 + 1.0))
    return round(theta / 2.0) * 2.0, off_c, off_r


def main(argv):
    depth = detect_depth()
    idle = fps = None
    fps = 2.0
    charset = "blocks" if "--blocks" in argv else "ascii"
    info = "--no-info" not in argv
    size = shutil.get_terminal_size((110, 40))
    cols, rows = size.columns, size.lines
    for i, a in enumerate(argv):
        nxt = argv[i + 1] if i + 1 < len(argv) else ""
        if a == "--idle":
            idle = float(nxt)
        elif a == "--fps":
            fps = max(0.2, float(nxt))
        elif a == "--depth":
            depth = int(nxt)
        elif a == "--size":
            cols, rows = [int(v) for v in nxt.split("x")]
    try:
        os.nice(19)
    except OSError:
        pass
    ramp = RAMP if charset == "ascii" else RAMP_BLOCKS
    scene = Scene(cols, rows, ramp)
    cur_pose = pose(3.0, cols)
    scene.build(*cur_pose)
    lines = system_lines() if info else []
    if "--frame" in argv:
        t0 = float(argv[argv.index("--t") + 1]) if "--t" in argv else 3.0
        grid = scene.frame(t0)
        overlay_info(grid, lines, ANCHORS[0], (1, 0), cols, rows)
        sys.stdout.write(to_ansi(grid, depth) + "\n")
        return 0
    if "--bench" in argv:
        c0, w0 = time.process_time(), time.time()
        t = 0.0
        frames = 0
        builds = 0
        while t < 120.0:                      # two simulated minutes
            p = pose(t, cols)
            if p != cur_pose:
                cur_pose = p
                scene.build(*p)
                builds += 1
            grid = scene.frame(t)
            if frames % 20 == 0:
                lines = system_lines() if info else []
            overlay_info(grid, lines, ANCHORS[0], (1, 0), cols, rows)
            out = Output(depth) if frames == 0 else out
            out.draw(grid)
            frames += 1
            t += 1.0 / fps
        cpu = time.process_time() - c0
        print("%d frames, %d pose rebuilds over 120 simulated s: %.2f CPU-s  ->  %.2f%% of one core at %.1f fps"
              % (frames, builds, cpu, 100.0 * cpu / 120.0, fps))
        return 0
    import termios
    import tty
    fd = sys.stdin.fileno()
    old = termios.tcgetattr(fd)
    out = Output(depth)
    try:
        tty.setcbreak(fd)
        sys.stdout.write("\x1b[?1049h\x1b[?25l")
        t_start = time.time()
        last_info = last_anchor = 0.0
        anchor_i = 0
        jitter = (1, 0)
        while True:
            t = time.time() - t_start
            p = pose(t + 3.0, cols)
            if p != cur_pose:
                cur_pose = p
                scene.build(*p)
            if info and t - last_info > 20.0:
                lines, last_info = system_lines(), t
            if t - last_anchor > 90.0:                   # drift the panel to another corner
                anchor_i = (anchor_i + 1) % 4
                jitter = (int(t) % 4, int(t / 7) % 2)
                last_anchor = t
            grid = scene.frame(t)
            overlay_info(grid, lines, ANCHORS[anchor_i], jitter, cols, rows)
            sys.stdout.write(out.draw(grid))
            sys.stdout.flush()
            r, _, _ = select.select([sys.stdin], [], [], 1.0 / fps)
            if r:
                break
            if idle is not None and t > idle:
                break
            new = shutil.get_terminal_size((cols, rows))
            if (new.columns, new.lines) != (cols, rows):
                cols, rows = new.columns, new.lines
                scene = Scene(cols, rows, ramp)
                cur_pose = pose(t + 3.0, cols)
                scene.build(*cur_pose)
                out = Output(depth)
    finally:
        sys.stdout.write("\x1b[0m\x1b[?25h\x1b[?1049l")
        sys.stdout.flush()
        termios.tcsetattr(fd, termios.TCSADRAIN, old)
    return 0


ORBIT = build_orbit_table()

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
