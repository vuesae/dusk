#version 330
// Dusk - night motorcycle scene (procedural, no external textures)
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

const vec3 MOON_DIR = normalize(vec3(0.30, 0.30, 0.90));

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
vec3 starField(vec3 rd, float t, float flash) {
    vec3 col = vec3(0.0);
    if (rd.y < 0.0) return col;
    vec2 sp = rd.xz / (rd.y + 0.34) * 2.2;
    for (int layer = 0; layer < 3; layer++) {
        float fl = float(layer);
        float sc = 8.0 + fl * 11.0;
        vec2 g = sp * sc + vec2(13.1 * fl, 7.7 * fl);
        vec2 cell = floor(g);
        vec2 f = fract(g);
        float present = step(0.56, hash12(cell + 3.7 + fl * 21.0));
        vec2 rnd = hash22(cell + fl * 17.0 + 2.0);
        vec2 pos = 0.14 + 0.72 * rnd;
        float d = length(f - pos);
        float tw = 0.72 + 0.28 * sin(t * (1.2 + rnd.x * 2.6) + rnd.y * 40.0);
        float sz = 0.035 + 0.055 * hash12(cell + 9.1 + fl);
        float star = exp(-d * d / (sz * sz)) * present * tw;
        float bright = 0.35 + 2.0 * pow(hash12(cell + 5.2 + fl), 3.0);
        vec3 tint = mix(vec3(0.72, 0.82, 1.0), vec3(1.0, 0.86, 0.68), hash12(cell + 11.3 + fl));
        star *= smoothstep(0.0, 0.18, rd.y);
        col += tint * star * bright * 1.5;
    }
    // faint milky band
    float band = exp(-pow((rd.x * 0.72 + rd.y * 0.55 - rd.z * 0.12) * 2.6, 2.0));
    float mw = band * fbm2(sp * 2.1 + 10.0);
    col += vec3(0.055, 0.072, 0.12) * smoothstep(0.35, 0.85, mw) * smoothstep(0.0, 0.25, rd.y) * 1.2;
    return col * (1.0 - 0.35 * flash);
}

vec3 moonColor(vec3 rd, out float moonMask) {
    vec3 col = vec3(0.0);
    moonMask = 0.0;
    float c = clamp(dot(rd, MOON_DIR), -1.0, 1.0);
    float ang = acos(c);
    float R = 0.031;
    float halo = exp(-ang * 22.0) * 0.34 + exp(-ang * 5.0) * 0.055 + exp(-ang * 1.6) * 0.012;
    col += vec3(0.52, 0.64, 0.95) * halo;
    if (ang < R * 1.2) {
        vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), MOON_DIR));
        vec3 up = cross(MOON_DIR, right);
        vec2 q = vec2(dot(rd, right), dot(rd, up)) / R;
        float rr = length(q);
        if (rr < 1.03) {
            float z = sqrt(max(0.0, 1.0 - rr * rr));
            float maria = fbm2(q * 2.4 + vec2(3.7, 1.9));
            float detail = fbm2(q * 9.0 + vec2(1.3, 7.2));
            float albedo = 0.92 + 0.17 * (detail - 0.5) - 0.27 * smoothstep(0.42, 0.66, maria);
            albedo += 0.14 * pow(noise2(q * 24.0 + 5.0), 3.0);
            float limb = (0.72 + 0.28 * z) * smoothstep(1.02, 0.90, rr);
            vec3 mcol = vec3(1.0, 0.965, 0.89) * albedo * limb * 2.0;
            col = mix(col, mcol, smoothstep(1.025, 0.975, rr));
            moonMask = smoothstep(1.025, 0.96, rr);
        }
    }
    return col;
}

