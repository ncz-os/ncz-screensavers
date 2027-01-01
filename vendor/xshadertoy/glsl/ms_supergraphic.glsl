// SPDX-License-Identifier: Apache-2.0
// Title:  Supergraphic
// Desc:   Two wide painted bands rolling over a cream wall.
//         Original NCZ work, from the MagmaSimplex visual set, without the sound input.

#define TAU 6.28318530718

float hash21(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + 1.0), f.x), f.y);
}
const vec3 PAL0 = vec3(1.000, 0.431, 0.039);
const vec3 PAL1 = vec3(0.000, 0.686, 0.647);
const vec3 PAL2 = vec3(1.000, 0.902, 0.471);
vec3 bright(vec3 c) { float m = max(c.r, max(c.g, c.b)); return m < 0.03 ? vec3(0.75) : c * max(m, 0.8) / m; }
// Picture time: starts at a place the seed picks, so two runs differ.
float motion() { return iTime * 0.6 + 600.0 * fract(iSeed.x); }
vec4 finish(vec2 fragCoord, vec3 c) { return vec4(clamp(c + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0); }
// Slow stand-ins for the bass, middle and treble levels.
float bassLevel() { return 0.28 + 0.18 * sin(iTime * 0.71); }
float midLevel() { return 0.25 + 0.15 * sin(iTime * 0.47 + 2.0); }
float trebleLevel() { return 0.22 + 0.12 * sin(iTime * 0.93 + 4.0); }

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 p = (2.0 * fragCoord - iResolution.xy) / iResolution.y;
    float wide = iResolution.x / iResolution.y, um = motion(), bass = bassLevel(), mid = midLevel();
    vec3 ground = vec3(0.93, 0.85, 0.68);
    vec3 col = ground * (0.96 + 0.05 * noise2(p * 140.0));
    vec3 ink[5] = vec3[5](PAL0 * 0.45, PAL0, bright(PAL1), mix(bright(PAL1), bright(PAL2), 0.55), bright(PAL2));
    for (int k = 0; k < 2; k++) { // a far band and a near one
        float s = float(k), dir = k == 0 ? 1.0 : -1.0;
        float x = p.x / wide, ph = um * 0.22 * dir + s * 2.4;
        float yc = (k == 0 ? 0.42 : -0.34) + 0.30 * sin(x * 2.6 + ph) + 0.10 * sin(x * 5.3 - ph * 1.6)
                   + mid * 0.10 * sin(x * 4.0 + ph * 2.0);
        float slope = (0.30 * 2.6 * cos(x * 2.6 + ph) + 0.10 * 5.3 * cos(x * 5.3 - ph * 1.6)) / wide;
        float d = (p.y - yc) / sqrt(1.0 + slope * slope);
        float w = 0.070 * (1.0 + 0.75 * bass);
        float v = d / w + 2.5, aa = 1.5 / iResolution.y / w * 2.0;
        float inside = smoothstep(-aa, aa, v) * (1.0 - smoothstep(5.0 - aa, 5.0 + aa, v));
        col *= 1.0 - 0.22 * (1.0 - smoothstep(0.0, 1.1, max(-v, v - 5.0) + 0.35)) * (1.0 - inside);
        int i = clamp(int(floor(v)), 0, 4);
        int j = clamp(int(floor(v + 0.5)), 1, 4);
        vec3 band = ink[i];
        band = mix(band, mix(ink[j - 1], ink[j], smoothstep(-aa, aa, v - float(j))), step(abs(v - float(j)), aa));
        band = mix(band, ground, (1.0 - smoothstep(0.07 - aa, 0.07 + aa, abs(fract(v + 0.5) - 0.5))) * step(0.5, v) * step(v, 4.5));
        col = mix(col, band, inside);
    }
    vec2 c = p - vec2(wide * 0.55 * sin(iTime * 0.07), 0.02);
    float r = length(c), R = 0.17 * (1.0 + 0.22 * bass);
    col = mix(col, ink[int(mod(floor((r / R) * 4.0 - um * 0.8), 5.0))], 1.0 - smoothstep(R - 0.004, R + 0.004, r));
    fragColor = finish(fragCoord, col);
}
