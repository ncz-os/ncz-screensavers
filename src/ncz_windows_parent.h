/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_WINDOWS_PARENT_H
#define NCZ_WINDOWS_PARENT_H

#include <windows.h>
#include <tlhelp32.h>

/* The creator PID in the snapshot can outlive the creator. Pin the process
 * object once, rejecting a PID recycled between creation and startup. */
static inline HANDLE ncz_windows_open_parent(void)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return NULL;
    PROCESSENTRY32W entry = { .dwSize = sizeof entry };
    DWORD self = GetCurrentProcessId(), pid = 0;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == self) {
                pid = entry.th32ParentProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    if (!pid) return NULL;
    HANDLE parent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!parent) return NULL;
    FILETIME creator, child, end, kernel, user;
    if (!GetProcessTimes(parent, &creator, &end, &kernel, &user) ||
        !GetProcessTimes(GetCurrentProcess(), &child, &end, &kernel, &user) ||
        CompareFileTime(&creator, &child) > 0) {
        CloseHandle(parent);
        return NULL;
    }
    return parent;
}

static inline int ncz_windows_parent_alive(HANDLE parent)
{
    return parent && WaitForSingleObject(parent, 0) == WAIT_TIMEOUT;
}
#endif
