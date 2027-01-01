// SPDX-License-Identifier: Apache-2.0
#include "../../src/blackhole_flight_plans.h"
#ifdef __unix__
#define _GNU_SOURCE /* setenv/unsetenv declarations on glibc */
#endif
#include <SDL3/SDL.h>
#ifndef NCZ_SETTINGS_PANEL
#include <SDL3/SDL_main.h>
#endif
#ifdef NCZ_SETTINGS_PANEL
#else
#include <SDL3/SDL_opengles2.h>
#endif
#include "preset_rules.h"
#include "../../src/bh_shuffle.h"
#include "../../src/blackhole_season.h"
#include "../../src/bh_credits_data.h"
#ifndef NCZ_SETTINGS_PANEL
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#endif

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <memory>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

struct Opt {
    std::string name, type, def, lo, hi, label, desc, cat;
    std::vector<std::string> choices;
};

static std::vector<Opt> g_opts;
static std::map<std::string, std::string> g_val;
static std::vector<std::pair<std::string, std::string>> g_presets;
static std::map<std::string, Values> g_preset_val;
static std::string g_dir, g_conf, g_status;
/* Every process Preview started, in the order it started them. The saver runs one
 * process per non-black display, so Preview must hold them all; a single handle would
 * drop all but the last and leak the rest.
 *
 * The deleter ends the child first: SDL_DestroyProcess only frees the handle,
 * so destroying without killing would orphan the process. An already-exited
 * process is reaped by the non-blocking wait and needs no kill. A functor (not
 * a function pointer) so the handle can be built from the raw pointer alone:
 * std::unique_ptr<T, D>(pointer) with a function-pointer D does not compile. */
struct MonProcessDeleter {
    void operator()(SDL_Process *p) const
    {
        if (!p) return;
        int code = 0;
        if (!SDL_WaitProcess(p, false, &code)) {
            SDL_KillProcess(p, true);
            SDL_WaitProcess(p, true, &code);
        }
        SDL_DestroyProcess(p);
    }
};
using mon_process = std::unique_ptr<SDL_Process, MonProcessDeleter>;
static std::vector<mon_process> g_preview;

/* The plain black windows a single+blank preview covers the other displays with. They
 * are ordinary SDL windows with no renderer attached: no GPU work, no engine process,
 * the same as the black window the .scr stub opens. */
static std::vector<SDL_Window *> g_blank_windows;

static void dbg(const char *m)
{
    const char *t = std::getenv("TEMP");
    if (!t || !std::getenv("NCZ_SETTINGS_DEBUG")) return;
    std::ofstream f(std::string(t) + "/bh-settings.log", std::ios::app);
    f << m << "\n";
}

static std::vector<std::string> split(const std::string &s, char c)
{
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == c) { out.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    out.push_back(cur);
    return out;
}

static std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static void load_schema()
{
    std::ifstream f(g_dir + "blackhole-options.tsv");
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto c = split(line, '\t');
        if (c.size() < 9) continue;
        Opt o{c[0], c[1], c[2], c[3], c[4], c[6], c[7], c[8], {}};
        if (!c[5].empty()) o.choices = split(c[5], ',');
        if (o.name == "taa") o.def = "off";
        g_opts.push_back(o);
        g_val[o.name] = o.def;
    }
}

static const Opt *find_opt(const std::string &n)
{
    for (auto &o : g_opts) if (o.name == n) return &o;
    return nullptr;
}

static std::string conf_path()
{
    const char *ov = std::getenv("NCZ_BLACKHOLE_CONFIG");
    if (ov && *ov) return ov;
    const char *x = std::getenv("XDG_CONFIG_HOME"), *h = std::getenv("HOME");
    if (x && *x) return std::string(x) + "/ncz-screensavers/blackhole.conf";
    return std::string(h ? h : ".") + "/.config/ncz-screensavers/blackhole.conf";
}

static void load_conf()
{
    for (auto &o : g_opts) g_val[o.name] = o.def;
    std::ifstream f(g_conf);
    std::string line, scene, seasonal;
    bool in = false, chose_palette = false;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') { in = line == "[blackhole]"; continue; }
        if (!in) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (find_opt(k)) g_val[k] = v;
        if (k == "scene") scene = v;
        if (k == "seasonal") seasonal = v;
        if (k == "palette") chose_palette = true;
    }
    /* An older file's holiday setting becomes its Palette choice. */
    if (find_opt("palette"))
        g_val["palette"] = bh_palette_choice(seasonal.c_str(), std::string(g_val["palette"]).c_str(), chose_palette, 0);
    if (!scene.empty()) pick_scene(g_preset_val, g_val, scene);
}

static bool save_conf()
{
    std::error_code ec;
    fs::create_directories(fs::path(g_conf).parent_path(), ec);
    std::ofstream f(g_conf, std::ios::trunc);
    if (!f) return false;
    f << "[blackhole]\n";
    for (auto &o : g_opts)
        if (g_val[o.name] != o.def && !g_val[o.name].empty())
            f << o.name << "=" << g_val[o.name] << "\n";
    f.close();
    return true;
}

static void add_preset(const fs::path &path)
{
    if (path.extension() != ".conf") return;
    std::string id = path.stem().string(), nm = id;
    std::ifstream f(path);
    std::string line, section;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') { section = line; continue; }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (section == "[preset]" && k == "name") nm = v;
        else if (section == "[blackhole]") g_preset_val[id][k] = v;
    }
    g_presets.push_back({id, nm});
}

/* Presets sit either directly in presets/ or one folder down (presets/<group>/). */
static void load_presets()
{
    g_presets.clear();
    g_preset_val.clear();
    std::error_code ec;
    for (auto &e : fs::directory_iterator(g_dir + "presets", ec)) {
        if (e.is_directory(ec)) {
            for (auto &p : fs::directory_iterator(e.path(), ec)) add_preset(p.path());
        } else {
            add_preset(e.path());
        }
    }
    std::sort(g_presets.begin(), g_presets.end(), [](auto &a, auto &b) { return a.second < b.second; });
}

/* ---- monitors -------------------------------------------------------------
 * One layout choice (docs/WINDOWS-INSTALL.md): which screens show the visual, which
 * shows the science facts, which stays black. The values live in the settings file
 * next to the other options, so Preview and the saver read the same thing. */
struct MonState {
    std::string layout = "single";   /* single, twin, single+data, single+blank */
    int display = 0;                 /* index of the display that shows the visual */
    bool independent = false;        /* twin: a different scene on each display */
    int count = 1;                   /* displays SDL reports right now */
    std::vector<std::string> names;  /* one label per display */
};
static MonState g_mon;

