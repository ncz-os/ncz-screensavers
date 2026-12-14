/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_SDL_ARGS_H
#define NCZ_SDL_ARGS_H

#include <stdbool.h>
#include <stdint.h>
#include "ncz_display_map.h"

typedef struct {
    bool fullscreen, saver, have_rect;
    int mode, index;
    ncz_disp_rect rect;
} ncz_sdl_window_args;

/* Consume window options, leaving all other arguments in order for the engine. */
static inline int ncz_sdl_window_arg(ncz_sdl_window_args *w, const char *arg)
{
    if (!strcmp(arg, "--fullscreen")) w->fullscreen = true;
    else if (!strcmp(arg, "--windowed")) w->fullscreen = false;
    else if (!strcmp(arg, "/s") || !strcmp(arg, "/S") || !strcmp(arg, "--saver"))
        w->fullscreen = w->saver = true;
    else if (!strncmp(arg, "--display=", 10)) {
        w->mode = ncz_disp_parse(arg + 10, &w->index);
        if (w->mode == NCZ_DISP_INVALID) return -1;
        if (w->mode == NCZ_DISP_ALL) w->index = 0;
        w->have_rect = false;
    } else if (!strncmp(arg, "--display-rect=", 15)) {
        if (!ncz_disp_parse_rect(arg + 15, &w->rect)) return -1;
        w->have_rect = true;
        w->mode = NCZ_DISP_SINGLE;
    } else if (!strcmp(arg, "--all-displays")) {
        w->have_rect = false;
        w->mode = NCZ_DISP_ALL;
        w->index = 0;
    } else return 0;
    return 1;
}

/* Borrow the original strings. Only the pointer vector is compacted by main. */
static inline char **ncz_sdl_parser_argv(int argc, char **argv)
{
    if (argc < 1 || (size_t)argc >= SIZE_MAX / sizeof *argv) return NULL;
    size_t bytes = ((size_t)argc + 1) * sizeof *argv;
    char **copy = malloc(bytes);
    if (copy) memcpy(copy, argv, bytes);
    return copy;
}

static inline const char **ncz_sdl_child_argv(int argc, char **argv, const char *display)
{
    if (argc < 1 || (size_t)argc > SIZE_MAX / sizeof *argv - 3) return NULL;
    size_t n = (size_t)argc;
    const char **args = malloc((n + 3) * sizeof *args);
    if (args) {
        for (size_t i = 0; i < n; i++) args[i] = argv[i];
        args[n++] = display;
        args[n++] = "--watch-parent";
        args[n] = NULL;
    }
    return args;
}
/* The same, with up to two extra engine arguments (the second-screen role). */
static inline const char **ncz_sdl_child_argv_ex(int argc, char **argv, const char *display, const char *extra1, const char *extra2)
{
    if (argc < 1 || (size_t)argc > SIZE_MAX / sizeof *argv - 5) return NULL;
    size_t n = (size_t)argc;
    const char **args = malloc((n + 5) * sizeof *args);
    if (args) {
        for (size_t i = 0; i < n; i++) args[i] = argv[i];
        args[n++] = display;
        if (extra1) args[n++] = extra1;
        if (extra2) args[n++] = extra2;
        args[n++] = "--watch-parent";
        args[n] = NULL;
    }
    return args;
}
#endif
