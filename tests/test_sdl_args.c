/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdio.h>
#include "ncz_sdl_args.h"

static void check_launch(char *saver_arg)
{
    enum { argc = 96 };
    char *argv[argc + 1] = { "engine with spaces", saver_arg,
        "--display-rect=-1920,0,1920,1080", "--all-displays", "--warm-cache" };
    for (int i = 5; i < argc - 1; i++) argv[i] = "--spin=0.7";
    argv[argc - 1] = "--seed=123";
    char *original[argc + 1];
    memcpy(original, argv, sizeof original);

    ncz_sdl_window_args parent = { .fullscreen = true, .mode = NCZ_DISP_ALL };
    char **parser = ncz_sdl_parser_argv(argc, argv);
    assert(parser);
    int n = 1;
    for (int i = 1; i < argc; i++) {
        int rc = ncz_sdl_window_arg(&parent, parser[i]);
        assert(rc >= 0);
        if (!rc && strcmp(parser[i], "--warm-cache")) parser[n++] = parser[i];
    }
    parser[n] = NULL;
    assert(!strcmp(parser[1], "--spin=0.7") && !strcmp(parser[n-1], "--seed=123"));
    free(parser);
    assert(!memcmp(argv, original, sizeof original));
    assert(parent.fullscreen && parent.mode == NCZ_DISP_ALL && !parent.have_rect && parent.index == 0);

    const char **child = ncz_sdl_child_argv(argc, argv, "--display=2");
    assert(child);
    for (int i = 0; i < argc; i++) assert(!strcmp(child[i], original[i]));
    assert(!strcmp(child[argc], "--display=2") && !strcmp(child[argc + 1], "--watch-parent"));
    assert(!child[argc + 2]);
    ncz_sdl_window_args window = { .fullscreen = true, .mode = NCZ_DISP_ALL };
    for (int i = 1; child[i]; i++) assert(ncz_sdl_window_arg(&window, child[i]) >= 0);
    assert(window.fullscreen && window.saver == (strcmp(saver_arg, "--fullscreen") != 0));
    assert(window.mode == NCZ_DISP_SINGLE && window.index == 2 && !window.have_rect);
    free(child);
}

int main(void)
{
    check_launch("/s");
    check_launch("/S");
    check_launch("--saver");
    check_launch("--fullscreen");
    ncz_sdl_window_args w = {0};
    assert(ncz_sdl_window_arg(&w, "--display-rect=0,0,10,20") == 1 && w.have_rect);
    assert(ncz_sdl_window_arg(&w, "--display=all") == 1);
    assert(w.mode == NCZ_DISP_ALL && w.index == 0 && !w.have_rect);
    assert(ncz_sdl_window_arg(&w, "--display=bad") == -1);
    assert(ncz_sdl_window_arg(&w, "--display-rect=bad") == -1);
    puts("test_sdl_args: ok");
    return 0;
}
