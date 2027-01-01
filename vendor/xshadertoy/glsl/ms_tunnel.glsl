// SPDX-License-Identifier: Apache-2.0
// Title:  Poster Bore
// Desc:   Concert-poster bands down a bending bore (MagmaSimplex's Poster Bore).
//         Original NCZ work. Sound-driven look from MagmaSimplex,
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
const vec3 PAL[4] = vec3[4](vec3(0.10, 0.02, 0.22), vec3(0.15, 0.55, 0.95), vec3(0.95, 0.30, 0.55), vec3(1.00, 0.85, 0.50));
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

// Short-side units, so a phone held upright sees the whole mouth of the tunnel.
vec2 screen_p(vec2 uv) {
    return (uv - 0.5) * iResolution.xy / min(iResolution.x, iResolution.y);
}
// Depth along a bending axis. One correction step is enough for gentle bends.
vec3 bore(vec2 p, float t, float amount) {
    float r = length(p) + 1e-4;
    float z = 0.42 / r;
    vec2 bend = vec2(sin((z + t) * 0.45) - sin(t * 0.45), cos((z + t) * 0.31) - cos(t * 0.31));
    vec2 q = p - bend * min(amount, 0.32) * smoothstep(0.0, 0.6, r) * r; // under 1:1, so one vanishing point
    r = length(q) + 1e-4;
    return vec3(q, r);
}
float dither(vec2 px) { return (fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0; }

// A. Poster Bore: flat concert-poster bands with crisp inked edges. The wall is
// a flower that changes its petal count every 16 beats; each kick sends a lit
// band out past the viewer; bass deepens the petals, mids twist the bore.
vec4 look(vec2 uv) {
    float t = motion() * 0.8, m = 1.0;
    float punch = exp(-beatSince() * 7.0) * m;
    vec3 b = bore(screen_p(uv) * (1.0 - 0.11 * punch), t, 0.55 * m);
    float a = atan(b.y, b.x), r = b.z;
    float n = 5.0 + mod(floor(beatCount() / 16.0), 4.0);
    a += (0.30 + 0.5 * midLevel()) * sin(t * 0.21 + 0.6 / r) * m;
    float petal = 1.0 + 0.16 * cos(a * n);
    float z = 0.42 / (r * petal) + t;
    float v = z * 2.6 + (0.20 + 0.55 * bassLevel()) * sin(a * n + z * 1.3) + 0.25 * sin(a * 2.0 - z * 0.7);
    float fw = min(fwidth(v), 1.0);
    float i = floor(v), f = v - i;
    vec3 c0 = PAL[int(mod(i + 4000.0, 4.0))], c1 = PAL[int(mod(i + 4001.0, 4.0))];
    vec3 col = mix(c0, c1, smoothstep(1.0 - fw * 1.5, 1.0, f));
    float line = 0.03 + 0.07 * bassLevel() + 0.06 * punch;
    float ink = 1.0 - smoothstep(line - fw, line + fw, abs(f - 0.5));
    col = mix(col, ground(), ink * 0.85);
    // Treble: a ring of beads inside every other band.
    float seg = fract(a / TAU * n * 4.0) - 0.5;
    vec2 cell = vec2(seg * r * TAU / (n * 4.0), (f - 0.22) * r * r / 1.1);
    float bead = 1.0 - smoothstep(-0.0015, 0.0015, length(cell) - 0.010 * r * (0.6 + 1.6 * trebleLevel()));
    col = mix(col, PAL[3], bead * step(0.5, fract(i * 0.5 + 0.25)));
    // The kick's band leaves the far end and arrives in about half a second.
    float wave = z - (t + 6.0 * exp(-beatSince() * 4.0));
    col += PAL[3] * exp(-wave * wave * 9.0) * exp(-beatSince() * 2.0) * 0.55;
    col = mix(col, (PAL[0] + PAL[1] + PAL[2]) / 3.0, smoothstep(0.45, 1.0, fw)); // no moire far away
    col *= mix(0.45, 1.0, smoothstep(-0.2, 0.9, cos(a * n))) * 0.35 + 0.65;
    col = mix(ground(), col, smoothstep(0.035, 0.24, r));
    col += PAL[3] * exp(-r * 17.0) * (0.45 + 0.8 * 0.35);
    return vec4(col + dither(uv * iResolution.xy), 1);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec4 c = look(fragCoord / iResolution.xy);
    fragColor = vec4(clamp(c.rgb + (hash21(fragCoord) - 0.5) / 255.0, 0.0, 1.0), 1.0);
}
