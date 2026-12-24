/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_harness_cfg.h - command line, environment and config handling shared by
 * every GLES3 hack, resolved before any Wayland or EGL work.
 *
 * Generic options (all hacks): render-scale, max-render-height,
 * render-scale-mode. A hack may add its own table by defining the weak
 * function ncz_hack_options(); both tables are parsed together so the hack's
 * options and the generic ones share one precedence chain
 * (defaults < config file < environment < command line).
 *
 * Unknown command-line options and stray arguments are errors (exit 2), so a
 * typo can never fall through to running the full simulation.
 */
#ifndef NCZ_HARNESS_CFG_H
#define NCZ_HARNESS_CFG_H
#include "ncz_options.h"

/* Returns an exit code (>= 0) when the process should exit now (help, list,
 * version, schema dump, a command-line error, or an initialisation failure
 * such as memory exhaustion: a positive code), else -1, which alone means
 * "continue and render". */
int ncz_harness_cfg_init(int argc, char **argv);

/* Test hook: when non-NULL, replaces realloc for the --list-presets table. */
extern void *(*ncz_harness_cfg_realloc_hook)(void *, size_t);
/* Test hook: when non-NULL, replaces calloc for the merged option table. */
extern void *(*ncz_harness_cfg_calloc_hook)(size_t, size_t);

/* The merged, resolved option set (generic plus the hack's own). */
const ncz_opts *ncz_harness_opts(void);

/* Read preset `id` of this hack by itself: the option defaults plus the values of its key file.
 * Returns 0, or -1 when the preset does not exist or memory ran out. Free with ncz_opts_free. */
int ncz_cfg_load_preset(const char *id, ncz_opts *out);

/* Effective generic render configuration. */
double ncz_cfg_render_scale(void);
int    ncz_cfg_max_render_height(int *explicit_set);
int    ncz_cfg_scale_auto(void);
int    ncz_cfg_render_scale_is_set(void);

/* A definition that follows one of these declarations is weak too. In a Windows
 * executable several weak copies of one name resolve by link order, so a hack
 * built there defines NCZ_HOOK_WEAK as empty before its first include. */
#ifndef NCZ_HOOK_WEAK
#define NCZ_HOOK_WEAK __attribute__((weak))
#endif

/* Hack hook (weak): return the hack's option table. prefix is the environment
 * prefix, group the config-file group / file name. */
extern const ncz_opt_def *ncz_hack_options(size_t *n, const char **prefix, const char **group)
    NCZ_HOOK_WEAK;

/* Hack hook (weak): return nonzero when the hack draws its sharp geometry at
 * the output resolution and scales only its own soft layers, so the weak-GPU
 * default of half resolution would only blur its edges. The user's own
 * render-scale setting still applies. */
extern int ncz_hack_native_scale(void) NCZ_HOOK_WEAK;

/* Hack hook (weak): return nonzero while the hack picks its own picture size
 * and frame rate from the load. The harness then draws at the full configured
 * size and leaves the scale alone; it goes back to its own scale after. */
extern int ncz_hack_sizes_itself(void) NCZ_HOOK_WEAK;

/* Hack hook (weak): return nonzero when the hack wants the shared audio layer
 * to run its engine bus (docs/AUDIO-REACTIVITY.md, "How a saver opts in").
 * The layer creates a bus only when this returns 1 and audio-reactive is not
 * off, so the opt-in is what makes a saver audio-reactive at all. A hack that
 * opts in must also have capture built in (the `ncz_audio_capture_c_args`
 * meson variable) if it wants system/mic to hear anything, and a hack with
 * its own beat engine must not define this hook: two buses would mean two
 * capture children in one process. */
extern int ncz_hack_audio_optin(void) NCZ_HOOK_WEAK;

/* Hack hook (weak): the audio phase slots this saver needs. The harness
 * calls it before it configures the audio layer, so the layer can
 * allocate exactly those slots (src/ncz_audio_layer.h,
 * ncz_audio_layer_phase_register()).
 *
 * The hook fills `names` with up to `max` canonical slot names
 * (NCZ_AUDIO_PHASE_NAME_*) and returns how many it wrote; 0 means "no
 * registration", which leaves the layer on the compatibility path (the
 * four canonical slots). The names must not repeat. */
extern int ncz_hack_audio_phase_slots(const char **names, int max)
    NCZ_HOOK_WEAK;
#endif
