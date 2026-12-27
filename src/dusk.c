// Dusk - a night motorcycle ride.
// C99 + raylib + GLSL 330. Everything is procedural except the cockpit overlay.
//
// Controls:  W / Up = throttle,  S / Down = brake,  A D / Left Right = steer,
//            click the round terminal button (top right) = toggle doodle world,
//            F11 = windowed/fullscreen,  ESC = quit.
//
// Build flags: see build scripts (gcc src/dusk.c ... -lraylib -lm ...).
// Runtime flags: --windowed, --capture <dir>, --capture-logo <dir>.

#include "raylib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "dusk_assets.h"

#define NCARS 16
#define TAU 6.2831853f
#define HW 5.3f
#define ROAD_LEN 1600.0f
#define LAMP_SPACING 34.0f
#define LAMP_ARM 3.30f
#define LOGO_END 4.0f

// ------------------------------------------------------------------ helpers
static unsigned int g_rng = 0x1234567u;
static float frand(void) { g_rng = g_rng * 1664525u + 1013904223u; return (float)((g_rng >> 8) & 0xFFFFFF) / 16777216.0f; }
static float frange(float a, float b) { return a + (b - a) * frand(); }
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float smoothf(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
static float expf_approx_toward(float cur, float target, float rate, float dt) { return cur + (target - cur) * (1.0f - expf(-rate * dt)); }

typedef struct { float lane, d, dir, speed, seed, prevD; } Car;

typedef struct {
    float s, px, speed;
    float lean, steer, throttle, brake;
    float wobble;
    float daze;         // wobble left after a crash
} Bike;

typedef struct {
    int active;
    float t;
    int stage;          // 0 rapid black flash, 1 hold black, 2 fade back
    float shake;        // impact shake envelope
} Crash;

// ------------------------------------------------------------- shader wiring
typedef struct { int res, time, s, px, speed, lean, steer, throttle, brake, rain, flash, exposure, crash, doodle, wobble, cars; } SceneU;
typedef struct { int res, shake, time, speed, lean, flash, exposure, fade, crash, black, doodle, focus, zoom, glare, rain; } PostU;
typedef struct { int res, shake, time, speed, lean, steer, throttle, brake, wobble, doodle, flash, exposure, fade, black, crash; } OverlayU;

static void sf(Shader sh, int loc, float v) { SetShaderValue(sh, loc, &v, SHADER_UNIFORM_FLOAT); }
static void sv2(Shader sh, int loc, float x, float y) { float v[2] = { x, y }; SetShaderValue(sh, loc, v, SHADER_UNIFORM_VEC2); }

// -------------------------------------------------------------- state (file scope keeps main readable)
static Bike g_bike;
static Car g_cars[NCARS];
static Crash g_crash;
static float g_time = 0.0f;
static int g_state = 0;            // 0 logo, 1 playing
static float g_logoTime = 0.0f;
static float g_fadeIn = 0.0f;      // gameplay fade in after the logo
static float g_stormT = -100.0f;
static float g_stormNext = 4.0f;
static float g_exposure = 1.0f;
static float g_glare = 0.0f;
static float g_rain = 0.82f;
static float g_doodle = 0.0f;      // current mix
static float g_doodleTarget = 0.0f;
static float g_btnPress = 0.0f;
static float g_thunderAt = -1.0f;
static float g_flashNow = 0.0f;
static int g_capture = 0;
static float g_btnHover = 0.0f;

// --------------------------------------------------------------- audio synth
static Sound sEngine, sRain, sThunder, sCrashSnd, sWind, sWhoosh, sPop;
static bool audioOn = false;
static int g_popArmed = 0;

static Wave makeWave(short *data, int frames, int rate) {
    Wave w; memset(&w, 0, sizeof(w));
    w.frameCount = (unsigned int)frames; w.sampleRate = rate; w.sampleSize = 16; w.channels = 1; w.data = data;
    return w;
}
static short toS16(float v) { v = clampf(v, -1.0f, 1.0f); return (short)(v * 32000.0f); }
static float aNoise(void) { return frange(-1.0f, 1.0f); }

static void initAudio(void) {
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    int rate = 22050;

    // engine: 2 s loop, 50 Hz fundamental, 100 whole cycles -> seamless
    {
        int n = rate * 2; short *d = (short *)malloc(n * sizeof(short));
        unsigned int seed = 77u;
        for (int i = 0; i < n; i++) {
            float t = (float)i / rate, tt = t * 50.0f, m = 0.0f;
            float f = tt - floorf(tt);
            m += 0.62f * sinf(TAU * tt);                       // crank
            m += 0.42f * sinf(TAU * tt * 0.5f + 0.4f);         // half order burble
            m += 0.30f * sinf(TAU * tt * 2.0f + 1.1f);
            m += 0.22f * sinf(TAU * tt * 3.0f + 2.3f);
            m += 0.16f * sinf(TAU * tt * 4.0f + 0.7f);
            m += 0.10f * sinf(TAU * tt * 6.0f + 1.9f);
            // exhaust pulse roughness
            seed = seed * 1664525u + 1013904223u;
            float nz = (float)((seed >> 8) & 0xFFFF) / 32768.0f - 1.0f;
            m += nz * (0.10f + 0.20f * smoothf(0.82f, 1.0f, f) * (1.0f - smoothf(1.0f, 1.02f, f)));
            d[i] = toS16(m * 0.36f);
        }
        sEngine = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // rain: filtered noise bed with droplets
    {
        int n = rate * 2; short *d = (short *)malloc(n * sizeof(short));
        float lp = 0.0f, lp2 = 0.0f, drop = 0.0f;
        for (int i = 0; i < n; i++) {
            float nz = aNoise();
            lp += 0.35f * (nz - lp);
            lp2 += 0.04f * (nz - lp2);
            if (frand() < 0.0016f) drop = frange(0.4f, 1.0f);
            drop *= 0.9965f;
            float v = lp * 0.20f + lp2 * 0.55f + drop * sinf((float)i * 0.11f) * 0.12f;
            // crossfade ends to hide the loop seam
            float k = (float)i / n; float w = (k < 0.02f) ? k / 0.02f : (k > 0.98f ? (1.0f - k) / 0.02f : 1.0f);
            d[i] = toS16(v * 0.55f * (0.4f + 0.6f * w));
        }
        sRain = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // thunder: 3.6 s rolling rumble
    {
        int n = (int)(rate * 3.6f); short *d = (short *)malloc(n * sizeof(short));
        float lp = 0.0f, lp2 = 0.0f;
        for (int i = 0; i < n; i++) {
            float t = (float)i / rate;
            float nz = aNoise();
            lp += 0.05f * (nz - lp); lp2 += 0.02f * (nz - lp2);
            float e = expf(-t * 1.25f) * (0.45f + 0.55f * (0.5f + 0.5f * sinf(t * 17.0f + sinf(t * 5.0f))));
            e += 0.85f * expf(-powf((t - 0.35f) / 0.16f, 2.0f));
            e += 0.45f * expf(-powf((t - 1.05f) / 0.35f, 2.0f));
            float crack = (t < 0.25f) ? lp * 2.2f * expf(-t * 9.0f) : 0.0f;
            float v = (lp * 2.6f + lp2 * 5.5f + crack) * e * 1.9f;
            d[i] = toS16(v);
        }
        sThunder = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // crash: metal crunch + sub thud, 1.0 s
    {
        int n = rate; short *d = (short *)malloc(n * sizeof(short));
        float hp = 0.0f, lp = 0.0f;
        for (int i = 0; i < n; i++) {
            float t = (float)i / rate;
            float nz = aNoise();
            lp += 0.25f * (nz - lp);
            hp = nz - lp;
            float e = expf(-t * 7.5f);
            float thud = sinf(TAU * (48.0f - t * 16.0f) * t) * expf(-t * 6.0f) * 0.85f;
            float ring = sinf(TAU * 1730.0f * t) * expf(-t * 16.0f) * 0.20f + sinf(TAU * 2480.0f * t) * expf(-t * 20.0f) * 0.14f;
            d[i] = toS16((hp * 0.55f + lp * 0.5f) * e + thud + ring);
        }
        sCrashSnd = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // wind / road rush: 2 s looped band-limited noise with slow gusts
    {
        int n = rate * 2, xf = rate * 15 / 100;
        float *b = (float *)malloc((n + xf) * sizeof(float));
        short *d = (short *)malloc(n * sizeof(short));
        float lp = 0.0f, lp2 = 0.0f;
        for (int i = 0; i < n + xf; i++) {
            float t = (float)i / rate;
            float nz = aNoise();
            lp += 0.075f * (nz - lp);
            lp2 += 0.30f * (nz - lp2);
            float gust = 0.62f + 0.24f * sinf(TAU * t / 2.0f + 0.6f) + 0.14f * sinf(TAU * t * 1.5f + 1.9f);
            b[i] = (lp * 1.15f + lp2 * 0.30f) * gust;
        }
        for (int i = 0; i < n; i++) {
            float v = b[i];
            if (i < xf) { float w = (float)i / xf; v = b[i] * w + b[n + i] * (1.0f - w); }
            d[i] = toS16(v * 0.85f);
        }
        free(b);
        sWind = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // car pass-by: short doppler-ish air whoosh, 0.8 s
    {
        int n = (int)(rate * 0.8f); short *d = (short *)malloc(n * sizeof(short));
        float lp = 0.0f, hp = 0.0f;
        for (int i = 0; i < n; i++) {
            float t = (float)i / rate;
            float nz = aNoise();
            float rise = smoothf(0.0f, 0.10f, t);
            float env = rise * expf(-(t > 0.10f ? (t - 0.10f) : 0.0f) * 5.2f);
            lp += (0.04f + 0.30f * env) * (nz - lp);
            hp = nz - lp;
            float body = lp * 2.4f * env + hp * 0.28f * env * env;
            d[i] = toS16(body * 1.15f);
        }
        sWhoosh = LoadSoundFromWave(makeWave(d, n, rate));
    }
    // exhaust pop on throttle chop: thump + crackle, 0.30 s
    {
        int n = (int)(rate * 0.30f); short *d = (short *)malloc(n * sizeof(short));
        float lp = 0.0f;
        for (int i = 0; i < n; i++) {
            float t = (float)i / rate;
            float nz = aNoise();
            lp += 0.45f * (nz - lp);
            float hp = nz - lp;
            float p1 = expf(-t * 46.0f);
            float p2 = (t > 0.045f) ? expf(-(t - 0.045f) * 38.0f) * 0.55f : 0.0f;
            float thud = sinf(TAU * 74.0f * t) * expf(-t * 34.0f) * 0.80f;
            float crack = hp * (p1 + p2) * 0.75f + lp * (p1 * 0.6f + p2 * 0.35f);
            d[i] = toS16(thud + crack);
        }
        sPop = LoadSoundFromWave(makeWave(d, n, rate));
    }
    audioOn = true;
}

// ------------------------------------------------------------------ gameplay
static float laneOffsetFor(const Car *c) { return sinf(g_time * 0.6f + c->seed * 17.0f) * 0.16f; }

static float pickCarD(int dir, float minD, float maxD) {
    for (int tries = 0; tries < 12; tries++) {
        float d = frange(minD, maxD);
        int ok = 1;
        for (int i = 0; i < NCARS; i++) {
            if (g_cars[i].dir == dir && fabsf(g_cars[i].d - d) < 16.0f) { ok = 0; break; }
        }
        if (ok) return d;
    }
    return frange(minD, maxD);
}

static void spawnCar(Car *c) {
    float r = frand();
    c->dir = (r < 0.60f) ? 0.0f : 1.0f;
    c->seed = frand();
    if (c->dir < 0.5f) {
        c->lane = (frand() < 0.5f) ? -1.6f : -3.95f;
        c->speed = frange(23.0f, 31.0f);
        c->d = pickCarD(0.0f, 95.0f, 250.0f);
    } else {
        c->lane = (frand() < 0.45f) ? 1.6f : 3.95f;
        c->speed = frange(19.0f, 28.0f);
        c->d = pickCarD(1.0f, 55.0f, 240.0f);
    }
    c->prevD = c->d;
}

static void resetWorld(void) {
    memset(&g_bike, 0, sizeof(g_bike));
    g_bike.s = 240.0f; g_bike.px = 1.6f; g_bike.speed = 22.0f; g_bike.throttle = 0.25f; g_bike.wobble = 0.0f;
    memset(&g_crash, 0, sizeof(g_crash));
    g_popArmed = 0;
    for (int i = 0; i < NCARS; i++) spawnCar(&g_cars[i]);
}

static void sortCarsFarToNear(void) {
    for (int i = 1; i < NCARS; i++) {
        Car key = g_cars[i]; int j = i - 1;
        while (j >= 0 && g_cars[j].d < key.d) { g_cars[j + 1] = g_cars[j]; j--; }
        g_cars[j + 1] = key;
    }
}

static void triggerCrash(void) {
    if (g_crash.active) return;
    g_crash.active = 1; g_crash.t = 0.0f; g_crash.stage = 0; g_crash.shake = 1.0f;
    g_bike.daze = 1.0f;
    if (audioOn) { StopSound(sCrashSnd); PlaySound(sCrashSnd); }
}

static void respawnAfterCrash(void) {
    g_bike.px = (frand() < 0.5f) ? 1.6f : 3.95f;
    g_bike.speed = 16.0f; g_bike.lean = 0.0f; g_bike.steer = 0.0f; g_bike.throttle = 0.3f; g_bike.brake = 0.0f;
    for (int i = 0; i < NCARS; i++) {
        if (g_cars[i].d < 55.0f) {
            g_cars[i].seed = frand();
            g_cars[i].dir = (frand() < 0.6f) ? 0.0f : 1.0f;
            if (g_cars[i].dir < 0.5f) { g_cars[i].lane = (frand() < 0.5f) ? -1.6f : -3.95f; g_cars[i].speed = frange(23.0f, 31.0f); g_cars[i].d = pickCarD(0.0f, 110.0f, 250.0f); }
            else { g_cars[i].lane = (frand() < 0.45f) ? 1.6f : 3.95f; g_cars[i].speed = frange(19.0f, 28.0f); g_cars[i].d = pickCarD(1.0f, 75.0f, 240.0f); }
            g_cars[i].prevD = g_cars[i].d;
        }
    }
}

static float stormFlash(float t) {
    float dt = t - g_stormT;
    if (dt < 0.0f || dt > 2.5f) return 0.0f;
    float f = expf(-dt * 15.0f);
    if (dt > 0.12f) f += 0.85f * expf(-(dt - 0.12f) * 9.0f);
    if (dt > 0.31f) f += 0.50f * expf(-(dt - 0.31f) * 6.0f);
    f *= 0.82f + 0.18f * sinf(dt * 110.0f + 1.7f);
    return clampf(f, 0.0f, 1.0f);
}

static void updateGameplay(float dt) {
    Bike *b = &g_bike;
    float crashT = g_crash.active ? g_crash.t : -1.0f;
    int controls = g_crash.active ? (g_crash.stage == 2 && g_crash.t > 0.55f) : 1;

    // ---------- input ----------
    float thIn = 0.0f, brIn = 0.0f, stIn = 0.0f;
    if (controls) {
        if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) thIn = 1.0f;
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_SPACE)) brIn = 1.0f;
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) stIn += 1.0f;
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) stIn -= 1.0f;
    }
    b->throttle = expf_approx_toward(b->throttle, thIn, 9.0f, dt);
    b->brake = expf_approx_toward(b->brake, brIn, 12.0f, dt);
    b->steer = expf_approx_toward(b->steer, stIn, 5.0f, dt);

    // ---------- exhaust pop on throttle chop ----------
    if (audioOn && !g_capture && !g_crash.active) {
        if (b->throttle > 0.72f) g_popArmed = 1;
        else if (g_popArmed && b->throttle < 0.36f) {
            g_popArmed = 0;
            if (b->speed > 14.0f) {
                StopSound(sPop);
                SetSoundPitch(sPop, frange(0.9f, 1.12f));
                SetSoundVolume(sPop, clampf(0.35f + 0.4f * b->speed / 60.0f, 0.3f, 0.85f));
                PlaySound(sPop);
            }
        }
    }

    // ---------- longitudinal ----------
    float offroad = smoothf(HW - 0.95f, HW - 0.45f, fabsf(b->speed > 0.0f ? b->px : b->px));
    if (g_crash.active) {
        // bike is down: heavy braking, no power
        b->speed += (-26.0f - 0.02f * b->speed) * dt;
    } else {
        float accel = b->throttle * 13.5f * clampf(1.0f - b->speed / 66.0f, 0.0f, 1.2f);
        float decel = b->brake * 21.0f + 0.30f + 0.011f * b->speed + offroad * 7.0f;
        b->speed += (accel - decel) * dt;
    }
    if (b->speed < 0.0f) b->speed = 0.0f;
    if (b->speed > 66.0f) b->speed = 66.0f;

    // ---------- lateral ----------
    if (!g_crash.active) {
        float lat = b->steer * clampf(b->speed * 0.105f, 0.0f, 6.6f);
        b->px += lat * dt;
        if (b->px < -5.35f) { b->px = -5.35f; b->speed *= 0.985f; }
        if (b->px > 5.35f) { b->px = 5.35f; b->speed *= 0.985f; }
        float leanT = -b->steer * clampf(b->speed / 42.0f, 0.0f, 1.0f) * 0.44f;
        b->lean = expf_approx_toward(b->lean, leanT, 4.2f, dt);
    } else {
        b->lean = expf_approx_toward(b->lean, 1.15f * (b->steer >= 0.0f ? 1.0f : -1.0f) * expf(-g_crash.t * 2.2f), 6.0f, dt);
    }

    b->s += b->speed * dt;
    if (b->s > 100000.0f) b->s -= 100000.0f;

    // ---------- wobble ----------
    b->daze = expf_approx_toward(b->daze, 0.0f, 0.9f, dt);
    float offW = offroad * clampf(b->speed / 30.0f, 0.0f, 1.0f);
    float engW = 0.05f + 0.10f * b->throttle * clampf(b->speed / 50.0f, 0.0f, 1.0f);
    float highW = smoothf(58.0f, 66.0f, b->speed) * 0.22f;       // rear getting light at top speed
    float tgt = offW * 0.85f + engW * 0.35f + highW + b->daze * 0.55f;
    b->wobble = expf_approx_toward(b->wobble, clampf(tgt, 0.0f, 0.9f), 6.0f, dt);
    if (g_crash.active) b->wobble = 1.0f;

    // ---------- traffic ----------
    for (int i = 0; i < NCARS; i++) {
        Car *c = &g_cars[i];
        c->d += (c->dir > 0.5f ? (b->speed - c->speed) : -(b->speed + c->speed)) * dt;
        if (c->prevD > 0.3f && c->d <= 0.3f && audioOn && !g_capture) {
            // a car just went past the bike: whoosh, louder the closer the lane
            float lat = fabsf(c->lane + laneOffsetFor(c) - b->px);
            if (lat < 4.2f) {
                float rel = (c->dir > 0.5f) ? fabsf(b->speed - c->speed) : (b->speed + c->speed);
                float vol = clampf(1.0f - lat / 4.6f, 0.0f, 1.0f) * clampf(0.5f + rel / 130.0f, 0.35f, 1.0f) * 0.85f;
                StopSound(sWhoosh);
                SetSoundPitch(sWhoosh, clampf(0.75f + rel / 120.0f, 0.7f, 1.7f));
                SetSoundVolume(sWhoosh, vol * 0.9f);
                PlaySound(sWhoosh);
            }
        }
        c->prevD = c->d;
        if (c->d > 260.0f || c->d < -5.0f) spawnCar(c);
    }
    sortCarsFarToNear();

    // ---------- collision ----------
    if (!g_crash.active) {
        for (int i = 0; i < NCARS; i++) {
            Car *c = &g_cars[i];
            if (c->d < -0.5f || c->d > 4.5f) continue;
            if (fabsf(c->lane + laneOffsetFor(c) - b->px) < 1.02f) { triggerCrash(); break; }
        }
    }
    // ---------- crash timeline ----------
    if (g_crash.active) {
        g_crash.t += dt;
        float t = g_crash.t;
        if (g_crash.stage == 0 && t > 0.62f) { g_crash.stage = 1; g_crash.t = 0.0f; respawnAfterCrash(); }
        else if (g_crash.stage == 1 && t > 0.34f) { g_crash.stage = 2; g_crash.t = 0.0f; }
        else if (g_crash.stage == 2 && t > 1.15f) { g_crash.active = 0; g_crash.stage = 0; g_crash.t = 0.0f; }
    }
    g_crash.shake = expf_approx_toward(g_crash.shake, 0.0f, 4.5f, dt);

    // ---------- storm ----------
    if (g_time > g_stormNext) {
        g_stormT = g_time;
        g_stormNext = g_time + frange(4.5f, 10.5f);
        g_thunderAt = g_time + frange(0.25f, 0.85f);
    }
    float fl = stormFlash(g_time);
    if (g_capture) fl = 0.0f;
    if (fl > 0.02f) g_exposure -= fl * dt * 5.2f;                       // eyes stop down
    g_exposure += (1.0f - g_exposure) * (1.0f - expf(-1.15f * dt));      // slow recovery
    g_exposure = clampf(g_exposure, 0.24f, 1.0f);

    // ---------- thunder sound (delayed) ----------
    if (audioOn && g_thunderAt > 0.0f && g_time > g_thunderAt) {
        SetSoundPitch(sThunder, frange(0.85f, 1.15f));
        SetSoundVolume(sThunder, frange(0.55f, 0.95f));
        PlaySound(sThunder);
        g_thunderAt = -1.0f;
    }
    g_flashNow = fl;

    // ---------- eye flash when staring into lights ----------
    float glareT = 0.0f;
    float yaw = b->steer * 0.042f;
    for (int i = 0; i < NCARS; i++) {
        Car *c = &g_cars[i];
        if (c->dir > 0.5f) {
            // leading car tail lights are dim; only count them when very close
            if (c->d > 2.0f && c->d < 30.0f) {
                float ax = (c->lane - b->px) / c->d - yaw;
                glareT += 0.20f * expf(-powf((ax - 0.0f) / 0.10f, 2.0f)) * (1.0f - c->d / 32.0f);
            }
            continue;
        }
        if (c->d < 4.0f || c->d > 120.0f) continue;
        for (int s2 = -1; s2 <= 1; s2 += 2) {
            float lx = c->lane + (float)s2 * 0.60f - b->px;
            float ax = lx / c->d - yaw;
            float ay = (0.66f - 1.20f) / c->d + 0.048f;
            float q = (ax * ax) / (0.085f * 0.085f) + (ay * ay) / (0.10f * 0.10f);
            glareT += expf(-q) * (1.0f - c->d / 125.0f);
        }
    }
    // street lamp luminaires (same layout as the scene shader)
    for (int side = 0; side < 2; side++) {
        float sgn = side == 0 ? 1.0f : -1.0f;
        float phase = side == 0 ? 0.0f : LAMP_SPACING * 0.5f;
        float base = floorf((b->s + phase) / LAMP_SPACING) * LAMP_SPACING;
        for (int k = 0; k < 3; k++) {
            float dl = base + (float)k * LAMP_SPACING - b->s;
            if (dl < 3.0f || dl > 70.0f) continue;
            float ax = (sgn * LAMP_ARM - b->px) / dl - yaw;
            float ay = 8.3f / dl + 0.048f;
            float q = (ax * ax) / (0.10f * 0.10f) + (ay * ay) / (0.16f * 0.16f);
            glareT += 0.85f * expf(-q) * (1.0f - dl / 80.0f);
        }
    }
    glareT = clampf(glareT, 0.0f, 1.6f);
    float gr = (glareT > g_glare) ? 14.0f : 2.6f;
    g_glare = expf_approx_toward(g_glare, glareT, gr, dt);

    // ---------- doodle toggle animation ----------
    g_doodle += (g_doodleTarget - g_doodle) * (1.0f - expf(-7.5f * dt));
    if (fabsf(g_doodle - g_doodleTarget) < 0.002f) g_doodle = g_doodleTarget;
    g_btnPress = expf_approx_toward(g_btnPress, 0.0f, 10.0f, dt);

    // ---------- audio levels ----------
    if (audioOn) {
        if (!IsSoundPlaying(sEngine)) PlaySound(sEngine);      // manual looping (raylib 5.x)
        if (!IsSoundPlaying(sRain)) PlaySound(sRain);
        if (!IsSoundPlaying(sWind)) PlaySound(sWind);
        float spd = clampf(b->speed / 66.0f, 0.0f, 1.0f);
        SetSoundPitch(sWind, 0.78f + 0.42f * spd);
        SetSoundVolume(sWind, 0.05f + 0.42f * spd * spd + 0.10f * spd * g_rain);
        float rpm = 0.55f + (b->speed / 66.0f) * 2.05f + b->throttle * 0.12f;
        if (g_crash.active) rpm = 0.42f;
        SetSoundPitch(sEngine, clampf(rpm, 0.4f, 3.1f));
        SetSoundVolume(sEngine, 0.20f + 0.30f * b->throttle + 0.10f * clampf(b->speed / 60.0f, 0.0f, 1.0f));
        SetSoundVolume(sRain, 0.34f * g_rain + 0.28f * clampf(b->speed / 60.0f, 0.0f, 1.0f) * g_rain);
    }
    (void)crashT;
}

static void saveShot(const char *path) {
    Image im = LoadImageFromScreen();
    bool ok = ExportImage(im, path);
    UnloadImage(im);
    fprintf(stderr, "dusk: shot %s -> %s\n", path, ok ? "ok" : "FAILED");
}

// ------------------------------------------------------------------- drawing
static float computeShake(float t, float speed, float wobble, float crashAmt, float crashShake) {
    float sk = smoothf(5.0f, 60.0f, speed);
    float amp = 0.00055f * sk + 0.0055f * wobble + 0.016f * crashShake + 0.004f * crashAmt;
    return amp;
}

static void renderScene(Shader shScene, SceneU *su, RenderTexture2D rt, float W, float H) {
    Bike *b = &g_bike;
    float cars[NCARS][4];
    for (int i = 0; i < NCARS; i++) {
        cars[i][0] = g_cars[i].lane + laneOffsetFor(&g_cars[i]);
        cars[i][1] = g_cars[i].d;
        cars[i][2] = g_cars[i].dir;
        cars[i][3] = g_cars[i].seed;
    }
    sv2(shScene, su->res, W, H);
    sf(shScene, su->time, g_time);
    sf(shScene, su->s, b->s);
    sf(shScene, su->px, b->px);
    sf(shScene, su->speed, b->speed);
    sf(shScene, su->lean, b->lean);
    sf(shScene, su->steer, b->steer);
    sf(shScene, su->throttle, b->throttle);
    sf(shScene, su->brake, b->brake);
    sf(shScene, su->rain, g_rain);
    sf(shScene, su->flash, g_flashNow);
    sf(shScene, su->exposure, g_exposure);
    float crashAmt = (g_crash.active && g_crash.stage != 1) ? (g_crash.stage == 0 ? 1.0f : 0.4f) : 0.0f;
    sf(shScene, su->crash, crashAmt);
    sf(shScene, su->doodle, g_doodle);
    sf(shScene, su->wobble, b->wobble);
    SetShaderValueV(shScene, su->cars, cars, SHADER_UNIFORM_VEC4, NCARS);

    BeginTextureMode(rt);
    ClearBackground(BLACK);
    BeginShaderMode(shScene);
    DrawRectangle(0, 0, (int)W, (int)H, WHITE);
    EndShaderMode();
    EndTextureMode();
}

static void drawFrame(Shader shPost, PostU *pu, Shader shOverlay, OverlayU *ou, Texture2D atlas, RenderTexture2D rt,
                      float W, float H, float dt) {
    Bike *b = &g_bike;
    // ---------- post uniforms ----------
    float fade = 1.0f, black = 0.0f, crashAmt = 0.0f;
    if (g_state == 0) return;
    fade = g_fadeIn;
    if (g_crash.active) {
        float t = g_crash.t;
        if (g_crash.stage == 0) {
            // rapid strobing black screen right after impact
            float ph = fmodf(t, 0.075f);
            black = (ph < 0.046f) ? 1.0f : 0.0f;
            crashAmt = clampf(1.0f - t * 0.55f, 0.35f, 1.0f);
            fade = 1.0f;
        } else if (g_crash.stage == 1) {
            black = 1.0f; crashAmt = 0.0f; fade = 1.0f;
        } else {
            float s = clampf(t / 1.15f, 0.0f, 1.0f);
            fade = s * s * (3.0f - 2.0f * s);
            black = 0.0f;
            crashAmt = clampf(1.0f - t * 2.6f, 0.0f, 0.6f);
        }
    }
    float speedK = smoothf(8.0f, 64.0f, b->speed);
    float shakeAmp = computeShake(g_time, b->speed, b->wobble, crashAmt, g_crash.shake);
    float shx = (sinf(g_time * 71.3f) + 0.55f * sinf(g_time * 43.1f + 1.2f)) * shakeAmp;
    float shy = (cosf(g_time * 67.7f) + 0.55f * sinf(g_time * 39.3f + 0.4f)) * shakeAmp;

    sv2(shPost, pu->res, W, H);
    sv2(shPost, pu->shake, shx, shy);
    sf(shPost, pu->time, g_time);
    sf(shPost, pu->speed, b->speed);
    sf(shPost, pu->lean, b->lean);
    sf(shPost, pu->flash, g_flashNow);
    sf(shPost, pu->exposure, g_exposure);
    sf(shPost, pu->fade, fade);
    sf(shPost, pu->crash, crashAmt);
    sf(shPost, pu->black, black);
    sf(shPost, pu->doodle, g_doodle);
    sf(shPost, pu->focus, 0.42f + 0.25f * speedK + 0.30f * crashAmt + 0.35f * clampf(g_glare * 0.6f, 0.0f, 1.0f));
    sf(shPost, pu->zoom, 0.85f);
    sf(shPost, pu->glare, g_glare);
    sf(shPost, pu->rain, g_rain);

    // ---------- overlay uniforms ----------
    sv2(shOverlay, ou->res, W, H);
    sv2(shOverlay, ou->shake, shx * 1.15f, shy * 1.15f);
    sf(shOverlay, ou->time, g_time);
    sf(shOverlay, ou->speed, b->speed);
    sf(shOverlay, ou->lean, b->lean);
    sf(shOverlay, ou->steer, b->steer);
    sf(shOverlay, ou->throttle, b->throttle);
    sf(shOverlay, ou->brake, b->brake);
    sf(shOverlay, ou->wobble, b->wobble);
    sf(shOverlay, ou->doodle, g_doodle);
    sf(shOverlay, ou->flash, g_flashNow);
    sf(shOverlay, ou->exposure, g_exposure);
    sf(shOverlay, ou->fade, fade);
    sf(shOverlay, ou->black, black);
    sf(shOverlay, ou->crash, crashAmt + g_crash.shake * 0.6f);

    // ---------- post pass ----------
    BeginShaderMode(shPost);
    DrawTextureRec(rt.texture, (Rectangle){ 0.0f, 0.0f, W, -H }, (Vector2){ 0.0f, 0.0f }, WHITE);
    EndShaderMode();

    // ---------- cockpit overlay ----------
    BeginShaderMode(shOverlay);
    DrawTexturePro(atlas, (Rectangle){ 0.0f, 0.0f, (float)atlas.width, (float)atlas.height },
                   (Rectangle){ 0.0f, 0.0f, W, H }, (Vector2){ 0.0f, 0.0f }, 0.0f, WHITE);
    EndShaderMode();

    // ---------- terminal button (the only UI element) ----------
    if (!g_capture) {
        float sc = H / 1080.0f;
        float R = 23.0f * sc + 1.0f;
        Vector2 c = { W - 52.0f * sc, 52.0f * sc };
        Vector2 m = GetMousePosition();
        int hov = CheckCollisionPointCircle(m, c, R * 1.35f);
        g_btnHover = expf_approx_toward(g_btnHover, hov ? 1.0f : 0.0f, 12.0f, dt);
        float active = g_doodleTarget > 0.5f ? 1.0f : 0.0f;
        unsigned char aBg = (unsigned char)(120 + 70 * g_btnHover + 30 * active);
        DrawCircleV(c, R, (Color){ 8, 10, 14, aBg });
        Color ink = (Color){ (unsigned char)(225 + 20 * g_btnHover), (unsigned char)(230 + 18 * g_btnHover), (unsigned char)(240), (unsigned char)(200 + 40 * g_btnHover) };
        DrawRing(c, R - 2.0f * sc - 0.5f, R + 0.5f, 0.0f, 360.0f, 48, ink);
        DrawRing(c, R - 6.5f * sc, R - 5.5f * sc, 0.0f, 360.0f, 40, (Color){ 225, 230, 240, (unsigned char)(55 + 45 * g_btnHover) });
        // terminal prompt glyph ">_"
        float u = R * 0.40f - 0.5f;
        float th = 2.4f * sc + 0.6f;
        Vector2 a1 = { c.x - u * 0.95f, c.y - u * 0.62f };
        Vector2 a2 = { c.x - u * 0.15f, c.y - u * 0.02f };
        Vector2 a3 = { c.x - u * 0.95f, c.y + u * 0.58f };
        DrawLineEx(a1, a2, th, ink);
        DrawLineEx(a2, a3, th, ink);
        DrawLineEx((Vector2){ c.x + u * 0.02f, c.y + u * 0.62f }, (Vector2){ c.x + u * 0.95f, c.y + u * 0.62f }, th, ink);
        if (fmodf(g_time, 1.1f) < 0.55f) DrawRectangleRec((Rectangle){ c.x + u * 0.18f, c.y + u * 0.30f, u * 0.62f, th * 0.9f }, (Color){ 225, 230, 240, 170 });
    }
}

// --------------------------------------------------------------------- main
int main(int argc, char **argv) {
    const char *capDir = NULL; const char *logoDir = NULL; int windowed = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--capture") && i + 1 < argc) { capDir = argv[++i]; g_capture = 1; }
        else if (!strcmp(argv[i], "--capture-logo") && i + 1 < argc) { logoDir = argv[++i]; g_capture = 1; }
        else if (!strcmp(argv[i], "--windowed")) windowed = 1;
    }
    int isCapture = (capDir != NULL || logoDir != NULL);

    if (isCapture) {
        int cw = getenv("DUSK_CAP_W") ? atoi(getenv("DUSK_CAP_W")) : 1600;
        int ch = getenv("DUSK_CAP_H") ? atoi(getenv("DUSK_CAP_H")) : 900;
        if (cw < 320) cw = 320; if (ch < 180) ch = 180;
        InitWindow(cw, ch, "Dusk");
    } else if (windowed) {
        SetConfigFlags(FLAG_VSYNC_HINT);
        InitWindow(1280, 720, "Dusk");
    } else {
        SetConfigFlags(FLAG_VSYNC_HINT | FLAG_FULLSCREEN_MODE);
        InitWindow(1920, 1080, "Dusk");
    }
    if (!IsWindowReady()) { fprintf(stderr, "dusk: window init failed\n"); return 1; }
    SetExitKey(KEY_ESCAPE);
    SetTraceLogLevel(LOG_WARNING);

    // ---------- shaders ----------
    Shader shScene = LoadShaderFromMemory(0, DUSK_SCENE_FRAG);
    Shader shPost = LoadShaderFromMemory(0, DUSK_POST_FRAG);
    Shader shOverlay = LoadShaderFromMemory(0, DUSK_OVERLAY_FRAG);
    Shader shLogo = LoadShaderFromMemory(0, DUSK_LOGO_FRAG);
    if (shScene.id == 0 || shPost.id == 0 || shOverlay.id == 0 || shLogo.id == 0) {
        fprintf(stderr, "dusk: shader compile failed (scene=%d post=%d overlay=%d logo=%d)\n", shScene.id, shPost.id, shOverlay.id, shLogo.id);
        return 2;
    }
    SceneU su = { 0 };
    su.res = GetShaderLocation(shScene, "res"); su.time = GetShaderLocation(shScene, "uTime");
    su.s = GetShaderLocation(shScene, "uS"); su.px = GetShaderLocation(shScene, "uPx");
    su.speed = GetShaderLocation(shScene, "uSpeed"); su.lean = GetShaderLocation(shScene, "uLean");
    su.steer = GetShaderLocation(shScene, "uSteer"); su.throttle = GetShaderLocation(shScene, "uThrottle");
    su.brake = GetShaderLocation(shScene, "uBrake"); su.rain = GetShaderLocation(shScene, "uRain");
    su.flash = GetShaderLocation(shScene, "uFlash"); su.exposure = GetShaderLocation(shScene, "uExposure");
    su.crash = GetShaderLocation(shScene, "uCrash"); su.doodle = GetShaderLocation(shScene, "uDoodle");
    su.wobble = GetShaderLocation(shScene, "uWobble"); su.cars = GetShaderLocation(shScene, "uCars");

    PostU pu;
    pu.res = GetShaderLocation(shPost, "uRes"); pu.shake = GetShaderLocation(shPost, "uShake");
    pu.time = GetShaderLocation(shPost, "uTime"); pu.speed = GetShaderLocation(shPost, "uSpeed");
    pu.lean = GetShaderLocation(shPost, "uLean"); pu.flash = GetShaderLocation(shPost, "uFlash");
    pu.exposure = GetShaderLocation(shPost, "uExposure"); pu.fade = GetShaderLocation(shPost, "uFade");
    pu.crash = GetShaderLocation(shPost, "uCrash"); pu.black = GetShaderLocation(shPost, "uBlack");
    pu.doodle = GetShaderLocation(shPost, "uDoodle"); pu.focus = GetShaderLocation(shPost, "uFocus");
    pu.zoom = GetShaderLocation(shPost, "uZoom"); pu.glare = GetShaderLocation(shPost, "uGlare");
    pu.rain = GetShaderLocation(shPost, "uRain");

    OverlayU ou;
    ou.res = GetShaderLocation(shOverlay, "uRes"); ou.shake = GetShaderLocation(shOverlay, "uShake");
    ou.time = GetShaderLocation(shOverlay, "uTime"); ou.speed = GetShaderLocation(shOverlay, "uSpeed");
    ou.lean = GetShaderLocation(shOverlay, "uLean"); ou.steer = GetShaderLocation(shOverlay, "uSteer");
    ou.throttle = GetShaderLocation(shOverlay, "uThrottle"); ou.brake = GetShaderLocation(shOverlay, "uBrake");
    ou.wobble = GetShaderLocation(shOverlay, "uWobble"); ou.doodle = GetShaderLocation(shOverlay, "uDoodle");
    ou.flash = GetShaderLocation(shOverlay, "uFlash"); ou.exposure = GetShaderLocation(shOverlay, "uExposure");
    ou.fade = GetShaderLocation(shOverlay, "uFade"); ou.black = GetShaderLocation(shOverlay, "uBlack");
    ou.crash = GetShaderLocation(shOverlay, "uCrash");

    int uLogoRes = GetShaderLocation(shLogo, "res");
    int uLogoTime = GetShaderLocation(shLogo, "uTime");

    // same name in post & overlay: bind texture unit explicitly
    SetShaderValue(shPost, GetShaderLocation(shPost, "texture0"), (int[]){ 0 }, SHADER_UNIFORM_INT);
    SetShaderValue(shOverlay, GetShaderLocation(shOverlay, "texture0"), (int[]){ 0 }, SHADER_UNIFORM_INT);

    // ---------- cockpit atlas ----------
    Image img = LoadImageFromMemory(".png", DUSK_ATLAS_PNG, (int)DUSK_ATLAS_PNG_LEN);
    if (img.data == NULL) { fprintf(stderr, "dusk: atlas decode failed\n"); return 3; }
    Texture2D atlas = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&atlas);
    SetTextureFilter(atlas, TEXTURE_FILTER_TRILINEAR);

    int W = GetScreenWidth(), H = GetScreenHeight();
    RenderTexture2D rt = LoadRenderTexture(W, H);
    SetTextureFilter(rt.texture, TEXTURE_FILTER_POINT);

    g_rng = (unsigned int)(time(NULL)) ^ 0x9E3779B9u;

    // ---------- logo capture mode: dump frames of the intro ----------
    // The logo shader is a pure function of uTime, so each sample can be
    // rendered directly instead of running the intro in real time.
    if (logoDir != NULL) {
        float samples[] = { 0.25f, 0.50f, 0.90f, 1.50f, 1.75f, 2.00f, 2.25f, 2.55f, 3.00f, 3.55f };
        int ns = (int)(sizeof(samples) / sizeof(samples[0]));
        for (int si = 0; si < ns; si++) {
            if (WindowShouldClose()) break;
            BeginDrawing();
            ClearBackground(BLACK);
            sf(shLogo, uLogoTime, samples[si]);
            sv2(shLogo, uLogoRes, (float)W, (float)H);
            BeginShaderMode(shLogo);
            DrawRectangle(0, 0, W, H, WHITE);
            EndShaderMode();
            char path[512]; snprintf(path, sizeof(path), "%s/logo_%02d_t%.2f.png", logoDir, si, samples[si]);
            saveShot(path);
            EndDrawing();
        }
        CloseWindow();
        return 0;
    }

    // ---------- gameplay capture mode: two deterministic hero shots ----------
    if (capDir != NULL) {
        g_state = 1; g_fadeIn = 1.0f; g_time = 0.0f;
        resetWorld();
        g_bike.s = 247.0f; g_bike.px = 0.62f; g_bike.speed = 46.0f; g_bike.throttle = 0.86f; g_bike.brake = 0.0f;
        g_bike.steer = -0.30f; g_bike.lean = 0.125f; g_bike.wobble = 0.04f;
        float cars[NCARS][4] = {
            { -1.6f, 17.0f, 0, 0 }, { -3.95f, 38.0f, 0, 0 }, { -1.6f, 63.0f, 0, 0 }, { -3.95f, 96.0f, 0, 0 },
            { 3.95f, 24.0f, 1, 0 }, { 3.95f, 52.0f, 1, 0 }, { 1.6f, 44.0f, 1, 0 }, { 3.95f, 112.0f, 1, 0 },
            { -1.6f, 148.0f, 0, 0 }, { 1.6f, 176.0f, 1, 0 }, { -3.95f, 208.0f, 0, 0 }, { -1.6f, 236.0f, 0, 0 },
            { 3.95f, 250.0f, 1, 0 }, { -3.95f, 120.0f, 0, 0 }, { 1.6f, 92.0f, 1, 0 }, { -1.6f, 255.0f, 0, 0 },
        };
        for (int i = 0; i < NCARS; i++) {
            g_cars[i].lane = cars[i][0]; g_cars[i].d = cars[i][1]; g_cars[i].dir = cars[i][2];
            g_cars[i].speed = 24.0f; g_cars[i].seed = 0.31f + 0.07f * i;
        }
        sortCarsFarToNear();
        g_stormNext = 1e9f; g_exposure = 1.0f; g_glare = 0.10f; g_rain = 0.85f;
        g_doodleTarget = 0.0f; g_doodle = 0.0f; g_time = 0.0f;

        float t = 0.0f; float shot1 = 1.0f, shot2 = 2.2f; int done1 = 0;
        while (!WindowShouldClose()) {
            float dt = GetFrameTime(); t += dt; g_time += dt;
            if (getenv("DUSK_DEBUG")) fprintf(stderr, "dusk: frame t=%.2f dt=%.2f\n", t, dt);
            if (!done1) {
                if (t >= shot1) {
                    char path[512]; snprintf(path, sizeof(path), "%s/dusk-realistic.png", capDir);
                    g_doodle = 0.0f;
                    BeginDrawing(); ClearBackground(BLACK);
                    renderScene(shScene, &su, rt, (float)W, (float)H);
                    drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, 0.016f);
                    saveShot(path);
                    EndDrawing();
                    done1 = 1;
                    g_doodleTarget = 1.0f;
                } else {
                    BeginDrawing(); ClearBackground(BLACK);
                    renderScene(shScene, &su, rt, (float)W, (float)H);
                    drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, 0.016f);
                    EndDrawing();
                }
            } else {
                if (t >= shot2) {
                    char path[512]; snprintf(path, sizeof(path), "%s/dusk-doodle.png", capDir);
                    g_doodle = 1.0f;
                    BeginDrawing(); ClearBackground(BLACK);
                    renderScene(shScene, &su, rt, (float)W, (float)H);
                    drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, 0.016f);
                    saveShot(path);
                    EndDrawing();
                    break;
                }
                g_doodle += (g_doodleTarget - g_doodle) * (1.0f - expf(-7.5f * dt));
                BeginDrawing(); ClearBackground(BLACK);
                renderScene(shScene, &su, rt, (float)W, (float)H);
                drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, dt);
                EndDrawing();
            }
        }
        CloseWindow();
        return 0;
    }

    // ---------- normal game ----------
    initAudio();
    SetTargetFPS(60);
    resetWorld();
    g_state = 0; g_logoTime = 0.0f; g_fadeIn = 0.0f;
    g_stormNext = LOGO_END + 3.5f;

    bool paused = false;
    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.05f) dt = 0.05f;
        if (dt <= 0.0f) dt = 1.0f / 60.0f;
        g_time += dt;

        if (IsKeyPressed(KEY_F11)) { ToggleFullscreen(); W = GetScreenWidth(); H = GetScreenHeight(); UnloadRenderTexture(rt); rt = LoadRenderTexture(W, H); SetTextureFilter(rt.texture, TEXTURE_FILTER_POINT); }
        (void)paused;

        if (g_state == 0) {
            g_logoTime += dt;
            if (g_logoTime >= LOGO_END) {
                g_state = 1; g_fadeIn = 0.0f; g_time = 0.0f; g_stormNext = 3.2f;
                resetWorld();
            }
        } else {
            if (g_fadeIn < 1.0f) { g_fadeIn = clampf(g_fadeIn + dt / 0.7f, 0.0f, 1.0f); }
            updateGameplay(dt);
            // terminal button click
            float sc = H / 1080.0f; float R = 23.0f * sc + 1.0f;
            Vector2 c = { W - 52.0f * sc, 52.0f * sc };
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointCircle(GetMousePosition(), c, R * 1.35f)) {
                g_doodleTarget = (g_doodleTarget > 0.5f) ? 0.0f : 1.0f;
                g_btnPress = 1.0f;
            }
        }

        BeginDrawing();
        ClearBackground(BLACK);
        if (g_state == 0) {
            sv2(shLogo, uLogoRes, (float)W, (float)H);
            sf(shLogo, uLogoTime, g_logoTime);
            BeginShaderMode(shLogo);
            DrawRectangle(0, 0, W, H, WHITE);
            EndShaderMode();
        } else {
            renderScene(shScene, &su, rt, (float)W, (float)H);
            drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, dt);
        }
        EndDrawing();
    }

    if (audioOn) { UnloadSound(sEngine); UnloadSound(sRain); UnloadSound(sThunder); UnloadSound(sCrashSnd); CloseAudioDevice(); }
    UnloadTexture(atlas); UnloadRenderTexture(rt);
    UnloadShader(shScene); UnloadShader(shPost); UnloadShader(shOverlay); UnloadShader(shLogo);
    CloseWindow();
    return 0;
}
