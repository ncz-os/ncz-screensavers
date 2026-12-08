/* SPDX-License-Identifier: Apache-2.0 */
/* Build and run on Windows: cc -Isrc tests/test_windows_parent.c -o test-parent.exe */
#include "ncz_windows_parent.h"
#include <stdlib.h>
#include <wchar.h>

int main(int argc, char **argv)
{
    if (argc == 2) {
        HANDLE parent = ncz_windows_open_parent();
        int ok = ncz_windows_parent_alive(parent) && GetProcessId(parent) == strtoul(argv[1], NULL, 10);
        if (parent) CloseHandle(parent);
        return ok ? 0 : 1;
    }
    wchar_t exe[MAX_PATH], cmd[64];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH || ncz_windows_parent_alive(NULL)) return 1;
    swprintf(cmd, 64, L"test-parent %lu", GetCurrentProcessId());
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return 1;
    DWORD code;
    int ok = WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0 &&
             GetExitCodeProcess(pi.hProcess, &code) && code == 0 &&
             !ncz_windows_parent_alive(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok ? 0 : 1;
}
