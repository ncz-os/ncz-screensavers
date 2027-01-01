// SPDX-License-Identifier: Apache-2.0
// Title:  Rain Pool
// Desc:   Rain rings on still water at dusk.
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

vec3 dusk(vec3 d) {
    float y = d.y;
    vec3 c = mix(mix(bright(PAL1), bright(PAL2), 0.3) * 0.85, PAL0 * 0.30, smoothstep(0.0, 0.22, y));
    c = mix(c, vec3(0.008, 0.012, 0.035), smoothstep(0.15, 0.6, y));
    float x = atan(d.x, d.z);
    float g = (y - 0.05) * 26.0;
    c += bright(PAL2) * 0.55 * exp(-g * g) * (0.35 + 0.65 * smoothstep(0.1, 0.95, noise2(vec2(x * 5.0, 0.5 + iTime * 0.02))));
    c += vec3(1.0, 0.95, 0.85) * (1.0 - smoothstep(0.040, 0.045, length(vec2(x + 0.18, y - 0.16)))) * 0.9;
    return c;
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 p = (2.0 * fragCoord - iResolution.xy) / iResolution.y;
    float hor = 0.28, um = motion();
    vec3 rd = normalize(vec3(p.x * 0.55, (p.y - hor) * 0.55, 1.0));
    vec3 col;
    if (rd.y >= 0.0) col = dusk(rd);
    else {
        float t = -1.0 / rd.y;
        vec2 w = rd.xz * t, grad = vec2(0.0);
        for (int i = 0; i < 12; i++) { // one stone in each slot every 4.8 s
            float since = iTime + 0.4 * float(i);
            float turn = floor(since / 4.8), age = since - turn * 4.8;
            if (age > 4.0) continue;
            vec2 id = vec2(float(i), mod(turn, 512.0) + floor(64.0 * fract(iSeed.y)));
            vec2 at = vec2(-4.5 + 9.0 * hash21(id), 2.2 + 8.8 * hash21(id + 17.17));
            float power = i % 4 == 0 ? 0.6 : 0.24;
            vec2 q = w - at;
            float r = length(q) + 1e-4, x = r - age * 1.25;
            if (abs(x) > 1.5) continue;
            float a = power * exp(-x * x * 7.0) * exp(-age * 0.8) / (1.0 + r * 0.6) * smoothstep(0.0, 0.15, age);
            grad += q / r * cos(x * 17.0) * a * 0.42;
        }
        grad += 0.018 * vec2(sin(w.x * 2.3 + w.y * 1.1 + um), sin(w.y * 3.1 - w.x * 0.7 + um * 0.8)) * (1.0 + midLevel());
        grad *= exp(-t * 0.045);
        vec3 n = normalize(vec3(-grad.x, 1.0, -grad.y));
        vec3 rf = reflect(rd, n); rf.y = abs(rf.y);
        float fr = 0.25 + 0.75 * pow(clamp(1.0 - dot(n, -rd), 0.001, 1.0), 3.0);
        col = dusk(rf) * fr + PAL0 * 0.035 * (1.0 - fr);
        col = mix(col, dusk(vec3(rd.x, 0.0, rd.z)), smoothstep(14.0, 60.0, t));
    }
    fragColor = finish(fragCoord, col);
}