struct LayoutChoice { const char *value, *label, *help; };
static const LayoutChoice LAYOUTS[] = {
    { "single", "Single screen",
      "The black hole on one screen only. Nothing else is touched. A computer with one "
      "screen is locked to this choice." },
    { "twin", "Both screens",
      "Both screens show the black hole. With the box below clear they show the same "
      "scene; with it set, each screen runs its own scene." },
    { "single+data", "Screen + science facts",
      "The black hole on the screen you pick, and the science facts about the same "
      "object on the other screen." },
    { "single+blank", "Screen + black screen",
      "The black hole on the screen you pick, and a plain black screen on the other." },
};

/* The values the .scr launcher reads (Windows only): HKCU, then HKLM. */

/* A value the user changed in this program wins over the registry. An option that
 * is at its default was not changed here (the file does not hold defaults), so it
 * must not hide what the installer or an earlier Save put in the registry. */
static const std::string *mon_changed(const char *name)
{
    const Opt *o = find_opt(name);
    if (!o) return nullptr;
    auto it = g_val.find(o->name);
    return it == g_val.end() || it->second.empty() || it->second == o->def ? nullptr : &it->second;
}

static void load_monitors()
{
    g_mon.layout = "single";
    g_mon.display = 0;
    g_mon.independent = false;
    if (auto *v = mon_changed("layout")) g_mon.layout = *v;
    if (auto *v = mon_changed("primary-display")) g_mon.display = std::atoi(v->c_str());
    if (auto *v = mon_changed("twin-independent")) g_mon.independent = *v == "true" || *v == "1";
}

static void scan_displays()
{
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    /* SDL_GetDisplays returns null when there is no display. Treat that as a single
     * unnamed display rather than dereferencing a null pointer or leaving names empty. */
    if (!ids || count < 1) {
        SDL_free(ids);
        g_mon.count = 1;
        g_mon.names.assign(1, std::string());
        g_mon.display = 0;
        return;
    }
    g_mon.count = count;
    g_mon.names.assign(count, std::string());
    SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    for (int i = 0; i < count; i++) {
        const char *name = SDL_GetDisplayName(ids[i]);
        SDL_Rect b = { 0, 0, 0, 0 };
        SDL_GetDisplayBounds(ids[i], &b);
        char buf[128];
        snprintf(buf, sizeof buf, "%d: %s, %dx%d%s", i, name && *name ? name : "display", b.w, b.h,
                 ids[i] == primary ? ", primary" : "");
        g_mon.names[i] = buf;
    }
    SDL_free(ids);
    /* A monitor that was unplugged falls back to the primary (docs/WINDOWS-INSTALL.md),
     * never to whatever happens to be last: the combo box must show a display the
     * saver would actually follow. */
    if (g_mon.display < 0 || g_mon.display >= (int)g_mon.names.size()) g_mon.display = 0;
}

/* Build the exact display order once: the chosen display first, then the rest in
 * order. Every index lands in range, so the preview loop cannot index outside the
 * attached displays the way chosen-index arithmetic inside the loop could. */
static std::vector<int> mon_display_order(int chosen, int covered)
{
    if (covered < 0) covered = 0;
    std::vector<int> order;
    order.reserve((size_t)covered);
    int first = (chosen >= 0 && chosen < covered) ? chosen : 0;
    order.push_back(first);
    for (int display = 0; display < covered; display++) {
        if (display != first) order.push_back(display);
    }
    return order;
}

/* Which display carries the visual: the chosen one while it still exists, else the
 * primary. A screen that was unplugged never leaves a display with nothing on it. */
static int mon_visual_display()
{
    int want = (g_mon.layout == "single+data" || g_mon.layout == "single+blank") ? g_mon.display : 0;
    if (want < 0 || want >= g_mon.count) want = 0;
    return want;
}

/* Does this layout put something on more than one screen? */
static bool mon_multiscreen()
{
    return g_mon.count > 1 && (g_mon.layout == "twin" || g_mon.layout == "single+data" || g_mon.layout == "single+blank");
}

/* The engine arguments the saver starts with, from these choices: one engine per
 * screen, the visual first, the fact screens with --screen-role=data, and the dual
 * fact layout on the scene. The .scr launcher (ports/windows/saver_stub.c) builds
 * the same list from the same settings, so Preview shows what the saver shows. */
/* The arguments for one engine process on one display. --display is appended here and
 * nowhere else, so a caller cannot end up with two of them. */
static std::vector<std::string> mon_engine_args(const std::string &exe,
                                                const std::vector<std::string> &opts, int display)
{
    /* The same window the saver's engines open: --fullscreen is the engine's window
     * flag and /s its saver mode, so Preview shows the saver's picture and not a
     * windowed one; --display names the screen this process draws on. */
    std::vector<std::string> args{exe, "--fullscreen", "/s", "--display=" + std::to_string(display)};
    /* Dual facts only where a data panel runs: twin and single+blank have none,
     * and the saver keeps the rotating facts on those scene screens. */
    if (g_mon.layout == "single+data" && g_mon.count > 1) args.push_back("--fact-layout=dual");
    for (auto &o : opts) args.push_back(o);
    return args;
}

/* The environment the fact screens read: one session id shared with the scene, and
 * the directory the state file goes in (the engine's own rules, NCZ_SESSION_DIR). */
static void mon_preview_env(std::vector<std::string> &env)
{
    char session[48];
    snprintf(session, sizeof session, "set%llx", (unsigned long long)SDL_GetTicksNS());
    env.push_back("NCZ_SESSION_AUTO=" + std::string(session));
    const char *t = std::getenv("XDG_RUNTIME_DIR"), *h = std::getenv("HOME");
    if (t && *t) env.push_back(std::string("NCZ_SESSION_DIR=") + t + "/ncz-saver");
    else if (h && *h) env.push_back(std::string("NCZ_SESSION_DIR=") + h + "/.cache/ncz-screensavers");
}

/* A plain black fullscreen window over one display, with no renderer and therefore no
 * GPU work. The window is created on the display the layout names, so single+blank
 * covers the screen that is supposed to stay dark and not the one with the visual.
 * Returns null when the display is no longer attached. */
