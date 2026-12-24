/* SPDX-License-Identifier: Apache-2.0 */
/* NCZ-BlackHole.scr: /s starts one engine process per monitor inside a Job
 * object (KILL_ON_JOB_CLOSE), so input on any monitor, or the launcher being
 * killed, ends every process. /p draws a small static preview and exits when
 * the preview window goes away. /c opens the settings program. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "saver_plan.h"

static int exe_exists(const char *dir)
{
    char p[MAX_PATH + 64];
    snprintf(p, sizeof p, "%s\\blackhole_gles3.exe", dir);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

static int reg_dir(HKEY root, char *out, DWORD cap)
{
    HKEY k;
    DWORD n = cap, type = 0;
    if (RegOpenKeyExA(root, "Software\\NCZ-OS\\BlackHole", 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        return 0;
    LONG r = RegQueryValueExA(k, "InstallDir", NULL, &type, (BYTE *)out, &n);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && type == REG_SZ && exe_exists(out);
}

/* Engine directory: beside this .scr (per-user install), else HKCU, else HKLM. */
static int install_dir(char *out, DWORD cap)
{
    char self[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, self, sizeof self);
    if (n && n < sizeof self) {
        char *s = strrchr(self, '\\');
        if (s) { *s = 0; if (exe_exists(self)) { snprintf(out, cap, "%s", self); return 1; } }
    }
    return reg_dir(HKEY_CURRENT_USER, out, cap) || reg_dir(HKEY_LOCAL_MACHINE, out, cap);
}

struct mon_scan { int count, primary; };

/* Counts the monitors and notes which one (in this enumeration order, the same one
 * --display=N uses) is the primary monitor. */
static BOOL CALLBACK scan_mon(HMONITOR m, HDC dc, LPRECT r, LPARAM lp)
{
    (void)dc; (void)r;
    struct mon_scan *s = (struct mon_scan *)lp;
    MONITORINFO mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(m, &mi) && (mi.dwFlags & MONITORINFOF_PRIMARY)) s->primary = s->count;
    s->count++;
    return TRUE;
}