vec3 skyColor(vec3 rd, float t, float flash, float withMoon) {
    float y = max(rd.y, 0.0);
    vec3 zen = vec3(0.050, 0.082, 0.170);
    vec3 hor = vec3(0.230, 0.280, 0.410);
    vec3 col = mix(hor, zen, pow(y, 0.52));
    // distant town glow on the horizon
    float az = atan(rd.x, rd.z);
    float glow = exp(-y * 13.0) * (0.35 + 0.65 * smoothstep(-0.9, 0.9, cos(az - 0.55)));
    col += vec3(0.20, 0.10, 0.05) * glow * 0.72;
    // rolling storm clouds, thin so the stars stay clean
    vec2 cuv = rd.xz / (0.26 + abs(rd.y)) * 1.15;
    float cl = fbm2(cuv * 1.05 + vec2(t * 0.011, t * 0.004));
    float cl2 = fbm2(cuv * 2.3 + vec2(-t * 0.017, t * 0.006));
    float cloud = smoothstep(0.50, 0.78, cl * 0.72 + cl2 * 0.36);
    float lowCloud = smoothstep(0.32, 0.04, rd.y) * smoothstep(0.32, 0.72, cl2);
    cloud = max(cloud, lowCloud * 0.85);
    cloud *= 1.0 - 0.9 * exp(-pow(acos(clamp(dot(rd, MOON_DIR), -1.0, 1.0)) * 7.0, 2.0));
    vec3 cloudCol = vec3(0.095, 0.120, 0.180) + vec3(0.52, 0.60, 0.86) * flash * 0.85;
    cloudCol += vec3(0.14, 0.17, 0.26) * smoothstep(0.62, 0.95, cl2);
    cloudCol += vec3(0.12, 0.15, 0.22) * exp(-pow(acos(clamp(dot(rd, MOON_DIR), -1.0, 1.0)) * 3.2, 2.0)) * 0.5;
    col = mix(col, cloudCol, cloud * 0.90);
    col += starField(rd, t, flash) * (1.0 - cloud * 0.8);
    if (withMoon > 0.5) {
        float mm;
        col += moonColor(rd, mm) * (1.0 - cloud * 0.12);
    } else {
        // cheap moon/sky sample for reflections: discard stars but keep moon disc + glow
        float mm;
        col += moonColor(rd, mm);
    }
    return col;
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

const float LAMP_SPACING = 34.0;
const float LAMP_H = 9.6;
const float POLE_X = 7.7;
const float LAMP_ARM = 3.3;

// p = (road-relative x, y, distance d). Returns diffuse irradiance; spec = glossy highlight.
float uThrottleVis() { return 0.86 + 0.14 * uThrottle; } // headlight barely varies, keeps beam visible
vec3 streetLighting(vec3 p, vec3 n, out vec3 spec) {
    vec3 diff = vec3(0.0);
    spec = vec3(0.0);
    vec3 toCam = normalize(vec3(uPx - p.x, 1.20 - p.y, -p.z));
    float specPow = 110.0;
    for (int side = 0; side < 2; side++) {
        float sgn = side == 0 ? 1.0 : -1.0;
        float phase = side == 0 ? 0.0 : LAMP_SPACING * 0.5;
        float base = floor((uS + phase) / LAMP_SPACING) * LAMP_SPACING;
        for (int k = -1; k <= 2; k++) {
            float dl = base + float(k) * LAMP_SPACING - uS;
            if (dl < -7.0 || dl > 160.0) continue;
            vec3 L = vec3(sgn * LAMP_ARM + (roadOff(uS, dl) - roadOff(uS, p.z)) - p.x, LAMP_H - p.y, dl - p.z);
            float d2 = dot(L, L) + 1.2;
            float att = min(480.0 / (d2 + 0.075 * d2 * d2), 2.4);
            float flick = 0.94 + 0.06 * sin(uTime * (7.0 + float(k)) + float(side) * 2.0);
            vec3 lcol = vec3(1.0, 0.58, 0.24) * flick;
            vec3 ldir = L / sqrt(d2);
            float ndl = max(dot(n, ldir), 0.0);
            diff += lcol * att * ndl;
            vec3 H = normalize(ldir + toCam);
            spec += lcol * att * pow(max(dot(n, H), 0.0), specPow) * 2.3;
        }
    }
    // motorcycle headlight
    vec3 hl = vec3(uPx, 0.92, 0.18);
    vec3 Lh = vec3(p.x - hl.x, p.y - hl.y, p.z - hl.z);
    float dh2 = dot(Lh, Lh);
    vec3 lh = normalize(Lh);
    float spot = smoothstep(0.48, 0.95, lh.z + 0.12 * lh.y);
    float attH = min(150.0 / (dh2 * 0.55 + 5.0), 3.2) * smoothstep(0.6, 3.0, p.z);
    float head = attH * spot * uThrottleVis();
    diff += vec3(0.82, 0.90, 1.0) * head * max(dot(n, -lh), 0.0) * 1.25;
    vec3 Hh = normalize(-lh + toCam);
    spec += vec3(0.80, 0.90, 1.0) * head * pow(max(dot(n, Hh), 0.0), specPow) * 1.6;
    // oncoming / leading car light spill
    for (int i = 0; i < NCARS; i++) {
        float cd = uCars[i].y;
        if (cd < 0.5 || cd > 150.0) continue;
        float lane = uCars[i].x;
        float dir = uCars[i].z;
        vec3 cpos = vec3(lane + (roadOff(uS, cd) - roadOff(uS, p.z)), 0.72, cd);
        if (dir < 0.5) {
            for (int s2 = -1; s2 <= 1; s2 += 2) {
                vec3 Lc = vec3(cpos.x + float(s2) * 0.58 - p.x, 0.66 - p.y, cpos.z - 1.0 - p.z);
                float dc2 = dot(Lc, Lc) + 0.6;
                vec3 lc = Lc / sqrt(dc2);
                float cone = smoothstep(-0.25, 0.65, -lc.z);
                float att = min(620.0 / (dc2 + 0.12 * dc2 * dc2), 3.0);
                diff += vec3(0.78, 0.86, 1.0) * att * cone * max(dot(n, lc), 0.0) * 1.4;
                vec3 Hc = normalize(lc + toCam);
                spec += vec3(0.78, 0.86, 1.0) * att * cone * pow(max(dot(n, Hc), 0.0), specPow) * 1.8;
            }
        } else {
            vec3 Lc = vec3(cpos.x - p.x, 0.86 - p.y, cpos.z - 2.2 - p.z);
            float dc2 = dot(Lc, Lc) + 0.8;
            vec3 lc = Lc / sqrt(dc2);
            float att = min(95.0 / (dc2 + 0.15 * dc2 * dc2), 2.0);
            diff += vec3(1.0, 0.08, 0.04) * att * max(dot(n, lc), 0.0) * 1.2;
            vec3 Hc = normalize(lc + toCam);
            spec += vec3(1.0, 0.1, 0.05) * att * pow(max(dot(n, Hc), 0.0), specPow) * 1.2;
        }
    }
    // moonlight + sky ambient
    diff += vec3(0.26, 0.34, 0.56) * max(dot(n, MOON_DIR), 0.0) * (1.0 + uFlash * 2.0);
    diff += vec3(0.085, 0.108, 0.165);
    return diff;
}

// ------------------------------------------------------------------- road
vec2 rippleNormal(vec2 wp, float t) {
    vec2 n = vec2(0.0);
    for (int k = 0; k < 3; k++) {
        float fk = float(k);
        vec2 sc = wp * (0.62 + 0.21 * fk) + vec2(13.7 * fk, 7.1 * fk + 3.3);
        vec2 id = floor(sc);
        vec2 f = fract(sc) - 0.5;
        vec2 rnd = hash22(id + 3.0);
        float phase = fract(t * (1.25 + 0.35 * fk) + rnd.x * 7.0 + fk * 0.37);
        float rad = phase * 0.52;
        vec2 q = f - (rnd - 0.5) * 0.55;
        float dist = length(q) + 1e-4;
        float ring = smoothstep(0.075, 0.0, abs(dist - rad)) * (1.0 - phase) * (1.0 - phase);
        ring += 0.5 * smoothstep(0.05, 0.0, abs(dist - rad * 0.55)) * (1.0 - phase);
        n += normalize(q) * ring * sin((dist - rad) * 95.0);
    }
    n += (vec2(noise2(wp * 38.0 + t * 3.0), noise2(wp * 38.0 + 17.0 - t * 2.0)) - 0.5) * 0.15;
    return n * 1.7;
}

vec3 roadShade(vec3 ro, vec3 rd, float tGround, vec3 baseCol, float d) {
    float Xw = ro.x + rd.x * tGround;
    float offd = roadOff(uS, d);
    float x = Xw - offd;
    float z = mod(uS + d, LOOP_LEN);
    float ax = abs(x);

    // grass / gravel / shoulder
    float grassNoise = fbm2(vec2(x, z) * vec2(0.8, 0.25) + 4.0);
    vec3 grass = mix(vec3(0.055, 0.075, 0.045), vec3(0.120, 0.130, 0.070), grassNoise);
    grass *= 0.75 + 0.5 * noise2(vec2(x, z) * 5.0);
    float roadMask = smoothstep(HW + 0.28, HW - 0.08, ax);
    vec3 albedo = mix(grass, vec3(0.0), 0.0);

    // asphalt
    float an = noise2(vec2(x * 9.0, z * 3.2)) * 0.5 + noise2(vec2(x * 34.0, z * 21.0)) * 0.35 + noise2(vec2(x * 90.0, z * 55.0)) * 0.15;
    vec3 asphalt = vec3(0.078, 0.082, 0.094) + (an - 0.5) * 0.055;
    asphalt *= 0.82 + 0.36 * fbm2(vec2(x * 0.33, z * 0.045) + 2.0);
    float wear = exp(-pow((ax - 2.65) / 1.05, 2.0));
    asphalt *= 1.0 - 0.17 * wear * (0.55 + 0.45 * noise2(vec2(x * 2.2, z * 0.30)));
    // cracks / tar seams
    float crack = smoothstep(0.035, 0.0, abs(fbm2(vec2(x * 0.7, z * 0.22) + 5.0) - 0.5));
    asphalt *= 1.0 - 0.35 * crack;
    // lane markings
    float aaX = clamp(fwidth(x) * 1.1, 0.004, 0.12);
    float dashF = fract(z / 12.0);
    float dash = smoothstep(0.0, 0.03, dashF) * (1.0 - smoothstep(0.40, 0.43, dashF));
    float centre = smoothstep(0.075 + aaX, 0.075, ax) * dash;
    float edgeLine = smoothstep(0.085 + aaX, 0.085, abs(ax - (HW - 0.42)));
    float worn = 0.72 + 0.28 * smoothstep(0.30, 0.72, noise2(vec2(x * 6.0, z * 3.0)));
    float mark = clamp(centre + edgeLine, 0.0, 1.0) * worn;
    vec3 paintCol = vec3(0.72, 0.72, 0.68);
    // faint yellow line beside centre
    float yellowEdge = smoothstep(0.06 + aaX, 0.06, abs(ax - 0.18));
    asphalt = mix(asphalt, vec3(0.62, 0.50, 0.22), yellowEdge * 0.55);

    // wetness & puddles
    float pf = fbm2(vec2(x * 0.55 + 3.4, z * 0.075));
    float pf2 = fbm2(vec2(x * 0.34 + 9.0, z * 0.05 + 1.7));
    float puddle = smoothstep(0.49, 0.59, pf) * smoothstep(HW + 1.1, HW - 0.5, ax);
    puddle = max(puddle, smoothstep(0.53, 0.62, pf2) * smoothstep(HW + 1.5, HW - 0.3, ax));
    puddle = max(puddle, smoothstep(0.53, 0.60, fbm2(vec2(x * 0.72 + 20.0, z * 0.085))) * exp(-pow((ax - (HW - 0.6)) / 0.55, 2.0)));
    puddle *= roadMask;
    puddle *= smoothstep(0.25, 0.65, uRain + 0.25);
    float wet = clamp(uRain * (0.55 + 0.45 * smoothstep(0.25, 0.60, pf)) + puddle * 0.9, 0.0, 1.0);

    vec2 rn = rippleNormal(vec2(x, z), uTime);
    float rstr = (0.16 + 0.84 * puddle) * (0.35 + 0.65 * uRain);
    vec3 N = normalize(vec3(rn.x * rstr, 1.0, rn.y * rstr));
    // road surface bump
    vec2 bump = (vec2(noise2(vec2(x, z) * 18.0), noise2(vec2(x, z) * 18.0 + 7.0)) - 0.5) * 0.10 * (1.0 - puddle);
    N = normalize(vec3(N.x + bump.x, N.y, N.z + bump.y));

    vec3 spec;
    vec3 pLoc = vec3(x, 0.0, d);
    vec3 E = streetLighting(pLoc, N, spec);
    vec3 surf = mix(grass, asphalt, roadMask);
    surf = mix(surf, paintCol, mark * roadMask);
    vec3 lit = surf * E;
    lit += spec * roadMask * mix(0.30, 1.6, wet) * (0.35 + 0.65 * puddle);

    // mirror-like sky / moon reflection on wet film and puddles
    vec3 refl = reflect(rd, N);
    if (refl.y < 0.01) refl.y = 0.01;
    vec3 env = skyColor(refl, uTime, uFlash, 1.0);
    float ndv = max(dot(-rd, N), 0.0);
    float fres = 0.025 + 0.975 * pow(1.0 - ndv, 5.0);
    float mirrorAmt = wet * fres * roadMask * 1.35;
    // puddles strongly mirror the sky; wet film adds a faint sheen
    vec3 mirror = env * (0.55 + 0.85 * puddle) * 1.25;
    lit = mix(lit, mirror + lit * 0.18, clamp(mirrorAmt * (0.55 + 0.75 * puddle), 0.0, 0.92));
    // crisp wet specular from lamps/headlight already in spec; boost glints on puddles
    lit += spec * puddle * 1.2 * smoothstep(0.0, 0.5, uRain);

    // headlight pool scattering on the wet film
    float beamK = exp(-pow((x - ro.x + 0.25) / (1.5 + 0.10 * d), 2.0)) * exp(-d * 0.038) * 0.95 * uThrottleVis();
    lit += vec3(0.42, 0.52, 0.72) * beamK * (0.45 + 0.55 * wet);

    // rain splash shimmer on asphalt
    float splash = smoothstep(0.86, 1.0, noise2(vec2(x * 55.0, z * 55.0) + uTime * 9.0)) * roadMask * uRain;
    lit += vec3(0.35, 0.42, 0.55) * splash * 0.35;

    return mix(grass * E * 0.85 + spec * 0.05, lit, roadMask);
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
    // street lamps
    for (int side = 0; side < 2; side++) {
        float sgn = side == 0 ? 1.0 : -1.0;
        float phase = side == 0 ? 0.0 : LAMP_SPACING * 0.5;
        float base = floor((uS + phase) / LAMP_SPACING) * LAMP_SPACING;
        for (int k = -1; k <= 3; k++) {
            float dl = base + float(k) * LAMP_SPACING - uS;
            if (dl < 2.0 || dl > 170.0) continue;
            vec3 L = vec3(sgn * LAMP_ARM + roadOff(uS, dl) - uPx, LAMP_H - 1.20, dl);
            float dist = length(L);
            vec3 ld = L / dist;
            float ang = acos(clamp(dot(rd, ld), -1.0, 1.0));
            float rad = 0.013 + 4.5 / (dist + 22.0) * 0.036;
            float flick = 0.9 + 0.1 * sin(t * 6.0 + float(k) * 1.7 + float(side));
            vec3 col = vec3(1.0, 0.69, 0.38);
            sum += col * bokehKernel(ang, rad) * flick * (0.16 + 85.0 / (dist + 25.0) * 0.24);
        }
    }
    // vehicle lights
    for (int i = 0; i < NCARS; i++) {
        float d = uCars[i].y;
        if (d < 2.0 || d > 260.0) continue;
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
                lcol = vec3(0.86, 0.92, 1.0);
            } else {
                lx = lane + offd + float(s2) * 0.62 - uPx;
                ly = 0.84 - 1.20;
                lz = d - 2.0;
                lcol = vec3(1.0, 0.10, 0.05);
            }
            vec3 L = vec3(lx, ly, lz);
            float dist = length(L);
            if (lz < 1.0) continue;
            vec3 ld = L / dist;
            float ang = acos(clamp(dot(rd, ld), -1.0, 1.0));
            float rad = 0.010 + 2.2 / (dist + 6.0) * (dir < 0.5 ? 0.055 : 0.035);
            sum += lcol * bokehKernel(ang, rad) * (0.15 + (dir < 0.5 ? 55.0 : 28.0) / (dist + 6.0));
            // wet-road reflected glow beneath oncoming lights
            if (dir < 0.5) {
                vec3 Lr = normalize(vec3(L.x, -0.55, L.z));
                float ang2 = acos(clamp(dot(rd, Lr), -1.0, 1.0));
                sum += lcol * bokehKernel(ang2, rad * 1.6) * 0.18 * exp(-d * 0.012);
            }
        }
    }
    return sum;
}

