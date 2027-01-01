// SPDX-License-Identifier: Apache-2.0
/* cellular.frag - Cellular Weave: twisted strands threading over and under
 * living cells, as MagmaSimplex draws it. Which cells are awake comes from a
 * 1D elementary automaton (u_ca, a 251 x 128 R8 ring stepped on the CPU);
 * the ring is filled once per cycle and does not scroll (u_params.z = 0).
 *
 * Original to ncz-screensavers (Apache-2.0).
 */

uniform sampler2D u_ca;

#define TAU 6.28318531
#define sat(x) clamp(x, 0.0, 1.0)
#define CELL_PITCH 0.235 /* weave spacing, of the short side */
#define HALF 0.130       /* strand half width, in spacings */

float hash1(vec2 p) {
    p = fract(p * vec2(0.1031, 0.1137));
    p += dot(p, p.yx + 33.33);
    return fract((p.x + p.y) * p.x);
}
vec2 turn(vec2 p, float a) { float c = cos(a), s = sin(a); return vec2(c * p.x - s * p.y, s * p.x + c * p.y); }
/* A palette color at full strength, so a dark palette still glows. */
vec3 vivid(vec3 c) {
    c *= 0.96 / max(max(c.r, max(c.g, c.b)), 0.30);
    return sat(mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, 1.3));
}

struct Strand { float a, z, edge; vec3 col; };

/* One twisted three-ply rope. `x` runs across the weave, `y` along it (in
 * spacings); `flip` sets which crossings this family passes over. */
Strand strand(float x, float y, float flip, float px, vec3 base, vec3 other,
                     float t, float loud, float treble) {
    Strand s;
    float i = floor(x + 0.5);
    float h = hash1(vec2(i, flip * 7.0 + 3.0));
    float d = x - i - 0.040 * sin(y * 1.9 + i * 2.3 + t * 0.45) - 0.018 * sin(y * 4.3 - i + t * 0.23);
    float w = HALF * (0.90 + 0.20 * h);
    float n = d / w;
    s.a = 1.0 - smoothstep(w - px, w + px, abs(d));
    s.edge = max(abs(d) - w, 0.0);
    float parity = mod(abs(i), 2.0) < 0.5 ? 1.0 : -1.0;
    s.z = flip * parity * cos(3.14159265 * y);
    float across = asin(clamp(n, -1.0, 1.0));
    float ply = y * 2.6 + across * 0.95 + h * 5.0 - t * 0.05;
    float groove = pow(abs(sin(3.14159265 * ply)), 0.45);
    float fibre = 0.5 + 0.5 * sin(TAU * (ply * 4.0 + across * 0.6));
    float round_ = sqrt(max(1.0 - n * n, 0.0));
    float light = 0.16 + 0.84 * clamp(round_ * 0.72 - n * 0.45, 0.0, 1.0);
    vec3 col = mix(base, other, step(0.66, fract(floor(ply) / 3.0)) * 0.75);
    col *= light * (0.38 + 0.62 * groove) * (0.90 + 0.10 * fibre);
    float spec = pow(max(1.0 - abs(n + 0.38), 0.0), 7.0) * groove;
    col += mix(other, vec3(1.0), 0.6) * spec * (0.38 + 0.25 * treble);
    col += base * pow(abs(n), 5.0) * 0.30; // rim light off the glow behind
    /* a bead of light running along the thread */
    float run = fract(y * 0.19 - (flip > 0.0 ? 1.0 : -1.0) * parity * t * 0.11 + h) - 0.5;
    float bead = exp(-run * run * 160.0) * (0.45 + 0.55 * loud);
    col += mix(base, vec3(1.0), 0.45) * bead * (0.35 + 0.65 * round_) * 0.65;
    s.col = col * (0.72 + 0.28 * smoothstep(-1.0, 1.0, s.z));
    return s;
}

float mottle(vec2 p) {
    vec2 i = floor(p), f = fract(p), k = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash1(i), hash1(i + vec2(1, 0)), k.x), mix(hash1(i + vec2(0, 1)), hash1(i + vec2(1, 1)), k.x), k.y);
}

/* Soft out-of-focus cells, far behind: one to a tile, kept inside it. */
vec3 bokeh(vec2 q, float t, vec3 a, vec3 b) {
    vec2 id = floor(q), f = fract(q) - 0.5;
    float h = hash1(id + 11.0), k = hash1(id + 29.0);
    f -= vec2(sin(t * 0.11 + h * TAU), cos(t * 0.09 + k * TAU)) * 0.08;
    float r = 0.20 + 0.17 * k, d = length(f);
    float body = 1.0 - smoothstep(r - 0.08, r + 0.02, d);
    float ring = exp(-pow((d - r + 0.035) * 24.0, 2.0));
    return mix(a, b, h) * (body * 0.45 + ring * 0.55) * step(0.25, h);
}

