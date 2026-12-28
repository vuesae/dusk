#version 330
// Dusk - post processing: radial speed blur, wide-lens focus falloff,
// chromatic aberration, overcast halation / glare, crash glitch,
// phone-camera grade, doodle conversion, grain + vignette.
out vec4 finalColor;
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;

uniform vec2 uRes;
uniform vec2 uShake;     // uv-space camera shake
uniform float uTime;
uniform float uSpeed;
uniform float uLean;
uniform float uFlash;    // lightning 0..1
uniform float uExposure; // eye adaptation 0..1
uniform float uFade;     // fade in from intro / crash recovery
uniform float uCrash;    // crash glitch amount
uniform float uBlack;    // full blackout
uniform float uDoodle;   // 0 realistic, 1 doodle
uniform float uFocus;    // edge blur strength
uniform float uZoom;     // radial speed blur strength
uniform float uGlare;    // eye flash when staring into lights
uniform float uRain;

float hash12(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
float hash11(float p) { p = fract(p * 0.1031); p *= p + 33.33; p *= p + p; return fract(p); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), f.x),
               mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), f.x), f.y);
}
float lum(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 S(vec2 uv) { return texture(texture0, clamp(uv, vec2(0.001), vec2(0.999))).rgb; }
// sample with lateral chromatic aberration baked in (R shifted out, B shifted in)
vec3 SCA(vec2 u, vec2 cad) {
    return vec3(texture(texture0, clamp(u + cad, vec2(0.001), vec2(0.999))).r,
                texture(texture0, clamp(u, vec2(0.001), vec2(0.999))).g,
                texture(texture0, clamp(u - cad, vec2(0.001), vec2(0.999))).b);
}

// ------------------------------------------------------------------ doodle
vec3 doodlePass(vec2 uv, vec2 p) {
    float aspect = uRes.x / uRes.y;
    vec3 paper = vec3(0.930, 0.905, 0.845);
    vec3 ink = vec3(0.070, 0.078, 0.105);
    float tstep = floor(uTime * 10.0);
    vec2 pot = vec2(vnoise(p * 6.0 + tstep * 1.7), vnoise(p * 6.0 + 31.0 + tstep * 2.3)) - 0.5;
    vec2 duv = uv + pot * 0.0024;
    vec3 sc = S(duv);
    vec2 px = 1.0 / uRes;
    float l0 = lum(sc);
    float lx1 = lum(S(duv + vec2(px.x * 1.7, 0.0)));
    float lx2 = lum(S(duv - vec2(px.x * 1.7, 0.0)));
    float ly1 = lum(S(duv + vec2(0.0, px.y * 1.7)));
    float ly2 = lum(S(duv - vec2(0.0, px.y * 1.7)));
    float gx = lx1 - lx2, gy = ly1 - ly2;
    float edge = sqrt(gx * gx + gy * gy);
    // daytime tone: bright sky -> 1 (paper), road / fields / trees -> dark (hatch)
    float tone = pow(clamp(l0 * 1.06, 0.0, 1.0), 1.30);

    // camera roll + horizon match the scene camera
    float roll = -uLean;
    float cr = cos(roll), sr = sin(roll);
    vec2 cv = vec2(cr * p.x + sr * p.y, -sr * p.x + cr * p.y);
    float horizonY = 0.034 + 0.010 * sin(uTime * 1.1);
    float sky = smoothstep(horizonY - 0.012, horizonY + 0.045, cv.y);

    // sky decorations: scribbled daytime cloud outlines
    float cloudInk = 0.0;
    for (int ci = 0; ci < 4; ci++) {
        float fc = float(ci);
        float cx0 = -0.78 + fc * 0.40 + 0.07 * sin(fc * 2.3 + 0.7);
        float cy = horizonY + 0.085 + 0.075 * fract(fc * 0.61 + 0.23) + 0.012 * sin(fc * 3.7 + uTime * 0.06);
        float wd = 0.30 + 0.10 * hash11(fc * 3.1 + 1.0);
        float tx = (cv.x - cx0) / wd;
        float inX = smoothstep(0.0, 0.10, tx) * smoothstep(1.0, 0.90, tx);
        float puff = 0.016 + 0.014 * abs(sin(tx * 9.0 + fc * 2.0)) + 0.006 * sin(tx * 21.0 + fc * 1.7);
        float topLine = smoothstep(0.0030, 0.0009, abs(cv.y - (cy + puff)));
        float baseLine = smoothstep(0.0030, 0.0009, abs(cv.y - cy)) * smoothstep(0.12, 0.45, tx) * smoothstep(0.88, 0.55, tx) * 0.55;
        cloudInk = max(cloudInk, (topLine + baseLine) * inX);
    }
    // a couple of quick gull marks
    for (int bi = 0; bi < 2; bi++) {
        float fb = float(bi);
        vec2 bp = vec2(0.18 - fb * 0.36, horizonY + 0.15 + fb * 0.05) + vec2(sin(uTime * 0.17 + fb) * 0.05, 0.0);
        vec2 bq = cv - bp;
        float wing = abs(bq.y - 0.010 * abs(sin(bq.x * 85.0))) ;
        cloudInk = max(cloudInk, smoothstep(0.0028, 0.0008, wing) * smoothstep(0.022, 0.012, abs(bq.x)) * 0.8);
    }
    float skyInk = clamp(cloudInk, 0.0, 1.0);

    // horizon line
    float hline = smoothstep(0.0032, 0.0008, abs(cv.y - horizonY - 0.004 * sin(cv.x * 21.0 + 1.3)));
    hline *= 1.0 - smoothstep(0.10, 0.40, tone);
    skyInk = max(skyInk, hline * 0.75);

    // hatching (3 directions) - hand-drawn strokes: thickness + breaks vary per line
    float wob = (vnoise(p * 8.0 + tstep * 0.7) - 0.5) * 1.6;
    vec2 q = p * 70.0;
    float c1 = q.x * 0.581 + q.y * 0.814 + wob;
    float c2 = q.x * 0.752 - q.y * 0.659 + wob * 1.35 + 0.23;
    float c3 = q.x * 0.968 + q.y * 0.249 + wob * 0.6 + 0.41;
    float i1 = floor(c1), i2 = floor(c2), i3 = floor(c3);
    float th1 = 0.20 + 0.10 * hash11(i1 * 7.1 + 1.0);
    float th2 = 0.18 + 0.10 * hash11(i2 * 5.3 + 2.0);
    float th3 = 0.16 + 0.09 * hash11(i3 * 3.7 + 3.0);
    float l1 = smoothstep(th1, th1 * 0.45, abs(fract(c1) - 0.5));
    float l2 = smoothstep(th2, th2 * 0.45, abs(fract(c2) - 0.5));
    float l3 = smoothstep(th3, th3 * 0.45, abs(fract(c3) - 0.5));
    // strokes fade in and out along their length like quick pen work
    l1 *= 0.45 + 0.55 * vnoise(vec2(c1 * 0.7, i1 * 2.13 + 4.0));
    l2 *= 0.45 + 0.55 * vnoise(vec2(c2 * 0.7, i2 * 1.71 + 9.0));
    l3 *= 0.45 + 0.55 * vnoise(vec2(c3 * 0.7, i3 * 2.37 + 17.0));
    float ground = 1.0 - sky;
    float d1 = smoothstep(0.72, 0.20, tone);
    float d2 = smoothstep(0.26, 0.08, tone);
    float d3 = smoothstep(0.10, 0.02, tone);
    float hmass = l1 * (0.14 + 0.86 * d1) + l2 * d2 * 0.55 + l3 * d3 * 0.40;
    hmass *= ground;
    // edge ink: sobel-ish magnitude with slight dilation for a pen feel
    float e1 = smoothstep(0.030, 0.16, edge * 2.5);
    float e2 = smoothstep(0.018, 0.10, edge);
    float edges = clamp(e1 + e2 * 0.35, 0.0, 1.0);
    float inkAmt = clamp(hmass * 0.82 + edges * 0.96, 0.0, 1.0);
    // ink bleed variation
    inkAmt *= 0.88 + 0.24 * vnoise(p * 130.0);
    // keep sky free of hatch / edges
    inkAmt = mix(inkAmt, 0.0, smoothstep(0.35, 0.9, sky));
    inkAmt = max(inkAmt, skyInk * sky);
    // paper texture
    vec3 pcol = paper * (0.965 + 0.035 * vnoise(p * 210.0));
    pcol *= 1.0 - 0.04 * smoothstep(0.55, 1.15, length(p * vec2(0.8, 1.0)));
    vec3 dcol = mix(pcol, ink, clamp(inkAmt, 0.0, 1.0));
    // soft pale ink wash where mid-tones get some shading
    float wash = (1.0 - tone) * 0.10 * ground * (1.0 - clamp(inkAmt, 0.0, 1.0));
    dcol = mix(dcol, ink, wash);
    return dcol;
}

void main() {
    vec2 uv = fragTexCoord;
    vec2 fc = uv * uRes;
    vec2 p = (fc - 0.5 * uRes) / uRes.y;
    float aspect = uRes.x / uRes.y;
    float r = length(p);

    uv += uShake;
    uv = clamp(uv, vec2(0.0005), vec2(0.9995));

    float speedK = smoothstep(8.0, 64.0, uSpeed);
    float zoomAmt = uZoom * speedK + uCrash * 1.1;

    // vanishing point of the road (slightly above centre)
    vec2 vp = vec2(0.5, 0.515);
    vec2 dirC = uv - vp;
    float rv = length(dirC * vec2(aspect, 1.0));
    float edgeW = smoothstep(0.10, 0.78, rv);
    // chromatic aberration: stronger toward the lens edges
    float ca = (0.0009 + uCrash * 0.0070 + uGlare * 0.0016 + 0.0006 * speedK) * (0.20 + r * r * 2.6);
    vec2 cad = dirC * ca;
    float zk = zoomAmt * (0.015 + 0.16 * edgeW * edgeW) + 0.006;

    // ---------------- focus falloff: sharp centre, blurred wide edges ----------
    vec3 colF = SCA(uv, cad);
    float fedge = smoothstep(0.14, 0.72, length((uv - 0.5) * vec2(aspect, 1.0) * 1.32));
    float focusAmt = clamp((uFocus + 0.26) * fedge, 0.0, 1.0);
    if (focusAmt > 0.01) {
        float rad = 0.015 * focusAmt * (0.72 + 0.58 * speedK);
        vec3 b = vec3(0.0);
        for (int i = 0; i < 12; i++) {
            float fi = float(i);
            float a = fi * 2.399963;
            float rr = rad * sqrt((fi + 0.5) / 12.0);
            b += SCA(uv + vec2(cos(a) / aspect, sin(a)) * rr, cad);
        }
        b /= 12.0;
        // extra far ring for stronger bokeh feel
        vec3 b2 = vec3(0.0);
        for (int i = 0; i < 6; i++) {
            float fi = float(i);
            float a = fi * 1.0471976 + 0.3;
            b2 += SCA(uv + vec2(cos(a) / aspect, sin(a)) * rad * 1.9, cad);
        }
        b2 /= 6.0;
        b = mix(b, b2, 0.38);
        colF = mix(colF, b, clamp(focusAmt * 0.90, 0.0, 0.95));
    }

    // ---------------- radial speed blur around the vanishing point ----------
    vec3 col = vec3(0.0);
    float wsum = 0.0;
    const int ZS = 10;
    for (int i = 0; i < ZS; i++) {
        float fi = float(i) / float(ZS - 1);
        float k = 1.0 - fi * zk;
        vec2 su = vp + dirC * k;
        float w = (i == 0) ? 1.0 : (1.0 - fi * 0.55);
        col += SCA(su, cad) * w;
        wsum += w;
    }
    col /= wsum;
    col = mix(col, colF, 0.55);   // combine radial smear + edge focus falloff

    // ---------------- overcast halation / light bloom -----------------------
    float bloomK = 0.50 + 1.15 * uGlare + 1.7 * uFlash;
    vec3 bp = vec3(0.0);
    for (int i = 0; i < 16; i++) {
        float fi = float(i);
        float a = fi * 2.399963;
        float rr = sqrt((fi + 0.5) / 16.0) * (0.085 + 0.050 * uGlare);
        vec3 c2 = S(uv + vec2(cos(a) / aspect, sin(a)) * rr);
        c2 = max(c2 - 0.60, 0.0) * 0.52;
        bp += c2 / (1.0 + fi * 0.05);
    }
    bp /= 16.0;
    // wide soft halation halo around the blown-out sky and tail lights
    vec3 halo = vec3(0.0);
    for (int i = 0; i < 12; i++) {
        float fi = float(i);
        float a = fi * 1.813799 + 0.7;
        float rr = 0.17 + 0.05 * hash11(fi + 7.0);
        vec3 c3 = S(uv + vec2(cos(a) / aspect, sin(a)) * rr);
        halo += max(c3 - 0.72, 0.0) * 0.24;
    }
    halo /= 12.0;
    // anamorphic horizontal streak on very bright sources
    vec3 st = vec3(0.0);
    for (int i = 1; i <= 10; i++) {
        float fi = float(i);
        float o = fi * 0.010 * (0.7 + uGlare);
        st += (max(S(uv + vec2(o / aspect, 0.0)) - 2.2, 0.0) + max(S(uv - vec2(o / aspect, 0.0)) - 2.2, 0.0)) * 0.04 / (1.0 + fi * 0.45);
    }
    st /= 10.0;
    col += (bp * 1.0 + halo * 0.55 + st * vec3(0.75, 0.82, 1.0) * 0.5 * clamp(uGlare, 0.0, 1.0)) * bloomK;
    // eye flash veil: washes contrast, adds a pale halo
    col = mix(col, col * 1.10 + vec3(0.32, 0.35, 0.40) * (0.35 + 0.65 * bp.r + 0.4 * st.b), clamp(uGlare * 0.30, 0.0, 0.55));

    // ---------------- lightning flash (whole frame) -----------------
    float fl = uFlash;
    float flick = 0.62 + 0.38 * vnoise(p * vec2(2.1, 4.2) + vec2(uTime * 33.0, 7.0));
    col *= 1.0 + fl * 0.9;
    col += vec3(0.50, 0.56, 0.74) * fl * flick * 0.55;

    // ---------------- rain streaks near the lens -----------------
    float rain = clamp(uRain, 0.0, 1.0);
    if (rain > 0.01) {
        for (int l = 0; l < 4; l++) {
            float fl2 = float(l);
            float sc = 2.3 + fl2 * 1.15;
            float slant = 0.42 + 0.05 * fl2;
            vec2 q = vec2(p.x * aspect + p.y * slant, p.y) * sc;
            q.x += 7.31 * fl2;
            float id = floor(q.x);
            float f = fract(q.x) - 0.5;
            float h1 = hash11(id * 1.31 + fl2 * 3.7);
            float h2 = hash11(id * 2.57 + fl2 * 9.1);
            float sp = 3.2 + h1 * 2.6;
            float y = fract(q.y * 0.11 + uTime * sp * 0.42 + h2);
            float len = 0.22 + 0.30 * h1;
            float width = 0.035 + 0.030 * h2;
            float streak = smoothstep(width, 0.0, abs(f)) * smoothstep(len, 0.0, y) * smoothstep(0.0, 0.02, y);
            float bright = 0.35 + 0.65 * h2;
            col += vec3(0.72, 0.80, 0.95) * streak * rain * bright * (0.34 + 0.35 * uFlash + 0.08 * speedK) * (1.0 - uDoodle);
        }
    }

    // ---------------- crash glitch -----------------
    if (uCrash > 0.001) {
        float fr = floor(uTime * 42.0);
        float band = floor((p.y + 1.0) * 22.0);
        float hb = hash12(vec2(band, fr));
        float off = (hash12(vec2(band * 1.7, fr + 3.0)) - 0.5) * 0.16 * uCrash;
        if (hb > 0.52) {
            vec3 g1 = S(uv + vec2(off, 0.0));
            col = mix(col, g1, 0.82 * uCrash);
        }
        // tear band
        float tear = smoothstep(0.02, 0.0, abs(fract(p.y * 3.0 + uTime * 1.7) - 0.5) - 0.01);
        col = mix(col, col * vec3(1.3, 0.94, 0.92) + 0.04, tear * uCrash * 0.4);
        col = mix(col, vec3(lum(col)) * vec3(1.25, 0.95, 0.92), uCrash * 0.45);
    }

    // ---------------- soft low-contrast phone-camera grade ------------------
    col = mix(col, vec3(lum(col)), 0.14);                       // gently desaturated
    col *= vec3(0.985, 0.995, 1.015);                           // slight cool cast
    col = col * 0.92 + vec3(0.050, 0.052, 0.055);               // lifted blacks, softer contrast
    col = mix(col, col * vec3(1.02, 1.01, 0.98), smoothstep(0.55, 1.0, lum(col))); // warm blown highlights

    // ---------------- doodle ----------------
    if (uDoodle > 0.002) {
        vec3 dcol = doodlePass(uv, p);
        col = mix(col, dcol, clamp(uDoodle, 0.0, 1.0));
    }

    // exposure + eye adaptation
    col *= uExposure;

    // grain
    float grainK = 0.036 + 0.020 * speedK + 0.05 * uFlash + 0.035 * uDoodle;
    col += (hash12(fc + fract(uTime) * vec2(431.7, 297.1)) - 0.5) * grainK * (0.35 + 0.65 * clamp(1.0 - lum(col), 0.15, 1.0));

    // vignette
    float vig = 1.0 - (0.20 + 0.26 * uFocus + 0.06 * speedK) * smoothstep(0.40, 1.16, length(p * vec2(0.84, 1.0)));
    col *= max(vig, 0.0);

    // fade / blackout
    col *= uFade;
    col = mix(col, vec3(0.0), clamp(uBlack, 0.0, 1.0));

    finalColor = vec4(max(col, 0.0), 1.0);
}
