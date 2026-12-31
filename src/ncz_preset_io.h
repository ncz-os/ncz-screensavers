/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_PRESET_IO_H
#define NCZ_PRESET_IO_H

#ifdef NCZ_SDL
#include <SDL3/SDL_filesystem.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <errno.h>
#endif
#define ncz_preset_name(entry) (*(entry))
#define ncz_preset_close(dir) SDL_free(dir)
typedef char **ncz_preset_dir;
/* Why SDL_GlobDirectory returned NULL, from the platform's own error code
 * (SDL_GetPathInfo false does not mean "absent"): 1 the path is missing or a
 * component is not a directory (optional, skip it), -1 anything else
 * (permission, overlong name, allocation, enumeration): a failure. */
static inline int ncz_preset_glob_failure(const char *path)
{
#ifdef _WIN32
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    if (!wide) return -1;
    DWORD attrs = GetFileAttributesW(wide);
    DWORD err = attrs == INVALID_FILE_ATTRIBUTES ? GetLastError() : 0;
    SDL_free(wide);
    if (attrs != INVALID_FILE_ATTRIBUTES) return (attrs & FILE_ATTRIBUTE_DIRECTORY) ? -1 : 1;
    return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND || err == ERROR_DIRECTORY) ? 1 : -1;
#else
    DIR *d = opendir(path);
    if (d) { closedir(d); return -1; } /* listable, so SDL failed for another reason */
    return (errno == ENOENT || errno == ENOTDIR) ? 1 : -1;
#endif
}
/* 0 opened, 1 the directory is absent (optional, skip it), -1 it exists but
 * cannot be listed (a failure, never an empty list). */
static inline int ncz_preset_open(const char *path, ncz_preset_dir *dir)
{
    *dir = SDL_GlobDirectory(path, "*.conf", 0, NULL);
    if (*dir) return 0;
    return ncz_preset_glob_failure(path);
}
#else
#include <dirent.h>
#include <errno.h>
#define ncz_preset_name(entry) entry->d_name
#define ncz_preset_close closedir
typedef DIR *ncz_preset_dir;
/* 0 opened, 1 the directory is absent (ENOENT/ENOTDIR: optional, skip it),
 * -1 any other open error (EMFILE, ENOMEM, EACCES ...): a failure, never an
 * empty list. */
static inline int ncz_preset_open(const char *path, ncz_preset_dir *dir)
{
    *dir = opendir(path);
    if (*dir) return 0;
    return (errno == ENOENT || errno == ENOTDIR) ? 1 : -1;
}
#endif

#if defined(NCZ_SDL) && defined(_WIN32)
#include <stdio.h>
#include <wchar.h>
#define ncz_path_env SDL_getenv
static inline FILE *ncz_fopen(const char *path, const char *mode)
{
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    if (!wide) return NULL;
    wchar_t *wide_mode = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", mode, SDL_strlen(mode) + 1);
    FILE *file = wide_mode ? _wfopen(wide, wide_mode) : NULL;
    SDL_free(wide_mode);
    SDL_free(wide);
    return file;
}
#else
#define ncz_path_env getenv
#define ncz_fopen fopen
#endif

#endif
