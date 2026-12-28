// Dusk - a procedural motorcycle ride with 24-hour time of day.
// C99 + raylib + GLSL 330. Everything is procedural except the cockpit overlay.
//
// Controls:  W / Up = throttle,  S / Down = brake,  A D / Left Right = steer,
//            click the round terminal button (top right) = toggle doodle world,
//            bottom-left settings tab = graphics quality, motion blur,
//            time of day (24h slider), weather,
//            F11 = windowed/fullscreen,  ESC = quit.
//
// Build flags: see build scripts (gcc src/dusk.c ... -lraylib -lm ...).
// Runtime flags: --windowed, --capture <dir>, --capture-logo <dir>.

#include "raylib.h"
void rlDrawRenderBatchActive(void); // rlgl: flush pending draw batch before screen capture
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
typedef struct { int res, time, s, px, speed, lean, steer, throttle, brake, rain, flash, exposure, crash, doodle, wobble, cars, hour, quality, motion, wind; } SceneU;
typedef struct { int res, shake, time, speed, lean, flash, exposure, fade, crash, black, doodle, focus, zoom, glare, rain, hour, quality, motion; } PostU;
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
static float g_exposure = 1.0f;
static float g_glare = 0.0f;
static float g_rain = 0.0f;
static float g_rainTarget = 0.0f;  // 0 clear, 1 rain (settings weather)
static float g_hour = 13.0f;       // 0..24 time of day
static int g_quality = 2;          // 0 low, 1 medium, 2 high
static float g_motion = 1.0f;      // whole-screen motion blur scale 0..1.5
static float g_wind = 0.65f;       // tree wind strength
static float g_doodle = 0.0f;      // current mix
static float g_doodleTarget = 0.0f;
static float g_btnPress = 0.0f;
static float g_flashNow = 0.0f;
static int g_capture = 0;
static int g_captureUI = 0;
static float g_btnHover = 0.0f;
static int g_settingsOpen = 0;
static float g_settingsAnim = 0.0f;
static int g_settingsTab = 0;      // 0 graphics, 1 world
static int g_settingsDrag = -1;    // 0 motion slider, 1 hour slider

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

    // ---------- exposure (overcast day: steady) ----------
    g_exposure = 1.0f;
    g_flashNow = 0.0f;

    // ---------- eye flash when staring into lights ----------
    float glareT = 0.0f;
    float yaw = b->steer * 0.042f;
    for (int i = 0; i < NCARS; i++) {
        Car *c = &g_cars[i];
        if (c->dir > 0.5f) {
            // leading car tail lights glow softly in daylight
            if (c->d > 2.0f && c->d < 34.0f) {
                float ax = (c->lane - b->px) / c->d - yaw;
                glareT += 0.26f * expf(-powf((ax - 0.0f) / 0.10f, 2.0f)) * (1.0f - c->d / 36.0f);
            }
            continue;
        }
        if (c->d < 4.0f || c->d > 120.0f) continue;
        for (int s2 = -1; s2 <= 1; s2 += 2) {
            float lx = c->lane + (float)s2 * 0.60f - b->px;
            float ax = lx / c->d - yaw;
            float ay = (0.66f - 1.20f) / c->d + 0.028f;
            float q = (ax * ax) / (0.085f * 0.085f) + (ay * ay) / (0.10f * 0.10f);
            glareT += 0.32f * expf(-q) * (1.0f - c->d / 125.0f);
        }
    }
    glareT = clampf(glareT, 0.0f, 1.2f);
    float gr = (glareT > g_glare) ? 10.0f : 2.6f;
    g_glare = expf_approx_toward(g_glare, glareT, gr, dt);

    // ---------- doodle toggle animation ----------
    g_doodle += (g_doodleTarget - g_doodle) * (1.0f - expf(-7.5f * dt));
    if (fabsf(g_doodle - g_doodleTarget) < 0.002f) g_doodle = g_doodleTarget;
    g_btnPress = expf_approx_toward(g_btnPress, 0.0f, 10.0f, dt);

    // ---------- weather (rain ramps smoothly) ----------
    g_rain = expf_approx_toward(g_rain, g_rainTarget, 1.1f, dt);
    if (fabsf(g_rain - g_rainTarget) < 0.002f) g_rain = g_rainTarget;

    // ---------- audio levels ----------
    if (audioOn) {
        float atten = 1.0f - 0.55f * g_settingsAnim;
        if (!IsSoundPlaying(sEngine)) PlaySound(sEngine);      // manual looping (raylib 5.x)
        if (!IsSoundPlaying(sWind)) PlaySound(sWind);
        float spd = clampf(b->speed / 66.0f, 0.0f, 1.0f);
        SetSoundPitch(sWind, 0.78f + 0.42f * spd);
        SetSoundVolume(sWind, (0.05f + 0.42f * spd * spd) * atten);
        float rpm = 0.55f + (b->speed / 66.0f) * 2.05f + b->throttle * 0.12f;
        if (g_crash.active) rpm = 0.42f;
        SetSoundPitch(sEngine, clampf(rpm, 0.4f, 3.1f));
        SetSoundVolume(sEngine, (0.20f + 0.30f * b->throttle + 0.10f * clampf(b->speed / 60.0f, 0.0f, 1.0f)) * atten);
        if (g_rain > 0.03f && !g_capture) {
            if (!IsSoundPlaying(sRain)) PlaySound(sRain);
            SetSoundVolume(sRain, 0.24f * g_rain * atten);
        } else if (IsSoundPlaying(sRain) && g_rain <= 0.03f) {
            StopSound(sRain);
        }
    }
    (void)crashT;
}

