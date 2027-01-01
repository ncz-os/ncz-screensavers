// SPDX-License-Identifier: Apache-2.0 AND MIT
// Title:  Marbled Ink
// Desc:   Ink marbled by a slow current.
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
const vec3 PAL[4] = vec3[4](vec3(0.02, 0.07, 0.20), vec3(0.05, 0.55, 0.60), vec3(0.92, 0.55, 0.15), vec3(1.00, 0.93, 0.80));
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

// Marble: streams of a divergence-free flow; bass pushes, treble brightens veins.
// fbm's slope, worked out in one walk of the noise instead of four of fbm.
vec2 curl(vec2 p) {
    vec2 grad = vec2(0.0);
    mat2 turn = mat2(cos(0.6), sin(0.6), -sin(0.6), cos(0.6)) * 2.03, J = mat2(1.0);
    float a = 0.5;
    for (int i = 0; i < 4; i++) {
        vec2 c = floor(p), f = fract(p), k = f * f * (3.0 - 2.0 * f), dk = 6.0 * f * (1.0 - f);
        float n00 = hash2(c).x, n10 = hash2(c + vec2(1, 0)).x, n01 = hash2(c + vec2(0, 1)).x, n11 = hash2(c + vec2(1, 1)).x;
        vec2 slope = vec2(dk.x * mix(n10 - n00, n11 - n01, k.y), dk.y * (mix(n01, n11, k.x) - mix(n00, n10, k.x)));
        grad += a * (slope * J); // slope * J is transpose(J) * slope
        p = turn * p + 11.1;
        J = turn * J;
        a *= 0.5;
    }
    return vec2(grad.y, -grad.x);
}
vec4 look(vec2 uv) {
    vec2 p = centred(uv) * 2.2;
    float t = motion() * 0.09;
    vec2 q = p;
    for (int i = 0; i < 5; i++) q += curl(q + vec2(t, -t * 0.6) + float(i) * 0.13) * (0.13 + 0.16 * bassLevel());
    float n = fbm(q * 1.6 + t);
    float bands = sin((q.x + q.y * 0.4 + n * 2.4) * (3.0 + 2.0 * midLevel()));
    vec3 col = ramp(n * 1.4 + midLevel() * 0.2 + motion() * 0.012);
    col *= 0.35 + 0.65 * smoothstep(-0.9, 0.7, bands);
    float vein = smoothstep(0.16, 0.0, abs(bands)) * (0.25 + 0.75 * trebleLevel());
    col = mix(col, PAL[3], vein);
    // Each beat drops one ring of ink that spreads through the flow.
    vec2 drop = (hash2(vec2(beatCount(), 7.0)) - 0.5) * vec2(3.2, 1.8);
    float d = length(q - drop), r = beatSince() * 1.1;
    col = mix(col, ramp(beatCount() * 0.27), smoothstep(0.09, 0.0, abs(d - r)) * exp(-beatSince() * 2.0) * 0.8);
    return vec4(col, 1);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec4 c = look(fragCoord / iResolution.xy);
    fragColor = vec4(clamp(c.rgb + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0);
}