static SDL_Window *mon_open_blank(int display)
{
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    if (!ids || display < 0 || display >= count) { SDL_free(ids); return nullptr; }
    SDL_Rect b = { 0, 0, 0, 0 };
    SDL_GetDisplayBounds(ids[display], &b);
    SDL_free(ids);
    /* A borderless window at the display's own size; a zero-sized window would be
     * placed by the desktop. Position first, then fullscreen: setting the position
     * on an already-fullscreen window only moves its windowed restore position,
     * leaving it fullscreen on the wrong display. */
    SDL_Window *w = SDL_CreateWindow("NCZ Black Hole (blank)", b.w > 0 ? b.w : 0,
                                     b.h > 0 ? b.h : 0, SDL_WINDOW_BORDERLESS);
    if (!w) return nullptr;
    SDL_SetWindowPosition(w, b.x, b.y);
    if (!SDL_SetWindowFullscreen(w, true)) { SDL_DestroyWindow(w); return nullptr; }
    SDL_Surface *surf = SDL_GetWindowSurface(w);
    if (surf) {
        SDL_FillSurfaceRect(surf, nullptr, SDL_MapSurfaceRGB(surf, 0, 0, 0));
        SDL_UpdateWindowSurface(w);
    }
    return w;
}

/* One engine process, started with these arguments and that environment. */
static SDL_Process *mon_spawn(const std::vector<std::string> &args, const std::vector<std::string> &env)
{
    /* argv points into `args`, which outlives the call below, so the pointers are
     * stable for as long as SDL_CreateProcess runs. */
    std::vector<const char *> argv;
    argv.reserve(args.size() + 1);
    for (auto &a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    /* The engine reads its session and state directory from the environment. These are
     * set for the duration of the spawn and put back afterwards, so one preview does not
     * leave its values behind for the next one or for the settings program itself.
     *
     * POSIX putenv() keeps a POINTER to the string it is given, so a name=value built
     * in a local std::string and passed as c_str() left the environment pointing at
     * freed memory as soon as the loop iteration ended, corrupting the settings program
     * and every preview spawned after it. setenv() and unsetenv() copy their arguments,
     * so nothing leaks and no freed pointer can survive; unsetenv() removes a variable
     * that was not set before this spawn. _putenv_s on Windows copies both strings as
     * well. */
    std::vector<std::pair<std::string, std::string>> saved;
    for (auto &e : env) {
        auto eq = e.find('=');
        if (eq == std::string::npos) continue;
        std::string name = e.substr(0, eq);
        const char *old = std::getenv(name.c_str());
        saved.emplace_back(name, old ? old : "");
        setenv(name.c_str(), e.c_str() + eq + 1, 1);
    }
    SDL_Process *proc = SDL_CreateProcess(argv.data(), false);
    for (auto &kv : saved) {
        if (kv.second.empty()) {
            /* The variable was not set before this spawn, so the preview must not
             * leave it set. */
            unsetenv(kv.first.c_str());
        } else {
            setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }
    }
    return proc;
}

/* End every process and blank window Preview started. The .scr stub ends all of its
 * processes together on the same input rule, so Preview does the same. */
static void stop_preview()
{
    for (auto &p : g_preview) p.reset();
    g_preview.clear();
    for (SDL_Window *w : g_blank_windows) if (w) SDL_DestroyWindow(w);
    g_blank_windows.clear();
}

/* Reap preview processes that ended on their own: Esc or input in a preview window
 * exits that engine, exactly as input on a monitor ends the saver. A process that
 * exited normally ends the whole preview, blank windows included; one that failed
 * to start is dropped and the rest keep running (the stub's early-failure rule). */
static void reap_preview()
{
    if (g_preview.empty()) return;
    for (auto it = g_preview.begin(); it != g_preview.end();) {
        int code = 0;
        if (it->get() && SDL_WaitProcess(it->get(), false, &code)) {
            if (code == 0) {
                stop_preview();
                g_status = "Preview ended.";
                return;
            }
            /* Failed to start: already reaped by the wait above, so release the
             * handle instead of running the deleter's kill on it. erase(it) hands
             * back the iterator after this entry, so the loop never touches the
             * removed position. */
            SDL_Process *raw = it->release();
            SDL_DestroyProcess(raw);
            it = g_preview.erase(it);
            continue;
        }
        ++it;
    }
    /* Nothing left running (every engine failed to start): drop stray blanks. */
    if (g_preview.empty()) stop_preview();
}

static const char *stored_value(void *, const char *name)
{
    const Opt *o = find_opt(name);
    auto v = g_val.find(name);
    return o && v != g_val.end() && v->second != o->def ? v->second.c_str() : nullptr;
}

static void launch_preview();

// New scene, colors and view; what the user chose stays (bh_shuffle.h).
static void randomize()
{
    uint32_t next = ncz_bh_randomize(uint32_t(std::strtoul(g_val["shuffle"].c_str(), nullptr, 10)),
                                     ncz_bh_shuffle_pinned(stored_value, nullptr), uint32_t(SDL_GetTicksNS()));
    if (!next) { g_status = "Every choice is yours already. Reset one to randomize it."; return; }
    g_val["shuffle"] = std::to_string(next);
    g_status = "Randomized. Press Save to keep it.";
    launch_preview();
}

static void launch_preview()
{
    /* The engine and its settings sit beside this program (SDL_GetBasePath) and the
     * working directory is that folder, the same place the .scr launcher starts the
     * engine from. Another engine, another folder or another argument set would mean
     * a different shader-cache key and a two-to-five-minute cold start. */
    std::string exe = g_dir +
        "blackhole_gles3";
    /* The screen layout is carried out here (one process for each screen), not by the
     * engine, so it is not passed on. */
    std::vector<std::string> opts;
    for (auto &o : g_opts)
        if (o.name != "layout" && o.name != "primary-display" && o.name != "twin-independent"
            && g_val[o.name] != o.def && !g_val[o.name].empty())
            opts.push_back("--" + o.name + "=" + g_val[o.name]);
    std::vector<std::string> env;
    if (mon_multiscreen()) mon_preview_env(env);

    /* Start exactly what the saver would start with these unsaved choices: one engine
     * process per display that is not a black window, the fact screen on the rest of
     * a single+data machine, and a plain black window where the layout says blank.
     * Preview showing a different count or set of arguments than the saver is the bug
     * this replaces. */
    stop_preview();

    int chosen = mon_visual_display();
    bool twin = g_mon.layout == "twin";
    bool blank = g_mon.layout == "single+blank";
    bool data = g_mon.layout == "single+data";
    /* Every display except the one carrying the visual gets its own process, twin
     * included: an independent twin is two scenes, a mirrored twin is the same scene
     * on both displays, and both need a process per display. */
    int covered = mon_multiscreen() ? g_mon.count : 1;
    std::vector<int> display_order = mon_display_order(chosen, covered);

    int started = 0;
    bool mirror = twin && !g_mon.independent && covered > 1;
    if (mirror && !env.empty()) {
        char seed[16];
        snprintf(seed, sizeof seed, "%u", (unsigned)((SDL_GetTicksNS() >> 8) % 2147483646u + 1u));
        env.push_back(std::string("NCZ_BLACKHOLE_FIXED_SEED=") + seed);
    }
    for (int i = 0; i < covered; i++) {
        /* Every display is covered once, the visual's first, as the saver's plan puts
         * it at [0]: chosen, then the rest in order. */
        int order = display_order[i];
        if (blank && i != 0) {
            /* single+blank: a plain black window, no engine process and no GPU work.
             * A display that vanished mid-preview opens nothing and counts nothing. */
            SDL_Window *bw = mon_open_blank(order);
            if (bw) {
                g_blank_windows.emplace_back(bw);
                started++;
            }
            continue;
        }
        std::vector<std::string> args = mon_engine_args(exe, opts, order);
        if (data && i != 0) args.push_back("--screen-role=data");
        SDL_Process *proc = mon_spawn(args, env);
        if (!proc) continue;
        g_preview.emplace_back(proc);
        started++;
    }
    g_status = started ? (started > 1 ? "Preview started on " + std::to_string(started) +
                                       " screens. Press Esc to return."
                                      : "Preview started. Press Esc to return.")
                       : "Could not start the preview.";
}

/* ---- window ------------------------------------------------------------
 * The layout follows the Mac settings window (another port): preset,
 * Randomize, Reset and search on top, one tab for each option group, a row for each
 * option with its description under it, and Cancel and Save below. */
#ifndef NCZ_SETTINGS_PANEL
static float g_scale = 1.f;
static ImFont *g_bold;
static const float TEXT_PX = 14.f, SMALL_PX = 12.f, LABEL_PX = 210.f;

static float px(float v) { return v * g_scale; }
static const ImVec4 GRAY(.62f, .62f, .65f, 1), ACCENT(.04f, .48f, 1.f, 1);

#endif /* NCZ_SETTINGS_PANEL */
/* Options the launcher or a test sets, and ones the renderer does not read. They are
 * kept, on their own tab, so the other tabs hold what people change. */
static bool advanced_option(const Opt &o)
{
    static const char *const names[] = { "screen-role", "session", "fact-layout", "data-fps", "lensing", "plan-jitter",
        "background-detail", "galaxies", "nebulae", "nebula-kinds", "debris", "debris-infall-rate" };
    if (o.cat == "Capture") return true;
    for (const char *n : names)
        if (o.name == n) return true;
    return false;
}

/* The tab an option is drawn on; empty when something else draws it. */
static std::string tab_of(const Opt &o)
{
    if (o.name == "preset" || o.name == "shuffle" /* set by the Randomize button */
        || o.name == "layout" || o.name == "primary-display" || o.name == "twin-independent" /* Monitors */)
        return "";
    if (advanced_option(o)) return "Advanced";
    return o.cat.empty() ? "Other" : o.cat;
}

static std::vector<std::string> tab_list()
{
    std::vector<std::string> tabs = {"Scene", "Camera", "Style", "Palette", "Jets", "Sky", "Image",
                                     "Physics", "Geometry", "Overlay", "System"};
    for (auto &o : g_opts) {
        const std::string t = tab_of(o);
        if (!t.empty() && t != "Advanced" && std::find(tabs.begin(), tabs.end(), t) == tabs.end())
            tabs.push_back(t);
    }
    tabs.insert(tabs.end(), {"Monitors", "Advanced", "About"});
    return tabs;
}

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

static bool matches(const Opt &o, const std::string &q)
{
    return q.empty() || lower(o.name + " " + o.label + " " + o.desc).find(q) != std::string::npos;
}

#ifndef NCZ_SETTINGS_PANEL
static void small_text(const std::string &t)
{
    ImGui::PushFont(nullptr, px(SMALL_PX));
    ImGui::PushStyleColor(ImGuiCol_Text, GRAY);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(t.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

/* The right-aligned label column. Leaves the cursor where the control goes. */
static void row_label(const char *text, bool changed, bool fixed)
{
    ImGui::PushFont(changed && g_bold ? g_bold : nullptr, px(TEXT_PX));
    const float left = ImGui::GetCursorPosX(), w = ImGui::CalcTextSize(text).x, col = px(LABEL_PX);
    ImGui::SetCursorPosX(left + (w < col ? col - w : 0.f));
    ImGui::AlignTextToFramePadding();
    if (fixed) ImGui::TextColored(GRAY, "%s", text);
    else ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::SameLine(left + col + px(12));
}

static void row_note(const std::string &t)
{
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(LABEL_PX + 12));
    small_text(t);
}

static bool toggle(const char *id, bool *on)
{
    const ImVec2 p = ImGui::GetCursorScreenPos(), size(px(44), px(22));
    const float y = p.y + (ImGui::GetFrameHeight() - size.y) * .5f;
    const bool hit = ImGui::InvisibleButton(id, ImVec2(size.x, ImGui::GetFrameHeight()));
    if (hit) *on = !*on;
    const float alpha = ImGui::GetStyle().Alpha;
    ImDrawList *d = ImGui::GetWindowDrawList();
    const ImVec4 track = *on ? ACCENT : ImVec4(.28f, .28f, .31f, 1);
    d->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + size.x, y + size.y),
                     ImGui::GetColorU32(ImVec4(track.x, track.y, track.z, alpha)), size.y * .5f);
    const float r = size.y * .5f - px(2);
    d->AddCircleFilled(ImVec2(*on ? p.x + size.x - r - px(2) : p.x + r + px(2), y + size.y * .5f), r,
                       ImGui::GetColorU32(ImVec4(1, 1, 1, alpha)));
    if (ImGui::IsItemFocused()) d->AddRect(ImVec2(p.x, y), ImVec2(p.x + size.x, y + size.y), ImGui::GetColorU32(ImGuiCol_NavCursor), size.y * .5f);
    return hit;
}

