// SPDX-License-Identifier: Apache-2.0
// Title:  Bubbles
// Desc:   Glossy soap bubbles rising through colored light.
//         Original NCZ work, from the MagmaSimplex visual set, without the sound input.

#define TAU 6.28318530718

float hash21(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + 1.0), f.x), f.y);
}
const vec3 PAL0 = vec3(0.000, 0.235, 0.275);
const vec3 PAL1 = vec3(0.118, 0.902, 0.784);
const vec3 PAL2 = vec3(0.980, 0.353, 0.471);
vec3 bright(vec3 c) { float m = max(c.r, max(c.g, c.b)); return m < 0.03 ? vec3(0.75) : c * max(m, 0.8) / m; }
// Picture time: starts at a place the seed picks, so two runs differ.
float motion() { return iTime * 0.6 + 600.0 * fract(iSeed.x); }
vec4 finish(vec2 fragCoord, vec3 c) { return vec4(clamp(c + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0); }
// Slow stand-ins for the bass, middle and treble levels.
float bassLevel() { return 0.28 + 0.18 * sin(iTime * 0.71); }
float midLevel() { return 0.25 + 0.15 * sin(iTime * 0.47 + 2.0); }
float trebleLevel() { return 0.22 + 0.12 * sin(iTime * 0.93 + 4.0); }

vec3 glossSky(vec2 p) {
    float y = clamp(p.y * 0.5 + 0.5, 0.0, 1.0), um = motion();
    vec3 c = mix(PAL0 * 0.35, mix(bright(PAL0), vec3(1), 0.25), y * y);
    float w = noise2(vec2(p.x * 2.2 + sin(p.y * 2.0 + um * 0.3), p.y * 0.7 - um * 0.08));
    c += bright(PAL1) * 0.22 * pow(w, 3.0) * (0.6 + 0.8 * midLevel());
    for (int i = 0; i < 3; i++) {
        float f = float(i);
        float line = p.y + 0.55 - 0.16 * f - 0.14 * sin(p.x * (1.3 + 0.4 * f) + um * (0.35 + 0.12 * f) + f * 2.0) * (1.0 + 0.8 * bassLevel());
        c = mix(c, mix(bright(PAL2), vec3(1), 0.5), (1.0 - smoothstep(-0.004, 0.004, line)) * 0.10);
        c += vec3(1) * exp(-abs(line) * 90.0) * 0.16;
    }
    return c;
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 p = (2.0 * fragCoord - iResolution.xy) / iResolution.y;
    vec3 col = glossSky(p);
    float um = motion();
    for (int i = 0; i < 34; i++) { // small ones first, so the big ones pass in front
        float n = float(i), r = 0.045 + 0.19 * pow((n + 0.5) / 34.0, 2.2);
        float h = hash21(vec2(n, 3.1));
        float x = -1.8 + 3.6 * hash21(vec2(n, 7.7)) + 0.07 * sin(um * 0.9 + 6.28 * h);
        float y = mod(2.6 * hash21(vec2(n, 11.3)) + um * (0.05 + r * 0.55), 2.6) - 1.3;
        float rad = r * (1.0 + 0.20 * bassLevel());
        vec2 q = (p - vec2(x, y)) / rad;
        float d2 = dot(q, q);
        if (d2 > 1.0) continue;
        float z = sqrt(1.0 - d2);
        vec3 through = glossSky(p - q * rad * 0.9 * (1.0 - z * 0.5));
        float rim = pow(1.0 - z, 2.0);
        vec3 film = 0.5 + 0.5 * cos(TAU * (h + z * 0.9 + q.y * 0.25 + iTime * 0.03 + vec3(0.0, 0.33, 0.67)));
        vec3 c = through * 1.04 + film * rim * 0.55 + vec3(1) * rim * 0.22;
        c += vec3(1) * pow(max(dot(vec3(q, z), normalize(vec3(-0.45, 0.6, 0.65))), 0.0), 40.0) * (0.85 + 0.15 * trebleLevel());
        c += bright(PAL2) * pow(max(dot(vec3(q, z), normalize(vec3(0.4, -0.75, 0.35))), 0.0), 8.0) * 0.30;
        col = mix(col, c, 1.0 - smoothstep(1.0 - 6.0 / (iResolution.y * rad), 1.0, d2));
    }
    fragColor = finish(fragCoord, col);
}
