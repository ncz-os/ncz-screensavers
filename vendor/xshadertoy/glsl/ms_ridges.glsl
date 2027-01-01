// SPDX-License-Identifier: Apache-2.0
// Title:  Ridges
// Desc:   Neon ridge lines running toward a striped sun.
//         Original NCZ work, from the MagmaSimplex visual set, without the sound input.

#define TAU 6.28318530718

float hash21(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + 1.0), f.x), f.y);
}
const vec3 PAL0 = vec3(0.000, 0.784, 0.804);
const vec3 PAL1 = vec3(1.000, 0.314, 0.392);
const vec3 PAL2 = vec3(1.000, 0.804, 0.353);
vec3 bright(vec3 c) { float m = max(c.r, max(c.g, c.b)); return m < 0.03 ? vec3(0.75) : c * max(m, 0.8) / m; }
// Picture time: starts at a place the seed picks, so two runs differ.
float motion() { return iTime * 0.6 + 600.0 * fract(iSeed.x); }
vec4 finish(vec2 fragCoord, vec3 c) { return vec4(clamp(c + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0); }
// Slow stand-ins for the bass, middle and treble levels.
float bassLevel() { return 0.28 + 0.18 * sin(iTime * 0.71); }
float midLevel() { return 0.25 + 0.15 * sin(iTime * 0.47 + 2.0); }
float trebleLevel() { return 0.22 + 0.12 * sin(iTime * 0.93 + 4.0); }

// Level of band a (0..1) in row "when", a tenth of a second of picture time each.
float bandAt(float a, float when) {
    float x = clamp(a, 0.0, 1.0) * 15.0, i = floor(x);
    float l = noise2(vec2(i * 3.7, when * 0.13)), r = noise2(vec2((i + 1.0) * 3.7, when * 0.13));
    return mix(l * l, r * r, x - i) * 1.25 * (1.0 - 0.4 * a);
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 p = (2.0 * fragCoord - iResolution.xy) / iResolution.y;
    float wide = iResolution.x / iResolution.y, hor = 0.30, bass = bassLevel();
    float now = motion() * 10.0, scroll = fract(now);
    vec3 col = mix(PAL0 * 0.30, vec3(0.01, 0.0, 0.03), smoothstep(hor, 1.0, p.y));
    vec2 sp = p - vec2(0.0, 0.52);
    float sr = 0.30 * (1.0 + 0.05 * bass);
    float cut = step(0.35, fract((sp.y - iTime * 0.03) * 14.0) + smoothstep(-0.05, 0.25, sp.y));
    vec3 sun = mix(bright(PAL1), bright(PAL2), smoothstep(-sr, sr, sp.y));
    col = mix(col, sun, (1.0 - smoothstep(sr - 0.004, sr + 0.004, length(sp))) * cut);
    col += sun * 0.18 * exp(-max(length(sp) - sr, 0.0) * 6.0);
    const int ROWS = 36;
    for (int i = ROWS - 1; i >= 0; i--) { // far to near
        float age = (float(i) + scroll) / float(ROWS);
        float persp = 1.0 / (0.45 + age * 1.9);
        float base = hor - 0.62 * (persp - 0.425);
        float x = p.x / (wide * 0.62 * persp + 0.28);
        float a = abs(x);
        float h = 0.0;
        if (a < 1.0) {
            float amp = bandAt(a, floor(now) - float(i));
            h = (0.04 + 0.52 * amp * amp) * persp * (1.0 - smoothstep(0.55, 1.0, a)) * (0.72 + 0.56 * noise2(vec2(x * 13.0, a * 4.0)));
        }
        float d = p.y - (base + h), px = 2.0 / iResolution.y;
        col = mix(col, PAL0 * 0.05, 1.0 - smoothstep(-px, px, d));
        vec3 line = mix(bright(PAL1), bright(PAL2), age) * (1.15 - 0.75 * age) * (1.0 - smoothstep(0.94, 1.0, age)) * smoothstep(0.0, 0.05, age);
        col += line * ((1.0 - smoothstep(0.2 * px, 1.8 * px, abs(d))) + 0.30 * exp(-abs(d) * 70.0) * persp);
    }
    fragColor = finish(fragCoord, col);
}
