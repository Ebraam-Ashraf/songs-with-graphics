#include "songs/have-a-cigar/HaveACigarCover.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace lc {

namespace {

inline float clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

inline float smoothstep(float e0, float e1, float x) {
    const float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float approach(float cur, float target, float speed, float dt) {
    return target + (cur - target) * std::exp(-speed * dt);
}

// Bottom-up FBO quad vertex shader: (0,0) bottom-left, (1,1) top-right (+y UP).
constexpr const char* kSimVert = R"GLSL(
#version 330 core
out vec2 vTc;
void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    gl_Position = vec4(pos, 0.0, 1.0);
    vTc = pos * 0.5 + 0.5;
}
)GLSL";

constexpr const char* kCurlFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2 uTexel;
uniform sampler2D uTex0;
void main() {
    float vL = texture(uTex0, vTc - vec2(uTexel.x, 0.0)).y;
    float vR = texture(uTex0, vTc + vec2(uTexel.x, 0.0)).y;
    float vB = texture(uTex0, vTc - vec2(0.0, uTexel.y)).x;
    float vT = texture(uTex0, vTc + vec2(0.0, uTexel.y)).x;
    float curl = 0.5 * ((vR - vL) - (vT - vB));
    outVal = vec4(curl, 0.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* kForcesFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2  uTexel;
uniform float uDt;
uniform vec4  uWind;      // windX, windPhase, windGust, time
uniform vec4  uAudio;     // bass, mid, treble, hasImg
uniform float uVorticity;
uniform int   uClickCount;
uniform vec4  uClickA[16]; // u, 1-v, size, seed
uniform vec4  uClickB[16]; // emitEnv, ageNorm, 0, 0
uniform sampler2D uTex0;   // vel
uniform sampler2D uTex1;   // state (fuel, temp, smoke, burn)
uniform sampler2D uTex2;   // curl

float hash01(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash01(i), hash01(i + vec2(1.0, 0.0)), u.x),
               mix(hash01(i + vec2(0.0, 1.0)), hash01(i + vec2(1.0, 1.0)), u.x), u.y);
}

float segDist(vec2 tc, vec2 aImgUv, vec2 bImgUv) {
    vec2 p = vec2(tc.x * 0.75, tc.y);
    vec2 a = vec2(aImgUv.x * 0.75, 1.0 - aImgUv.y);
    vec2 b = vec2(bImgUv.x * 0.75, 1.0 - bImgUv.y);
    vec2 ab = b - a;
    float denom = max(dot(ab, ab), 1e-6);
    float h = clamp(dot(p - a, ab) / denom, 0.0, 1.0);
    return length(p - (a + ab * h));
}

void main() {
    vec2 vel = texture(uTex0, vTc).xy;
    vec4 st  = texture(uTex1, vTc);
    float temp = st.g;
    float smoke = st.b;

    // 1. Open-air turbulent gusting wind field.
    float wNoise = vnoise(vTc * vec2(4.2, 5.6) - vec2(uWind.y * 1.4, uWind.w * 0.65));
    float wVert  = (vnoise(vTc * vec2(5.5, 4.0) + vec2(0.0, -uWind.w * 1.1)) - 0.5) * 12.0;
    vec2 windField = vec2(uWind.x * 44.0 * (0.62 + 0.72 * wNoise), wVert * (0.5 + uWind.z));
    float windDrag = 1.0 - exp(-2.2 * uDt);
    vel = mix(vel, windField, windDrag);

    // 2. Thermal buoyancy (hot gas rises briskly before bending into wind).
    float audioLift = 1.0 + 0.25 * uAudio.x + 0.12 * uAudio.y;
    vel.y += (245.0 * temp + 32.0 * smoke) * audioLift * uDt;

    // 3. Vorticity confinement (preserves and sharpens rolling eddies & flame curls).
    float cL = texture(uTex2, vTc - vec2(uTexel.x, 0.0)).x;
    float cR = texture(uTex2, vTc + vec2(uTexel.x, 0.0)).x;
    float cB = texture(uTex2, vTc - vec2(0.0, uTexel.y)).x;
    float cT = texture(uTex2, vTc + vec2(0.0, uTexel.y)).x;
    float c  = texture(uTex2, vTc).x;
    vec2 eta = 0.5 * vec2(abs(cR) - abs(cL), abs(cT) - abs(cB));
    vec2 N = eta / (length(eta) + 1e-5);
    vel += uVorticity * vec2(N.y * c, -N.x * c) * uDt;

    // 4. Fine buoyancy-driven micro-instability inside reacting fire.
    float activeMask = smoothstep(0.04, 0.35, st.r + temp);
    if (activeMask > 0.01) {
        float ang = vnoise(vTc * vec2(28.0, 38.0) - vec2(uWind.y * 2.1, uWind.w * 5.6)) * 6.2831853;
        vel += vec2(cos(ang), sin(ang) * 0.7 + 0.4) * (90.0 * activeMask * uDt);
    }

    // 5. Upward/outward jet kick along the burning man's body segments.
    float dHead = segDist(vTc, vec2(0.574, 0.378), vec2(0.610, 0.405));
    float dBack = segDist(vTc, vec2(0.656, 0.432), vec2(0.674, 0.476));
    float dArm  = segDist(vTc, vec2(0.668, 0.480), vec2(0.630, 0.508));
    float dThigh= segDist(vTc, vec2(0.653, 0.592), vec2(0.644, 0.624));
    float dCalf = segDist(vTc, vec2(0.686, 0.710), vec2(0.696, 0.736));
    float bodyJet = exp(-pow(dHead  / 0.010, 2.0)) * 0.75
                  + exp(-pow(dBack  / 0.012, 2.0)) * 0.95
                  + exp(-pow(dArm   / 0.009, 2.0)) * 0.75
                  + exp(-pow(dThigh / 0.009, 2.0)) * 0.75
                  + exp(-pow(dCalf  / 0.008, 2.0)) * 0.70;
    vel += vec2(18.0 * uWind.x, 78.0) * min(bodyJet, 1.3) * uDt;

    // 6. Click fire ignition updrafts.
    vec2 pAsp = vec2(vTc.x * 0.75, vTc.y);
    for (int i = 0; i < 16; ++i) {
        if (i >= uClickCount) break;
        vec2 cPos = vec2(uClickA[i].x * 0.75, uClickA[i].y);
        float d = length(pAsp - cPos);
        float r = 0.014 * uClickA[i].z;
        float k = exp(-(d * d) / max(r * r, 1e-6)) * uClickB[i].x;
        vel.y += 105.0 * k * uDt;
    }

    float spd = length(vel);
    if (spd > 240.0) vel *= 240.0 / spd;
    outVal = vec4(vel, 0.0, 1.0);
}
)GLSL";

