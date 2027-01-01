// SPDX-License-Identifier: Apache-2.0
// physarum.glsl - a network of transport veins (a procedural
// approximation of the LOOK of physarum networks, not an agent simulation).
//
// What this is, honestly: a single-pass, stateless picture. Real physarum
// needs agents depositing into a persistent trail field (multipass feedback);
// here nothing persists between frames. The veins are the borders between drifting
// cells (Worley's F2 - F1 distance, 1996): thin tubes that always join into one
// network and swell where they meet, seen through a domain warp; the motion
// comes from the cell points orbiting and from a bounded analytic flow:
//
//   - stretching and folding: alternating shear maps (x += a sin(b y + phase),
//     y += a sin(b x + phase), then a smaller x shear again); a composition of
//     shears is area-preserving and
//     is the textbook mechanism of stretching and folding (a "standard map").
//     Their phases come from the director's integrated phases, their amplitude,
//     orientation and the filament density from its slow parameters, so the
//     network re-forms over minutes and never jumps;
//   - finer internal motion: each finer octave drifts a little faster along
//     the flow (a slight depth-dependent drift), so striations slide inside
//     the forms;
//   - filament density varies over minutes and across the frame (a broad,
//     slowly moving mask), so the network never dissolves everywhere at once.
//
// Cost: 9 cell points per network. Quality 0 draws one network with 2 warp
// octaves x2; quality 1 and 2 add a fine side-branch network (18 cell points).
//
// Original work (2026-09-26, reworked 2026-09-29 by LEAD 27), Apache-2.0.

//@saver id=physarum version=2 family=dark|ink|botanical director=80
//@palette-native bg=#0e1526 body=#e9dcc6 accent=#f4e6cc accent2=#8a7058
//@option name=density type=float default=0.5 min=0 max=1 rand=0.42:0.75 group=Simulation
//@+ label="Filament density" desc="How much of the network is grown: thicker veins and more side branches. The director still thickens and thins them regionally over minutes."
//@option name=fold type=float default=0.55 min=0 max=1 rand=0.35:0.8 group=Simulation
//@+ label="Stretch and fold" desc="Amplitude of the shear flow that stretches and folds the forms. 0 = only the slow warp drift."
//@option name=scale type=float default=1 min=0.5 max=2 rand=0.8:1.35 group=Simulation
//@+ label="Form scale" desc="Size of the network; larger values give fewer, broader cells."
//@option name=striation type=float default=0.65 min=0 max=1 rand=0.4:0.9 group=Look
//@+ label="Streaming" desc="Strength of the pulses of material that travel inside the veins."
//@option name=flow type=float default=1 min=0 max=2 rand=0.7:1.15 group=Motion
//@+ label="Flow rate" desc="Speed of the flow relative to the global speed. 0 freezes the flow; the director's slow parameters (density, fold, heading) still reshape the forms over minutes."
//@option name=depth-drift type=float default=0.3 min=0 max=1 rand=0.15:0.5 group=Motion
//@+ label="Depth drift" desc="How much faster the finer layers slide than the broad forms."
//@option name=vignette type=float default=0.25 min=0 max=1 group=Look
//@+ label="Vignette" desc="Darkening toward the corners."

#include "xst_common.glsl"

#if NCZ_QUALITY == 0
#define WARP_OCT 2
#elif NCZ_QUALITY == 1
#define WARP_OCT 3
#define SIDE_BRANCHES 1
#else
#define WARP_OCT 3
#define SIDE_BRANCHES 1
#endif

// fbm of gradient noise; each finer octave is offset along `drift` by an
// extra fraction (depth-dependent drift) and faded below the pixel footprint.
float fbm(vec2 p, vec2 drift, float fscale, const int oct) {
    float a = 0.5, v = 0.0, f = fscale;
    for (int i = 0; i < 5; i++) {
        if (i >= oct) break;
        v += a * xst_octave_fade(f) * xst_noise(p + drift * (float(i) * OPT_DEPTH_DRIFT));
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + vec2(3.1, 1.7);
        f *= 2.0;
        a *= 0.5;
    }
    return v;
}

