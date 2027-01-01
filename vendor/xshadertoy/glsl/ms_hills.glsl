// SPDX-License-Identifier: Apache-2.0
// Title:  Voxel Hills
// Desc:   A flight over rolling voxel hills.
//         Original NCZ work, from the MagmaSimplex visual set, without the sound input.

#define TAU 6.28318530718

float hash21(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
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

#define CRYSTAL 0

vec2 hash2(vec2 p) {
    p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
    return fract(sin(p) * 43758.5453);
}
float lnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i).x, hash2(i + vec2(1, 0)).x, f.x), mix(hash2(i + vec2(0, 1)).x, hash2(i + 1.0).x, f.x), f.y);
}
vec3 ramp(float t) {
    vec3 pal[4] = vec3[4](PAL0, PAL1, PAL2, mix(PAL2, vec3(1), 0.5));
    t = fract(t) * 4.0;
    int i = int(t);
    return mix(pal[i & 3], pal[(i + 1) & 3], smoothstep(0.0, 1.0, fract(t)));
}
// Height and color position of the ground under p.
vec2 land(vec2 p) {
    vec2 q = (floor(p * 14.0) + 0.5) / 14.0; // voxel columns
    float h, c;
#if CRYSTAL == 0
    float t = motion() * 0.15;
    vec2 w = vec2(lnoise(q * 0.7 + t), lnoise(q * 0.7 + 7.3 - t)) * 2.2;
    c = lnoise(q * 0.55 + w);
    h = c * c * (0.7 + 1.1 * bassLevel()) + 0.12 * lnoise(q * 2.3 + w);
#else
    vec2 i = floor(q * 1.3), f = fract(q * 1.3);
    float near = 9.0, second = 9.0, id = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            vec2 o = vec2(x, y), r = o + hash2(i + o) - f;
            float d = dot(r, r);
            if (d < near) { second = near; near = d; id = hash2(i + o + 31.7).x; }
            else if (d < second) second = d;
        }
    float wall = smoothstep(0.03, 0.3, sqrt(second) - sqrt(near)); // cracks between cells are the canyons
    h = wall * (0.25 + id * id * (0.9 + 0.8 * bassLevel()) + 0.25 * (1.0 - sqrt(near)));
    c = id;
#endif
    // Each beat sends a ripple out from under the camera.
    float since = iTime - 2.4 * floor(iTime / 2.4), go = motion() * 0.9;
    float d = length(q - vec2(sin(go * 0.11) * 2.5, go));
    h += 0.16 * exp(-4.0 * pow(d - since * 4.0, 2.0)) * exp(-since * 1.2);
    return vec2(floor(h * 14.0) / 14.0, c);
}
vec3 sky(vec3 d) {
    float t = motion() * 0.08;
    vec2 p = d.xy * 2.2;
    p += vec2(lnoise(p * 1.5 + t), lnoise(p * 1.5 - t + 5.0)) * 1.6;
    return ramp(lnoise(p) * 0.9 + t * 0.2) * (0.45 + 0.35 * smoothstep(-0.1, 0.5, d.y));
}
void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 s = (fragCoord - 0.5 * iResolution.xy) / iResolution.y;
    float go = motion() * 0.9;
    vec3 eye = vec3(sin(go * 0.11) * 2.5, 2.35, go);
    vec3 d = normalize(vec3(s.x + sin(go * 0.07) * 0.15, s.y - 0.28, 1.1));
    vec3 col = sky(d);
    float t = 0.3, last = 0.3;
    // Nothing on the ground is taller than this.
    float tallest = (CRYSTAL == 1 ? 1.4 + 0.8 * bassLevel() : 0.82 + 1.1 * bassLevel()) + 0.17;
    for (int i = 0; i < 110 && t < 16.0; i++) {
        vec3 p = eye + d * t;
        if (p.y >= tallest) {
            if (d.y >= 0.0) break;
            last = t;
            t += 0.025 + t * 0.014;
            continue;
        }
        vec2 g = land(p.xz);
        if (p.y < g.x) {
            float a = last, b = t; // close in on the face
            for (int k = 0; k < 5; k++) {
                float m = 0.5 * (a + b);
                vec3 q = eye + d * m;
                if (q.y < land(q.xz).x) b = m; else a = m;
            }
            vec3 q = eye + d * a;
            bool side = land((eye + d * b).xz).x - q.y > 0.05; // entered through a wall
            vec3 face = ramp(g.y * (CRYSTAL == 1 ? 1.0 : 1.6) + g.x * 0.25);
            float light = side ? 0.42 : 0.75 + 0.25 * clamp(g.x, 0.0, 1.0);
            if (CRYSTAL == 1) light += 0.35 * pow(fract(g.y * 7.0 + g.x), 6.0) * trebleLevel();
            col = mix(face * light, sky(normalize(vec3(d.x, 0.05, d.z))), smoothstep(7.0, 16.0, b));
            break;
        }
        last = t;
        t += 0.025 + t * 0.014;
    }
    fragColor = finish(fragCoord, col);
}