#endif /* NCZ_SETTINGS_PANEL */
static std::string number(float f)
{
    char b[32];
    snprintf(b, sizeof b, "%g", f);
    return b;
}

#ifndef NCZ_SETTINGS_PANEL
static void widget(const Opt &o)
{
    /* A setting the preset decides shows the preset's value and cannot be changed here;
     * only the scene can, and that ends the preset. */
    const std::string *theirs = preset_sets(g_preset_val, g_val, o.name);
    const bool scene = o.name == "scene";
    const bool fixed = theirs && !scene;
    std::string shown = theirs ? *theirs : "";
    const std::string was = shown;
    std::string &v = theirs ? shown : g_val[o.name];

    ImGui::PushID(o.name.c_str());
    row_label(o.label.empty() ? o.name.c_str() : o.label.c_str(), !theirs && v != o.def, fixed);
    ImGui::BeginDisabled(fixed);
    const bool onoff = o.type == "enum" && o.choices.size() == 2 &&
        (o.choices[0] == "on" || o.choices[0] == "off") && (o.choices[1] == "on" || o.choices[1] == "off");
    const std::string label = "##" + o.name;
    const bool ranged = !o.lo.empty() && !o.hi.empty() && std::atof(o.hi.c_str()) > std::atof(o.lo.c_str());
    if (o.type == "bool") {
        bool b = v == "true";
        if (toggle(label.c_str(), &b)) v = b ? "true" : "false";
    } else if (onoff) {
        bool b = v == "on";
        if (toggle(label.c_str(), &b)) v = b ? "on" : "off";
    } else if (o.type == "enum" && !o.choices.empty()) {
        /* Flight plans show their names; the saved value stays the id. */
        auto plan_of = [&](const std::string &id) -> const BhFlightPlan * {
            for (const BhFlightPlan &p : bhf_plans)
                if (o.name == "flightplan" && id == p.id) return &p;
            return nullptr;
        };
        const BhFlightPlan *chosen = plan_of(v);
        ImGui::SetNextItemWidth(px(230));
        auto name_of = [](const std::string &c) {
            return c == BH_PALETTE_HOLIDAYS ? BH_PALETTE_HOLIDAYS_LABEL : c.c_str();
        };
        if (ImGui::BeginCombo(label.c_str(), chosen ? chosen->name : name_of(v))) {
            for (auto &c : o.choices) {
                bool sel = c == v;
                const BhFlightPlan *p = plan_of(c);
                if (ImGui::Selectable(p ? p->name : name_of(c), sel)) v = c;
                if (p && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p->desc);
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    } else if (o.type == "float" && ranged) {
        const float lo = (float)std::atof(o.lo.c_str()), hi = (float)std::atof(o.hi.c_str());
        float f = (float)std::atof(v.c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - px(190));
        if (ImGui::SliderFloat(label.c_str(), &f, lo, hi, "")) v = number(f);
        ImGui::SameLine();
        float typed = (float)std::atof(v.c_str());
        ImGui::SetNextItemWidth(px(80));
        ImGui::InputFloat("##box", &typed, 0.f, 0.f, "%g");
        if (ImGui::IsItemDeactivatedAfterEdit()) v = number(std::clamp(typed, lo, hi));
        ImGui::SameLine();
        ImGui::TextColored(GRAY, "%s to %s", o.lo.c_str(), o.hi.c_str());
    } else if (o.type == "float" || o.type == "int") {
        ImGui::SetNextItemWidth(px(130));
        if (o.type == "int") {
            int i = std::atoi(v.c_str());
            if (ImGui::InputInt(label.c_str(), &i)) {
                if (ranged) i = std::clamp(i, std::atoi(o.lo.c_str()), std::atoi(o.hi.c_str()));
                v = std::to_string(i < 0 && !ranged ? 0 : i);
            }
        } else {
            float f = (float)std::atof(v.c_str());
            if (ImGui::InputFloat(label.c_str(), &f, 0.f, 0.f, "%g")) v = number(f);
        }
        if (ranged) {
            ImGui::SameLine();
            ImGui::TextColored(GRAY, "%s to %s", o.lo.c_str(), o.hi.c_str());
        }
    } else if ((o.name == "hud-readouts" || o.name == "hud-hide") && !o.choices.empty()) {
        /* One switch per choice; the value is the chosen ones, comma separated. */
        std::vector<std::string> on = split(v, ',');
        /* Empty is not "no readouts": Readout style off does that. */
        const bool pick = o.name == "hud-readouts";
        std::string summary = !v.empty() ? v : pick ? "(set by the style)" : "(nothing hidden)";
        ImGui::SetNextItemWidth(px(360));
        if (ImGui::BeginCombo(label.c_str(), summary.c_str())) {
            if (pick) ImGui::TextDisabled("None ticked: the style chooses.");
            std::string next;
            for (auto &c : o.choices) {
                bool sel = std::find(on.begin(), on.end(), c) != on.end();
                ImGui::Checkbox(c.c_str(), &sel);
                if (sel) next += (next.empty() ? "" : ",") + c;
            }
            v = next;
            ImGui::EndCombo();
        }
    } else {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", v.c_str());
        const std::string hint = o.def.empty() ? "None" : "Default: " + o.def;
        ImGui::SetNextItemWidth(px(360));
        if (ImGui::InputTextWithHint(label.c_str(), hint.c_str(), buf, sizeof buf)) v = buf;
    }
    ImGui::EndDisabled();
    if (theirs && scene && shown != was) pick_scene(g_preset_val, g_val, shown);
    if (!o.desc.empty()) row_note(o.desc);
    ImGui::Dummy(ImVec2(0, px(6)));
    ImGui::PopID();
}

#endif /* NCZ_SETTINGS_PANEL */
// Whether the ray marcher has been built on this computer, read from the files
// the saver and its builder leave in the program cache.
static std::string ray_status()
{
    namespace fs = std::filesystem;
    std::string dir;
    if (char *pref = SDL_GetPrefPath("ncz-os", "blackhole")) { dir = pref; SDL_free(pref); }
    bool job = false, ready = false, failed = false;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string ext = it->path().extension().string();
        const std::string name = it->path().filename().string();
        // A .tries file counts attempts; only 3 (BBG_TRIES) mean the build was given up.
        fs::path tries = it->path();
        if (ext == ".job" || ext == ".tries") {
            int n = 0;
            std::ifstream(tries.replace_extension(".tries")) >> n;
            if (n >= 3) failed = true;
            else if (ext == ".job") job = true;
        }
        else if (ext == ".bin" && name.rfind("prog-", 0) == 0) ready = true;
    }
    if (job) return "Ray march: preparing\xE2\x80\xA6";
    if (ready) return "Ray march: Ready";
    if (failed) return "Ray march: could not be prepared on this computer. Black Hole keeps using the voxel engine.";
    return "Ray march: not prepared yet. Black Hole uses the voxel engine until it is.";
}

#ifndef NCZ_SETTINGS_PANEL
/* The Monitors tab: the layout choice, the display that carries the visual, and
 * the independent-scenes box for twin. With one screen the choice is locked to
 * "Single" and the rest is disabled, exactly as the installer writes it. */
static void monitors()
{
    if (g_mon.count <= 1) {
        row_label("Screen layout", false, true);
        ImGui::TextDisabled("Single (no second monitor detected)");
        row_note("One screen is attached, so the black hole runs on it and nothing else is touched.");
        g_mon.layout = "single";
        /* Reset the chooser too: a single-monitor machine has no index to keep, and
         * persisting a stale one would move the scene to a display that is not there. */
        g_mon.display = 0;
        g_mon.independent = false;
        return;
    }
    const LayoutChoice *sel = &LAYOUTS[0];
    for (auto &c : LAYOUTS) if (g_mon.layout == c.value) sel = &c;
    row_label("Screen layout", g_mon.layout != "single", false);
    ImGui::SetNextItemWidth(px(260));
    if (ImGui::BeginCombo("##layout", sel->label)) {
        for (auto &c : LAYOUTS) {
            bool on = g_mon.layout == c.value;
            if (ImGui::Selectable(c.label, on)) g_mon.layout = c.value;
            if (on) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    row_note(sel->help);
    ImGui::Dummy(ImVec2(0, px(6)));
    /* Only the layouts that put something on another screen take a display: single
     * always renders on the primary, like the saver does. */
    const bool chooser = g_mon.layout == "single+data" || g_mon.layout == "single+blank";
    row_label("Screen with the black hole", false, !chooser);
    ImGui::BeginDisabled(!chooser);
    ImGui::SetNextItemWidth(px(360));
    /* Resolve the label once. Indexing only happens when there is a name to index,
     * so a machine where SDL reported no display never reads past the vector. */
    const char *combo_label = "-";
    if (!g_mon.names.empty())
        combo_label = g_mon.names[std::clamp(g_mon.display, 0, (int)g_mon.names.size() - 1)].c_str();
    if (ImGui::BeginCombo("##screen", combo_label)) {
        for (size_t i = 0; i < g_mon.names.size(); i++) {
            bool on = (int)i == g_mon.display;
            if (ImGui::Selectable(g_mon.names[i].c_str(), on)) g_mon.display = (int)i;
            if (on) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    row_note("Every other screen follows the layout.");
    ImGui::Dummy(ImVec2(0, px(6)));
    const bool twin = g_mon.layout == "twin";
    row_label("Different scene on each screen", false, !twin);
    ImGui::BeginDisabled(!twin);
    toggle("##independent", &g_mon.independent);
    ImGui::EndDisabled();
    row_note("Both screens layout only. Off: both screens show the same scene. On: each screen runs its own scene.");
}

/* The credits screen: up or not, held still or rolling. */
static bool g_credits, g_credits_held;

static void open_credits()
{
    g_credits = true;
    g_credits_held = false;
}

/* The Apple TV's credits screen: black, the words rolling by themselves, the
 * website and its code beside them when there is room. A click holds them, the
 * wheel moves them, Close or Esc goes back. */
static void credits_screen()
{
    const ImVec4 ink(1.f, .914f, .788f, 1.f), hot(1.f, .616f, .29f, 1.f);
    const ImVec2 all = ImGui::GetContentRegionAvail();
    const float side = px(216), module = side / BHC_QR;
    const bool wide = all.x >= px(860);
    auto code = [&](ImVec2 at) {
        ImDrawList *d = ImGui::GetWindowDrawList();
        d->AddRectFilled(at, ImVec2(at.x + side, at.y + side), IM_COL32_WHITE);
        for (int r = 0; r < BHC_QR; r++)
            for (int c = 0; c < BHC_QR; c++)
                if (bhc_qr[r][c] == '1')
                    d->AddRectFilled(ImVec2(at.x + c * module, at.y + r * module),
                                     ImVec2(at.x + (c + 1) * module, at.y + (r + 1) * module), IM_COL32_BLACK);
    };
    auto words = [](const char *t, ImFont *font, float size, const ImVec4 &color) {
        ImGui::PushFont(font, px(size));
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(t);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    };

    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 1));
    ImGui::BeginChild("##credits", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    static float at;
    if (ImGui::IsWindowAppearing()) {
        at = 0.f;
        ImGui::SetScrollY(0.f);
    } else if (ImGui::GetScrollY() != (float)(int)at) {
        at = ImGui::GetScrollY(); /* the wheel or the scroll bar moved it */
    }
    if (!g_credits_held && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        at = std::min(at + px(30) * ImGui::GetIO().DeltaTime, ImGui::GetScrollMaxY());
        ImGui::SetScrollY((float)(int)at);
    }
    const float column = std::min(px(560), all.x - px(48));
    ImGui::Indent(wide ? px(48) : px(16));
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + column);
    words(BHC_TITLE, g_bold, 44, ink);
    words(BHC_AUTHOR, nullptr, 22, hot);
    words(BHC_SITE, nullptr, 22, ink);
    if (!wide) {
        ImGui::Dummy(ImVec2(0, px(8)));
        code(ImGui::GetCursorScreenPos());
        ImGui::Dummy(ImVec2(side, side));
    }
    for (int i = 0; bhc_lines[i].line; i++) {
        if (bhc_lines[i].title) {
            ImGui::Dummy(ImVec2(0, px(22)));
            words(bhc_lines[i].title, g_bold, 18, hot);
        }
        words(bhc_lines[i].line, nullptr, TEXT_PX, ink);
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, px(60)));
    ImGui::Unindent(wide ? px(48) : px(16));
    /* A click on the words; the Close button lies over their top right corner. */
    const ImVec2 close_at(start.x + all.x - px(120), start.y + px(12));
    if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseHoveringRect(close_at, ImVec2(close_at.x + px(92), close_at.y + ImGui::GetFrameHeight()), false) &&
        ImGui::GetIO().MouseDragMaxDistanceSqr[0] < 36.f)
        g_credits_held = !g_credits_held;
    if (wide) code(ImVec2(start.x + all.x - side - px(40), start.y + all.y - side - px(40)));
    ImGui::EndChild();
    ImGui::PopStyleColor();
    const ImVec2 size(px(92), 0);
    ImGui::SetCursorScreenPos(ImVec2(start.x + all.x - px(120), start.y + px(12)));
    ImGui::BeginChild("##credits-close", ImVec2(size.x, ImGui::GetFrameHeight()));
    if (ImGui::Button("Close", size)) g_credits = false;
    ImGui::EndChild();
}

static void about()
{
    ImGui::PushFont(g_bold, px(18));
    ImGui::TextUnformatted("NCZ-OS Black Hole Screensaver");
    ImGui::PopFont();
    ImGui::TextWrapped("The Black Hole screensaver is a real-time relativistic ray tracer: gravitational lensing, "
                       "accretion disks, jets, tidal disruption, binary mergers, and named real objects with sourced masses.");
    ImGui::SeparatorText("Contact");
    ImGui::TextUnformatted("contact@ncz-os.com");
    ImGui::TextUnformatted("www.ncz-os.com");
    ImGui::Spacing();
    if (ImGui::Button("Credits")) open_credits();
    ImGui::SeparatorText("AI and this project");
    ImGui::TextWrapped("We use AI coding assistants as tools, the way we use compilers and static analyzers. "
                       "A person is accountable for everything we ship: AI tools cannot take responsibility, sign off "
                       "or certify anything. Changes go through automated tests and review, and the numbers on screen are "
                       "checked against the cited papers. This is the approach the Linux kernel project takes: tools are "
                       "allowed, and humans are responsible for the result.");
    ImGui::TextWrapped("If you find an error, tell us and we will fix it. If you would rather not use software built "
                       "with AI-assisted tools, we understand and respect that.");
    ImGui::SeparatorText("More from NCZ-OS");
    ImGui::BulletText("NCZ-OS: Linux for ARM and x86 with the Singularity desktop");
    ImGui::BulletText("zoder: agentic coding harness");
    ImGui::BulletText("MNEMOS: agent memory server");
    ImGui::BulletText("Hive: agentic coordination bus");
    ImGui::Spacing();
    small_text("Settings file: " + g_conf);
}

#endif /* NCZ_SETTINGS_PANEL */
#ifndef NCZ_SETTINGS_PANEL
static const std::string &ray_line()
{
    static std::string ray;
    static Uint64 ray_read;
    if (ray.empty() || SDL_GetTicks() - ray_read > 2000) { ray = ray_status(); ray_read = SDL_GetTicks(); }
    return ray;
}

static void preset_bar(char *search, size_t search_size)
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Preset:");
    ImGui::SameLine();
    const std::string pv = g_val["preset"];
    std::string cur = pv.empty() ? "None" : pv;
    for (auto &p : g_presets) if (p.first == pv) cur = p.second;
    ImGui::SetNextItemWidth(px(240));
    if (ImGui::BeginCombo("##preset", cur.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable("None", pv.empty())) g_val["preset"].clear();
        ImGui::Separator();
        for (auto &p : g_presets)
            if (ImGui::Selectable((p.second + "##" + p.first).c_str(), p.first == pv)) {
                auto *sc = find_opt("scene");
                pick_preset(g_preset_val, g_val, p.first, sc ? sc->def : "random");
            }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("A preset sets the scene and look of a named object or style. Settings it does not decide stay as you set them.");
    ImGui::SameLine();
    if (ImGui::Button("Randomize")) randomize();
    ImGui::SetItemTooltip("A new scene, colors and view. Settings you chose yourself stay.");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.80f, .47f, .05f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.90f, .55f, .08f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.70f, .40f, .03f, 1));
    if (ImGui::Button("Reset to Defaults")) ImGui::OpenPopup("Reset all settings?");
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    const float w = std::min(px(230), ImGui::GetContentRegionAvail().x);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
    ImGui::SetNextItemWidth(w);
    ImGui::InputTextWithHint("##search", "Search settings", search, search_size);

    if (ImGui::BeginPopupModal("Reset all settings?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Every setting, including the preset, goes back to its default.\nNothing is saved until you click Save.");
        if (ImGui::Button("Reset")) {
            for (auto &o : g_opts) g_val[o.name] = o.def;
            g_mon.layout = "single";
            g_mon.display = 0;
            g_mon.independent = false;
            /* Write the monitor defaults into the option store too, so Save persists
             * what the UI shows even if the chooser defaults in the TSV ever drift. */
            if (auto *o = find_opt("layout")) g_val[o->name] = g_mon.layout;
            if (auto *o = find_opt("primary-display")) g_val[o->name] = std::to_string(g_mon.display);
            if (auto *o = find_opt("twin-independent")) g_val[o->name] = g_mon.independent ? "true" : "false";
            g_status = "Defaults restored. Press Save to keep them.";
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel##reset")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

/* One segmented bar, centered, as on the Mac. */
static void tab_bar(const std::vector<std::string> &tabs, std::string &tab)
{
    const float pad = px(9);
    float total = 0;
    for (auto &t : tabs) total += ImGui::CalcTextSize(t.c_str()).x + pad * 2;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (total < avail) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - total) * .5f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + total, p.y + ImGui::GetFrameHeight()),
                                              ImGui::GetColorU32(ImVec4(.19f, .19f, .21f, 1)), px(7));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, ImGui::GetStyle().ItemSpacing.y));
    for (size_t i = 0; i < tabs.size(); i++) {
        const bool on = tabs[i] == tab;
        if (i) ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(.40f, .40f, .43f, 1) : ImVec4(0, 0, 0, 0));
        if (ImGui::Button(tabs[i].c_str(), ImVec2(ImGui::CalcTextSize(tabs[i].c_str()).x + pad * 2, 0))) tab = tabs[i];
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleVar();
}

