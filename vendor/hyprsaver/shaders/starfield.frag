#version 320 es
precision highp float;
precision highp int;

// SPDX-License-Identifier: Apache-2.0
// ---------------------------------------------------------------------------
// starfield.frag - flight through a field of stars.
// Original NCZ work, Apache-2.0.
//
// Plain perspective projection, seen along the flight axis. A star sits at a
// fixed angle and a fixed distance r from the axis; at depth z it appears at
// radius r / z, so it drifts outward and speeds up as it approaches. Its
// streak is the radial segment between where it is now and where it was a
// moment ago. The screen angle is divided into sectors with one star each per
// layer, so a pixel only has to test the star of its own sector: cost is
// LAYERS segment distances per pixel, with no loop over stars.
// ---------------------------------------------------------------------------

uniform float u_time;
uniform vec2  u_resolution;
uniform vec2  u_mouse;
uniform int   u_frame;

const int   LAYERS  = 6;
const float SECTORS = 90.0;
const float TAU     = 6.28318530718;

// Three values in [0,1) from an integer key (multiply and xor-shift mixing).
vec3 starRand(uint sector, uint layer, uint pass) {
    uint h = sector * 2654435761u + layer * 2246822519u + pass * 3266489917u + 374761393u;
    h ^= h >> 15; h *= 2246822519u;
    h ^= h >> 13; h *= 3266489917u;
    h ^= h >> 16;
    uint h2 = h * 2654435761u;
    uint h3 = h2 * 2246822519u + 668265263u;
    return vec3(h >> 8, h2 >> 8, h3 >> 8) * (1.0 / 16777216.0);
}

void main() {
    vec2 uv = (gl_FragCoord.xy - 0.5 * u_resolution.xy) / u_resolution.y;
    float rho = length(uv);
    float turn = atan(uv.y, uv.x + 1e-6) / TAU + 0.5;      // 0..1 around the axis
    float px = 1.0 / u_resolution.y;
    float t = u_time * u_speed_scale * 0.11;

    // a faint glow ahead, in the palette's cool end
    vec3 col = palette(0.65) * 0.05 * exp(-rho * 3.5);

    for (int k = 0; k < LAYERS; k++) {
        float fk = float(k);
        float u = turn * SECTORS + fk / float(LAYERS);     // layers are offset in angle
        float sector = mod(floor(u), SECTORS);
        vec3 who = starRand(uint(sector), uint(k), 0u);    // phase and speed of this lane
        float run = t * (0.7 + 0.6 * who.y) + who.x;
        float pass = floor(run);
        vec3 h = starRand(uint(sector), uint(k), uint(mod(pass, 4096.0)) + 1u);

        float z = 1.0 - fract(run) * 0.96;                  // 1 = far, 0.04 = passing
        float r = mix(0.025, 0.40, h.x * h.x);              // distance from the axis
        float head = r / z;
        float tail = r / min(z + 0.015 + 0.05 * h.z, 1.0);

        // angle from the star's ray, then distance to the radial segment
        float da = (fract(u) - (0.2 + 0.6 * h.y)) * TAU / SECTORS;
        float along = rho * cos(da), across = rho * sin(da);
        float s = clamp(along, tail, head);
        float d = length(vec2(along - s, across));

        float nearness = 1.0 - z;
        float width = max(mix(0.0009, 0.0042, nearness * nearness), 0.9 * px);
        float core = smoothstep(width + px, width * 0.35, d);
        float halo = exp(-d / (width * 2.5)) * 0.25;
        // fade in from the far end; taper the streak toward its tail
        float fade = smoothstep(0.0, 0.25, nearness);
        float taper = mix(0.25, 1.0, clamp((s - tail) / max(head - tail, 1e-4), 0.0, 1.0));

        vec3 tint = mix(palette(h.z), vec3(1.0), 0.45);
        col += tint * (core + halo) * fade * taper * (0.55 + 0.9 * nearness);
    }

    col = col / (1.0 + 0.35 * col);
    fragColor = vec4(col, 1.0);
}