constexpr const char* kAdvectVelFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2  uTexel;
uniform float uDt;
uniform sampler2D uTex0; // vel
void main() {
    vec2 v0 = texture(uTex0, vTc).xy;
    vec2 midTc = clamp(vTc - 0.5 * uDt * v0 * uTexel, vec2(0.0), vec2(1.0));
    vec2 vMid = texture(uTex0, midTc).xy;
    vec2 backTc = clamp(vTc - uDt * vMid * uTexel, vec2(0.0), vec2(1.0));
    vec2 velNew = texture(uTex0, backTc).xy * exp(-0.16 * uDt);
    outVal = vec4(velNew, 0.0, 1.0);
}
)GLSL";

constexpr const char* kDivFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2 uTexel;
uniform sampler2D uTex0; // vel
void main() {
    float vL = texture(uTex0, vTc - vec2(uTexel.x, 0.0)).x;
    float vR = texture(uTex0, vTc + vec2(uTexel.x, 0.0)).x;
    float vB = texture(uTex0, vTc - vec2(0.0, uTexel.y)).y;
    float vT = texture(uTex0, vTc + vec2(0.0, uTexel.y)).y;
    float div = 0.5 * ((vR - vL) + (vT - vB));
    outVal = vec4(div, 0.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* kJacobiFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2 uTexel;
uniform sampler2D uTex0; // pressure
uniform sampler2D uTex1; // divergence
void main() {
    // Open-air Dirichlet boundary (p = 0) so flames & wind leave the domain cleanly.
    if (vTc.x <= uTexel.x || vTc.x >= 1.0 - uTexel.x ||
        vTc.y <= uTexel.y || vTc.y >= 1.0 - uTexel.y) {
        outVal = vec4(0.0);
        return;
    }
    float pL = texture(uTex0, vTc - vec2(uTexel.x, 0.0)).x;
    float pR = texture(uTex0, vTc + vec2(uTexel.x, 0.0)).x;
    float pB = texture(uTex0, vTc - vec2(0.0, uTexel.y)).x;
    float pT = texture(uTex0, vTc + vec2(0.0, uTexel.y)).x;
    float div = texture(uTex1, vTc).x;
    float pNew = 0.25 * (pL + pR + pB + pT - div);
    outVal = vec4(pNew, 0.0, 0.0, 1.0);
}
)GLSL";

constexpr const char* kGradSubFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2 uTexel;
uniform sampler2D uTex0; // vel
uniform sampler2D uTex1; // pressure
void main() {
    float pL = texture(uTex1, vTc - vec2(uTexel.x, 0.0)).x;
    float pR = texture(uTex1, vTc + vec2(uTexel.x, 0.0)).x;
    float pB = texture(uTex1, vTc - vec2(0.0, uTexel.y)).x;
    float pT = texture(uTex1, vTc + vec2(0.0, uTexel.y)).x;
    vec2 vel = texture(uTex0, vTc).xy;
    vel -= 0.5 * vec2(pR - pL, pT - pB);
    outVal = vec4(vel, 0.0, 1.0);
}
)GLSL";

constexpr const char* kAdvectStateFwdFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2  uTexel;
uniform float uDt;
uniform sampler2D uTex0; // state
uniform sampler2D uTex1; // vel
void main() {
    vec2 vel = texture(uTex1, vTc).xy;
    vec2 backTc = clamp(vTc - uDt * vel * uTexel, vec2(0.0), vec2(1.0));
    outVal = texture(uTex0, backTc);
}
)GLSL";

