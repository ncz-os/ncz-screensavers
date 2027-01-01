// Title:  Polar Night
// Author: supervitas
// URL:    https://www.shadertoy.com/view/3ss3R4
// Date:   18-Dec-2018
// Desc:   Simple raymarching terrain by supervitas, under an aurora.
// Aurora: NCZ-OS original (folded curtain sheets), MIT License.

// Relicensed as MIT License, by permission, 28-Jul-2026.


#define MAX_MARCHING_STEPS 256
#define MAX_DIST 6. // far
#define EPSILON 0.001
#define PI 3.1415926535

#define u_time iTime
#define u_resolution iResolution


float random(vec2 p)
{
    vec3 p3  = fract(vec3(p.xyx) * .1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}


vec3 noise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);

  vec2 df = 20.0*f*f*(f*(f-2.0)+1.0);
  f = f*f*f*(f*(f*6.-15.)+10.);

  float a = random(i + vec2(0.5));
  float b = random(i + vec2(1.5, 0.5));
  float c = random(i + vec2(.5, 1.5));
  float d = random(i + vec2(1.5, 1.5));

  float k = a - b - c + d;
  float n = mix(mix(a, b, f.x), mix(c, d, f.x), f.y);

  return vec3(n, vec2(b - a + k * f.y, c - a + k * f.x) * df);
}

mat2 terrainProps = mat2(0.8,-0.4, 0.5,0.8);
float fbmM(vec2 p) {
  vec2 df = vec2(0.0);
  float f = 0.0;
  float w = 0.5;

  for (int i = 0; i < 8; i++) {
    vec3 n = noise(p);
    df += n.yz;
    f += abs(w * n.x / (1.0 + dot(df, df)));
    w *= 0.5;
    p = 2. * terrainProps * p;
  }
  return f;
}

float fbmH(vec2 p) {
  vec2 df = vec2(0.0);
  float f = 0.0;
  float w = 0.5;

  for (int i = 0; i < 12; i++) {
    vec3 n = noise(p);
    df += n.yz;
    f += abs(w * n.x / (1.0 + dot(df, df)));
    w *= 0.5;
    p = 2. * terrainProps * p;
  }
  return f;
}


float fbmL(vec2 p) {
  vec2 df = vec2(0.0);
  float f = 0.0;
  float w = 0.5;

  for (int i = 0; i < 2; i++) {
    vec3 n = noise(p);
    df += n.yz;
    f += abs(w * n.x / (1.0 + dot(df, df)));
    w *= 0.5;
    p = 2. * terrainProps * p;
  }
  return f;
}



// The lake: NCZ-OS original, MIT License. It lies along the path of the camera
// (the line x = z), with a wandering shore, so there is always open water in
// front of the mountains.
#define WATER 0.06

float shore(vec2 p) {
  float off = abs(p.x - p.y) * 0.7071;
  float width = 0.95 + 1.3 * (noise(vec2((p.x + p.y) * 0.45, 3.0)).x - 0.5);
  return smoothstep(0.55 * width, 1.55 * width, off);
}

float map(vec3 p) {
  return p.y - fbmM(p.xz) * shore(p.xz);
}


float raymarch(vec3 ro, vec3 rd) {
  float d = 0.;
  float t = 0.;
  for (int i = 0; i < MAX_MARCHING_STEPS; i++) {
    d = map(ro + t * rd);
    if (d < EPSILON * t || t > MAX_DIST) break;
    t += 0.5 * d;
  }

  return d < EPSILON * t ? t : -1.;
}

// A shorter march for what the water mirrors.
float mirrorMarch(vec3 ro, vec3 rd) {
  float t = 0.02;
  for (int i = 0; i < 72; i++) {
    float d = map(ro + t * rd);
    if (d < 0.004 * t) return t;
    t += max(0.6 * d, 0.01);
    if (t > MAX_DIST) break;
  }
  return -1.;
}

float heightH(vec2 p) { return fbmH(p) * shore(p); }

vec3 normal(vec3 pos, float t) {
	vec2  eps = vec2( 0.002*t, 0.0 );
    return normalize( vec3( heightH(pos.xz-eps.xy) - heightH(pos.xz+eps.xy),
                            2.0*eps.x,
                            heightH(pos.xz-eps.yx) - heightH(pos.xz+eps.yx) ) );
}

struct light {
  vec3 lightPosition;
  vec3 amibnetColor;
  float ambientIntencity;
  vec3 directLightColor;
  vec3 directLightIntencity;
};

