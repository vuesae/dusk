#version 330
// Dusk - daytime overcast motorcycle scene (procedural, no external textures)
out vec4 finalColor;

uniform vec2 res;
uniform float uTime;
uniform float uS;
uniform float uPx;
uniform float uSpeed;
uniform float uLean;
uniform float uSteer;
uniform float uThrottle;
uniform float uBrake;
uniform float uRain;
uniform float uFlash;
uniform float uExposure;
uniform float uCrash;
uniform float uDoodle;
uniform float uWobble;
uniform vec4 uCars[16];

#define NCARS 16
#define LOOP_LEN 1600.0
#define TAU 6.28318530718
#define HW 5.3

float hash11(float p) { p = fract(p * 0.1031); p *= p + 33.33; p *= p + p; return fract(p); }
float hash12(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
vec2 hash22(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.xx + p3.yz) * p3.zy); }
float hash13(vec3 p3) { p3 = fract(p3 * 0.1031); p3 += dot(p3, p3.zyx + 31.32); return fract((p3.x + p3.y) * p3.z); }

float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), f.x),
               mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), f.x), f.y);
}
float fbm2(vec2 p) {
    float a = 0.5, s = 0.0;
    for (int i = 0; i < 4; i++) { s += a * noise2(p); p = p * 2.03 + vec2(17.7, -9.3); a *= 0.5; }
    return s;
}

// ------------------------------------------------------------------ road path
float roadC(float z) {
    return 15.0 * sin(TAU * 1.5 * z / LOOP_LEN) + 6.0 * sin(TAU * 4.0 * z / LOOP_LEN + 1.1) + 2.0 * sin(TAU * 7.0 * z / LOOP_LEN + 0.3);
}
float roadDc(float z) {
    return 15.0 * TAU * 1.5 / LOOP_LEN * cos(TAU * 1.5 * z / LOOP_LEN)
         + 6.0 * TAU * 4.0 / LOOP_LEN * cos(TAU * 4.0 * z / LOOP_LEN + 1.1)
         + 2.0 * TAU * 7.0 / LOOP_LEN * cos(TAU * 7.0 * z / LOOP_LEN + 0.3);
}
float roadOff(float s, float d) { return roadC(s + d) - roadC(s) - roadDc(s) * d; }
float roadDoff(float s, float d) { return roadDc(s + d) - roadDc(s); }

// ---------------------------------------------------------------------- sky
vec3 skyColor(vec3 rd, float t, float flash, float withMoon) {
    float y = max(rd.y, 0.0);
    // flat white overcast: soft cloud texture, brighter toward horizon
    vec2 cuv = rd.xz / (0.20 + abs(rd.y)) * 1.35;
    float cl = fbm2(cuv * 0.85 + vec2(t * 0.006, t * 0.002));
    float cl2 = fbm2(cuv * 2.1 + vec2(-t * 0.010, 3.1));
    float cloud = cl * 0.68 + cl2 * 0.32;
    vec3 zen = vec3(0.845, 0.864, 0.908);
    vec3 hor = vec3(0.958, 0.963, 0.986);
    float g = pow(smoothstep(0.0, 0.80, y), 0.72);
    vec3 col = mix(hor, zen, g);
    // broad brighter opening (blown-out overcast toward upper-left)
    float open = smoothstep(0.42, 0.86, cloud) * (0.35 + 0.65 * smoothstep(0.25, -0.55, rd.x));
    col += vec3(0.028, 0.028, 0.032) * open;
    // slightly darker cloud bellies
    col -= vec3(0.080, 0.076, 0.066) * smoothstep(0.54, 0.26, cloud);
    // pale bright haze right at the horizon
    col += vec3(0.040, 0.040, 0.042) * exp(-y * 9.0);
    // subtle cool cast
    col *= vec3(0.990, 0.995, 1.015);
    return max(col, 0.0);
}

