"""The quality governor on a fake clock: order, floor, hysteresis, no oscillation."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
DRIVER = r'''
#include <stdio.h>
#include <math.h>
#include "bh_governor.h"
#include "ncz_render.h"
/* frame time as a function of what is shed: each effect is worth `gain` ms */
static double cost(const BhGovernor *g, double base, double gain) { return base - gain * g->level; }
int main(void) {
    BhGovernor g; double t = 0; int changes = 0, ok = 1;
    /* 1. a GPU far too slow sheds everything in order, one per window, and stops at the end */
    bhg_init(&g, 0, 0);
    for (int i = 0; i < 2000; i++) { t += 0.08; int r = bhg_frame(&g, t, 80.0, 0.60); if (r) { changes++; if (r != 1) ok = 0; } }
    printf("slow: level=%d changes=%d\n", g.level, changes);
    if (g.level != BHG_EFFECTS || changes != BHG_EFFECTS) ok = 0;
    for (int i = 0; i < BHG_EFFECTS; i++) if (g.keep[i] != 0.0) ok = 0;
    /* 2. nothing is shed while the render scale still has room */
    bhg_init(&g, 0, t);
    for (int i = 0; i < 500; i++) { t += 0.08; if (bhg_frame(&g, t, 80.0, 1.0)) ok = 0; }
    printf("scale first: level=%d\n", g.level);
    /* 3. a fast GPU restores one effect at a time, no sooner than every ten seconds */
    bhg_init(&g, BHG_EFFECTS, t); double last = t; changes = 0;
    for (int i = 0; i < 9000; i++) { t += 0.016; int r = bhg_frame(&g, t, 16.0, 0.7); if (r) { if (r != -1 || t - last < 9.9) ok = 0; last = t; changes++; } }
    printf("fast: level=%d restores=%d\n", g.level, changes);
    if (g.level != 0 || changes != BHG_EFFECTS) ok = 0;
    for (int i = 0; i < BHG_EFFECTS; i++) if (g.keep[i] != 1.0) ok = 0;
    /* 4. on the edge: restoring the effect makes it too slow again. It must not flap. */
    bhg_init(&g, 2, t); changes = 0;
    for (int i = 0; i < 20000; i++) { double dt = cost(&g, 70.0, 22.0) / 1000.0; t += dt; if (bhg_frame(&g, t, dt * 1000.0, 0.6)) changes++; }
    printf("edge: level=%d changes=%d over %.0f s\n", g.level, changes, 20000 * 0.03);
    if (changes > 6) ok = 0;
    /* 5. an effect fades, it does not pop */
    bhg_init(&g, 0, t); t += 0.016; g.level = 1; bhg_frame(&g, t, 16.0, 0.6);
    if (!(g.keep[0] < 1.0 && g.keep[0] > 0.9)) ok = 0;
    /* 6. the scale floor stays at 0.55 while something can still be shed */
    bhg_init(&g, 0, t); if (bhg_scale_floor(&g, 0.35) != BHG_SCALE_WHILE_SHEDDING) ok = 0;
    bhg_init(&g, BHG_EFFECTS, t); if (bhg_scale_floor(&g, 0.35) != 0.35) ok = 0;
    /* 7. dynamic resolution: three frames far over the target go straight to the scale that fits, not below the floor */
    NczRenderScale c; ncz_render_scale_init(&c, 1.0, 0.35, 1.0, NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES);
    int moved = 0; for (unsigned long f = 31; f < 40 && !moved; f++) moved = ncz_render_scale_update(&c, 211.0, f);
    printf("drs: moved=%d scale=%.3f\n", moved, ncz_render_scale_value(&c));
    if (!moved || ncz_render_scale_value(&c) > 0.55 || ncz_render_scale_value(&c) < 0.35) ok = 0;
    NczRenderScale d; ncz_render_scale_init(&d, 1.0, 0.35, 1.0, NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES);
    ncz_render_scale_update(&d, 16.0, 40); ncz_render_scale_update(&d, 300.0, 41); ncz_render_scale_update(&d, 16.0, 42);
    if (ncz_render_scale_value(&d) != 1.0) ok = 0;      /* one hitch changes nothing */
    /* Only the first shed can regret a restore; backoff never exceeds 30 minutes. */
    bhg_init(&g, 1, t);
    g.lock_s = 960.;
    for (int i = 0; i < 800 && g.level; i++) { t += .016; bhg_frame(&g, t, 16., .6); }
    if (g.level) ok = 0;
    for (int i = 0; i < 45; i++) { t += .08; bhg_frame(&g, t, 80., .6); }
    printf("regret: ceiling=%d next_lock=%.0f\n", g.ceiling, g.lock_s);
    if (g.level < 2 || g.ceiling != 1 || g.lock_s != 1800.) ok = 0;
    puts(ok ? "GOVERNOR OK" : "GOVERNOR FAIL");
    return !ok;
}
'''


def test_governor_and_dynamic_resolution_on_a_fake_clock(tmp_path):
    source = tmp_path / 'driver.c'
    source.write_text(DRIVER)
    exe = tmp_path / 'driver'
    build = subprocess.run(['cc', '-std=c11', '-O1', '-Wall', '-D_GNU_SOURCE', f'-I{ROOT}/src', f'-I{ROOT}/include', str(source),
                            str(ROOT / 'src/ncz_render.c'), '-lm', '-o', str(exe)], capture_output=True, text=True)
    assert build.returncode == 0, build.stderr[-2000:]
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    assert run.returncode == 0 and 'GOVERNOR OK' in run.stdout, run.stdout + run.stderr