vec3 diffuseLight(vec3 k_d, vec3 p, vec3 eye, vec3 lightPos, vec3 lightIntensity) {
  vec3 N = normal(p, 0.01);
  vec3 L = normalize(lightPos - p);

  float dotLN = dot(L, N);

  if (dotLN < 0.0) {
    return vec3(0.0, 0.0, 0.0);
  }

  return lightIntensity * (k_d * dotLN);
}

vec3 calcLights(light data, vec3 p, vec3 eye) {
  vec3 ambientColor = data.ambientIntencity * data.amibnetColor;
  vec3 phongColor = diffuseLight(data.directLightColor, p, eye, data.lightPosition, data.directLightIntencity);

  return ambientColor + phongColor;
}

mat3 calcLookAtMatrix(vec3 origin, vec3 target, float roll) {
  vec3 rr = vec3(sin(roll), cos(roll), 0.0);
  vec3 ww = normalize(target - origin);
  vec3 uu = cross(ww, rr);
  vec3 vv = cross(uu, ww);

  return mat3(uu, vv, ww);
}

void setColor(vec3 p, vec3 n, out vec3 color) {
  float a = smoothstep(0.440 * n.y, 0.816 * n.y, fbmM(p.xz));
  vec3 ground = vec3(0.046,0.043,0.100);
  // moonlit snow: well under white, so slopes and gullies keep their shape
  color = mix(vec3(0.34, 0.40, 0.55), ground, a);
}

// Aurora: a few folded vertical curtains, far from the viewer. Each sight line
// is met with each curtain, and the curtain is shaded where it is crossed.
float wave1(float x, float seed) {
  float i = floor(x);
  float f = x - i;
  f = f * f * (3.0 - 2.0 * f);
  return mix(random(vec2(i, seed)), random(vec2(i + 1.0, seed)), f);
}

// How far the curtain's foot stands off its straight line, at a place along it.
float fold(float along, float k) {
  float drift = u_time * (0.018 + 0.006 * k);
  return 1.6 * (wave1(along * 0.45 + drift, 11.0 + k) - 0.5)
       + 0.45 * (wave1(along * 1.3 - 1.7 * drift, 23.0 + k) - 0.5);
}

vec3 curtains(vec3 rd) {
  vec3 sum = vec3(0.0);
  if (rd.y <= 0.0) return sum;
  for (int n = 0; n < 4; n++) {
    float k = float(n);
    float turn = -0.55 + 0.38 * k;
    vec2 ahead = vec2(cos(turn), sin(turn));
    vec2 side = vec2(-ahead.y, ahead.x);
    float facing = dot(rd.xz, ahead);
    if (facing < 0.08) continue;
    float base = 3.2 + 1.9 * k;
    float t = base / facing;
    for (int i = 0; i < 4; i++) {
      float to = (base + fold(dot(rd.xz, side) * t, k)) / facing;
      t = mix(t, to, 0.6);
    }
    float along = dot(rd.xz, side) * t;
    float height = rd.y * t;
    // Where the sight line runs along a fold it crosses more of the curtain.
    float slope = (fold(along + 0.08, k) - fold(along - 0.08, k)) / 0.16;
    float depth = abs(facing - slope * dot(rd.xz, side));
    float thick = min(0.5 / (depth + 0.18), 1.8);

    float foot = 0.85 + 0.22 * k + 0.35 * wave1(along * 0.7 + u_time * 0.03, 37.0 + k);
    float up = height - foot;
    float shape = smoothstep(-0.05, 0.07, up) * exp(-max(up, 0.0) * 1.1);
    float rays = wave1(along * 9.0 + u_time * 0.22, 41.0 + k);
    float fine = wave1(along * 23.0 - u_time * 0.35, 53.0 + k);
    float streak = mix(1.0, 0.5 + 1.2 * rays * rays + 0.4 * fine,
                       smoothstep(0.02, 0.35, up));
    float patchy = 0.2 + 0.8 * smoothstep(0.2, 0.7,
                                          wave1(along * 0.35 - u_time * 0.025,
                                                67.0 + k));

    vec3 tint = mix(vec3(0.07, 0.95, 0.46), vec3(0.04, 0.48, 0.58),
                    smoothstep(0.05, 0.55, up));
    tint = mix(tint, vec3(0.21, 0.07, 0.40), smoothstep(0.6, 1.6, up));

    sum += tint * shape * streak * patchy * thick
         * smoothstep(0.08, 0.35, facing) * (1.05 - 0.12 * k);
  }
  // the faint light the curtains throw on the air around them
  sum += vec3(0.004, 0.035, 0.028) * exp(-rd.y * 2.5);
  return sum * smoothstep(0.0, 0.14, rd.y);
}