// ---------------------------------------------------------------- lighting
float seg2(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}
float sdRoundBox2(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

#define LAMP_SPACING 85.0
#define LAMP_H 8.6
#define POLE_X 7.4
#define LAMP_ARM 2.4

// overcast sky dome lighting: bright cool top, warm dark ground bounce
vec3 dayLighting(vec3 n, out vec3 spec) {
    spec = vec3(0.0);
    vec3 sky = vec3(0.92, 0.94, 0.97);
    vec3 gnd = vec3(0.30, 0.31, 0.29);
    float up = 0.5 + 0.5 * n.y;
    vec3 diff = mix(gnd, sky, up) * 0.90;
    diff += vec3(0.88, 0.90, 0.94) * max(n.y, 0.0) * 0.26;
    diff += vec3(0.26, 0.27, 0.29) * (1.0 - abs(n.y)) * 0.95;
    return diff;
}
vec3 daylightFogCol(vec3 rd) {
    return mix(vec3(0.66, 0.70, 0.72), vec3(0.78, 0.80, 0.81), exp(-max(rd.y, 0.0) * 6.0));
}

// ------------------------------------------------------------------- road
vec3 roadShade(vec3 ro, vec3 rd, float tGround, float d) {
    float Xw = ro.x + rd.x * tGround;
    float offd = roadOff(uS, d);
    float x = Xw - offd;
    float z = mod(uS + d, LOOP_LEN);
    float ax = abs(x);

    // muted green / olive fields
    float grassNoise = fbm2(vec2(x, z) * vec2(0.55, 0.16) + 4.0);
    vec3 grass = mix(vec3(0.095, 0.105, 0.058), vec3(0.205, 0.212, 0.112), grassNoise);
    grass = mix(grass, vec3(dot(grass, vec3(0.3333))), 0.28);
    grass *= 0.80 + 0.40 * noise2(vec2(x * 2.2, z * 0.85));
    // mowed / crop banding in the far fields
    grass *= 0.90 + 0.10 * sin(z * 0.11 + x * 0.03 + grassNoise * 3.0);
    float roadMask = smoothstep(HW + 0.40, HW - 0.06, ax);

    // asphalt
    float an = noise2(vec2(x * 9.0, z * 1.7)) * 0.45 + noise2(vec2(x * 30.0, z * 6.5)) * 0.33 + noise2(vec2(x * 95.0, z * 28.0)) * 0.22;
    vec3 asphalt = vec3(0.255, 0.255, 0.262) + (an - 0.5) * 0.070;
    // long longitudinal streaking (tar / wear bands, reads as speed streaks)
    asphalt *= 0.86 + 0.28 * fbm2(vec2(x * 1.4, z * 0.035) + 2.0);
    asphalt *= 0.93 + 0.14 * noise2(vec2(x * 16.0, z * 0.35));
    // tire wear tracks along each lane
    float tr1 = exp(-pow((abs(abs(x) - 1.6) - 0.80) / 0.38, 2.0));
    float tr2 = exp(-pow((abs(abs(x) - 3.95) - 0.80) / 0.38, 2.0));
    float wear = clamp(tr1 + tr2, 0.0, 1.0);
    asphalt *= 1.0 - 0.14 * wear * (0.55 + 0.45 * noise2(vec2(x * 2.5, z * 0.30)));
    // faint cracks / seams
    float crack = smoothstep(0.035, 0.0, abs(fbm2(vec2(x * 0.7, z * 0.20) + 5.0) - 0.5));
    asphalt *= 1.0 - 0.22 * crack;

    // lane markings: dashed dividers, solid white edge lines
    float aaX = clamp(fwidth(x) * 1.1, 0.004, 0.12);
    float dashF = fract(z / 12.0);
    float dash = smoothstep(0.0, 0.025, dashF) * (1.0 - smoothstep(0.34, 0.365, dashF));
    float dd = min(abs(x), abs(abs(x) - 2.775));
    float centre = smoothstep(0.070 + aaX, 0.070, dd) * dash;
    float edgeLine = smoothstep(0.095 + aaX, 0.095, abs(ax - (HW - 0.44)));
    float worn = 0.70 + 0.30 * smoothstep(0.28, 0.70, noise2(vec2(x * 5.0, z * 2.2)));
    float mark = clamp(centre + edgeLine, 0.0, 1.0) * worn;
    vec3 paintCol = vec3(0.78, 0.78, 0.75);

    // gravel shoulder strip between asphalt and grass
    float shoulder = smoothstep(HW + 0.05, HW + 0.24, ax) * smoothstep(HW + 1.05, HW + 0.62, ax);
    vec3 gravel = vec3(0.34, 0.34, 0.33) * (0.78 + 0.44 * noise2(vec2(x * 7.0, z * 4.0)));

    vec3 surf = mix(grass, gravel, shoulder);
    surf = mix(surf, asphalt, roadMask);
    surf = mix(surf, paintCol, mark * roadMask);

    // dry surface: only a shallow normal bump
    vec2 bump = (vec2(noise2(vec2(x, z) * 17.0), noise2(vec2(x, z) * 17.0 + 7.0)) - 0.5) * 0.07;
    vec3 N = normalize(vec3(bump.x, 1.0, bump.y));
    vec3 spec;
    vec3 E = dayLighting(N, spec);
    return surf * E;
}

// ---------------------------------------------------------------- bokeh
float bokehKernel(float ang, float radius) {
    float core = exp(-(ang * ang) / (radius * radius * 0.60));
    float disc = smoothstep(radius * 1.02, radius * 0.70, ang) * 0.20;
    float ring = smoothstep(radius * 1.06, radius * 0.9, ang) * smoothstep(radius * 0.72, radius * 0.86, ang) * 0.12;
    return core * 1.0 + disc + ring;
}

vec3 bokehLights(vec3 rd, float t) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < NCARS; i++) {
        float d = uCars[i].y;
        if (d < 2.0 || d > 240.0) continue;
        float lane = uCars[i].x;
        float dir = uCars[i].z;
        float offd = roadOff(uS, d);
        for (int s2 = -1; s2 <= 1; s2 += 2) {
            float lx, ly, lz;
            vec3 lcol;
            if (dir < 0.5) {
                lx = lane + offd + float(s2) * 0.60 - uPx;
                ly = 0.64 - 1.20;
                lz = d - 1.0;
                lcol = vec3(0.86, 0.92, 1.0) * 0.45;
            } else {
                lx = lane + offd + float(s2) * 0.62 - uPx;
                ly = 0.84 - 1.20;
                lz = d - 2.0;
                lcol = vec3(1.0, 0.12, 0.05);
            }
            vec3 L = vec3(lx, ly, lz);
            if (lz < 1.0) continue;
            float dist = length(L);
            vec3 ld = L / dist;
            float ang = acos(clamp(dot(rd, ld), -1.0, 1.0));
            float rad = 0.0065 + 1.5 / (dist + 4.5) * (dir < 0.5 ? 0.040 : 0.033);
            sum += lcol * bokehKernel(ang, rad) * (0.05 + (dir < 0.5 ? 10.0 : 24.0) / (dist + 4.5));
            // faint reflection smear underneath on the dry road
            if (dir > 0.5) {
                vec3 Lr = normalize(vec3(L.x, -0.35, L.z));
                float ang2 = acos(clamp(dot(rd, Lr), -1.0, 1.0));
                sum += lcol * bokehKernel(ang2, rad * 1.5) * 0.06 * exp(-d * 0.02);
            }
        }
    }
    return sum;
}