// ----------------------------------------------------------------- trees
float treeMask(float xrel, float y, float H, float seed, float kind) {
    float tw = 0.16 + 0.15 * kind;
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
    if (kind > 0.62) {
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
    vec3 metal = vec3(0.11, 0.12, 0.13) * corrug;
    vec3 n = normalize(vec3(-side * 0.55, (y - 0.58) * 2.0, 0.35));
    vec3 spec;
    vec3 E = streetLighting(vec3(xrel, y, d), n, spec);
    vec3 col = metal * E * 1.1 + spec * 0.55;
    // wet reflection sheen
    col += vec3(0.05, 0.07, 0.10) * pow(corrug, 2.0);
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
    vec2 cv = R * uv;
    float yaw = uSteer * 0.042;
    float bob = sin(uTime * 24.0) * 0.0022 * smoothstep(4.0, 55.0, uSpeed) + uWobble * 0.008;
    float pitch = -0.048 + bob + 0.012 * sin(uTime * 1.1);
    vec3 ro = vec3(uPx, 1.20 + sin(uTime * 19.0) * 0.008 * smoothstep(4.0, 50.0, uSpeed), 0.0);
    vec3 rd = normalize(vec3(cv.x + yaw, cv.y + pitch, 1.0));

    vec3 col = skyColor(rd, uTime, uFlash, 1.0);

    // ground / road
    float tGround = 1e9;
    if (rd.y < -0.012) {
        tGround = -ro.y / rd.y;
        float d = rd.z * tGround;
        if (d > 0.0) {
            vec3 gcol = roadShade(ro, rd, tGround, col, d);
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
            if (p.y < -0.4 || p.y > 18.0) continue;
            float xr = p.x - roadOff(uS, d);
            for (int sIdx = 0; sIdx < 2; sIdx++) {
                float side = sIdx == 0 ? -1.0 : 1.0;
                for (int j = 0; j < 2; j++) {
                    float fj = float(j);
                    vec2 seed = vec2(cell * 1.13 + fj * 13.7 + side * 5.1, side * 3.3 + fj * 7.9);
                    float r0 = hash12(seed);
                    if (r0 < 0.24) continue;
                    float tx = side * (8.8 + hash12(seed + 1.7) * 11.0 + fj * 2.3 + 1.2);
                    float H = 5.2 + hash12(seed + 4.1) * 8.0 + fj * 1.2;
                    float kind = hash12(seed + 6.3);
                    float seedN = hash12(seed + 8.8) * 20.0;
                    float mask = treeMask(xr - tx, p.y, H, seedN, kind);
                    if (mask > 0.004) {
                        // faux leaf normal from silhouette gradient
                        vec3 n = normalize(vec3((xr - tx) / (H * 0.30), (p.y - H * 0.66) / (H * 0.34), -0.35));
                        vec3 spec;
                        vec3 E = streetLighting(vec3(xr, p.y, d), n, spec);
                        float leaf = noise2(vec2(xr * 3.0 + seedN, p.y * 2.7));
                        vec3 leafCol = mix(vec3(0.022, 0.034, 0.026), vec3(0.075, 0.120, 0.065), leaf);
                        leafCol = mix(leafCol, vec3(0.08, 0.06, 0.035), smoothstep(0.25, 0.9, p.y / H) * 0.25);
                        vec3 tcol = leafCol * E * 0.95 + spec * 0.35 * leaf;
                        tcol += vec3(0.015, 0.022, 0.035) * (0.5 + 0.5 * n.y);
                        float fog = 1.0 - exp(-d * 0.0095);
                        vec3 fogCol = mix(vec3(0.070, 0.092, 0.145), vec3(0.14, 0.10, 0.06), exp(-max(rd.y, 0.0) * 7.0));
                        tcol = mix(tcol, fogCol, fog);
                        col = mix(col, tcol, clamp(mask, 0.0, 1.0));
                    }
                }
            }
        }
    }

    // ---- highway light posts (billboards far to near) ----
    for (int side = 0; side < 2; side++) {
        float sgn = side == 0 ? 1.0 : -1.0;
        float phase = side == 0 ? 0.0 : LAMP_SPACING * 0.5;
        float base = floor((uS + phase) / LAMP_SPACING) * LAMP_SPACING;
        for (int k = 4; k >= -1; k--) {
            float dl = base + float(k) * LAMP_SPACING - uS;
            if (dl < 1.5 || dl > 175.0 || rd.z < 0.02) continue;
            float t = dl / rd.z;
            vec3 p = ro + rd * t;
            if (p.y < -0.5 || p.y > 15.0) continue;
            float xr = p.x - roadOff(uS, dl);
            float px = sgn * POLE_X;
            float y = p.y;
            float pm = smoothstep(0.11, 0.06, abs(xr - px)) * smoothstep(-0.1, 0.05, y) * smoothstep(10.05, 9.85, y);
            float arm = seg2(vec2(xr, y), vec2(px, 9.25), vec2(sgn * 3.6, 9.62));
            float am = smoothstep(0.085, 0.035, arm);
            // luminaire head
            float head = sdRoundBox2(vec2(xr - sgn * 3.45, y - 9.52), vec2(0.44, 0.10), 0.07);
            float hm = smoothstep(0.025, -0.025, head);
            float mask = max(max(pm, am), hm);
            if (mask > 0.004) {
                vec3 spec;
                vec3 E = streetLighting(vec3(xr, y, dl), normalize(vec3((xr - px) * 2.0, 0.1, -0.4)), spec);
                vec3 metal = vec3(0.085, 0.090, 0.100) * E * 1.2 + spec * 0.45;
                // rim highlight on pole edge
                metal += vec3(0.16, 0.13, 0.10) * smoothstep(0.12, 0.03, abs(abs(xr - px) - 0.08)) * 0.4;
                vec3 pcol = metal;
                if (hm > 0.01) {
                    // glowing sodium luminaire
                    pcol = mix(pcol, vec3(1.0, 0.72, 0.38) * 6.5, hm);
                }
                float fog = 1.0 - exp(-dl * 0.0075);
                pcol = mix(pcol, vec3(0.06, 0.05, 0.045), fog * 0.65);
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
            float cabin = sdRoundBox2(q - vec2(0.0, 1.26), vec2(0.70, 0.30), 0.18);
            float sdf = min(body, cabin);
            float alpha = smoothstep(0.03, -0.03, sdf);
            if (alpha < 0.004) continue;
            // pseudo rounded normal
            vec3 n = normalize(vec3((xr - lane) * 1.1, (p.y - 0.80) * 0.85, -0.55));
            float seed = hash12(vec2(i * 7.1 + 3.0, 5.0));
            vec3 paint = mix(vec3(0.025, 0.032, 0.045), vec3(0.22, 0.24, 0.28), seed);
            // glass region in the cabin
            float glass = smoothstep(0.22, 0.03, sdRoundBox2(q - vec2(0.0, 1.34), vec2(0.58, 0.19), 0.12)) * step(cabin, body + 0.01);
            vec3 spec;
            vec3 E = streetLighting(vec3(xr, p.y, d), n, spec);
            vec3 ccol = paint * (E + vec3(0.03, 0.04, 0.06)) * 0.9 + spec * 0.65;
            vec3 refl = reflect(rd, n);
            refl.y = max(refl.y, 0.04);
            ccol += skyColor(refl, uTime, uFlash, 1.0) * (0.20 + 0.30 * smoothstep(0.4, 0.9, n.y));
            // glass
            vec3 gcol = vec3(0.018, 0.026, 0.040) + skyColor(refl, uTime, uFlash, 0.0) * 0.5;
            ccol = mix(ccol, gcol, glass * 0.85);
            // wheels
            float wheel = max(smoothstep(0.24, 0.18, length(q - vec2(-0.80, 0.33))), smoothstep(0.24, 0.18, length(q - vec2(0.80, 0.33))));
            ccol = mix(ccol, vec3(0.012), wheel * 0.9);
            if (dir > 0.5) {
                // rear: tail-light bars
                float tl = smoothstep(0.03, 0.0, min(sdRoundBox2(q - vec2(-0.62, 0.88), vec2(0.24, 0.055), 0.04), sdRoundBox2(q - vec2(0.62, 0.88), vec2(0.24, 0.055), 0.04)));
                ccol = mix(ccol, vec3(1.2, 0.06, 0.03) * 2.2, tl);
                float plate = smoothstep(0.02, 0.0, sdRoundBox2(q - vec2(0.0, 0.52), vec2(0.20, 0.07), 0.02));
                ccol = mix(ccol, vec3(0.36, 0.38, 0.34), plate * 0.8);
            } else {
                // front: headlights
                float hl = smoothstep(0.06, 0.02, length(q - vec2(-0.60, 0.66)));
                hl = max(hl, smoothstep(0.06, 0.02, length(q - vec2(0.60, 0.66))));
                ccol = mix(ccol, vec3(0.95, 1.0, 0.92) * 3.4, hl);
                float grille = smoothstep(0.02, 0.0, sdRoundBox2(q - vec2(0.0, 0.62), vec2(0.26, 0.10), 0.03));
                ccol = mix(ccol, vec3(0.02), grille * 0.85);
            }
            float fog = 1.0 - exp(-d * 0.0085);
            vec3 fogCol = mix(vec3(0.072, 0.095, 0.15), vec3(0.14, 0.10, 0.06), exp(-max(rd.y, 0.0) * 6.0));
            ccol = mix(ccol, fogCol, fog);
            col = mix(col, ccol, alpha);
        }
    }

    // ---- guardrail W-beams on both shoulders ----
    if (rd.z > 0.02) {
        for (int side = 0; side < 2; side++) {
            float sgn = side == 0 ? 1.0 : -1.0;
            float d = -1.0;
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
                        float fog = 1.0 - exp(-guess * 0.009);
                        rcol = mix(rcol, vec3(0.075, 0.095, 0.14), fog);
                        col = mix(col, rcol, edge);
                    }
                }
            }
        }
    }

    // ---- additive bokeh / bloom from lamps and cars ----
    col += bokehLights(rd, uTime) * (0.55 + 0.45 * uRain);

    // subtle volumetric headlight mist ahead
    float beam = exp(-pow((uv.x - uSteer * 0.10) * 2.5, 2.0)) * smoothstep(0.18, -0.20, uv.y) * smoothstep(-0.75, -0.25, uv.y);
    col += vec3(0.07, 0.10, 0.15) * beam * (0.30 + 0.45 * uRain);

    // rain haze on the far horizon
    col = mix(col, vec3(0.075, 0.095, 0.135), 0.10 * uRain * smoothstep(0.15, 0.55, uv.y));

    finalColor = vec4(max(col, 0.0), 1.0);
}