#endif /* NCZ_SETTINGS_PANEL */
static void save_all()
{
    if (auto *o = find_opt("layout")) g_val[o->name] = g_mon.layout;
    if (auto *o = find_opt("primary-display")) g_val[o->name] = std::to_string(g_mon.display);
    if (auto *o = find_opt("twin-independent")) g_val[o->name] = g_mon.independent ? "true" : "false";
    g_status = save_conf() ? "Saved." : "Could not write the settings file.";
}

#ifndef NCZ_SETTINGS_PANEL
/* The whole window. Returns false when the user chose Cancel. */
static bool draw_window(char *search, size_t search_size, std::string &tab, std::string &searched)
{
    bool keep = true;
    preset_bar(search, search_size);
    if (auto *sc = preset_sets(g_preset_val, g_val, "scene"))
        small_text("This preset shows the " + *sc + " scene. The settings it decides are gray. Pick another scene to turn the preset off.");
    else if (!g_val["preset"].empty())
        small_text("The settings this preset decides are gray. Choose None to change them.");

    const std::vector<std::string> tabs = tab_list();
    const std::string q = lower(search);
    auto has_match = [&](const std::string &t) {
        for (auto &o : g_opts)
            if (tab_of(o) == t && matches(o, q)) return true;
        return false;
    };
    /* A new search moves to the first tab with a hit. */
    if (q != searched) {
        searched = q;
        if (!q.empty() && !has_match(tab))
            for (auto &t : tabs)
                if (has_match(t)) { tab = t; break; }
    }
    tab_bar(tabs, tab);

    const float foot = ImGui::GetFrameHeightWithSpacing() * 2 + px(4);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.145f, .145f, .165f, 1));
    ImGui::BeginChild(("page##" + tab).c_str(), ImVec2(0, -foot), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    if (tab == "About") about();
    else if (tab == "Monitors") monitors();
    else {
        if (tab == "Advanced") {
            small_text("Set by the launcher, by capture runs or by tests. Most people leave these alone.");
            ImGui::Dummy(ImVec2(0, px(6)));
        }
        for (auto &o : g_opts)
            if (tab_of(o) == tab && matches(o, q)) widget(o);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    small_text(ray_line());
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(GRAY, "%s", g_status.empty() ? "Preview shows your changes without saving them." : g_status.c_str());
    ImGui::SameLine();
    const ImVec2 size(px(92), 0);
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x
                         - size.x * 4 - ImGui::GetStyle().ItemSpacing.x * 3);
    if (ImGui::Button("Preview", size)) launch_preview();
    ImGui::SameLine();
    if (ImGui::Button("Revert", size)) { load_conf(); load_monitors(); scan_displays(); g_status = "Reverted to the saved settings."; }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", size)) keep = false;
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ACCENT);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.20f, .57f, 1.f, 1));
    if (ImGui::Button("Save", size)) save_all();
    ImGui::PopStyleColor(2);
    return keep;
}

