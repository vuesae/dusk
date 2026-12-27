#version 330
// Dusk - intro logo: 12 fps heart -> swirl -> dot morph with single-frame
// RGB-separation glitches on the white shapes.
out vec4 finalColor;
uniform vec2 res;
uniform float uTime;

const float T_OPEN = 0.30;
const float T_SW0 = 1.30;
const float T_SW1 = 2.45;
const float T_DOT1 = 3.35;
const float T_END = 4.00;
const float BEAT = 0.64;
const float TAU = 6.2831853;

float hash11(float p) { p = fract(p * 0.1031); p *= p + 33.33; p *= p + p; return fract(p); }
float hash12(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
vec2 rot2(vec2 v, float a) { float c = cos(a), s = sin(a); return vec2(c * v.x - s * v.y, s * v.x + c * v.y); }

float sdHeart(vec2 p) {
    p.x = abs(p.x);
    if (p.y + p.x > 1.0) { vec2 d = p - vec2(0.25, 0.75); return sqrt(dot(d, d)) - 0.35355339; }
    vec2 d1 = p - vec2(0.0, 1.0);
    vec2 d2 = p - 0.5 * max(p.x + p.y, 0.0);
    return sqrt(min(dot(d1, d1), dot(d2, d2))) * sign(p.x - p.y);
}
float sdSeg(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}
float beatEnv(float t) {
    float p = fract(t / BEAT);
    float e1 = exp(-pow((p - 0.07) / 0.045, 2.0));
    float e2 = 0.60 * exp(-pow((p - 0.24) / 0.055, 2.0));
    return e1 + e2;
}

// luminance mask of the whole logo animation at time tq (already 12fps quantized)
float logoMask(vec2 p, float tq) {
    float inten = 0.0;
    if (tq < T_SW0) {
        // ---------------- heart ----------------
        float open = smoothstep(0.0, T_OPEN, tq);
        float pop = 1.0 - pow(1.0 - open, 3.0);
        float sc = (0.80 + 0.20 * pop) * (1.0 + 0.085 * beatEnv(tq) * open);
        float K = 0.40;
        vec2 h = p / sc / K + vec2(0.0, 0.53);
        float d = sdHeart(h) * K * sc;                         // screen units
        float body = smoothstep(0.007, -0.007, d) * open;
        float glow = exp(-max(d, 0.0) * 26.0) * 0.30 * open;
        // heartbeat ring
        float pf = fract(tq / BEAT);
        float ringR = 0.19 + 0.34 * smoothstep(0.08, 0.70, pf);
        float ring = smoothstep(0.008, 0.0, abs(length(p) - ringR)) * (1.0 - smoothstep(0.45, 0.80, pf)) * 0.55;
        ring *= step(T_OPEN, tq);
        inten = body + glow + ring * open;
    } else if (tq < T_SW1) {
        // ---------------- swirl transition ----------------
        float s = clamp((tq - T_SW0) / (T_SW1 - T_SW0), 0.0, 1.0);
        float se = s * s * (3.0 - 2.0 * s);
        float r = length(p);
        // heart gets caught in the vortex: swirl + shrink toward the centre
        float ang = se * (0.6 + 3.2 * exp(-r * 2.4));
        vec2 q = rot2(p, ang) / (1.0 - 0.80 * se);
        float K = 0.40;
        vec2 h = q / K + vec2(0.0, 0.53);
        float d = sdHeart(h) * K * (1.0 - 0.80 * se);
        float body = smoothstep(0.007, -0.007, d) * (1.0 - smoothstep(0.25, 0.92, se));
        float glow = exp(-max(d, 0.0) * 26.0) * 0.25 * (1.0 - smoothstep(0.45, 0.95, se));
        inten += body + glow * 0.8;

        // spiral particle streaks pulled into the middle
        for (int i = 0; i < 56; i++) {
            float fi = float(i);
            float h1 = hash11(fi * 1.37 + 2.1);
            float h2 = hash11(fi * 2.71 + 5.7);
            float h3 = hash11(fi * 4.19 + 9.3);
            float delay = h3 * 0.42;
            float ps = clamp((s - delay) / (1.0 - delay * 0.85), 0.0, 1.0);
            float spin = 2.1 + 3.0 * h1;
            float r0 = 0.15 + 0.30 * h1;
            float rp = r0 * pow(1.0 - ps, 1.15);
            float ap = h2 * TAU + ps * spin;
            vec2 pp = vec2(cos(ap), sin(ap)) * rp;
            float psp = max(ps - 0.075, 0.0);
            float rpp = r0 * pow(1.0 - psp, 1.15);
            float app = h2 * TAU + psp * spin;
            vec2 pp2 = vec2(cos(app), sin(app)) * rpp;
            float dd = sdSeg(p, pp2, pp);
            float sz = 0.0045 + 0.0080 * h3;
            float vis = smoothstep(0.0, 0.10, ps) * (1.0 - smoothstep(0.90, 1.0, ps));
            inten += smoothstep(sz * 2.2, sz * 0.5, dd) * vis * 0.92;
        }
    } else {
        // ---------------- dot ----------------
        float s = clamp((tq - T_SW1) / (T_DOT1 - T_SW1), 0.0, 1.0);
        float tt = tq - T_SW1;
        float dotR = 0.027 + 0.085 * exp(-tt * 18.0) + 0.0028 * sin(tt * 13.0);
        float dd = length(p);
        inten += smoothstep(dotR, dotR * 0.70, dd);
        inten += exp(-max(dd - dotR, 0.0) * 30.0) * 0.34;
        // ripple ring
        float rr = 0.035 + tt * 0.24;
        inten += smoothstep(0.0075, 0.0, abs(dd - rr)) * exp(-tt * 3.2) * 0.55;
    }
    // fade to black at the very end
    float fade = 1.0 - smoothstep(T_DOT1 + 0.05, T_END - 0.06, tq);
    return clamp(inten, 0.0, 1.0) * fade;
}

float glitchBar(vec2 p, float fr, float b) {
    float by = (hash11(b * 3.7 + fr * 2.9) - 0.5) * 0.62;
    float bh = 0.004 + 0.010 * hash11(b * 1.3 + fr * 1.77);
    float bm = smoothstep(bh, bh * 0.35, abs(p.y - by));
    float cx = (hash11(b * 5.1 + fr * 0.9) - 0.5) * 0.6;
    float bw = 0.16 + 0.34 * hash11(b * 2.3 + fr * 1.3);
    float bx = smoothstep(bw, bw - 0.015, abs(p.x - cx));
    return bm * bx * 0.85;
}

void main() {
    vec2 fc = gl_FragCoord.xy;
    vec2 p = (fc - 0.5 * res) / res.y;
    float fr = floor(uTime * 12.0);
    float tq = fr / 12.0;

    float m = logoMask(p, tq);
    vec3 col = vec3(m);

    // glitch frames: single-frame RGB separation on the white shapes
    const float GF[8] = float[8](5.0, 10.0, 16.0, 21.0, 26.0, 31.0, 36.0, 41.0);
    float g = 0.0;
    float gi = 0.0;
    for (int i = 0; i < 8; i++) {
        if (abs(fr - GF[i]) < 0.5) { g = 1.0; gi = float(i); }
    }
    if (g > 0.5) {
        float dir = (mod(fr, 2.0) < 0.5) ? 1.0 : -1.0;
        float amt = hash11(fr * 1.37 + 4.2);
        float dx = (0.014 + 0.030 * amt) * dir;
        // horizontal slice tear
        float row = floor((p.y + 1.0) * 15.0);
        float sliceSh = 0.0;
        if (hash12(vec2(row, fr * 1.7 + 2.0)) > 0.62) sliceSh = (hash12(vec2(row * 3.1, fr + 9.0)) - 0.5) * 0.085 * dir;
        vec2 pS = p + vec2(sliceSh, 0.0);
        float mR = logoMask(pS - vec2(dx, 0.0), tq);
        float mG = logoMask(pS, tq);
        float mB = logoMask(pS + vec2(dx, 0.0), tq);
        col = vec3(mR, mG, mB);
        // white tracking bars, also channel split
        for (int b = 0; b < 3; b++) {
            float bb = float(b);
            float brG = glitchBar(pS, fr, bb);
            float brR = glitchBar(pS - vec2(dx * 1.4, 0.0), fr, bb);
            float brB = glitchBar(pS + vec2(dx * 1.4, 0.0), fr, bb);
            col = vec3(max(col.r, brR), max(col.g, brG), max(col.b, brB));
        }
    }

    // warm white, scanlines, grain, vignette
    col *= vec3(1.0, 0.985, 0.965);
    col *= 0.93 + 0.07 * sin(fc.y * 2.1 + fr * 1.7);
    col += (hash12(fc + fr * vec2(17.3, 9.1)) - 0.5) * 0.055;
    col *= 1.0 - 0.42 * smoothstep(0.50, 1.20, length(p * vec2(0.82, 1.0)));
    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