constexpr const char* kMacCormackStateFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform vec2  uTexel;
uniform float uDt;
uniform sampler2D uTex0; // state (phi^n)
uniform sampler2D uTex1; // stateTmp (phiHat^{n+1})
uniform sampler2D uTex2; // vel
void main() {
    vec2 vel = texture(uTex2, vTc).xy;
    vec2 backTc = vTc - uDt * vel * uTexel;
    vec4 phiHat = texture(uTex1, vTc);

    vec4 phiNew;
    if (backTc.x <= 2.0 * uTexel.x || backTc.x >= 1.0 - 2.0 * uTexel.x ||
        backTc.y <= 2.0 * uTexel.y || backTc.y >= 1.0 - 2.0 * uTexel.y) {
        phiNew = texture(uTex0, clamp(backTc, vec2(0.0), vec2(1.0)));
    } else {
        vec2 fwdTc = clamp(vTc + uDt * vel * uTexel, vec2(0.0), vec2(1.0));
        vec4 phiCur = texture(uTex0, vTc);
        vec4 phiHatBack = texture(uTex1, fwdTc);
        phiNew = phiHat + 0.5 * (phiCur - phiHatBack);

        // Clamp strictly to the 4 surrounding source texels to eliminate overshoot/ringing.
        vec2 st = backTc / uTexel - 0.5;
        vec2 i = floor(st);
        vec4 n00 = texture(uTex0, (i + vec2(0.5, 0.5)) * uTexel);
        vec4 n10 = texture(uTex0, (i + vec2(1.5, 0.5)) * uTexel);
        vec4 n01 = texture(uTex0, (i + vec2(0.5, 1.5)) * uTexel);
        vec4 n11 = texture(uTex0, (i + vec2(1.5, 1.5)) * uTexel);
        vec4 lo = min(min(n00, n10), min(n01, n11));
        vec4 hi = max(max(n00, n10), max(n01, n11));
        phiNew = clamp(phiNew, lo, hi);
    }

    float edgeX = smoothstep(0.0, 3.5 * uTexel.x, vTc.x) * smoothstep(0.0, 3.5 * uTexel.x, 1.0 - vTc.x);
    float edgeY = smoothstep(0.0, 3.5 * uTexel.y, vTc.y) * smoothstep(0.0, 3.5 * uTexel.y, 1.0 - vTc.y);
    outVal = max(phiNew, vec4(0.0)) * (edgeX * edgeY);
}
)GLSL";

constexpr const char* kCombustSplatFrag = R"GLSL(
#version 330 core
in vec2 vTc;
out vec4 outVal;
uniform float uDt;
uniform vec4  uWind;       // windX, windPhase, windGust, time
uniform vec4  uAudio;      // bass, mid, treble, hasImg
uniform int   uClickCount;
uniform vec4  uClickA[16]; // u, 1-v, size, seed
uniform vec4  uClickB[16]; // emitEnv, ageNorm, 0, 0
uniform sampler2D uTex0;   // state: R=fuel, G=temp, B=smoke, A=burnRate

float hash01(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash01(i), hash01(i + vec2(1.0, 0.0)), u.x),
               mix(hash01(i + vec2(0.0, 1.0)), hash01(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm2(vec2 p) {
    return 0.65 * vnoise(p) + 0.35 * vnoise(p * 2.13 + vec2(5.7, -3.9));
}

float segDist(vec2 tc, vec2 aImgUv, vec2 bImgUv) {
    vec2 p = vec2(tc.x * 0.75, tc.y);
    vec2 a = vec2(aImgUv.x * 0.75, 1.0 - aImgUv.y);
    vec2 b = vec2(bImgUv.x * 0.75, 1.0 - bImgUv.y);
    vec2 ab = b - a;
    float denom = max(dot(ab, ab), 1e-6);
    float h = clamp(dot(p - a, ab) / denom, 0.0, 1.0);
    return length(p - (a + ab * h));
}

void main() {
    vec4 st = texture(uTex0, vTc);
    float fuel  = st.r;
    float temp  = st.g;
    float smoke = st.b;
    float burn  = st.a;

    // 1. Reaction & nonlinear radiative cooling (crisp pointed flame tongues).
    float ignite = smoothstep(0.02, 0.25, temp);
    float burned = fuel * (1.0 - exp(-8.8 * uDt)) * max(ignite, 0.40);
    fuel  -= burned;
    temp  += burned * 2.15;
    smoke += burned * 0.34;

    temp  = max(0.0, temp - (1.40 * temp + 4.50 * temp * temp) * uDt);
    fuel *= exp(-1.45 * uDt);
    smoke *= exp(-2.20 * uDt);
    float burnRate = clamp(burned / max(uDt, 1e-4) * 0.32, 0.0, 1.4);
    burn = mix(burn * exp(-5.5 * uDt), burnRate, 0.55);

    // 2. Permanent fire emitters along the right-hand man's contour (Wish You Were Here).
    float t = uWind.w;
    float nTongue = fbm2(vTc * vec2(44.0, 56.0) - vec2(uWind.y * 2.4, t * 7.5));
    float nPocket = fbm2(vTc * vec2(19.0, 24.0) + vec2(3.1 - uWind.y * 1.1, -t * 4.0));
    float turb = smoothstep(0.24, 0.86, nTongue) * (0.50 + 0.85 * nPocket);

    float audioDrive = 1.0 + 0.28 * uAudio.x + 0.14 * uAudio.y;
    float eMan = 0.0;
    eMan += exp(-pow(segDist(vTc, vec2(0.574, 0.378), vec2(0.610, 0.405)) / 0.0068, 2.0)) * 0.92; // Head crown/back
    eMan += exp(-pow(segDist(vTc, vec2(0.656, 0.432), vec2(0.674, 0.476)) / 0.0085, 2.0)) * 1.06; // Shoulder / back
    eMan += exp(-pow(segDist(vTc, vec2(0.668, 0.480), vec2(0.630, 0.508)) / 0.0065, 2.0)) * 0.88; // Arm / sleeve
    eMan += exp(-pow(segDist(vTc, vec2(0.653, 0.592), vec2(0.644, 0.624)) / 0.0062, 2.0)) * 0.82; // Upper thigh
    eMan += exp(-pow(segDist(vTc, vec2(0.686, 0.710), vec2(0.696, 0.736)) / 0.0055, 2.0)) * 0.76; // Lower calf

    float injectFuel = eMan * turb * audioDrive * 9.5 * uDt;
    float injectTemp = eMan * (0.42 + 0.72 * turb) * audioDrive * 3.8 * uDt;

    // 3. Interactive 3-second mouse-click emitters.
    vec2 pAsp = vec2(vTc.x * 0.75, vTc.y);
    for (int i = 0; i < 16; ++i) {
        if (i >= uClickCount) break;
        vec2 cPos = vec2(uClickA[i].x * 0.75, uClickA[i].y);
        float d = length(pAsp - cPos);
        float r = 0.010 * uClickA[i].z;
        float env = uClickB[i].x;
        if (d < r * 3.0 && env > 0.001) {
            float cTurb = fbm2(vTc * vec2(46.0, 58.0) + vec2(uClickA[i].w, -t * 7.8));
            float k = exp(-(d * d) / max(r * r, 1e-6)) * env * (0.45 + 0.95 * cTurb);
            injectFuel += k * 10.5 * uDt;
            injectTemp += k * 4.4 * uDt;
        }
    }

    fuel = clamp(fuel + injectFuel, 0.0, 2.5);
    temp = clamp(temp + injectTemp, 0.0, 2.2);
    smoke = clamp(smoke, 0.0, 2.0);

    outVal = vec4(fuel, temp, smoke, clamp(burn, 0.0, 2.0));
}
)GLSL";

} // namespace