static void apply_style()
{
    ImGui::StyleColorsDark();
    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowRounding = 0;
    st.WindowBorderSize = 0;
    st.FrameRounding = 6;
    st.GrabRounding = 10;
    st.PopupRounding = 8;
    st.ChildRounding = 8;
    st.ScrollbarRounding = 8;
    st.GrabMinSize = 18;
    st.WindowPadding = ImVec2(16, 14);
    st.FramePadding = ImVec2(10, 5);
    st.ItemSpacing = ImVec2(8, 7);
    ImVec4 *c = st.Colors;
    const ImVec4 control(.22f, .22f, .24f, 1), hover(.28f, .28f, .31f, 1), active(.33f, .33f, .36f, 1);
    c[ImGuiCol_WindowBg] = ImVec4(.118f, .122f, .137f, 1);
    c[ImGuiCol_PopupBg] = ImVec4(.16f, .16f, .18f, 1);
    c[ImGuiCol_Border] = ImVec4(.27f, .27f, .29f, 1);
    c[ImGuiCol_Text] = ImVec4(.90f, .90f, .91f, 1);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = control;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive] = active;
    c[ImGuiCol_Header] = ImVec4(.04f, .48f, 1.f, .45f);
    c[ImGuiCol_HeaderHovered] = ImVec4(.04f, .48f, 1.f, .65f);
    c[ImGuiCol_HeaderActive] = ACCENT;
    c[ImGuiCol_SliderGrab] = ImVec4(.88f, .88f, .90f, 1);
    c[ImGuiCol_SliderGrabActive] = ImVec4(1, 1, 1, 1);
    c[ImGuiCol_CheckMark] = ACCENT;
    st.ScaleAllSizes(g_scale);
}

