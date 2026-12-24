// SPDX-License-Identifier: Apache-2.0
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#else
#include <SDL3/SDL_opengles2.h>
#endif
#include "preset_rules.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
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
#ifdef _WIN32
    const char *ad = std::getenv("APPDATA");
    return std::string(ad ? ad : ".") + "\\ncz-os\\blackhole\\blackhole.conf";
#else
    const char *x = std::getenv("XDG_CONFIG_HOME"), *h = std::getenv("HOME");
    if (x && *x) return std::string(x) + "/ncz-screensavers/blackhole.conf";
    return std::string(h ? h : ".") + "/.config/ncz-screensavers/blackhole.conf";
#endif
}

static void load_conf()
{
    for (auto &o : g_opts) g_val[o.name] = o.def;
    std::ifstream f(g_conf);
    std::string line, scene;
    bool in = false;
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
    }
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
#ifdef __APPLE__
    /* The screen saver host runs sandboxed with its own home directory, so the
     * saver reads its config from there. Keep that copy in step. */
    const char *h = std::getenv("HOME");
    if (h && !std::getenv("NCZ_BLACKHOLE_CONFIG")) {
        fs::path box = fs::path(h) / "Library/Containers/com.apple.ScreenSaver.Engine.legacyScreenSaver/Data";
        if (fs::is_directory(box, ec)) {
            fs::path dst = box / ".config/ncz-screensavers/blackhole.conf";
            fs::create_directories(dst.parent_path(), ec);
            fs::copy_file(g_conf, dst, fs::copy_options::overwrite_existing, ec);
        }
    }
#endif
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