HaveACigarCover::HaveACigarCover()
    : Song("Have a Cigar", "Pink Floyd",
           "src/songs/have-a-cigar/sound.mp3",
           {242, 118, 36, 255}) {}

HaveACigarCover::~HaveACigarCover() {
    if (compProg_ && gl::DeleteProgram) {
        gl::DeleteProgram(compProg_);
        compProg_ = 0;
    }
    if (imgTex_) {
        glDeleteTextures(1, &imgTex_);
        imgTex_ = 0;
    }
    destroyFluid();
}

float HaveACigarCover::rand01() {
    std::uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x;
    return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

bool HaveACigarCover::createTarget(RenderTarget& rt, GLenum internalFmt, GLenum fmt) {
    glGenTextures(1, &rt.tex);
    glBindTexture(GL_TEXTURE_2D, rt.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFmt), kSimW, kSimH, 0,
                 fmt, GL_HALF_FLOAT, nullptr);

    gl::GenFramebuffers(1, &rt.fbo);
    gl::BindFramebuffer(GL_FRAMEBUFFER, rt.fbo);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt.tex, 0);

    GLenum status = gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE && internalFmt != GL_RGBA16F) {
        // Fallback to RGBA16F if RG16F / R16F isn't color-renderable on a driver.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kSimW, kSimH, 0,
                     GL_RGBA, GL_HALF_FLOAT, nullptr);
        status = gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        SDL_Log("HaveACigarCover: FBO incomplete (0x%x)", status);
        return false;
    }
    return true;
}

void HaveACigarCover::destroyTarget(RenderTarget& rt) {
    if (rt.fbo && gl::DeleteFramebuffers) {
        gl::DeleteFramebuffers(1, &rt.fbo);
        rt.fbo = 0;
    }
    if (rt.tex) {
        glDeleteTextures(1, &rt.tex);
        rt.tex = 0;
    }
}

bool HaveACigarCover::compileSimProg(SimProg& sp, const char* fragSrc) {
    std::string err;
    sp.prog = gl::compileProgram(kSimVert, fragSrc, &err);
    if (!sp.prog) {
        SDL_Log("HaveACigarCover fluid shader failed: %s", err.c_str());
        return false;
    }
    sp.texel = gl::GetUniformLocation(sp.prog, "uTexel");
    sp.dt = gl::GetUniformLocation(sp.prog, "uDt");
    sp.wind = gl::GetUniformLocation(sp.prog, "uWind");
    sp.audio = gl::GetUniformLocation(sp.prog, "uAudio");
    sp.vorticity = gl::GetUniformLocation(sp.prog, "uVorticity");
    sp.clickCount = gl::GetUniformLocation(sp.prog, "uClickCount");
    sp.clickA = gl::GetUniformLocation(sp.prog, "uClickA");
    sp.clickB = gl::GetUniformLocation(sp.prog, "uClickB");
    sp.tex0 = gl::GetUniformLocation(sp.prog, "uTex0");
    sp.tex1 = gl::GetUniformLocation(sp.prog, "uTex1");
    sp.tex2 = gl::GetUniformLocation(sp.prog, "uTex2");
    return true;
}