static void saveShot(const char *path) {
    rlDrawRenderBatchActive(); // flush pending screen-space draws (UI) before reading the framebuffer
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
    sf(shScene, su->hour, g_hour);
    sf(shScene, su->quality, (float)g_quality);
    sf(shScene, su->motion, g_motion);
    sf(shScene, su->wind, g_wind);
    SetShaderValueV(shScene, su->cars, cars, SHADER_UNIFORM_VEC4, NCARS);

    BeginTextureMode(rt);
    ClearBackground(BLACK);
    BeginShaderMode(shScene);
    DrawRectangle(0, 0, (int)W, (int)H, WHITE);
    EndShaderMode();
    EndTextureMode();
}

// ------------------------------------------------------------------ settings UI
#define UIPI 3.14159265f
typedef struct { float s, pw, ph, px, py, railW, cx, cy, cw, rowH, firstRow; } UILayout;

static UILayout uiLayout(float W, float H) {
    UILayout L;
    L.s = H / 1080.0f;
    L.pw = 0.80f * W; if (L.pw > 1560.0f * L.s) L.pw = 1560.0f * L.s;
    L.ph = 0.82f * H; if (L.ph > 900.0f * L.s) L.ph = 900.0f * L.s;
    L.px = (W - L.pw) * 0.5f + (1.0f - g_settingsAnim) * 0.06f * W;
    L.py = (H - L.ph) * 0.5f;
    L.railW = L.pw * 0.26f;
    L.cx = L.px + L.railW + 72.0f * L.s;
    L.cy = L.py + 92.0f * L.s;
    L.cw = L.pw - L.railW - 144.0f * L.s;
    L.rowH = 118.0f * L.s;
    L.firstRow = L.py + 210.0f * L.s;
    return L;
}
static float uiRowY(UILayout L, int row) { return L.firstRow + row * L.rowH; }
static float uiCtrlW(UILayout L) { return L.cw * 0.54f; }
static float uiCtrlX(UILayout L) { return L.px + L.pw - 72.0f * L.s - uiCtrlW(L); }
static Rectangle uiPillRect(UILayout L, int row, int idx, int n) {
    float w = uiCtrlW(L) / (float)n;
    return (Rectangle){ uiCtrlX(L) + idx * w, uiRowY(L, row) - 8.0f * L.s, w - 8.0f * L.s, 46.0f * L.s };
}
static float uiSliderX0(UILayout L) { return uiCtrlX(L) + 6.0f * L.s; }
static float uiSliderW(UILayout L) { return uiCtrlW(L) - 104.0f * L.s; }
static Rectangle uiSliderHit(UILayout L, int row) {
    float y = uiRowY(L, row) + 22.0f * L.s;
    return (Rectangle){ uiSliderX0(L) - 16.0f * L.s, y - 26.0f * L.s, uiSliderW(L) + 32.0f * L.s, 52.0f * L.s };
}
static Rectangle uiTabRect(UILayout L, int i) {
    return (Rectangle){ L.px + 24.0f * L.s, L.py + 132.0f * L.s + i * 78.0f * L.s, L.railW - 48.0f * L.s, 62.0f * L.s };
}
static Rectangle uiCloseRect(UILayout L) {
    return (Rectangle){ L.px + L.pw - 80.0f * L.s, L.py + 30.0f * L.s, 48.0f * L.s, 48.0f * L.s };
}
static Rectangle uiBottomTabRect(float W, float H) {
    float s = H / 1080.0f;
    return (Rectangle){ 26.0f * s, H - 76.0f * s, 186.0f * s, 50.0f * s };
}

