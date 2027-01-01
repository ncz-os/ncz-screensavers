// SPDX-License-Identifier: Apache-2.0 AND MIT
// Title:  Stained Glass
// Desc:   Leaded panes zooming outward.
//         After hyprsaver by Mara Vexa (MIT). Original sound-driven look from MagmaSimplex,
//         here without the sound input.
//         The behavior follows xscreensaver's voronoi:
//
//   voronoi, Copyright (c) 2007-2018 Jamie Zawinski <jwz@jwz.org>
//
//   Permission to use, copy, modify, distribute, and sell this software and its
//   documentation for any purpose is hereby granted without fee, provided that
//   the above copyright notice appear in all copies and that both that
//   copyright notice and this permission notice appear in supporting
//   documentation.  No representations are made about the suitability of this
//   software for any purpose.  It is provided "as is" without express or
//   implied warranty.

#define TAU 6.28318530718

float hash21(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
// Picture time: starts at a place the seed picks, so two runs differ.
float motion() { return iTime * 0.6 + 600.0 * fract(iSeed.x); }
// Slow stand-ins for the sound levels and the beat.
float bassLevel() { return 0.28 + 0.18 * sin(iTime * 0.71); }
float midLevel() { return 0.25 + 0.15 * sin(iTime * 0.47 + 2.0); }
float trebleLevel() { return 0.22 + 0.12 * sin(iTime * 0.93 + 4.0); }
float beatCount() { return floor(iTime / 2.4); }
float beatSince() { return iTime - 2.4 * beatCount(); }
float beatLevel() { return exp(-3.0 * beatSince()) * smoothstep(0.0, 0.1, beatSince()); }
const vec3 PAL[4] = vec3[4](vec3(0.55, 0.05, 0.12), vec3(0.05, 0.25, 0.65), vec3(0.05, 0.50, 0.30), vec3(1.00, 0.75, 0.20));
vec3 ramp(float t) {
    t = fract(t) * 4.0;
    int i = int(t);
    return mix(PAL[i & 3], PAL[(i + 1) & 3], smoothstep(0.0, 1.0, fract(t)));
}
vec3 ground() { return PAL[0] * 0.10; }
vec2 centred(vec2 uv) { return (uv - 0.5) * vec2(iResolution.x / iResolution.y, 1.0); }
vec2 rot(vec2 p, float a) { float c = cos(a), s = sin(a); return vec2(c * p.x - s * p.y, s * p.x + c * p.y); }
vec2 hash2(vec2 p) {
    p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
    return fract(sin(p) * 43758.5453);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p), k = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i).x, hash2(i + vec2(1, 0)).x, k.x), mix(hash2(i + vec2(0, 1)).x, hash2(i + vec2(1, 1)).x, k.x), k.y);
}
float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) { v += a * vnoise(p); p = rot(p, 0.6) * 2.03 + 11.1; a *= 0.5; }
    return v;
}

// Voronoi as stained glass: lead lines, soft cells, cells born on beats, the
// window zooming outward for ever.
struct Glass { float edge, id, born, centre; };
Glass glass(vec2 p, float layer) {
    vec2 g = floor(p), f = fract(p);
    float best = 9.0, second = 9.0, id = 0.0, born = 0.0;
    vec2 bestd = vec2(0.0), sites[25];
    int n = 0;
    float t = motion() * 0.35;
    for (int y = -2; y <= 2; y++)
        for (int x = -2; x <= 2; x++) {
            vec2 cell = g + vec2(x, y) + layer * 37.0, h = hash2(cell);
            vec2 site = vec2(x, y) + 0.5 + 0.38 * sin(t * (0.5 + h) + TAU * h.yx);
            // A beat picks about one cell in nine: it swells into its neighbours.
            float chosen = step(hash2(cell + beatCount() * 0.731).x, 0.11);
            float grow = chosen * smoothstep(0.0, 0.25, beatSince()) * exp(-beatSince() * 1.6);
            vec2 d = site - f;
            float m = dot(d, d) - grow * 0.22;
            sites[n++] = d;
            if (m < best) { best = m; bestd = d; id = h.x; born = chosen * exp(-beatSince() * 2.2); }
        }
    // Distance to the nearest border, the same width everywhere.
    for (int i = 0; i < 25; i++) {
        vec2 r = sites[i] - bestd;
        if (dot(r, r) > 1e-4) second = min(second, dot(0.5 * (bestd + sites[i]), normalize(r)));
    }
    return Glass(second, id, born, length(bestd));
}
vec4 look(vec2 uv) {
    vec2 p = rot(centred(uv), 0.05 * sin(motion() * 0.11) * 1.0);
    // Two octaves of the same window, cross-faded, give the endless zoom out.
    float z = motion() * 0.055 * 1.0, zf = fract(z), zi = floor(z);
    vec3 col = vec3(0.0);
    float weight[2] = float[2](1.0 - zf, zf);
    for (int k = 0; k < 2; k++) {
        float level = zi + float(k);
        Glass g = glass(p * 7.0 * pow(2.0, zf - float(k)) + 3.0, mod(level, 16.0));
        float band = g.id < 0.34 ? bassLevel() : g.id < 0.67 ? midLevel() : trebleLevel();
        vec3 c = ramp(g.id + level * 0.11 + band * 0.16);
        float pane = 0.55 + 0.30 * band + 0.22 * (1.0 - smoothstep(0.0, 0.7, g.centre));
        pane *= 0.90 + 0.20 * vnoise(p * 90.0 + g.id * 50.0);   // uneven hand-made glass
        c = c * pane + PAL[3] * g.born * 0.30;
        float lead = smoothstep(0.020, 0.045, g.edge);
        float bevel = smoothstep(0.045, 0.11, g.edge);
        c = mix(vec3(0.015, 0.01, 0.02), c * (0.75 + 0.25 * bevel), lead);
        col += c * weight[k];
    }
    col *= 1.0 - 0.35 * dot(p, p);
    return vec4(col, 1);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec4 c = look(fragCoord / iResolution.xy);
    fragColor = vec4(clamp(c.rgb + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0);
}