bool HaveACigarCover::initFluid() {
    if (fluidReady_) return true;

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);

    bool ok = true;
    ok &= createTarget(vel_[0], GL_RG16F, GL_RG);
    ok &= createTarget(vel_[1], GL_RG16F, GL_RG);
    ok &= createTarget(state_[0], GL_RGBA16F, GL_RGBA);
    ok &= createTarget(state_[1], GL_RGBA16F, GL_RGBA);
    ok &= createTarget(stateTmp_, GL_RGBA16F, GL_RGBA);
    ok &= createTarget(curl_, GL_R16F, GL_RED);
    ok &= createTarget(div_, GL_R16F, GL_RED);
    ok &= createTarget(press_[0], GL_R16F, GL_RED);
    ok &= createTarget(press_[1], GL_R16F, GL_RED);

    gl::BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));

    ok &= compileSimProg(curlProg_, kCurlFrag);
    ok &= compileSimProg(forcesProg_, kForcesFrag);
    ok &= compileSimProg(advectVelProg_, kAdvectVelFrag);
    ok &= compileSimProg(divProg_, kDivFrag);
    ok &= compileSimProg(jacobiProg_, kJacobiFrag);
    ok &= compileSimProg(gradSubProg_, kGradSubFrag);
    ok &= compileSimProg(advectStateFwdProg_, kAdvectStateFwdFrag);
    ok &= compileSimProg(maccormackStateProg_, kMacCormackStateFrag);
    ok &= compileSimProg(combustSplatProg_, kCombustSplatFrag);

    if (!ok) {
        destroyFluid();
        return false;
    }

    fluidReady_ = true;
    clearFluid();
    return true;
}

void HaveACigarCover::destroyFluid() {
    fluidReady_ = false;
    destroyTarget(vel_[0]);
    destroyTarget(vel_[1]);
    destroyTarget(state_[0]);
    destroyTarget(state_[1]);
    destroyTarget(stateTmp_);
    destroyTarget(curl_);
    destroyTarget(div_);
    destroyTarget(press_[0]);
    destroyTarget(press_[1]);

    auto delProg = [](SimProg& sp) {
        if (sp.prog && gl::DeleteProgram) {
            gl::DeleteProgram(sp.prog);
            sp.prog = 0;
        }
    };
    delProg(curlProg_);
    delProg(forcesProg_);
    delProg(advectVelProg_);
    delProg(divProg_);
    delProg(jacobiProg_);
    delProg(gradSubProg_);
    delProg(advectStateFwdProg_);
    delProg(maccormackStateProg_);
    delProg(combustSplatProg_);
}

void HaveACigarCover::clearFluid() {
    if (!fluidReady_) return;

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    GLint prevVp[4]{};
    glGetIntegerv(GL_VIEWPORT, prevVp);
    const GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, kSimW, kSimH);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);

    const RenderTarget* targets[] = {
        &vel_[0], &vel_[1], &state_[0], &state_[1], &stateTmp_,
        &curl_, &div_, &press_[0], &press_[1]
    };
    for (const RenderTarget* rt : targets) {
        gl::BindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    velIdx_ = 0;
    stateIdx_ = 0;
    pressIdx_ = 0;

    if (prevScissor) glEnable(GL_SCISSOR_TEST);
    if (prevBlend) glEnable(GL_BLEND);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
    gl::BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
}

void HaveACigarCover::packClickUniforms(float* aBuf, float* bBuf, int& outCount) const {
    outCount = 0;
    for (const auto& cf : clickFires_) {
        if (!cf.active) continue;
        // Stop fuel injection before 3.0s so the actual simulated flame detaches & burns out cleanly.
        const float emitEnv = smoothstep(0.0f, 0.12f, cf.age) * (1.0f - smoothstep(1.85f, 2.38f, cf.age));
        if (emitEnv <= 0.001f) continue;

        aBuf[outCount * 4 + 0] = cf.u;
        aBuf[outCount * 4 + 1] = 1.0f - cf.v; // Bottom-up fluid texture space.
        aBuf[outCount * 4 + 2] = cf.size;
        aBuf[outCount * 4 + 3] = cf.seed;

        bBuf[outCount * 4 + 0] = emitEnv;
        bBuf[outCount * 4 + 1] = cf.age / cf.maxAge;
        bBuf[outCount * 4 + 2] = 0.0f;
        bBuf[outCount * 4 + 3] = 0.0f;
        if (++outCount >= kMaxClickFires) break;
    }
}

