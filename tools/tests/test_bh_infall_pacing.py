"""The infalling bodies drift: slow, few, seeded and never periodic.

They used to race round the hole and come and go like a light show. The checks here pin what fixed it:
the infall clock runs at a fraction of scene time and never depends on the frame rate, arrivals are a
seeded random process with no repeating period, and the default counts are small.
"""

import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
C_SOURCE = (ROOT / "src/gles3_blackhole.c").read_text()
HEADER = (ROOT / "src/bh_infall.h").read_text()

DRIVER = r"""
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bh_infall.h"

#define CAP BHI_DEFAULT_CAP_FULL
/* Scene seconds to infall clock, as the renderer does it. */
static double clk(double scene) { return scene * BHI_SCENE_TIME_SCALE; }

static void run(BhiPopulation *p, double fps, double seconds)
{
    bhi_init(p, 12345u, BHI_STELLAR, CAP, 0xffu, 1.0, NULL, -1.);
    int frames = (int)(seconds * fps + .5);
    for (int i = 1; i <= frames; i++) bhi_update(p, clk(i / fps));
    bhi_update(p, clk(seconds));
}

int main(void)
{
    /* 1. Frame-rate independence: the same scene time at 5, 30 and 144 frames a second. */
    static BhiPopulation a, b, c;
    run(&a, 5, 60); run(&b, 30, 60); run(&c, 144, 60);
    double worst = 0;
    int same = a.arrivals == b.arrivals && b.arrivals == c.arrivals;
    for (int i = 0; i < CAP; i++) {
        same = same && a.bodies[i].active == b.bodies[i].active && b.bodies[i].active == c.bodies[i].active;
        if (!a.bodies[i].active) continue;
        double d1 = fabs(remainder(a.bodies[i].phi - b.bodies[i].phi, 6.283185307179586));
        double d2 = fabs(remainder(c.bodies[i].phi - b.bodies[i].phi, 6.283185307179586));
        double d3 = fabs(a.bodies[i].r - b.bodies[i].r) / b.bodies[i].r;
        double d4 = fabs(c.bodies[i].r - b.bodies[i].r) / b.bodies[i].r;
        worst = fmax(worst, fmax(fmax(d1, d2), fmax(d3, d4)));
    }
    printf("rate same=%d worst=%.3g\n", same, worst);

    /* 2. Speed: the angle a body sweeps round the hole in one scene second, over ten minutes. */
    static BhiPopulation p;
    bhi_init(&p, 12345u, BHI_STELLAR, CAP, 0xffu, 1.0, NULL, -1.);
    double prev[BHI_MAX], birth[BHI_MAX], sweep = 0, mean = 0;
    int live_max = 0, samples = 0, spawns = 0;
    double gaps[4096], last = -1;
    for (int i = 0; i < BHI_MAX; i++) { prev[i] = 0; birth[i] = -1; }
    for (int s = 0; s <= 600; s++) {
        bhi_update(&p, clk(s));
        int live = 0;
        for (int i = 0; i < CAP; i++) {
            BhiBody *q = &p.bodies[i];
            if (!q->active) { birth[i] = -1; continue; }
            live++;
            if (birth[i] == q->birth) {
                double d = fabs(remainder(q->phi - prev[i], 6.283185307179586));
                if (q->r > 6) { sweep = fmax(sweep, d); mean += d; samples++; }
            } else {
                if (last >= 0 && spawns < 4096) gaps[spawns++] = s - last;
                last = s;
            }
            birth[i] = q->birth; prev[i] = q->phi;
        }
        if (live > live_max) live_max = live;
    }
    printf("speed max=%.4f mean=%.4f live_max=%d cap=%d\n", sweep, samples ? mean / samples : 0, live_max, CAP);

    /* 3. No repeating period: the arrival times of a ten-minute run never line up with a shifted copy. */
    double t[4096]; int n = 0;
    static BhiPopulation r;
    bhi_init(&r, 12345u, BHI_STELLAR, CAP, 0xffu, 1.0, NULL, -1.);
    long seen = r.arrivals;
    for (int s = 1; s <= 6000; s++) {
        bhi_update(&r, clk(s / 10.));
        if (r.arrivals != seen && n < 4096) { t[n++] = s / 10.; seen = r.arrivals; }
    }
    double best = 0; int best_period = 0;
    for (int period = 5; period <= 120; period++) {
        int hit = 0, total = 0;
        for (int i = 0; i < n; i++) {
            if (t[i] + period > 600) break;
            total++;
            for (int j = i + 1; j < n; j++)
                if (fabs(t[j] - t[i] - period) <= .25) { hit++; break; }
        }
        if (total > 8 && (double)hit / total > best) { best = (double)hit / total; best_period = period; }
    }
    printf("period arrivals=%d best_match=%.3f at=%d\n", n, best, best_period);

    /* 4. Another seed gives another run. */
    static BhiPopulation o;
    bhi_init(&o, 54321u, BHI_STELLAR, CAP, 0xffu, 1.0, NULL, -1.);
    bhi_update(&o, clk(60));
    printf("seed differs=%d\n", o.arrivals != b.arrivals || fabs(o.bodies[0].phi - b.bodies[0].phi) > 1e-6);

    /* 5. Two hundred seeds, two minutes each: count, brightness, colour and speed stay bounded. */
    int w_live = 0; double w_light = 0, w_chan = 0, w_sat = 0, w_sweep = 0;
    for (unsigned seed = 1; seed <= 200; seed++) {
        static BhiPopulation m;
        static float data[BHI_MAX][BHI_TEXELS][4];
        double was[BHI_MAX], born[BHI_MAX];
        for (int i = 0; i < BHI_MAX; i++) born[i] = -1;
        bhi_init(&m, seed * 2654435761u, seed % 3 ? BHI_STELLAR : BHI_SUPERMASSIVE, CAP, 0xffu, 1.0, NULL, -1.);
        for (int s = 0; s <= 120; s++) {
            bhi_update(&m, clk(s));
            bhi_pack(&m, data);
            int live = 0;
            for (int i = 0; i < CAP; i++) {
                BhiBody *q = &m.bodies[i];
                if (!q->active) { born[i] = -1; continue; }
                live++;
                w_light = fmax(w_light, bhi_soft_light(data[i][2][3]));
                double hi = fmax(q->color[0], fmax(q->color[1], q->color[2]));
                double lo = fmin(q->color[0], fmin(q->color[1], q->color[2]));
                w_chan = fmax(w_chan, hi);
                if (hi > 0) w_sat = fmax(w_sat, (hi - lo) / hi);
                if (born[i] == q->birth && q->r > 6)
                    w_sweep = fmax(w_sweep, fabs(remainder(q->phi - was[i], 6.283185307179586)));
                born[i] = q->birth; was[i] = q->phi;
            }
            if (live > w_live) w_live = live;
        }
    }
    printf("sweep live_max=%d light_max=%.3f channel_max=%.3f saturation_max=%.3f speed_max=%.4f\n",
           w_live, w_light, w_chan, w_sat, w_sweep);
    return 0;
}
"""


