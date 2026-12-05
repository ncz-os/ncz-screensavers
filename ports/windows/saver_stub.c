/* SPDX-License-Identifier: Apache-2.0 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int install_dir(char *out, DWORD cap)
{
    HKEY k;
    DWORD n = cap, type = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\NCZ-OS\\BlackHole", 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        return 0;
    LONG r = RegQueryValueExA(k, "InstallDir", NULL, &type, (BYTE *)out, &n);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && type == REG_SZ;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)inst; (void)prev; (void)show;
    char dir[MAX_PATH], exe[MAX_PATH + 64], line[2048];
    if (!install_dir(dir, sizeof dir)) return 1;
    const char *a = cmd ? cmd : "";
    int config = (a[0] == '/' || a[0] == '-') && (a[1] == 'c' || a[1] == 'C');
    int preview = (a[0] == '/' || a[0] == '-') && (a[1] == 'p' || a[1] == 'P');
    if (preview) return 0;
    snprintf(exe, sizeof exe, "%s\\blackhole_gles3.exe", dir);
    snprintf(line, sizeof line, "\"%s\" %s", exe, config ? "/c" : (a[0] ? a : "/s"));
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(exe, line, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return 1;
    if (!config) WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