// Cellular network: distance to the nearest (x) and second nearest (y) of one
// jittered point per cell; the points circle slowly so veins creep and rejoin.
vec2 cells(vec2 p, float t) {
    vec2 c0 = floor(p);
    vec2 d = vec2(8.0);
    for (int j = -1; j <= 1; j++)
    for (int i = -1; i <= 1; i++) {
        vec2 c = c0 + vec2(i, j);
        float a = XST_TAU * xst_hash21(c + 3.1) + t * (0.6 + 0.8 * xst_hash21(c + 8.7));
        vec2 q = c + 0.5 + 0.36 * vec2(cos(a), sin(a))
               + 0.12 * (vec2(xst_hash21(c), xst_hash21(c + 17.0)) - 0.5) - p;
        float r = dot(q, q);
        if (r < d.x) d = vec2(r, d.x);
        else if (r < d.y) d.y = r;
    }
    return sqrt(d);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 uv = xst_uv(fragCoord);
    float t = iTime * OPT_FLOW;

    // --- bounded analytic flow: rotate into the slowly turning dominant
    // direction, then two shear passes (stretch and fold).
    float ang = XST_TAU * (iSeed.x + 0.35 * (DIR_P1 - 0.5));
    vec2 p = xst_rot(ang) * uv;
    float scale = (0.8 + 0.5 * iSeed.y) * OPT_SCALE;
    p *= scale;
    float amp = OPT_FOLD * (0.16 + 0.18 * DIR_P2);          // shear amplitude (form units)
    float k1 = 0.9 + 0.5 * iSeed.z, k2 = 0.8 + 0.6 * iSeed.w;
    p.x += amp * sin(k1 * p.y + 0.061 * DIR_PH0 * OPT_FLOW);
    p.y += amp * 0.8 * sin(k2 * p.x + 0.047 * DIR_PH1 * OPT_FLOW + 1.7);
    p.x += amp * 0.45 * sin(1.7 * k2 * p.y - 0.083 * DIR_PH2 * OPT_FLOW + 4.1);

    // --- domain warp, drifting along the flow: bends the straight cell borders
    vec2 drift = vec2(0.022, 0.009) * t;
    float fs = scale * 0.5;                    // noise cycles per uv unit (for AA)
    vec2 w = vec2(fbm(p * 1.3 + vec2(0.0, 0.012 * t), drift, fs, WARP_OCT),
                  fbm(p * 1.3 + vec2(5.2, 1.3) - vec2(0.010 * t, 0.0), drift, fs, WARP_OCT));
    vec2 q = p + 0.95 * w + drift * 0.6;

    // --- density: global (option and director) and regional (broad mask)
    float region = xst_noise(uv * 0.55 + vec2(0.006, -0.004) * t + 19.1);
    float dens = clamp(OPT_DENSITY + 0.25 * (DIR_P0 - 0.5) + 0.9 * region, 0.0, 1.0);
    float px = xst_px() * scale;

    // --- trunk veins: width in the F2 - F1 field, thick where well fed
    vec2 d1 = cells(q * 1.7, 0.035 * t);
    float e1 = d1.y - d1.x;
    // how well this stretch is fed: starved veins thin almost to nothing
    float fed = smoothstep(-0.35, 0.40, xst_noise(q * 1.25 + 7.0 - 0.01 * t));
    float w1 = max(mix(0.035, 0.19, dens) * (0.06 + 1.3 * fed * fed), 0.008);
    float aa1 = px * 1.7 * 1.5;
    float vein = (1.0 - smoothstep(w1 - aa1, w1 + aa1, e1)) * (0.35 + 0.65 * smoothstep(0.0, 0.3, fed));
    float core = 1.0 - smoothstep(0.0, w1, e1);            // 1 on the centre line
    float halo = exp(-e1 / (w1 * 2.6 + 0.02)) * (0.25 + 0.75 * fed);

    // --- side branches: a finer, fainter network that fades with distance
    float twig = 0.0;
#ifdef SIDE_BRANCHES
    vec2 d2 = cells(q * 4.6 + 0.35 * w + 31.0, 0.06 * t);
    float e2 = d2.y - d2.x;
    float w2 = mix(0.02, 0.085, dens);
    float aa2 = px * 4.6 * 1.3;
    float grown = smoothstep(0.02, 0.55, halo * 0.6 + dens - 0.35);
    twig = (1.0 - smoothstep(w2 - aa2, w2 + aa2, e2)) * grown * (1.0 - vein);
#endif

    // --- streaming: beads of material moving through the trunk veins
    float bead = 0.5 + 0.5 * sin(9.0 * (q.x * 1.3 + q.y * 0.8) + 14.0 * xst_noise(q * 1.9) - 1.4 * t);
    bead = bead * bead * bead * core;

    // --- shading in linear light
    vec3 bg = PAL_BG * (1.0 + 0.45 * (region + 0.3) * (1.0 - length(uv) * 0.35));
    vec3 col = bg + PAL_ACCENT2 * halo * 0.16 * (0.4 + dens);
    col = mix(col, mix(bg, PAL_ACCENT2, 0.85), twig * 0.75);
    vec3 tube = mix(PAL_ACCENT2, PAL_BODY, 0.35 + 0.65 * smoothstep(0.0, 0.75, core));
    col = mix(col, tube, vein);
    col += PAL_ACCENT * bead * OPT_STRIATION * 0.55 * vein;
    // nodes: where three cells meet the tube is widest; let it glow
    col += PAL_ACCENT * smoothstep(0.55, 1.0, core) * vein * smoothstep(0.55, 0.95, d1.x) * 0.45;

    // vignette (multiplicative, in linear light)
    col *= 1.0 - OPT_VIGNETTE * 0.45 * dot(uv * vec2(0.6, 0.9), uv * vec2(0.6, 0.9));

    fragColor = xst_output(col, fragCoord);
}
