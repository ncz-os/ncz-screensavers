// SPDX-License-Identifier: Apache-2.0 AND MIT
// Title:  Mirror Scope
// Desc:   Warped color in turning mirrors.
//         After hyprsaver by Mara Vexa (MIT). Original sound-driven look from MagmaSimplex,
//         here without the sound input.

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
const vec3 PAL[4] = vec3[4](vec3(0.04, 0.03, 0.20), vec3(0.90, 0.25, 0.35), vec3(0.10, 0.65, 0.70), vec3(1.00, 0.88, 0.55));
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

// Kaleidoscope: mirrored warped noise; loudness opens it, beats add mirrors.
vec4 look(vec2 uv) {
    vec2 p = centred(uv);
    float t = motion();
    float r = length(p), a = atan(p.y, p.x) + t * 0.12 * 1.0;
    float section = floor(beatCount() / 16.0);
    float n = 6.0 + 2.0 * mod(section, 3.0);       // 6, 8, 10 mirrors, every sixteen beats
    float sector = TAU / n;
    a = abs(mod(a + 64.0 * TAU, sector) - sector * 0.5);
    vec2 k = vec2(cos(a), sin(a)) * r * (2.6 - 0.7 * 0.35);
    k += vec2(t * 0.09, sin(t * 0.07));
    vec2 w = vec2(fbm(k * 1.7), fbm(k * 1.7 + vec2(3.7, 1.9)));
    float v = fbm(k * 2.0 + w * (1.6 + 2.2 * bassLevel()));
    vec3 col = ramp(v * 2.2 + r * 0.5 + midLevel() * 0.2);
    col *= 0.35 + 0.65 * smoothstep(0.25, 0.65, v);
    vec2 cell = fract(k * 3.0 + w * 2.0) - 0.5;
    col = mix(col, PAL[3], smoothstep(0.12, 0.04, length(cell)) * (0.25 + 0.75 * trebleLevel()));
    col += ramp(v + 0.5) * smoothstep(0.03, 0.0, abs(r - beatSince() * 0.9)) * exp(-beatSince() * 2.0) * 0.6;
    col *= 1.0 - smoothstep(0.7, 1.15, r);
    return vec4(col, 1);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec4 c = look(fragCoord / iResolution.xy);
    fragColor = vec4(clamp(c.rgb + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0);
}