void HaveACigarCover::stepFluid(float dt) {
    if (!fluidReady_) return;

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    GLint prevVp[4]{};
    glGetIntegerv(GL_VIEWPORT, prevVp);
    const GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, kSimW, kSimH);

    constexpr float kTexelX = 1.0f / static_cast<float>(kSimW);
    constexpr float kTexelY = 1.0f / static_cast<float>(kSimH);
    const float hasImg = (imgTex_ != 0) ? 1.0f : 0.0f;
    const float vort = 32.0f + 10.0f * windGust_;

    float cfABuf[kMaxClickFires * 4]{};
    float cfBBuf[kMaxClickFires * 4]{};
    int cfCount = 0;
    packClickUniforms(cfABuf, cfBBuf, cfCount);

    auto bindTex = [](int unit, GLuint tex) {
        gl::ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glBindTexture(GL_TEXTURE_2D, tex);
    };

    // 1. Curl of current velocity.
    gl::UseProgram(curlProg_.prog);
    gl::Uniform2f(curlProg_.texel, kTexelX, kTexelY);
    bindTex(0, vel_[velIdx_].tex);
    gl::Uniform1i(curlProg_.tex0, 0);
    gl::BindFramebuffer(GL_FRAMEBUFFER, curl_.fbo);
    gl::drawFullscreen();

    // 2. External forces: wind, thermal buoyancy, vorticity confinement, emitter updrafts.
    const int velNext = 1 - velIdx_;
    gl::UseProgram(forcesProg_.prog);
    gl::Uniform2f(forcesProg_.texel, kTexelX, kTexelY);
    gl::Uniform1f(forcesProg_.dt, dt);
    gl::Uniform4f(forcesProg_.wind, windX_, windPhase_, windGust_, time_);
    gl::Uniform4f(forcesProg_.audio, smoothBass_, smoothMid_, smoothTreble_, hasImg);
    gl::Uniform1f(forcesProg_.vorticity, vort);
    gl::Uniform1i(forcesProg_.clickCount, cfCount);
    if (cfCount > 0) {
        gl::Uniform4fv(forcesProg_.clickA, cfCount, cfABuf);
        gl::Uniform4fv(forcesProg_.clickB, cfCount, cfBBuf);
    }
    bindTex(0, vel_[velIdx_].tex);
    bindTex(1, state_[stateIdx_].tex);
    bindTex(2, curl_.tex);
    gl::Uniform1i(forcesProg_.tex0, 0);
    gl::Uniform1i(forcesProg_.tex1, 1);
    gl::Uniform1i(forcesProg_.tex2, 2);
    gl::BindFramebuffer(GL_FRAMEBUFFER, vel_[velNext].fbo);
    gl::drawFullscreen();
    velIdx_ = velNext;

    // 3. RK2 semi-Lagrangian self-advection of velocity.
    {
        const int vOut = 1 - velIdx_;
        gl::UseProgram(advectVelProg_.prog);
        gl::Uniform2f(advectVelProg_.texel, kTexelX, kTexelY);
        gl::Uniform1f(advectVelProg_.dt, dt);
        bindTex(0, vel_[velIdx_].tex);
        gl::Uniform1i(advectVelProg_.tex0, 0);
        gl::BindFramebuffer(GL_FRAMEBUFFER, vel_[vOut].fbo);
        gl::drawFullscreen();
        velIdx_ = vOut;
    }

    // 4. Divergence of velocity.
    gl::UseProgram(divProg_.prog);
    gl::Uniform2f(divProg_.texel, kTexelX, kTexelY);
    bindTex(0, vel_[velIdx_].tex);
    gl::Uniform1i(divProg_.tex0, 0);
    gl::BindFramebuffer(GL_FRAMEBUFFER, div_.fbo);
    gl::drawFullscreen();

    // 5. Pressure Poisson solve (warm-started Jacobi with open-air boundary).
    gl::UseProgram(jacobiProg_.prog);
    gl::Uniform2f(jacobiProg_.texel, kTexelX, kTexelY);
    bindTex(1, div_.tex);
    gl::Uniform1i(jacobiProg_.tex1, 1);
    gl::Uniform1i(jacobiProg_.tex0, 0);
    for (int iter = 0; iter < kJacobiIters; ++iter) {
        const int pOut = 1 - pressIdx_;
        bindTex(0, press_[pressIdx_].tex);
        gl::BindFramebuffer(GL_FRAMEBUFFER, press_[pOut].fbo);
        gl::drawFullscreen();
        pressIdx_ = pOut;
    }

    // 6. Subtract pressure gradient to enforce incompressible divergence-free velocity.
    {
        const int vOut = 1 - velIdx_;
        gl::UseProgram(gradSubProg_.prog);
        gl::Uniform2f(gradSubProg_.texel, kTexelX, kTexelY);
        bindTex(0, vel_[velIdx_].tex);
        bindTex(1, press_[pressIdx_].tex);
        gl::Uniform1i(gradSubProg_.tex0, 0);
        gl::Uniform1i(gradSubProg_.tex1, 1);
        gl::BindFramebuffer(GL_FRAMEBUFFER, vel_[vOut].fbo);
        gl::drawFullscreen();
        velIdx_ = vOut;
    }

    // 7a. MacCormack forward semi-Lagrangian pass for state -> stateTmp_.
    gl::UseProgram(advectStateFwdProg_.prog);
    gl::Uniform2f(advectStateFwdProg_.texel, kTexelX, kTexelY);
    gl::Uniform1f(advectStateFwdProg_.dt, dt);
    bindTex(0, state_[stateIdx_].tex);
    bindTex(1, vel_[velIdx_].tex);
    gl::Uniform1i(advectStateFwdProg_.tex0, 0);
    gl::Uniform1i(advectStateFwdProg_.tex1, 1);
    gl::BindFramebuffer(GL_FRAMEBUFFER, stateTmp_.fbo);
    gl::drawFullscreen();

    // 7b. MacCormack error-corrected clamped advection -> state_[sOut].
    {
        const int sOut = 1 - stateIdx_;
        gl::UseProgram(maccormackStateProg_.prog);
        gl::Uniform2f(maccormackStateProg_.texel, kTexelX, kTexelY);
        gl::Uniform1f(maccormackStateProg_.dt, dt);
        bindTex(0, state_[stateIdx_].tex);
        bindTex(1, stateTmp_.tex);
        bindTex(2, vel_[velIdx_].tex);
        gl::Uniform1i(maccormackStateProg_.tex0, 0);
        gl::Uniform1i(maccormackStateProg_.tex1, 1);
        gl::Uniform1i(maccormackStateProg_.tex2, 2);
        gl::BindFramebuffer(GL_FRAMEBUFFER, state_[sOut].fbo);
        gl::drawFullscreen();
        stateIdx_ = sOut;
    }

    // 8. Fuel combustion, radiative cooling, burning-man emitters, 3-second click emitters.
    {
        const int sOut = 1 - stateIdx_;
        gl::UseProgram(combustSplatProg_.prog);
        gl::Uniform1f(combustSplatProg_.dt, dt);
        gl::Uniform4f(combustSplatProg_.wind, windX_, windPhase_, windGust_, time_);
        gl::Uniform4f(combustSplatProg_.audio, smoothBass_, smoothMid_, smoothTreble_, hasImg);
        gl::Uniform1i(combustSplatProg_.clickCount, cfCount);
        if (cfCount > 0) {
            gl::Uniform4fv(combustSplatProg_.clickA, cfCount, cfABuf);
            gl::Uniform4fv(combustSplatProg_.clickB, cfCount, cfBBuf);
        }
        bindTex(0, state_[stateIdx_].tex);
        gl::Uniform1i(combustSplatProg_.tex0, 0);
        gl::BindFramebuffer(GL_FRAMEBUFFER, state_[sOut].fbo);
        gl::drawFullscreen();
        stateIdx_ = sOut;
    }

    gl::ActiveTexture(GL_TEXTURE0);
    if (prevScissor) glEnable(GL_SCISSOR_TEST);
    if (prevBlend) glEnable(GL_BLEND);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
    gl::BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
}

