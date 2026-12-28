#version 330
// Dusk - cockpit overlay (drawn over the post-processed scene).
// Atlas texture0: left half realistic cockpit, right half doodle cockpit.
// Handles bike vibration, lean roll, throttle wrist twist, brake hand,
// doodle crossfade with boiling lines, flash / exposure / blackout.
out vec4 finalColor;
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;

uniform vec2 uRes;
uniform vec2 uShake;      // uv-space camera shake (post space: y-up)
uniform float uTime;
uniform float uSpeed;
uniform float uLean;
uniform float uSteer;
uniform float uThrottle;
uniform float uBrake;
uniform float uWobble;
uniform float uDoodle;
uniform float uFlash;
uniform float uExposure;
uniform float uFade;
uniform float uBlack;
uniform float uCrash;

vec2 rot2(vec2 v, float a) { float c = cos(a), s = sin(a); return vec2(c * v.x - s * v.y, s * v.x + c * v.y); }

void main() {
    const float ASP = 1.751; // atlas half aspect (1280 x 731)
    vec2 src = fragTexCoord;       // top-left origin cockpit uv
    vec2 uv0 = fragTexCoord;

    // camera shake (uShake is defined in y-up post space)
    src += vec2(uShake.x, -uShake.y);

    // engine / road vibration, stronger with speed
    float sk = smoothstep(5.0, 60.0, uSpeed);
    float vib = 0.00045 + 0.0011 * sk + 0.0022 * uWobble;
    src += vec2(sin(uTime * 47.0), sin(uTime * 61.0 + 1.3) * 0.8) * vib;

    // lean + steering body english around the tank bottom
    vec2 piv = vec2(0.5, 1.04);
    vec2 q = src - piv;
    q = rot2(q, uLean * 0.30 + uSteer * 0.018 + uWobble * 0.05);
    q *= 1.14;                                    // pull the cockpit back so more road shows
    q += vec2(-uSteer * 0.016 + uLean * 0.016, -0.030 + 0.014 * uThrottle - 0.010 * uBrake);
    src = q + piv;

    // ---- right hand: throttle wrist twist around the grip ----
    {
        vec2 pR = vec2(0.846, 0.782);              // top-left uv of right grip / glove
        vec2 dR = (src - pR) * vec2(ASP, 1.0);
        float r2 = dot(dR, dR);
        float fR = exp(-r2 / (0.185 * 0.185));
        float tw = ((uThrottle - 0.18) * 0.115 + sin(uTime * 63.0) * 0.014 * uThrottle + uWobble * 0.06) * fR;
        dR = rot2(dR, tw);
        // wrist also rolls slightly forward/back along the forearm
        dR.y += sin(tw) * 0.010 * fR * (dR.x < 0.0 ? -1.0 : 1.0);
        src = pR + dR / vec2(ASP, 1.0);
    }
    // ---- left hand: clutch / brake lever pull ----
    {
        vec2 pL = vec2(0.152, 0.778);
        vec2 dL = (src - pL) * vec2(ASP, 1.0);
        float r2 = dot(dL, dL);
        float fL = exp(-r2 / (0.175 * 0.175));
        float tw = (-uBrake * 0.095 + sin(uTime * 3.3) * 0.007 - uSteer * 0.020 + uWobble * 0.06) * fL;
        dL = rot2(dL, tw);
        dL.x -= uBrake * 0.008 * fL;
        src = pL + dL / vec2(ASP, 1.0);
    }

    // ---- doodle line boil (stepped at 12 fps) ----
    float tb = floor(uTime * 12.0);
    src += vec2(sin(tb * 1.7 + uv0.y * 90.0), cos(tb * 2.3 + uv0.x * 70.0)) * 0.0011 * uDoodle;

    // slight crush on impact
    if (uCrash > 0.001) {
        src = 0.5 + (src - 0.5) * (1.0 - 0.06 * uCrash) + vec2(sin(uTime * 37.0), cos(uTime * 41.0)) * 0.004 * uCrash;
    }

    // ---- sample atlas halves ----
    vec2 cl = clamp(src, vec2(0.0), vec2(1.0));
    vec4 cr = texture(texture0, vec2(cl.x * 0.5, cl.y));
    vec4 cd = texture(texture0, vec2(0.5 + cl.x * 0.5, cl.y));

    vec3 paper = vec3(0.930, 0.905, 0.845);
    vec3 ink = vec3(0.070, 0.078, 0.105);
    // doodle half: ink on transparent -> ink on paper, silhouette = real alpha
    vec3 doodleRgb = mix(paper, cd.rgb, cd.a);
    vec4 c = mix(cr, vec4(doodleRgb, cr.a), clamp(uDoodle, 0.0, 1.0));

    // soft frame fade at the atlas borders so the pulled-back cockpit melts into the scene
    float bx = smoothstep(0.0, 0.022, src.x) * smoothstep(1.0, 0.978, src.x);
    float by = smoothstep(0.0, 0.018, src.y) * smoothstep(1.0, 0.982, src.y);
    c.a *= bx * by;

    // global lighting states
    float lightK = uExposure * uFade * (1.0 - clamp(uBlack, 0.0, 1.0));
    vec3 rgb = c.rgb * lightK;
    rgb += vec3(0.50, 0.56, 0.74) * uFlash * 0.75 * (0.4 + 0.6 * c.a);
    finalColor = vec4(rgb, clamp(c.a * uFade, 0.0, 1.0));
}