/* What the other monitors do: HKCU then HKLM value SecondScreen, default data. */
static void second_screen_value(char *out, DWORD cap)
{
    static const HKEY roots[2] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    out[0] = 0;
    for (int i = 0; i < 2 && !out[0]; i++) {
        HKEY k;
        DWORD n = cap - 1, type = 0;
        if (RegOpenKeyExA(roots[i], "Software\\NCZ-OS\\BlackHole", 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
            continue;
        if (RegQueryValueExA(k, "SecondScreen", NULL, &type, (BYTE *)out, &n) != ERROR_SUCCESS || type != REG_SZ)
            out[0] = 0;
        else
            out[n < cap ? n : cap - 1] = 0;
        RegCloseKey(k);
    }
}

/* The settings app's data-screen switch, saved in the engine's settings file. */
static int data_screen_off(void)
{
    char path[MAX_PATH + 64], v[16];
    DWORD n = GetEnvironmentVariableA("APPDATA", path, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    snprintf(path + n, sizeof path - n, "\\ncz-os\\blackhole\\blackhole.conf");
    GetPrivateProfileStringA("blackhole", "data-screen", "", v, sizeof v, path);
    return !lstrcmpiA(v, "false");
}

static void paint_preview(HWND w)
{
    RECT r;
    if (!GetClientRect(w, &r)) return;
    HDC dc = GetDC(w);
    if (!dc) return;
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    int rad = (r.right - r.left < r.bottom - r.top ? r.right - r.left : r.bottom - r.top) / 3;
    HBRUSH bg = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &r, bg);
    DeleteObject(bg);
    static const COLORREF ring[] = { RGB(60, 25, 5), RGB(150, 70, 15), RGB(255, 170, 60), RGB(255, 225, 160) };
    for (int i = 0; i < 4; i++) {
        int rr = rad - i * rad / 12;
        HBRUSH b = CreateSolidBrush(ring[i]);
        HGDIOBJ o = SelectObject(dc, b);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ op = SelectObject(dc, np);
        Ellipse(dc, cx - rr, cy - rr / 3, cx + rr, cy + rr / 3);
        SelectObject(dc, op);
        SelectObject(dc, o);
        DeleteObject(b);
    }
    HBRUSH hole = CreateSolidBrush(RGB(0, 0, 0));
    HGDIOBJ o = SelectObject(dc, hole);
    HPEN np = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ op = SelectObject(dc, np);
    int h = rad / 4;
    Ellipse(dc, cx - h, cy - h, cx + h, cy + h);
    SelectObject(dc, op);
    SelectObject(dc, o);
    DeleteObject(hole);
    ReleaseDC(w, dc);
}

static int run_preview(unsigned long long hv)
{
    HWND w = (HWND)(ULONG_PTR)hv;
    while (IsWindow(w)) {
        paint_preview(w);
        Sleep(500);
    }
    return 0;
}

static int run_saver(const char *dir, const char *extra)
{
    struct mon_scan scan = { 0, 0 };
    int plan[SAVER_MAX_DISPLAYS], roles[SAVER_MAX_DISPLAYS];
    EnumDisplayMonitors(NULL, NULL, scan_mon, (LPARAM)&scan);
    int n = saver_plan_displays(scan.count, plan, SAVER_MAX_DISPLAYS);
    char ssv[32];
    second_screen_value(ssv, sizeof ssv);
    int ss = saver_second_screen_mode(ssv);
    if (ss == NCZ_SS_DATA && data_screen_off()) ss = NCZ_SS_OFF;
    for (int i = 0; i < n; i++) roles[i] = NCZ_ROLE_SCENE;
    n = saver_plan_roles(n, plan, roles, scan.primary, ss);
    /* One id ties the scene process to the data processes; a mirror shares one launch seed. */
    char session[48];
    snprintf(session, sizeof session, "scr%lx%lx", (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    if (n > 1 && ss == NCZ_SS_MIRROR) {
        char seed[16];
        snprintf(seed, sizeof seed, "%lu", (unsigned long)((GetTickCount() ^ (GetCurrentProcessId() << 8)) % 2147483646u + 1u));
        SetEnvironmentVariableA("NCZ_BLACKHOLE_FIXED_SEED", seed);
    }
    char exe[MAX_PATH + 64];
    snprintf(exe, sizeof exe, "%s\\blackhole_gles3.exe", dir);

    HANDLE job = CreateJobObjectA(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    HANDLE h[SAVER_MAX_DISPLAYS];
    DWORD t0[SAVER_MAX_DISPLAYS];
    int live = 0;
    for (int i = 0; i < n; i++) {
        char line[MAX_PATH + 640], disp[160] = "";
        if (plan[i] >= 0) snprintf(disp, sizeof disp, " --display=%d", plan[i]);
        if (n > 1 && ss == NCZ_SS_DATA) {
            size_t l = strlen(disp);
            snprintf(disp + l, sizeof disp - l, "%s --session=%s",
                     roles[i] == NCZ_ROLE_DATA ? " --screen-role=data" : " --fact-layout=dual", session);
        }
        snprintf(line, sizeof line, "\"%s\" /s%s %.300s", exe, disp, extra);
        STARTUPINFOA si = { sizeof si };
        PROCESS_INFORMATION pi;
        if (!CreateProcessA(exe, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, dir, &si, &pi)) continue;
        if (job) AssignProcessToJobObject(job, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        h[live] = pi.hProcess;
        t0[live] = GetTickCount();
        live++;
    }
    while (live > 0) {
        DWORD r = WaitForMultipleObjects((DWORD)live, h, FALSE, INFINITE);
        if (r >= WAIT_OBJECT_0 + (DWORD)live) break;
        int k = (int)(r - WAIT_OBJECT_0);
        DWORD code = 0;
        GetExitCodeProcess(h[k], &code);
        if (saver_child_exit_ends_saver(code, GetTickCount() - t0[k])) break;
        CloseHandle(h[k]);
        h[k] = h[live - 1];
        t0[k] = t0[live - 1];
        live--;
    }
    if (job) TerminateJobObject(job, 0);
    for (int i = 0; i < live; i++) {
        if (!job) TerminateProcess(h[i], 0);
        CloseHandle(h[i]);
    }
    if (job) CloseHandle(job);
    return 0;
}

static int run_config(const char *dir)
{
    char exe[MAX_PATH + 64], line[MAX_PATH + 96];
    snprintf(exe, sizeof exe, "%s\\blackhole_gles3.exe", dir);
    snprintf(line, sizeof line, "\"%s\" /c", exe);
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(exe, line, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return 1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)inst; (void)prev; (void)show;
    struct saver_cmd c = saver_parse(cmd);
    if (c.mode == SAVER_IGNORE) return 0;
    if (c.mode == SAVER_PREVIEW) return run_preview(c.hwnd);
    char dir[MAX_PATH];
    if (!install_dir(dir, sizeof dir)) return 1;
    return c.mode == SAVER_CONFIG ? run_config(dir) : run_saver(dir, c.extra);
}