static void launch_preview()
{
#ifdef __APPLE__
    std::string exe;
    for (const char *c : {"/Applications/NCZ Black Hole.app/Contents/MacOS/NCZ-BlackHole",
                          "NCZ Black Hole.app/Contents/MacOS/NCZ-BlackHole"}) {
        std::string cand = c[0] == '/' ? c : g_dir + "../../../" + c;
        if (fs::exists(cand)) { exe = cand; break; }
    }
    if (exe.empty()) { g_status = "NCZ Black Hole.app was not found in Applications."; return; }
#else
    std::string exe = g_dir +
#ifdef _WIN32
        "blackhole_gles3.exe";
#else
        "blackhole_gles3";
#endif
#endif
    std::vector<std::string> args{exe, "--fullscreen"};
    for (auto &o : g_opts)
        if (g_val[o.name] != o.def && !g_val[o.name].empty()) args.push_back("--" + o.name + "=" + g_val[o.name]);
    std::vector<const char *> argv;
    for (auto &a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_Process *p = SDL_CreateProcess(argv.data(), false);
    if (p) { SDL_DestroyProcess(p); g_status = "Preview started. Press Esc to return."; }
    else g_status = "Could not start the preview.";
}

static void widget(const Opt &o, const char *label_override = nullptr)
{
    /* A setting the preset decides shows the preset's value and cannot be changed here;
     * only the scene can, and that ends the preset. */
    const std::string *theirs = preset_sets(g_preset_val, g_val, o.name);
    const bool scene = o.name == "scene";
    std::string shown = theirs ? *theirs : "";
    const std::string was = shown;
    std::string &v = theirs ? shown : g_val[o.name];
    std::string label = (label_override ? label_override : o.label) + std::string("##") + o.name;
    ImGui::PushID(o.name.c_str());
    ImGui::BeginDisabled(theirs && !scene);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
    if (o.type == "bool") {
        bool b = v == "true";
        if (ImGui::Checkbox(label.c_str(), &b)) v = b ? "true" : "false";
    } else if (o.type == "enum" && !o.choices.empty()) {
        if (ImGui::BeginCombo(label.c_str(), v.c_str())) {
            for (auto &c : o.choices) {
                bool sel = c == v;
                if (ImGui::Selectable(c.c_str(), sel)) v = c;
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    } else if (o.type == "float") {
        float f = (float)std::atof(v.c_str());
        float lo = o.lo.empty() ? 0.f : (float)std::atof(o.lo.c_str());
        float hi = o.hi.empty() ? 1.f : (float)std::atof(o.hi.c_str());
        if (ImGui::SliderFloat(label.c_str(), &f, lo, hi)) {
            char b[32];
            snprintf(b, sizeof b, "%g", f);
            v = b;
        }
    } else if (o.type == "int") {
        int i = std::atoi(v.c_str());
        if (ImGui::InputInt(label.c_str(), &i)) v = std::to_string(i < 0 ? 0 : i);
    } else {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", v.c_str());
        if (ImGui::InputText(label.c_str(), buf, sizeof buf)) v = buf;
    }
    ImGui::EndDisabled();
    if (theirs && scene && shown != was) pick_scene(g_preset_val, g_val, shown);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !o.desc.empty()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.f);
        ImGui::TextUnformatted(o.desc.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::PopID();
}

static void basics()
{
    ImGui::TextWrapped("Pick a look and how the screensaver behaves. Hover any setting for details. "
                       "Changes apply when you press Save; Preview shows them without saving.");
    ImGui::SeparatorText("Scene");
    if (auto *o = find_opt("scene")) widget(*o, "Scene type");
    if (auto *o = find_opt("scene-cycle")) widget(*o, "Scene loop length (seconds, 0 = automatic)");
    const std::string pv = g_val["preset"];
    std::string cur = pv.empty() ? "(none)" : pv;
    for (auto &p : g_presets) if (p.first == pv) cur = p.second;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
    if (ImGui::BeginCombo("Named object or preset", cur.c_str())) {
        if (ImGui::Selectable("(none)", pv.empty())) g_val["preset"].clear();
        for (auto &p : g_presets)
            if (ImGui::Selectable(p.second.c_str(), p.first == pv)) {
                auto *sc = find_opt("scene");
                pick_preset(g_preset_val, g_val, p.first, sc ? sc->def : "random");
            }
        ImGui::EndCombo();
    }
    if (auto *sc = preset_sets(g_preset_val, g_val, "scene"))
        ImGui::TextDisabled("This preset shows the %s scene. The settings it decides are gray. Pick another scene to turn it off.", sc->c_str());
    else if (!g_val["preset"].empty())
        ImGui::TextDisabled("The settings this preset decides are gray. Choose (none) to change them.");
    ImGui::SeparatorText("Color");
    if (auto *o = find_opt("palette")) widget(*o, "Palette");
    if (auto *o = find_opt("seasonal")) widget(*o, "Holiday color themes");
    // The telescope blur is off by default for Sgr A* and M87*.
    if (auto *o = find_opt("eht-look")) widget(*o, "EHT look (telescope blur)");
    ImGui::SeparatorText("On-screen text");
    if (auto *o = find_opt("telemetry")) widget(*o, "Show telemetry");
    if (auto *o = find_opt("promo")) widget(*o, "Show www.ncz-os.com");
    if (auto *o = find_opt("caption")) widget(*o, "Object captions");
    ImGui::SeparatorText("Performance");
    if (auto *o = find_opt("render")) widget(*o);
    if (auto *o = find_opt("quality")) widget(*o, "Quality");
    if (auto *o = find_opt("debris")) widget(*o, "Debris");
    if (auto *o = find_opt("taa")) widget(*o, "Temporal smoothing");
}

static void all_options(char *filter)
{
    ImGui::InputTextWithHint("##filter", "Filter options", filter, 64);
    std::string f = filter;
    std::transform(f.begin(), f.end(), f.begin(), ::tolower);
    /* Known groups in a fixed order, then any other group in the schema in the order
     * it first appears, so a new group never hides its options. */
    std::vector<std::string> cats = {"Scene", "Look", "Image", "Sky", "Jets", "Camera",
                                     "Physics", "Geometry", "Overlay", "System", "Capture"};
    for (auto &o : g_opts)
        if (!o.cat.empty() && std::find(cats.begin(), cats.end(), o.cat) == cats.end())
            cats.push_back(o.cat);
    for (auto &cat : cats) {
        std::vector<const Opt *> list;
        for (auto &o : g_opts) {
            if (o.cat != cat) continue;
            std::string hay = o.name + " " + o.label;
            std::transform(hay.begin(), hay.end(), hay.begin(), ::tolower);
            if (f.empty() || hay.find(f) != std::string::npos) list.push_back(&o);
        }
        if (list.empty()) continue;
        std::string title = std::string(cat) + " (" + std::to_string(list.size()) + ")";
        if (ImGui::CollapsingHeader(title.c_str(), f.empty() ? 0 : ImGuiTreeNodeFlags_DefaultOpen))
            for (auto *o : list) widget(*o);
    }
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
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
    SDL_SetHintWithPriority(SDL_HINT_OPENGL_ES_DRIVER, "1", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_FORCE_EGL, "1", SDL_HINT_OVERRIDE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *win = SDL_CreateWindow("NCZ-OS Black Hole Screensaver Settings", 980, 720,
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
    float scale = SDL_GetWindowDisplayScale(win);
    if (scale < 1.f) scale = 1.f;
    ImGui::StyleColorsDark();
    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowRounding = 0; st.FrameRounding = 4; st.GrabRounding = 4;
    st.Colors[ImGuiCol_Header] = ImVec4(.45f, .28f, .06f, 1);
    st.Colors[ImGuiCol_HeaderHovered] = ImVec4(.62f, .38f, .08f, 1);
    st.Colors[ImGuiCol_HeaderActive] = ImVec4(.75f, .46f, .10f, 1);
    st.Colors[ImGuiCol_SliderGrab] = ImVec4(.95f, .62f, .15f, 1);
    st.Colors[ImGuiCol_CheckMark] = ImVec4(.95f, .62f, .15f, 1);
    st.Colors[ImGuiCol_Button] = ImVec4(.45f, .28f, .06f, 1);
    st.Colors[ImGuiCol_ButtonHovered] = ImVec4(.62f, .38f, .08f, 1);
    st.Colors[ImGuiCol_Tab] = ImVec4(.25f, .16f, .04f, 1);
    st.Colors[ImGuiCol_TabSelected] = ImVec4(.55f, .34f, .07f, 1);
    st.Colors[ImGuiCol_TabHovered] = ImVec4(.70f, .43f, .09f, 1);
    st.ScaleAllSizes(scale);
    io.FontGlobalScale = scale;

    ImGui_ImplSDL3_InitForOpenGL(win, ctx);
    dbg("sdl-init-done");
    if (!ImGui_ImplOpenGL3_Init(
#ifdef __APPLE__
            "#version 150"
#else
            "#version 300 es"
#endif
            )) dbg("gl3 init failed");
    dbg("imgui ready");

    char filter[64] = "";
    bool run = true;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) run = false;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        ImGui::TextColored(ImVec4(.95f, .62f, .15f, 1), "NCZ-OS Black Hole Screensaver");
        ImGui::SameLine();
        ImGui::TextDisabled("   www.ncz-os.com");
        float foot = ImGui::GetFrameHeightWithSpacing() * 2.2f;
        if (ImGui::BeginTabBar("tabs")) {
            if (ImGui::BeginTabItem("Basics")) {
                ImGui::BeginChild("b", ImVec2(0, -foot));
                basics();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("All options")) {
                ImGui::BeginChild("a", ImVec2(0, -foot));
                all_options(filter);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("About")) {
                ImGui::TextWrapped("The Black Hole screensaver is a real-time relativistic ray tracer: gravitational lensing, "
                                   "accretion disks, jets, tidal disruption, binary mergers, and named real objects with sourced masses.");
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
                ImGui::TextDisabled("Settings file: %s", g_conf.c_str());
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::Separator();
        if (ImGui::Button("Preview")) launch_preview();
        ImGui::SameLine();
        if (ImGui::Button("Save")) g_status = save_conf() ? "Saved." : "Could not write the settings file.";
        ImGui::SameLine();
        if (ImGui::Button("Revert")) { load_conf(); g_status = "Reverted to the saved settings."; }
        ImGui::SameLine();
        if (ImGui::Button("Reset to defaults")) {
            for (auto &o : g_opts) g_val[o.name] = o.def;
            g_status = "Defaults restored. Press Save to keep them.";
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", g_status.c_str());
        ImGui::End();

        ImGui::Render();
        static int nframe = 0;
        if (nframe++ < 3) dbg("frame");
        int w, h;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(.05f, .04f, .03f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(win);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