static void updateSettings(float W, float H, float dt) {
    g_settingsAnim = expf_approx_toward(g_settingsAnim, g_settingsOpen ? 1.0f : 0.0f, 11.0f, dt);
    float tgt = g_settingsOpen ? 1.0f : 0.0f;
    if (fabsf(g_settingsAnim - tgt) < 0.002f) g_settingsAnim = tgt;
    Vector2 m = GetMousePosition();
    int press = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (press && CheckCollisionPointRec(m, uiBottomTabRect(W, H))) {
        g_settingsOpen = !g_settingsOpen;
        if (g_settingsOpen) g_settingsTab = 0;
        g_settingsDrag = -1;
        return;
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) g_settingsDrag = -1;
    if (g_settingsAnim < 0.55f) return;
    UILayout L = uiLayout(W, H);
    if (press) {
        if (CheckCollisionPointRec(m, uiCloseRect(L))) { g_settingsOpen = 0; g_settingsDrag = -1; return; }
        if (!CheckCollisionPointRec(m, (Rectangle){ L.px, L.py, L.pw, L.ph })) { g_settingsOpen = 0; g_settingsDrag = -1; return; }
        for (int i = 0; i < 2; i++) if (CheckCollisionPointRec(m, uiTabRect(L, i))) g_settingsTab = i;
        if (g_settingsTab == 0) {
            for (int i = 0; i < 3; i++) if (CheckCollisionPointRec(m, uiPillRect(L, 0, i, 3))) g_quality = i;
            if (CheckCollisionPointRec(m, uiSliderHit(L, 1))) g_settingsDrag = 0;
        } else {
            if (CheckCollisionPointRec(m, uiSliderHit(L, 0))) g_settingsDrag = 1;
            for (int i = 0; i < 2; i++) if (CheckCollisionPointRec(m, uiPillRect(L, 1, i, 2))) g_rainTarget = (float)i;
        }
    }
    if (g_settingsDrag == 0) {
        float v = clampf((m.x - uiSliderX0(L)) / uiSliderW(L), 0.0f, 1.0f);
        g_motion = v * 1.5f;
    } else if (g_settingsDrag == 1) {
        float v = clampf((m.x - uiSliderX0(L)) / uiSliderW(L), 0.0f, 1.0f);
        g_hour = floorf(v * 96.0f + 0.5f) * 0.25f;
        if (g_hour > 23.75f) g_hour = 23.75f;
    }
}