// ----------------------------------------------------------------- trees
float treeMask(float xrel, float y, float H, float seed, float kind) {
    float tw = 0.06 + 0.08 * kind;
    float trunk = smoothstep(tw, tw * 0.55, abs(xrel)) * smoothstep(-0.2, 0.25, y) * smoothstep(H * 0.68, H * 0.45, y);
    float cy = H * (0.68 + 0.05 * kind);
    float rx = H * (0.24 + 0.07 * kind);
    float ry = H * 0.33;
    // jagged pine / broadleaf silhouette from layered blobs + noise
    vec2 q = vec2(xrel / rx, (y - cy) / ry);
    float n1 = noise2(vec2(xrel * 2.3 + seed, y * 2.1 + seed * 1.7));
    float n2 = noise2(vec2(xrel * 6.0 - seed, y * 5.5 + seed));
    float blob = length(q) + (n1 - 0.5) * 0.55 + (n2 - 0.5) * 0.28;
    float canopy = smoothstep(1.03, 0.80, blob);
    // a second lower clump
    vec2 q2 = vec2((xrel + rx * 0.35) / (rx * 0.85), (y - cy * 0.93 + ry * 0.45) / (ry * 0.85));
    canopy = max(canopy, smoothstep(1.02, 0.84, length(q2) + (n2 - 0.5) * 0.35));
    if (kind > 0.93) {
        // conifer: triangular tiered silhouette
        float hNorm = clamp((y - H * 0.15) / (H * 0.85), 0.0, 1.0);
        float halfW = (1.0 - hNorm) * H * 0.30 * (0.72 + 0.28 * abs(sin(y * 2.4 + seed)));
        float tier = smoothstep(0.10 + 0.06 * n2, 0.0, abs(xrel) - halfW);
        tier *= smoothstep(0.05, 0.16, hNorm) * smoothstep(1.02, 0.94, hNorm);
        canopy = max(canopy, tier);
    }
    return max(canopy, trunk);
}

