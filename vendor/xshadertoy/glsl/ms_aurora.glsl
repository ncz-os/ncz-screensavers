// SPDX-License-Identifier: Apache-2.0
// Title:  Aurora Lake
// Desc:   Aurora curtains over a ridge and its reflection.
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

float bandAt(float a, float k) {
    float x = clamp(a, 0.0, 1.0) * 15.0;
    return 0.1 + 0.6 * noise2(vec2(x * 0.7 + k * 5.0, motion() * (0.7 - 0.2 * k)));
}
vec3 night(vec2 p) {
    float um = motion();
    vec3 c = mix(vec3(0.01, 0.02, 0.06), PAL0 * 0.14, 1.0 - smoothstep(-0.2, 1.0, p.y));
    vec2 g = p * 46.0, id = floor(g);
    float s = step(0.975, hash21(id)) * (1.0 - smoothstep(0.0, 0.22, length(fract(g) - 0.5)));
    c += vec3(0.8, 0.85, 1.0) * s * (0.45 + 0.25 * sin(iTime * 1.3 + 40.0 * hash21(id + 3.0)) * trebleLevel());
    float wide = iResolution.x / iResolution.y;
    for (int k = 0; k < 3; k++) {
        float f = float(k);
        float x = p.x + 0.10 * sin(p.y * 2.0 + um * 0.4 + f) + f * 0.31;
        float amp = bandAt(p.x / wide * 0.5 + 0.5, f);
        float base = -0.06 + 0.20 * f + 0.16 * sin(x * (1.1 + 0.3 * f) + um * (0.25 + 0.08 * f) + f * 1.9) + 0.06 * sin(x * 3.7 - um * 0.5);
        float h = p.y - base;
        float ray = 0.35 + 0.65 * pow(noise2(vec2(x * 16.0 + 2.0 * sin(x * 2.0 + um * 0.2), f * 7.0 + um * 0.35)), 2.0);
        float body = smoothstep(-0.015, 0.03, h) * exp(-max(h, 0.0) / (0.14 + 0.62 * amp));
        vec3 hue = mix(bright(PAL1), bright(k == 1 ? PAL2 : PAL0), smoothstep(0.0, 0.55, h));
        c += hue * body * ray * (0.30 + 0.75 * amp) * (1.0 - 0.18 * f);
    }
    return c;
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 p = (2.0 * fragCoord - iResolution.xy) / iResolution.y;
    float hor = -0.42;
    float ridge = hor + 0.10 * noise2(vec2(p.x * 2.1, 1.0)) + 0.035 * noise2(vec2(p.x * 9.0, 2.0));
    vec3 col;
    if (p.y > hor) col = p.y > ridge ? night(p) : vec3(0.004, 0.008, 0.016);
    else {
        float d = hor - p.y;
        vec2 r = vec2(p.x + sin(d * 120.0 - iTime * 1.4) * 0.006 * (1.0 + 3.0 * bassLevel() * d), hor + d * 1.7);
        col = night(r) * 0.42 * (1.0 - 0.5 * d) + PAL0 * 0.02;
    }
    fragColor = finish(fragCoord, 1.0 - exp(-col * 2.4));
}