static void uiGearIcon(Vector2 c, float r, Color col) {
    DrawRing(c, r * 0.40f, r * 0.66f, 0.0f, 360.0f, 24, col);
    for (int i = 0; i < 8; i++) {
        float a = i * (UIPI * 0.25f) + 0.2f;
        float dx = cosf(a), dy = sinf(a);
        DrawLineEx((Vector2){ c.x + dx * r * 0.60f, c.y + dy * r * 0.60f },
                   (Vector2){ c.x + dx * r * 1.02f, c.y + dy * r * 1.02f }, r * 0.34f, col);
    }
}

static void uiPill(UILayout L, Rectangle r, const char *txt, int sel, float a) {
    Font f = GetFontDefault();
    int hov = CheckCollisionPointRec(GetMousePosition(), r);
    if (sel) DrawRectangleRounded(r, 0.46f, 12, (Color){ 226, 210, 176, (unsigned char)(246 * a) });
    else DrawRectangleRounded(r, 0.46f, 12, (Color){ hov ? 40 : 27, hov ? 47 : 32, hov ? 62 : 45, (unsigned char)(234 * a) });
    if (!sel) DrawRectangleRoundedLinesEx(r, 0.46f, 12, 1.2f, (Color){ 226, 208, 172, (unsigned char)((hov ? 120 : 46) * a) });
    Color tc = sel ? (Color){ 20, 24, 34, (unsigned char)(255 * a) }
                   : (hov ? (Color){ 236, 222, 194, (unsigned char)(255 * a) } : (Color){ 168, 178, 196, (unsigned char)(232 * a) });
    float fs = 21.0f * L.s;
    float tw = MeasureTextEx(f, txt, fs, 1.0f).x;
    DrawTextEx(f, txt, (Vector2){ r.x + (r.width - tw) * 0.5f, r.y + (r.height - fs) * 0.5f - 1.0f * L.s }, fs, 1.0f, tc);
}

static void uiRowLabel(UILayout L, int row, const char *title, const char *sub, float a) {
    Font f = GetFontDefault();
    float y = uiRowY(L, row);
    DrawTextEx(f, title, (Vector2){ L.cx, y - 2.0f * L.s }, 26.0f * L.s, 1.0f, (Color){ 232, 221, 198, (unsigned char)(250 * a) });
    DrawTextEx(f, sub, (Vector2){ L.cx, y + 34.0f * L.s }, 16.5f * L.s, 0.6f, (Color){ 132, 144, 166, (unsigned char)(215 * a) });
}

static void uiSlider(UILayout L, int row, float t, const char *valTxt, float a) {
    Font f = GetFontDefault();
    float x0 = uiSliderX0(L), w = uiSliderW(L);
    float y = uiRowY(L, row) + 22.0f * L.s;
    Color beige = { 236, 222, 194, (unsigned char)(255 * a) };
    DrawRectangleRounded((Rectangle){ x0, y - 3.0f * L.s, w, 6.0f * L.s }, 1.0f, 8, (Color){ 56, 64, 82, (unsigned char)(235 * a) });
    float fw = w * clampf(t, 0.0f, 1.0f);
    if (fw > 1.0f) DrawRectangleRounded((Rectangle){ x0, y - 3.0f * L.s, fw, 6.0f * L.s }, 1.0f, 8, (Color){ 214, 178, 108, (unsigned char)(245 * a) });
    DrawCircleV((Vector2){ x0 + fw, y }, 11.0f * L.s, beige);
    DrawRing((Vector2){ x0 + fw, y }, 12.5f * L.s, 14.5f * L.s, 0.0f, 360.0f, 28, (Color){ 214, 178, 108, (unsigned char)(205 * a) });
    DrawTextEx(f, valTxt, (Vector2){ x0 + w + 26.0f * L.s, y - 12.0f * L.s }, 22.0f * L.s, 1.0f, beige);
}