// --------------------------------------------------------------- railing
vec3 railShade(vec3 rd, vec3 ro, float side, float tHit, float y, float d, float xrel, float t) {
    float railBand = smoothstep(0.30, 0.36, y) * smoothstep(0.92, 0.84, y);
    if (railBand < 0.01) return vec3(0.0);
    float corrug = 0.55 + 0.45 * sin((y - 0.30) * 55.0 + noise2(vec2(xrel * 2.0, uS + d) + side) * 1.5);
    vec3 metal = vec3(0.52, 0.54, 0.57) * (0.70 + 0.30 * corrug);
    vec3 n = normalize(vec3(-side * 0.55, (y - 0.58) * 2.0, 0.35));
    vec3 spec;
    vec3 E = dayLighting(n, spec);
    vec3 col = metal * E * 1.05;
    // sky sheen on the top fold
    col += vec3(0.10, 0.11, 0.12) * pow(corrug, 2.0);
    return col * railBand;
}

void main() {
    vec2 fc = gl_FragCoord.xy;
    vec2 uv = (fc - 0.5 * res) / res.y;
    float aspect = res.x / res.y;

    // camera: roll with lean, slight look-in and idle vibration
    float roll = -uLean + sin(uTime * 31.0) * 0.0018 * smoothstep(5.0, 60.0, uSpeed) + uWobble * 0.012;
    float cr = cos(roll), sr = sin(roll);
    mat2 R = mat2(cr, -sr, sr, cr);
    vec2 ruv = R * uv;
    // wide action-cam lens: slight barrel exaggeration in projection
    float rr = dot(ruv, ruv);
    vec2 cv = ruv * (0.85 * (1.0 + 0.68 * rr));
    float yaw = uSteer * 0.042;
    float bob = sin(uTime * 24.0) * 0.0022 * smoothstep(4.0, 55.0, uSpeed) + uWobble * 0.008;
    float pitch = -0.034 + bob + 0.010 * sin(uTime * 1.1);
    vec3 ro = vec3(uPx, 1.20 + sin(uTime * 19.0) * 0.008 * smoothstep(4.0, 50.0, uSpeed), 0.0);
    vec3 rd = normalize(vec3(cv.x + yaw, cv.y + pitch, 1.0));

    vec3 col = skyColor(rd, uTime, uFlash, 1.0);

    // ground / road
    if (rd.y < -0.006) {
        float tGround = -ro.y / rd.y;
        float d = rd.z * tGround;
        if (d > 0.0) {
            vec3 gcol = roadShade(ro, rd, tGround, d);
            // distance haze blending the road into the pale horizon
            float fog = 1.0 - exp(-d * 0.0045);
            gcol = mix(gcol, daylightFogCol(rd) * 0.82, fog * 0.75);
            col = gcol;
        }
    }

    // ---- trees (billboard cells, painted far to near) ----
    if (rd.z > 0.02) {
        float baseCell = floor(uS / 7.5);
        for (int k = 34; k >= 0; k--) {
            float cell = baseCell + float(k);
            float d = cell * 7.5 - uS;
            if (d < 1.0 || d > 260.0) continue;
            float t = d / rd.z;
            vec3 p = ro + rd * t;
            if (p.y < -0.4 || p.y > 26.0) continue;
            float xr = p.x - roadOff(uS, d);
            for (int sIdx = 0; sIdx < 2; sIdx++) {
                float side = sIdx == 0 ? -1.0 : 1.0;
                for (int j = 0; j < 2; j++) {
                    float fj = float(j);
                    vec2 seed = vec2(cell * 1.13 + fj * 13.7 + side * 5.1, side * 3.3 + fj * 7.9);
                    float r0 = hash12(seed);
                    if (r0 < 0.20) continue;
                    float tx = side * (22.0 + hash12(seed + 1.7) * 32.0 + fj * 14.0);
                    float H = 3.2 + hash12(seed + 4.1) * 4.0 + fj * 1.4;
                    float kind = hash12(seed + 6.3);
                    float seedN = hash12(seed + 8.8) * 20.0;
                    float mask = treeMask(xr - tx, p.y, H, seedN, kind);
                    if (mask > 0.004) {
                        vec3 n = normalize(vec3((xr - tx) / (H * 0.30), (p.y - H * 0.66) / (H * 0.34), -0.35));
                        vec3 spec;
                        vec3 E = dayLighting(n, spec);
                        float leaf = noise2(vec2(xr * 3.0 + seedN, p.y * 2.7));
                        vec3 leafCol = mix(vec3(0.020, 0.026, 0.020), vec3(0.052, 0.066, 0.040), leaf);
                        vec3 tcol = leafCol * E * 0.95;
                        tcol += vec3(0.03, 0.04, 0.05) * (0.5 + 0.5 * n.y);
                        float fog = 1.0 - exp(-d * 0.0024);
                        tcol = mix(tcol, daylightFogCol(rd) * 0.70, fog);
                        col = mix(col, tcol, clamp(mask, 0.0, 1.0));
                    }
                }
            }
        }
    }

    // ---- highway light posts (billboards far to near, unlit in daylight) ----
    for (int side = 0; side < 2; side++) {
        float sgn = side == 0 ? 1.0 : -1.0;
        float phase = side == 0 ? 0.0 : LAMP_SPACING * 0.5;
        float base = floor((uS + phase) / LAMP_SPACING) * LAMP_SPACING;
        for (int k = 2; k >= -1; k--) {
            float dl = base + float(k) * LAMP_SPACING - uS;
            if (dl < 16.0 || dl > 190.0 || rd.z < 0.02) continue;
            float t = dl / rd.z;
            vec3 p = ro + rd * t;
            if (p.y < -0.5 || p.y > 15.0) continue;
            float xr = p.x - roadOff(uS, dl);
            float px = sgn * POLE_X;
            float y = p.y;
            float pm = smoothstep(0.085, 0.045, abs(xr - px)) * smoothstep(-0.1, 0.05, y) * smoothstep(LAMP_H + 0.45, LAMP_H + 0.25, y);
            float arm = seg2(vec2(xr, y), vec2(px, LAMP_H - 0.35), vec2(sgn * (POLE_X - LAMP_ARM), LAMP_H));
            float am = smoothstep(0.07, 0.03, arm);
            float head = sdRoundBox2(vec2(xr - sgn * (POLE_X - LAMP_ARM + 0.1), y - LAMP_H + 0.03), vec2(0.40, 0.085), 0.06);
            float hm = smoothstep(0.025, -0.025, head);
            float mask = max(max(pm, am), hm);
            if (mask > 0.004) {
                vec3 n = normalize(vec3((xr - px) * 2.0, 0.1, -0.4));
                vec3 spec;
                vec3 E = dayLighting(n, spec);
                vec3 pcol = vec3(0.30, 0.31, 0.33) * E * 0.9;
                pcol = mix(pcol, vec3(0.42, 0.43, 0.45) * E, hm * 0.5);
                float fog = 1.0 - exp(-dl * 0.0038);
                pcol = mix(pcol, daylightFogCol(rd) * 0.78, fog);
                col = mix(col, pcol, mask);
            }
        }
    }

    // ---- traffic (uCars sorted far -> near by C) ----
    if (rd.z > 0.02) {
        for (int i = 0; i < NCARS; i++) {
            float d = uCars[i].y;
            if (d < 1.2 || d > 260.0) continue;
            float lane = uCars[i].x;
            float dir = uCars[i].z;
            float t = d / rd.z;
            vec3 p = ro + rd * t;
            if (p.y < -0.4 || p.y > 4.5) continue;
            float xr = p.x - roadOff(uS, d);
            vec2 q = vec2(xr - lane, p.y);
            float body = sdRoundBox2(q - vec2(0.0, 0.68), vec2(0.95, 0.42), 0.20);
            float cabin = sdRoundBox2(q - vec2(0.0, 1.22), vec2(0.66, 0.27), 0.16);
            float sdf = min(body, cabin);
            float alpha = smoothstep(0.03, -0.03, sdf);
            if (alpha < 0.004) continue;
            vec3 n = normalize(vec3((xr - lane) * 1.1, (p.y - 0.80) * 0.85, -0.55));
            float seed = uCars[i].w;
            vec3 paint;
            if (seed < 0.15) paint = vec3(0.050, 0.055, 0.065);
            else if (seed < 0.28) paint = vec3(0.115, 0.125, 0.150);
            else if (seed < 0.40) paint = vec3(0.780, 0.790, 0.800);
            else if (seed < 0.78) paint = mix(vec3(0.500, 0.520, 0.550), vec3(0.650, 0.670, 0.700), (seed - 0.40) / 0.38);
            else if (seed < 0.88) paint = vec3(0.085, 0.120, 0.200);
            else paint = vec3(0.200, 0.045, 0.045);
            float glass = smoothstep(0.20, 0.03, sdRoundBox2(q - vec2(0.0, 1.31), vec2(0.58, 0.19), 0.10)) * step(cabin, body + 0.01);
            vec3 spec;
            vec3 E = dayLighting(n, spec);
            vec3 ccol = paint * E * 0.95;
            vec3 refl = reflect(rd, n);
            refl.y = max(refl.y, 0.04);
            ccol += skyColor(refl, uTime, uFlash, 1.0) * paint * 0.45 * smoothstep(0.35, 0.95, n.y);
            ccol += vec3(0.05, 0.055, 0.06) * smoothstep(0.2, 0.95, n.y) + skyColor(refl, uTime, uFlash, 0.0) * 0.16 * smoothstep(0.30, 0.95, n.y);
            // glass
            vec3 gcol = vec3(0.045, 0.055, 0.068) + skyColor(refl, uTime, uFlash, 0.0) * 0.20;
            ccol = mix(ccol, gcol, glass * 0.92);
            // wheels
            float wheel = max(smoothstep(0.24, 0.18, length(q - vec2(-0.80, 0.33))), smoothstep(0.24, 0.18, length(q - vec2(0.80, 0.33))));
            ccol = mix(ccol, vec3(0.030), wheel * 0.9);
            if (dir > 0.5) {
                // rear: bright tail-light bars + high stop lamp
                float tl = smoothstep(0.035, 0.0, min(sdRoundBox2(q - vec2(-0.60, 0.88), vec2(0.26, 0.062), 0.035), sdRoundBox2(q - vec2(0.60, 0.88), vec2(0.26, 0.062), 0.035)));
                ccol = mix(ccol, vec3(4.0, 0.20, 0.07), tl);
                float plate = smoothstep(0.02, 0.0, sdRoundBox2(q - vec2(0.0, 0.52), vec2(0.20, 0.07), 0.02));
                ccol = mix(ccol, vec3(0.62, 0.63, 0.60), plate * 0.85);
            } else {
                // front: headlights (kept subtle in daylight)
                float hl = smoothstep(0.06, 0.02, length(q - vec2(-0.60, 0.66)));
                hl = max(hl, smoothstep(0.06, 0.02, length(q - vec2(0.60, 0.66))));
                ccol = mix(ccol, vec3(2.6, 2.7, 2.6), hl);
                float grille = smoothstep(0.02, 0.0, sdRoundBox2(q - vec2(0.0, 0.62), vec2(0.26, 0.10), 0.03));
                ccol = mix(ccol, vec3(0.03), grille * 0.85);
            }
            float fog = 1.0 - exp(-d * 0.0035);
            ccol = mix(ccol, daylightFogCol(rd) * 0.82, fog * 0.8);
            col = mix(col, ccol, alpha);
        }
    }

    // ---- guardrail W-beams on both shoulders ----
    if (rd.z > 0.02) {
        for (int side = 0; side < 2; side++) {
            float sgn = side == 0 ? 1.0 : -1.0;
            if (sgn * rd.x <= 0.002) continue;
            float guess = 6.0;
            for (int it = 0; it < 4; it++) {
                float f = uPx + rd.x * (guess / rd.z) - roadOff(uS, guess) - sgn * 6.15;
                float df = rd.x / rd.z - roadDoff(uS, guess);
                if (abs(df) < 1e-4) break;
                guess -= f / df;
                if (guess < 0.5 || guess > 220.0) break;
            }
            if (guess > 0.8 && guess < 220.0) {
                float th = guess / rd.z;
                float y = ro.y + rd.y * th;
                if (y > 0.25 && y < 1.05) {
                    vec3 rcol = railShade(rd, ro, sgn, th, y, guess, sgn * 6.15, uTime);
                    if (dot(rcol, rcol) > 0.00001) {
                        float edge = smoothstep(0.28, 0.34, y) * smoothstep(0.98, 0.90, y);
                        float fog = 1.0 - exp(-guess * 0.0038);
                        rcol = mix(rcol, daylightFogCol(rd) * 0.80, fog);
                        col = mix(col, rcol, edge);
                    }
                }
            }
        }
    }

    // ---- additive bokeh / bloom from car lights ----
    col += bokehLights(rd, uTime);

    finalColor = vec4(max(col, 0.0), 1.0);
}