@pytest.fixture(scope="module")
def result(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    work = tmp_path_factory.mktemp("infall-pacing")
    (work / "driver.c").write_text(DRIVER)
    exe = work / "driver"
    subprocess.run(
        [
            cc,
            "-O1",
            "-I",
            str(ROOT / "src"),
            "-o",
            str(exe),
            str(work / "driver.c"),
            str(ROOT / "src/bh_infall.c"),
            "-lm",
        ],
        check=True,
    )
    out = subprocess.run(
        [str(exe)], check=True, capture_output=True, text=True, timeout=120
    ).stdout
    return {
        line.split()[0]: dict(kv.split("=") for kv in line.split()[1:])
        for line in out.splitlines()
    }


def test_motion_does_not_depend_on_the_frame_rate(result):
    assert result["rate"]["same"] == "1"
    assert float(result["rate"]["worst"]) < 2e-3


def test_bodies_drift(result):
    # A body sweeps at most a twentieth of a turn round the hole in a second of scene time.
    assert float(result["speed"]["max"]) < 0.314
    assert float(result["speed"]["mean"]) < 0.08


def test_live_count_stays_inside_the_default_cap(result):
    assert int(result["speed"]["live_max"]) <= int(result["speed"]["cap"]) == 6


def test_arrivals_have_no_repeating_period_under_two_minutes(result):
    assert int(result["period"]["arrivals"]) >= 20
    assert float(result["period"]["best_match"]) < 0.5


def test_two_hundred_seeds_stay_few_soft_and_slow(result):
    sweep = result["sweep"]
    assert int(sweep["live_max"]) <= 6
    assert float(sweep["light_max"]) <= 1.2
    assert float(sweep["channel_max"]) <= 0.68
    assert float(sweep["speed_max"]) < 0.6


def test_seed_changes_the_run(result):
    assert result["seed"]["differs"] == "1"


def test_clock_follows_scene_time_at_a_quarter_rate():
    assert re.search(r"#define BHI_SCENE_TIME_SCALE 0\.25\b", HEADER)
    assert (
        'double t=bt*ncz_opts_get_float(&g_o,"infall-time-scale")*BHI_SCENE_TIME_SCALE;'
        in C_SOURCE
    )


def test_default_counts_are_small_and_rich_lifts_them():
    assert re.search(r"#define BHI_DEFAULT_CAP_FULL 6\b", HEADER)
    assert re.search(r"#define BHI_DEFAULT_CAP_LITE 3\b", HEADER)
    assert re.search(r"#define BHI_DEFAULT_CLOUDS_FULL 8\b", HEADER)
    assert re.search(r"#define BHI_DEFAULT_CLOUDS_LITE 3\b", HEADER)
    assert 'if(!limit&&strcmp(density,"rich")&&cap>soft)cap=soft;' in C_SOURCE
    assert "if(cloud_quality<3&&s->cloud_count>soft)s->cloud_count=soft;" in C_SOURCE


def test_counts_and_clock_are_logged():
    assert "[diag] blackhole infall bodies cap=%d clock=%.2f of scene time" in C_SOURCE
    assert "[diag] blackhole nucleus clouds=%d cluster stars=%d" in C_SOURCE
    assert "infall_bodies=%d nucleus_clouds=%d cluster_stars=%d" in C_SOURCE


def test_infall_off_still_empties_the_layer():
    # infall=off resolves to an empty class mask or a zero cap before bhi_init; the switch is unchanged.
    assert '"off,light,normal,rich"' in (ROOT / "src/blackhole_opts.h").read_text()
    assert 'profile==BHI_OFF||!strcmp(density,"off")' in C_SOURCE