static void drawSettingsUI(float W, float H) {
    if (g_capture && !g_captureUI) return;
    float s = H / 1080.0f;
    Font f = GetFontDefault();
    Vector2 m = GetMousePosition();

    // ---- bottom-left settings tab ----
    {
        Rectangle bt = uiBottomTabRect(W, H);
        int bh = CheckCollisionPointRec(m, bt);
        int openK = g_settingsOpen ? 1 : 0;
        DrawRectangleRounded(bt, 0.5f, 12, (Color){ 9, 12, 18, (unsigned char)(116 + 70 * bh + 24 * openK) });
        DrawRectangleRoundedLinesEx(bt, 0.5f, 12, 1.5f, (Color){ 226, 208, 172, (unsigned char)(82 + 108 * bh + 40 * openK) });
        Color tcol = { 232, 221, 198, (unsigned char)(208 + 40 * bh) };
        uiGearIcon((Vector2){ bt.x + 27.0f * s, bt.y + 24.0f * s }, 8.5f * s, tcol);
        DrawTextEx(f, "SETTINGS", (Vector2){ bt.x + 47.0f * s, bt.y + 14.0f * s }, 19.0f * s, 1.6f, tcol);
    }

    if (g_settingsAnim <= 0.002f) return;
    float a = clampf(g_settingsAnim, 0.0f, 1.0f);
    DrawRectangle(0, 0, (int)W, (int)H, (Color){ 4, 6, 11, (unsigned char)(156 * a) });
    UILayout L = uiLayout(W, H);
    Color beige = { 236, 222, 194, (unsigned char)(255 * a) };
    Color dim = { 148, 158, 178, (unsigned char)(225 * a) };
    Color gold = { 214, 178, 108, (unsigned char)(255 * a) };

    DrawRectangleRounded((Rectangle){ L.px, L.py + 8.0f * s, L.pw, L.ph }, 0.025f, 16, (Color){ 0, 0, 0, (unsigned char)(80 * a) });
    DrawRectangleRounded((Rectangle){ L.px, L.py, L.pw, L.ph }, 0.025f, 16, (Color){ 14, 18, 27, (unsigned char)(246 * a) });
    DrawRectangleRoundedLinesEx((Rectangle){ L.px, L.py, L.pw, L.ph }, 0.025f, 16, 1.2f, (Color){ 226, 208, 172, (unsigned char)(34 * a) });
    // left rail
    DrawRectangleRounded((Rectangle){ L.px, L.py, L.railW, L.ph }, 0.025f, 16, (Color){ 9, 12, 19, (unsigned char)(252 * a) });
    DrawTextEx(f, "SETTINGS", (Vector2){ L.px + 42.0f * s, L.py + 42.0f * s }, 30.0f * s, 3.2f, beige);
    DrawRectangleRec((Rectangle){ L.px + 44.0f * s, L.py + 88.0f * s, 68.0f * s, 3.0f * s }, gold);

    const char *tabs[2] = { "Graphics", "World" };
    for (int i = 0; i < 2; i++) {
        Rectangle tr = uiTabRect(L, i);
        int active = (g_settingsTab == i);
        int hov = CheckCollisionPointRec(m, tr);
        if (active) {
            DrawRectangleRounded(tr, 0.28f, 10, (Color){ 33, 39, 55, (unsigned char)(225 * a) });
            DrawRectangleRec((Rectangle){ tr.x, tr.y + 10.0f * s, 4.0f * s, tr.height - 20.0f * s }, gold);
        } else if (hov) {
            DrawRectangleRounded(tr, 0.28f, 10, (Color){ 22, 27, 40, (unsigned char)(170 * a) });
        }
        Color ic = active ? gold : dim;
        if (i == 0) uiGearIcon((Vector2){ tr.x + 32.0f * s, tr.y + tr.height * 0.5f }, 8.5f * s, ic);
        else {
            Vector2 c = { tr.x + 32.0f * s, tr.y + tr.height * 0.5f };
            DrawRing(c, 7.5f * s, 9.5f * s, 0.0f, 360.0f, 28, ic);
            DrawLineEx(c, (Vector2){ c.x, c.y - 5.2f * s }, 2.2f * s, ic);
            DrawLineEx(c, (Vector2){ c.x + 3.6f * s, c.y + 1.8f * s }, 2.2f * s, ic);
        }
        DrawTextEx(f, tabs[i], (Vector2){ tr.x + 56.0f * s, tr.y + 17.0f * s }, 22.0f * s, 1.0f, (active || hov) ? beige : dim);
    }

    const char *title = g_settingsTab == 0 ? "Graphics" : "World";
    DrawTextEx(f, title, (Vector2){ L.cx, L.cy - 22.0f * s }, 34.0f * s, 2.0f, beige);
    DrawRectangleRec((Rectangle){ L.cx, L.cy + 34.0f * s, L.cw, 1.5f * s }, (Color){ 212, 192, 152, (unsigned char)(42 * a) });

    if (g_settingsTab == 0) {
        uiRowLabel(L, 0, "Graphics Quality", "Effects detail and draw distance", a);
        const char *qnames[3] = { "Low", "Medium", "High" };
        for (int i = 0; i < 3; i++) uiPill(L, uiPillRect(L, 0, i, 3), qnames[i], g_quality == i, a);
        uiRowLabel(L, 1, "Motion Blur", "Whole-screen camera blur", a);
        char mb[32]; snprintf(mb, sizeof(mb), "%d%%", (int)lroundf(g_motion * 100.0f));
        uiSlider(L, 1, g_motion / 1.5f, mb, a);
    } else {
        uiRowLabel(L, 0, "Time of Day", "24-hour day and night cycle", a);
        int hh = (int)floorf(g_hour), mm = (int)floorf((g_hour - hh) * 60.0f + 0.5f);
        if (mm >= 60) { mm = 0; hh = (hh + 1) % 24; }
        char tb[16]; snprintf(tb, sizeof(tb), "%02d:%02d", hh, mm);
        uiSlider(L, 0, g_hour / 24.0f, tb, a);
        // hour ticks
        for (int i = 0; i <= 4; i++) {
            float tx = uiSliderX0(L) + uiSliderW(L) * (i * 0.25f);
            float ty = uiRowY(L, 0) + 40.0f * s;
            DrawRectangleRec((Rectangle){ tx - 1.0f * s, ty, 2.0f * s, 6.0f * s }, (Color){ 130, 142, 164, (unsigned char)(140 * a) });
            char lb[8]; snprintf(lb, sizeof(lb), "%02d", i * 6);
            float lw = MeasureTextEx(f, lb, 14.0f * s, 0.5f).x;
            DrawTextEx(f, lb, (Vector2){ tx - lw * 0.5f, ty + 10.0f * s }, 14.0f * s, 0.5f, (Color){ 132, 144, 166, (unsigned char)(200 * a) });
        }
        uiRowLabel(L, 1, "Weather", "Rain, wet road and water on the lens", a);
        uiPill(L, uiPillRect(L, 1, 0, 2), "Clear", g_rainTarget < 0.5f, a);
        uiPill(L, uiPillRect(L, 1, 1, 2), "Rain", g_rainTarget >= 0.5f, a);
    }

    // close X
    Vector2 xc = { L.px + L.pw - 56.0f * s, L.py + 54.0f * s };
    int xh = CheckCollisionPointRec(m, uiCloseRect(L));
    if (xh) DrawCircleV(xc, 20.0f * s, (Color){ 38, 44, 58, (unsigned char)(200 * a) });
    Color xcol = xh ? beige : dim;
    DrawLineEx((Vector2){ xc.x - 9.0f * s, xc.y - 9.0f * s }, (Vector2){ xc.x + 9.0f * s, xc.y + 9.0f * s }, 2.4f * s, xcol);
    DrawLineEx((Vector2){ xc.x + 9.0f * s, xc.y - 9.0f * s }, (Vector2){ xc.x - 9.0f * s, xc.y + 9.0f * s }, 2.4f * s, xcol);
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
    sf(shPost, pu->hour, g_hour);
    sf(shPost, pu->quality, (float)g_quality);
    sf(shPost, pu->motion, g_motion);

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

    // ---------- bottom-left settings tab + panel ----------
    drawSettingsUI(W, H);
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
    su.hour = GetShaderLocation(shScene, "uHour"); su.quality = GetShaderLocation(shScene, "uQuality");
    su.motion = GetShaderLocation(shScene, "uMotion"); su.wind = GetShaderLocation(shScene, "uWind");

    PostU pu;
    pu.res = GetShaderLocation(shPost, "uRes"); pu.shake = GetShaderLocation(shPost, "uShake");
    pu.time = GetShaderLocation(shPost, "uTime"); pu.speed = GetShaderLocation(shPost, "uSpeed");
    pu.lean = GetShaderLocation(shPost, "uLean"); pu.flash = GetShaderLocation(shPost, "uFlash");
    pu.exposure = GetShaderLocation(shPost, "uExposure"); pu.fade = GetShaderLocation(shPost, "uFade");
    pu.crash = GetShaderLocation(shPost, "uCrash"); pu.black = GetShaderLocation(shPost, "uBlack");
    pu.doodle = GetShaderLocation(shPost, "uDoodle"); pu.focus = GetShaderLocation(shPost, "uFocus");
    pu.zoom = GetShaderLocation(shPost, "uZoom"); pu.glare = GetShaderLocation(shPost, "uGlare");
    pu.rain = GetShaderLocation(shPost, "uRain");
    pu.hour = GetShaderLocation(shPost, "uHour"); pu.quality = GetShaderLocation(shPost, "uQuality");
    pu.motion = GetShaderLocation(shPost, "uMotion");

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
        g_bike.s = 280.0f; g_bike.px = 2.0f; g_bike.speed = 46.0f; g_bike.throttle = 0.86f; g_bike.brake = 0.0f;
        g_bike.steer = 0.04f; g_bike.lean = 0.015f; g_bike.wobble = 0.03f;
        float cars[NCARS][4] = {
            { 1.6f, 14.0f, 1, 0.70f }, { 1.6f, 38.0f, 1, 0.24f }, { 3.95f, 112.0f, 1, 0.45f }, { 1.6f, 175.0f, 1, 0.82f },
            { -1.6f, 95.0f, 0, 0.33f }, { -3.95f, 145.0f, 0, 0.55f }, { -1.6f, 200.0f, 0, 0.20f }, { -3.95f, 230.0f, 0, 0.70f },
            { 3.95f, 205.0f, 1, 0.90f }, { 1.6f, 235.0f, 1, 0.60f }, { -1.6f, 240.0f, 0, 0.50f }, { 3.95f, 242.0f, 1, 0.10f },
            { -3.95f, 245.0f, 0, 0.40f }, { 1.6f, 248.0f, 1, 0.75f }, { -1.6f, 250.0f, 0, 0.30f }, { 3.95f, 252.0f, 1, 0.65f },
        };
        for (int i = 0; i < NCARS; i++) {
            g_cars[i].lane = cars[i][0]; g_cars[i].d = cars[i][1]; g_cars[i].dir = cars[i][2];
            g_cars[i].speed = 24.0f; g_cars[i].seed = cars[i][3];
        }
        sortCarsFarToNear();
        g_exposure = 1.0f; g_glare = 0.08f; g_rain = 0.0f; g_rainTarget = 0.0f;
        g_doodleTarget = 0.0f; g_doodle = 0.0f; g_time = 0.0f;
        g_hour = 13.0f; g_quality = 2; g_motion = 1.0f; g_wind = 0.65f;

        int extra = getenv("DUSK_CAP_EXTRA") ? 1 : 0;
        const char *names[6] = { "dusk-realistic.png", "dusk-doodle.png", "dusk-night.png", "dusk-rain.png", "dusk-settings.png", "dusk-settings-world.png" };
        int nshots = extra ? 6 : 2;
        for (int shot = 0; shot < nshots && !WindowShouldClose(); shot++) {
            float dt = 0.016f;
            g_time = 1.0f + shot * 1.0f;
            if (shot == 0) {
                g_doodle = 0.0f; g_doodleTarget = 0.0f; g_hour = 13.0f; g_rain = 0.0f; g_rainTarget = 0.0f;
                g_settingsOpen = 0; g_settingsAnim = 0.0f; g_captureUI = 0;
            } else if (shot == 1) {
                g_doodle = 1.0f; g_doodleTarget = 1.0f;
            } else if (shot == 2) {
                g_doodle = 0.0f; g_doodleTarget = 0.0f; g_hour = 22.0f; g_rain = 0.0f; g_rainTarget = 0.0f;
            } else if (shot == 3) {
                g_doodle = 0.0f; g_doodleTarget = 0.0f; g_hour = 14.0f; g_rain = 1.0f; g_rainTarget = 1.0f;
            } else if (shot == 4) {
                g_doodle = 0.0f; g_doodleTarget = 0.0f; g_hour = 13.0f; g_rain = 0.0f; g_rainTarget = 0.0f;
                g_settingsOpen = 1; g_settingsAnim = 1.0f; g_captureUI = 1; g_settingsTab = 0;
            } else if (shot == 5) {
                g_doodle = 0.0f; g_doodleTarget = 0.0f; g_hour = 18.6f; g_rain = 0.0f; g_rainTarget = 0.0f;
                g_settingsOpen = 1; g_settingsAnim = 1.0f; g_captureUI = 1; g_settingsTab = 1;
            }
            BeginDrawing(); ClearBackground(BLACK);
            renderScene(shScene, &su, rt, (float)W, (float)H);
            drawFrame(shPost, &pu, shOverlay, &ou, atlas, rt, (float)W, (float)H, dt);
            char path[512]; snprintf(path, sizeof(path), "%s/%s", capDir, names[shot]);
            saveShot(path);
            EndDrawing();
        }
        CloseWindow();
        return 0;
    }

    // ---------- normal game ----------
    initAudio();
    SetTargetFPS(60);
    resetWorld();
    g_state = 0; g_logoTime = 0.0f; g_fadeIn = 0.0f;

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
                g_state = 1; g_fadeIn = 0.0f; g_time = 0.0f;
                resetWorld();
            }
        } else {
            if (g_fadeIn < 1.0f) { g_fadeIn = clampf(g_fadeIn + dt / 0.7f, 0.0f, 1.0f); }
            updateSettings((float)W, (float)H, dt);
            if (!g_settingsOpen) {
                updateGameplay(dt);
                // terminal button click
                float sc = H / 1080.0f; float R = 23.0f * sc + 1.0f;
                Vector2 c = { W - 52.0f * sc, 52.0f * sc };
                if (g_settingsAnim < 0.2f && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointCircle(GetMousePosition(), c, R * 1.35f)) {
                    g_doodleTarget = (g_doodleTarget > 0.5f) ? 0.0f : 1.0f;
                    g_btnPress = 1.0f;
                }
            } else if (audioOn) {
                // settings panel is open: board is paused, fade the looped beds down
                float att = 1.0f - 0.55f * g_settingsAnim;
                SetSoundVolume(sEngine, 0.22f * att);
                SetSoundVolume(sWind, 0.12f * att);
                if (g_rain > 0.03f) SetSoundVolume(sRain, 0.10f * g_rain * att);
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