bool HaveACigarCover::loadResources() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/have-a-cigar/shader.frag", &err);
    if (!next) {
        SDL_Log("HaveACigarCover shader load failed: %s", err.c_str());
        return false;
    }
    if (compProg_) gl::DeleteProgram(compProg_);
    compProg_ = next;

    compU_.res = gl::GetUniformLocation(compProg_, "uRes");
    compU_.imgRect = gl::GetUniformLocation(compProg_, "uImgRect");
    compU_.wind = gl::GetUniformLocation(compProg_, "uWind");
    compU_.audio = gl::GetUniformLocation(compProg_, "uAudio");
    compU_.imgTex = gl::GetUniformLocation(compProg_, "uImgTex");
    compU_.stateTex = gl::GetUniformLocation(compProg_, "uStateTex");
    compU_.velTex = gl::GetUniformLocation(compProg_, "uVelTex");

    if (!imgTex_) {
        imgTex_ = gl::loadTexture("src/songs/have-a-cigar/assets/img.jpeg", &imgW_, &imgH_);
    }
    if (!fluidReady_) {
        if (!initFluid()) return false;
    }
    return true;
}

void HaveACigarCover::onOpen() {
    if (!compProg_ || !imgTex_ || !fluidReady_) loadResources();

    time_ = 0.0f;
    simAccum_ = 0.0f;
    windX_ = windTarget_ = 0.55f;
    windGust_ = gustTarget_ = 0.40f;
    windTimer_ = 0.9f;
    windPhase_ = 0.0f;
    smoothBass_ = 0.0f;
    smoothMid_ = 0.0f;
    smoothTreble_ = 0.0f;
    dragging_ = false;
    nextFire_ = 0;
    for (auto& cf : clickFires_) cf.active = false;

    clearFluid();
    // Pre-warm ~1.5s so the burning man already has lush curling flames on frame 1.
    constexpr float kStep = 1.0f / 60.0f;
    for (int i = 0; i < 90; ++i) {
        time_ += kStep;
        windPhase_ += windX_ * kStep;
        stepFluid(kStep);
    }
}

void HaveACigarCover::onClose() {
    dragging_ = false;
}

void HaveACigarCover::onReload() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/have-a-cigar/shader.frag", &err);
    if (next) {
        if (compProg_) gl::DeleteProgram(compProg_);
        compProg_ = next;
        compU_.res = gl::GetUniformLocation(compProg_, "uRes");
        compU_.imgRect = gl::GetUniformLocation(compProg_, "uImgRect");
        compU_.wind = gl::GetUniformLocation(compProg_, "uWind");
        compU_.audio = gl::GetUniformLocation(compProg_, "uAudio");
        compU_.imgTex = gl::GetUniformLocation(compProg_, "uImgTex");
        compU_.stateTex = gl::GetUniformLocation(compProg_, "uStateTex");
        compU_.velTex = gl::GetUniformLocation(compProg_, "uVelTex");
        SDL_Log("HaveACigarCover: reloaded shader.frag");
    }
}

HaveACigarCover::RectF HaveACigarCover::computeImgRect(int w, int h, bool preview) const {
    const float fw = static_cast<float>(std::max(1, w));
    const float fh = static_cast<float>(std::max(1, h));
    const float imgAspect = (imgH_ > 0) ? (static_cast<float>(imgW_) / static_cast<float>(imgH_)) : 0.7411f;

    if (preview) {
        const float rw = fw;
        const float rh = rw / imgAspect;
        const float y = std::clamp(0.5f * fh - 0.545f * rh, fh - rh, 0.0f);
        return {0.0f, y, rw, rh};
    }

    const float viewAspect = fw / fh;
    float rw = fw;
    float rh = fh;
    if (viewAspect > imgAspect) {
        rh = fh;
        rw = fh * imgAspect;
    } else {
        rw = fw;
        rh = fw / imgAspect;
    }
    return {0.5f * (fw - rw), 0.5f * (fh - rh), rw, rh};
}