vec3 stars(vec2 p) {
    float r = fbmL(p * 20.  );
    float isStar = step(0.707, r);
    return vec3(r) * isStar;
}

void setSkyColor(vec2 uv, out vec3 color, vec3 dir) {
   color = mix(vec3(0.006,0.026,0.095), vec3(0.007,0.011,0.035), uv.y);
   color += stars(dir.xz / dir.y);
   color += curtains(dir);
}

vec3 land(vec3 ro, vec3 rd, float t) {
  vec3 point = ro + t * rd;
  light light1 = light(
    ro + vec3(10., 150., 100.), // light position
    vec3(0.931,0.975,0.906), 0.412, // ambient color - ambient intencity
    vec3(0.254,1.000,0.777), vec3(0.162,0.555,0.560)); // direct light color - direct light intencity
  vec3 nor = normal(point, t);
  vec3 color;
  setColor(point, nor, color);
  color *= calcLights(light1, point, ro);
  // moonlight from one side, so ridges read, and haze that deepens with distance
  color *= 0.62 + 0.75 * max(dot(nor, normalize(vec3(-0.5, 0.55, 0.67))), 0.0);
  return mix(color, vec3(0.006, 0.022, 0.048), smoothstep(1.5, MAX_DIST, t));
}

vec3 water(vec3 ro, vec3 rd, float t) {
  vec3 point = ro + t * rd;
  // slow ripples, calmer with distance so the far water does not sparkle
  vec2 q = point.xz * vec2(7.0, 11.0);
  vec2 slope = noise(q + u_time * vec2(0.21, 0.13)).yz
             + 0.5 * noise(q * 2.3 - u_time * vec2(0.17, 0.29)).yz;
  vec3 nor = normalize(vec3(slope.x, 90.0 + 40.0 * t * t, slope.y));
  vec3 r = reflect(rd, nor);
  r.y = abs(r.y) + 0.002;
  r = normalize(r);
  float hit = mirrorMarch(point, r);
  vec3 seen;
  if (hit > 0.0) seen = land(point, r, hit);
  else setSkyColor(vec2(0.5, clamp(r.y * 2.0, 0.0, 1.0)), seen, r);
  float fres = 0.45 + 0.5 * pow(1.0 - max(-rd.y, 0.0), 4.0);
  vec3 color = vec3(0.002, 0.008, 0.016) + seen * fres;
  return mix(color, vec3(0.006, 0.022, 0.048), 0.8 * smoothstep(3.0, 14.0, t));
}

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
  vec2 uv = fragCoord.xy / u_resolution.xy;
  vec2 p = (-u_resolution.xy + 2.0 * gl_FragCoord.xy) / u_resolution.y;

  float speed = 0.002;
  float terrainEndTime = abs(sin(u_time * speed));
  vec3 ro = vec3(mix(0., 100., terrainEndTime), 1.2, mix(0., 100., terrainEndTime)); // cause endless will have problems with floats
    
  // low over the water, rising and falling a little along the way
  ro.y = WATER + 0.22 + 0.35 * fbmL(ro.xz);

  float a = sin(u_time * speed * 2.);	
  vec3 target = ro + vec3(mix(0.9, 1.64, (sin(u_time * 0.25  ))),
                          mix(-.1, .1, abs(sin(u_time * 0.125 + cos(u_time * 0.0125) ))),
                          a); // revert camera when near to end
  mat3 cam = calcLookAtMatrix(ro, target, 0.);
  vec3 rd = cam * normalize(vec3(p.xy, 1.064));

  vec3 color = vec3(0.0);
  float scene = raymarch(ro, rd);
  float surface = rd.y < 0.0 ? (WATER - ro.y) / rd.y : -1.;
  if (surface > 0.0 && (scene < 0.0 || surface < scene)) {
    color = water(ro, rd, surface);
  } else if (scene > -1.) {
    color = land(ro, rd, scene);
  } else {
    setSkyColor(uv, color, rd);
  }

  color = pow(color, vec3(1. / 2.2)); // gamma correction
  color = smoothstep(0., 1.,color);

  fragColor = vec4(color,1.0);
}