/* The system UI font, so the window reads like a native one. */
static void load_fonts()
{
    ImGuiIO &io = ImGui::GetIO();
    std::vector<std::pair<std::string, std::string>> fonts;
    fonts = {{"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
             {"/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"}};
    std::error_code ec;
    for (auto &f : fonts) {
        if (!fs::exists(f.first, ec)) continue;
        io.Fonts->AddFontFromFileTTF(f.first.c_str(), px(TEXT_PX));
        if (fs::exists(f.second, ec)) g_bold = io.Fonts->AddFontFromFileTTF(f.second.c_str(), px(TEXT_PX));
        break;
    }
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    ImGui::GetStyle().FontSizeBase = px(TEXT_PX);
}

int main(int, char **)
{
    const char *base = SDL_GetBasePath();
    g_dir = base ? base : "./";
    dbg("start");
    g_conf = conf_path();
    load_schema();
    load_presets();
    load_conf();
    dbg("loaded");

    if (!SDL_Init(SDL_INIT_VIDEO)) { dbg(SDL_GetError()); return 1; }
    SDL_SetHintWithPriority(SDL_HINT_OPENGL_ES_DRIVER, "1", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_FORCE_EGL, "1", SDL_HINT_OVERRIDE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *win = SDL_CreateWindow("NCZ Black Hole Settings", 980, 720,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win) { dbg(SDL_GetError()); return 1; }
    dbg("window");
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) { dbg(SDL_GetError()); return 1; }
    dbg("context");
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    /* What one unit of window size needs to be drawn at: the display scale less the
     * pixel density, which the renderer applies itself (macOS, Wayland). */
    const float density = SDL_GetWindowPixelDensity(win);
    g_scale = SDL_GetWindowDisplayScale(win) / (density > 0.f ? density : 1.f);
    if (g_scale < 1.f) g_scale = 1.f;
    if (g_scale > 1.f) {
        /* Grow the window with its text, but never past the screen. */
        int w = (int)(980 * g_scale), h = (int)(720 * g_scale);
        SDL_Rect area;
        if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win), &area)) {
            w = std::min(w, area.w - 40);
            h = std::min(h, area.h - 60);
        }
        SDL_SetWindowSize(win, w, h);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    apply_style();
    load_fonts();

    ImGui_ImplSDL3_InitForOpenGL(win, ctx);
    dbg("sdl-init-done");
    if (!ImGui_ImplOpenGL3_Init(
            "#version 300 es"
            )) dbg("gl3 init failed");
    dbg("imgui ready");

    load_monitors();
    scan_displays();
    dbg("monitors");

    char search[64] = "";
    std::string tab = "Scene", searched;
    bool run = true;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) run = false;
        }
        /* A preview that ended on its own (Esc in its window) takes the rest of
         * the preview with it, instead of leaving processes and black windows. */
        reap_preview();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        /* Esc is Cancel, unless it is closing a menu or leaving a field. */
        static bool busy;
        if (!busy && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (g_credits) g_credits = false;
            else run = false;
        }
        busy = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
        if (g_credits) credits_screen();
        else if (!draw_window(search, sizeof search, tab, searched)) run = false;
        ImGui::End();

        ImGui::Render();
        static int nframe = 0;
        if (nframe++ < 3) dbg("frame");
        int w, h;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(.118f, .122f, .137f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(win);
    }
    /* A running preview belongs to this program: end it on the way out rather
     * than leaking child processes and fullscreen black windows. */
    stop_preview();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
#else
#include "settings_panel_win32.inc"
#endif /* NCZ_SETTINGS_PANEL */