void HaveACigarCover::spawnFire(float u, float v, float size) {
    ClickFire& cf = clickFires_[nextFire_];
    nextFire_ = (nextFire_ + 1) % clickFires_.size();
    cf.u = clamp01(u);
    cf.v = clamp01(v);
    cf.age = 0.0f;
    cf.maxAge = 3.0f;
    cf.size = size;
    cf.seed = rand01() * 37.0f;
    cf.active = true;
}

void HaveACigarCover::onEvent(const SDL_Event& e, int w, int h) {
    if (w <= 0 || h <= 0) return;

    const RectF r = computeImgRect(w, h, false);
    auto toImgUv = [&](int px, int py, float& u, float& v) {
        u = (static_cast<float>(px) - r.x) / std::max(1.0f, r.w);
        v = (static_cast<float>(py) - r.y) / std::max(1.0f, r.h);
    };

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        float u = 0.0f, v = 0.0f;
        toImgUv(e.button.x, e.button.y, u, v);
        if (u >= -0.02f && u <= 1.02f && v >= -0.02f && v <= 1.02f) {
            spawnFire(u, v, 1.0f);
            dragging_ = true;
            lastU_ = u;
            lastV_ = v;
        }
        return;
    }

    if (e.type == SDL_MOUSEMOTION && dragging_) {
        if ((e.motion.state & SDL_BUTTON_LMASK) == 0) {
            dragging_ = false;
            return;
        }
        float u = 0.0f, v = 0.0f;
        toImgUv(e.motion.x, e.motion.y, u, v);
        const float du = u - lastU_;
        const float dv = v - lastV_;
        if (du * du + dv * dv >= 0.055f * 0.055f) {
            if (u >= -0.02f && u <= 1.02f && v >= -0.02f && v <= 1.02f) {
                spawnFire(u, v, 0.85f);
            }
            lastU_ = u;
            lastV_ = v;
        }
        return;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        dragging_ = false;
    }
}

void HaveACigarCover::update(const Frame& f) {
    const float dt = std::clamp(f.dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return;
    if (!fluidReady_ && !loadResources()) return;

    time_ += dt;
    smoothBass_ = approach(smoothBass_, f.audio.bass, f.audio.bass > smoothBass_ ? 14.0f : 5.0f, dt);
    smoothMid_ = approach(smoothMid_, f.audio.mid, f.audio.mid > smoothMid_ ? 12.0f : 5.0f, dt);
    smoothTreble_ = approach(smoothTreble_, f.audio.treble, f.audio.treble > smoothTreble_ ? 14.0f : 6.0f, dt);

    // Random gusting wind (predominantly blowing right, with occasional gusts left or lulls).
    windTimer_ -= dt;
    if (windTimer_ <= 0.0f) {
        windTimer_ = lerpf(0.60f, 2.00f, rand01());
        const float r = rand01();
        windTarget_ = (r < 0.16f) ? lerpf(-0.35f, 0.10f, rand01())
                                  : lerpf(0.30f, 1.30f, rand01());
        gustTarget_ = lerpf(0.22f, 1.00f, rand01());
    }

    const float baseWind = approach(windX_, windTarget_, 2.1f, dt);
    const float flutter = 0.16f * std::sin(time_ * 2.8f) * std::cos(time_ * 1.5f);
    windX_ = baseWind + flutter * 0.25f;
    windGust_ = approach(windGust_, gustTarget_, 2.3f, dt);
    windPhase_ += windX_ * dt;

    // 3-second click-fire lifecycle.
    for (auto& cf : clickFires_) {
        if (!cf.active) continue;
        cf.age += dt;
        if (cf.age >= cf.maxAge) {
            cf.active = false;
        }
    }

    // Fixed 60 Hz fluid step (at most 2 substeps per rendered frame).
    constexpr float kFixedStep = 1.0f / 60.0f;
    simAccum_ = std::min(simAccum_ + dt, kFixedStep * 2.5f);
    int steps = 0;
    while (simAccum_ >= kFixedStep && steps < 2) {
        stepFluid(kFixedStep);
        simAccum_ -= kFixedStep;
        ++steps;
    }
}

void HaveACigarCover::draw(const Frame& f) {
    if (f.w <= 0 || f.h <= 0) return;
    if ((!compProg_ || !fluidReady_) && !loadResources()) return;

    const RectF r = computeImgRect(f.w, f.h, f.preview);
    const float hasImg = (imgTex_ != 0) ? 1.0f : 0.0f;

    gl::UseProgram(compProg_);
    gl::Uniform2f(compU_.res, static_cast<float>(f.w), static_cast<float>(f.h));
    gl::Uniform4f(compU_.imgRect, r.x, r.y, r.w, r.h);
    gl::Uniform4f(compU_.wind, windX_, windPhase_, windGust_, time_);
    gl::Uniform4f(compU_.audio, smoothBass_, smoothMid_, smoothTreble_, hasImg);

    gl::ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, imgTex_);
    gl::Uniform1i(compU_.imgTex, 0);

    gl::ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, state_[stateIdx_].tex);
    gl::Uniform1i(compU_.stateTex, 1);

    gl::ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, vel_[velIdx_].tex);
    gl::Uniform1i(compU_.velTex, 2);

    gl::ActiveTexture(GL_TEXTURE0);
    gl::drawFullscreen();
}

} // namespace lc