void main() {
    float shortSide = min(u_resolution.x, u_resolution.y);
    // Picture space has y down, as the look was drawn.
    vec2 uv = vec2(gl_FragCoord.x / u_resolution.x, 1.0 - gl_FragCoord.y / u_resolution.y);
    vec2 p = (uv - 0.5) * u_resolution.xy / shortSide;
    float t = u_time * 0.55, amount = 1.0;
    // Slow stand-ins for the sound levels.
    float beat = 0.0, bass = (0.28 + 0.18 * sin(u_time * 0.71)) * amount;
    float treble = (0.22 + 0.12 * sin(u_time * 0.93 + 4.0)) * amount;
    float loud = 0.35 * amount;
    vec3 pal0 = fract_palette(0.12), pal1 = fract_palette(0.37), pal2 = fract_palette(0.62), pal3 = fract_palette(0.87);
    vec3 c0 = vivid(pal0), c1 = vivid(pal1), c2 = vivid(pal2), c3 = vivid(pal3);

    /* the deep: a dim glow, far cells and a fine weave out of focus */
    vec3 col = mix(pal0 * 0.13 + 0.012, c2 * 0.085,
                     0.5 + 0.5 * sin(p.x * 1.7 + t * 0.07) * sin(p.y * 2.1 - t * 0.05));
    col += bokeh(turn(p, -0.25) * 3.1 + vec2(t * 0.016, t * 0.028), t, c2, c1) * 0.28;
    col += bokeh(turn(p, 0.7) * 5.7 + vec2(-t * 0.020, t * 0.022) + 7.3, t, c3, c0) * 0.13;
    {
        vec2 b = turn(p, -0.42 + 0.02 * sin(t * 0.05)) / (CELL_PITCH * 0.43) + vec2(t * 0.05, t * 0.09);
        b += 0.10 * sin(b.yx * 0.9 + t * 0.2);
        vec2 n = floor(b + 0.5), d = b - n;
        float va = 1.0 - smoothstep(0.03, 0.15, abs(d.x)), ha = 1.0 - smoothstep(0.03, 0.15, abs(d.y));
        bool over = mod(abs(n.x + n.y), 2.0) < 0.5;
        float a = over ? va : ha, under = over ? ha : va;
        vec3 back = mix(c2, c0, 0.5 + 0.5 * sin(n.x * 1.3 + n.y * 0.7));
        col = mix(col, back * 0.25, under * (1.0 - a * 0.8));
        col = mix(col, back * 0.34, a);
    }

    /* the loom */
    vec2 q = turn(p, 0.50 + 0.035 * sin(t * 0.061)) / CELL_PITCH;
    q += 0.075 * vec2(sin(q.y * 0.83 + t * 0.21), sin(q.x * 0.71 - t * 0.17));
    q += vec2(t * 0.022, t * 0.075);
    float px = 1.2 / (CELL_PITCH * shortSide);
    float warpId = floor(q.x + 0.5), weftId = floor(q.y + 0.5);
    Strand a = strand(q.x, q.y, 1.0, px, mix(c1, c2, hash1(vec2(warpId, 1.0))), c3, t, loud, treble);
    Strand b = strand(q.y, q.x, -1.0, px, mix(c3, c0, hash1(vec2(weftId, 2.0))), c1, t, loud, treble);
    if (b.z > a.z) { Strand s = a; a = b; b = s; } // a is on top

    /* the cell in this opening */
    vec2 id = floor(q), f = q - id - 0.5;
    float h = hash1(id + 5.0), h2 = hash1(id + 17.0);
    // Rows 60..123 of the ring: far enough in that the pattern has grown.
    ivec2 at = ivec2(mod(id, 64.0)) + ivec2(0, 60);
    float awake = texelFetch(u_ca, at, 0).r > 0.001 ? 1.0 : 0.0;
    /* a slow swell passing from cell to cell */
    float swell = 0.5 + 0.5 * sin((id.x + id.y * 0.6) * 0.9 - t * 0.75 + h);
    float life = awake * (0.70 + 0.30 * swell) + (1.0 - awake) * (0.12 + 0.20 * swell);
    f -= 0.015 * vec2(sin(t * 0.53 + h * TAU), cos(t * 0.41 + h2 * TAU));
    float ang = atan(f.y, f.x), d = length(f);
    float R = (0.345 + 0.070 * awake) * (1.0 + 0.045 * sin(3.0 * ang + t * 0.7 + h * TAU)
                                          + 0.030 * sin(5.0 * ang - t * 0.9 + h2 * TAU) + 0.045 * bass);
    vec3 tint = h < 0.34 ? c3 : h < 0.67 ? c1 : c2;
    vec3 heart = h2 < 0.5 ? c0 : c3;

    float inside = 1.0 - smoothstep(R - px, R + px, d);
    float depth = sqrt(max(1.0 - (d * d) / (R * R), 0.0));
    vec3 cell = tint * (0.07 + 0.36 * life) * (1.25 - 0.70 * depth); // thin in the middle, dense at the skin
    vec2 sp = turn(f, t * 0.12 * (h < 0.5 ? 1.0 : -1.0)) * 17.0;
    vec2 gid = floor(sp), gf = fract(sp) - 0.5;
    float g = hash1(gid + id * 13.0);
    cell += mix(tint, vec3(1.0), 0.35) * (1.0 - smoothstep(0.10, 0.34, length(gf - (vec2(hash1(gid + 3.0), hash1(gid + 8.0)) - 0.5) * 0.3))) * step(0.70, g) * (0.08 + 0.34 * life) * depth;
    vec2 nf = f - 0.075 * vec2(cos(t * 0.33 + h * TAU), sin(t * 0.29 + h2 * TAU));
    float nd = length(nf * vec2(1.0, 1.18));
    float nr = 0.105 + 0.018 * awake + 0.012 * beat * awake;
    float nucleus = 1.0 - smoothstep(nr - 0.02, nr + 0.012, nd);
    vec3 nc = heart * 0.30 + heart * (0.75 * life + 0.12 * beat * awake);
    nc += vec3(0.45) * exp(-dot(nf, nf) * 420.0) * life;
    /* chromatin and a nucleolus, not a target */
    nc *= 0.76 + 0.34 * mottle(turn(nf, t * 0.07 + h * TAU) * 34.0 + h2 * 40.0);
    vec2 ol = nf - vec2(0.030, -0.022) * vec2(cos(h * TAU), sin(h2 * TAU));
    nc += mix(heart, vec3(1.0), 0.6) * exp(-dot(ol, ol) * 2600.0) * 0.35 * life;
    cell = mix(cell, min(nc, 1.0), nucleus * 0.93);
    cell += heart * exp(-nd * nd * 26.0) * 0.30 * life;
    float skin = exp(-pow((d - R + 0.012) / 0.018, 2.0));
    float inner = exp(-pow((d - R + 0.062) / 0.010, 2.0));
    cell += mix(tint, vec3(1.0), 0.28) * skin * (0.20 + 0.70 * life);
    cell += tint * inner * 0.28 * life;
    cell += vec3(1.0) * pow(max(dot(f / max(d, 1e-4), vec2(-0.6, -0.8)), 0.0), 8.0) * exp(-pow((d - R * 0.78) / 0.035, 2.0)) * 0.30 * depth;

    float cover = inside * (0.80 + 0.06 * awake);
    float halo = exp(-max(d - R, 0.0) * 13.0) * (1.0 - inside) * life * (0.30 + 0.16 * loud);

    /* put them in order: lower strand, upper strand and the cell at z = 0 */
    col += tint * halo;
    float lift = smoothstep(-0.16, 0.16, b.z); // the lower strand above the cell
    float liftA = smoothstep(-0.16, 0.16, a.z);
    vec3 bc = b.col;
    bc *= 1.0 - 0.66 * exp(-a.edge * 18.0) * smoothstep(0.05, 0.7, a.z - b.z); // shadow of the crossing
    col *= 1.0 - 0.45 * exp(-b.edge * 14.0) * (1.0 - b.a);
    col = mix(col, bc, b.a * (1.0 - lift));
    col = mix(col, a.col, a.a * (1.0 - liftA));
    col = mix(col, cell, cover);
    col = mix(col, bc * (1.0 + 0.12 * halo), b.a * lift);
    col *= 1.0 - 0.50 * exp(-a.edge * 16.0) * (1.0 - a.a) * liftA * smoothstep(0.05, 0.7, a.z - b.z);
    col = mix(col, a.col, a.a * liftA);

    /* a few motes adrift in front, and the frame's edge falls away */
    col += bokeh(p * 2.3 + vec2(t * 0.045, t * 0.11) + 19.1, t * 1.7, c3, c1) * 0.055;
    vec2 v = (uv - 0.5) * 2.0;
    col *= 1.0 - 0.24 * dot(v * v, v * v);
    col *= 0.94 + 0.10 * loud;
    col = col / (1.0 + max(col - 0.82, 0.0) * 0.8); // hold the highlights
    col += (hash1(gl_FragCoord.xy) - 0.5) / 255.0;
    frag_color = vec4(sat(col * u_exposure), 1.0);
}
