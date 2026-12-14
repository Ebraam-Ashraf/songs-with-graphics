#include "songs/givin-up/GivinUpCover.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace lc {

namespace {

constexpr float kDefaultYaw = 0.0f;
constexpr float kDefaultPitch = 0.0f;
constexpr float kDefaultDist = 2.65f;
constexpr float kTanHalfFov = 0.42f;

inline float clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float approach(float cur, float target, float speed, float dt) {
    return target + (cur - target) * std::exp(-speed * dt);
}

inline float smoothstep(float e0, float e1, float x) {
    const float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

GivinUpCover::GivinUpCover()
    : Song("Givin' Up (Not the One)", "Metro Boomin · Don Toliver",
           "src/songs/givin-up/sound.mp3",
           {255, 22, 168, 255}) {}

GivinUpCover::~GivinUpCover() {
    if (prog_ && gl::DeleteProgram) {
        gl::DeleteProgram(prog_);
        prog_ = 0;
    }
}

float GivinUpCover::rand01() {
    std::uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x;
    return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

bool GivinUpCover::loadShader() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/givin-up/shader.frag", &err);
    if (!next) {
        SDL_Log("GivinUpCover shader load failed: %s", err.c_str());
        return false;
    }
    if (prog_) gl::DeleteProgram(prog_);
    prog_ = next;

    u_.res = gl::GetUniformLocation(prog_, "uRes");
    u_.camPos = gl::GetUniformLocation(prog_, "uCamPos");
    u_.camFwd = gl::GetUniformLocation(prog_, "uCamFwd");
    u_.camRight = gl::GetUniformLocation(prog_, "uCamRight");
    u_.camUp = gl::GetUniformLocation(prog_, "uCamUp");
    u_.tanHalfFov = gl::GetUniformLocation(prog_, "uTanHalfFov");
    u_.objPos = gl::GetUniformLocation(prog_, "uObjPos");
    u_.objRot = gl::GetUniformLocation(prog_, "uObjRot");
    u_.time = gl::GetUniformLocation(prog_, "uTime");
    u_.audio = gl::GetUniformLocation(prog_, "uAudio");
    u_.style = gl::GetUniformLocation(prog_, "uStyle");
    u_.pulseCount = gl::GetUniformLocation(prog_, "uPulseCount");
    u_.pulseA = gl::GetUniformLocation(prog_, "uPulseA");
    u_.pulseB = gl::GetUniformLocation(prog_, "uPulseB");
    return true;
}

void GivinUpCover::resetCamera() {
    camYawTarget_ = kDefaultYaw;
    camPitchTarget_ = kDefaultPitch;
    camDistTarget_ = kDefaultDist;
    orbiting_ = false;
}

void GivinUpCover::onOpen() {
    if (!prog_) loadShader();

    camYaw_ = camYawTarget_ = kDefaultYaw;
    camPitch_ = camPitchTarget_ = kDefaultPitch;
    camDist_ = camDistTarget_ = kDefaultDist;

    objPos_ = {};
    objVel_ = {};
    grabTarget_ = {};
    objRot_ = {};
    grabbed_ = false;
    orbiting_ = false;
    lastRightClickMs_ = 0;

    time_ = 0.0f;
    stepped12_ = 0.0f;
    glitchTimer_ = 0.0f;
    nextGlitchIn_ = 1.6f;
    glitchStrength_ = 0.0f;
    glitchAmt_ = 0.0f;
    glitchSeed_ = 1.0f;
    spiderSense_ = 0.0f;
    sweepClock_ = 0.0f;
    sweepStyle_ = 1;

    nextPulse_ = 0;
    nextPulseStyle_ = 1;
    for (auto& p : pulses_) p.active = false;

    smoothBass_ = 0.0f;
    smoothMid_ = 0.0f;
    smoothTreble_ = 0.0f;
    smoothLevel_ = 0.0f;
    prevBass_ = 0.0f;
}

void GivinUpCover::onClose() {
    grabbed_ = false;
    orbiting_ = false;
}

void GivinUpCover::onReload() {
    if (loadShader()) {
        SDL_Log("GivinUpCover: reloaded shader.frag");
    }
}

void GivinUpCover::spawnPulse(float x, float y, float z, float intensity) {
    Pulse& p = pulses_[nextPulse_];
    nextPulse_ = (nextPulse_ + 1) % pulses_.size();
    p.origin = {x, y, z};
    p.age = 0.0f;
    p.maxAge = 1.65f;
    p.styleId = static_cast<float>(nextPulseStyle_);
    nextPulseStyle_ = (nextPulseStyle_ % 3) + 1;
    p.intensity = intensity;
    p.active = true;
}

void GivinUpCover::triggerGlitch(float strength, float duration) {
    glitchStrength_ = std::max(glitchStrength_, strength);
    glitchTimer_ = std::max(glitchTimer_, duration);
    spiderSense_ = std::max(spiderSense_, clamp01(0.75f * strength));
}

GivinUpCover::Camera GivinUpCover::buildCamera(bool preview) const {
    const float yaw = preview ? (0.24f * std::sin(time_ * 0.55f)) : camYaw_;
    const float pitch = preview ? (0.09f * std::sin(time_ * 0.42f)) : camPitch_;
    const float dist = preview ? 2.50f : camDist_;

    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);

    const Vec3 pos{dist * sy * cp, -dist * sp, dist * cy * cp};
    const float invLen = 1.0f / std::max(1e-6f, std::sqrt(pos.x * pos.x + pos.y * pos.y + pos.z * pos.z));
    const Vec3 forward{-pos.x * invLen, -pos.y * invLen, -pos.z * invLen};

    // right = normalize(cross(forward, (0, 1, 0))) = normalize((-fwd.z, 0, fwd.x))
    const float rx = -forward.z;
    const float rz = forward.x;
    const float rl = std::max(1e-6f, std::sqrt(rx * rx + rz * rz));
    const Vec3 right{rx / rl, 0.0f, rz / rl};

    // up = normalize(cross(right, forward))
    const float ux = right.y * forward.z - right.z * forward.y;
    const float uy = right.z * forward.x - right.x * forward.z;
    const float uz = right.x * forward.y - right.y * forward.x;
    const float ul = std::max(1e-6f, std::sqrt(ux * ux + uy * uy + uz * uz));
    const Vec3 up{ux / ul, uy / ul, uz / ul};

    return Camera{pos, forward, right, up, kTanHalfFov};
}

GivinUpCover::Vec3 GivinUpCover::screenRay(const Camera& cam, float px, float py, int w, int h) const {
    const float invHalfH = 2.0f / static_cast<float>(std::max(1, h));
    const float xNdc = (px + 0.5f - 0.5f * static_cast<float>(w)) * invHalfH;
    const float yNdc = (0.5f * static_cast<float>(h) - (py + 0.5f)) * invHalfH;
    const float u = xNdc * cam.tanHalfFov;
    const float v = yNdc * cam.tanHalfFov;
    const float dx = cam.forward.x + cam.right.x * u + cam.up.x * v;
    const float dy = cam.forward.y + cam.right.y * u + cam.up.y * v;
    const float dz = cam.forward.z + cam.right.z * u + cam.up.z * v;
    const float len = std::max(1e-6f, std::sqrt(dx * dx + dy * dy + dz * dz));
    return {dx / len, dy / len, dz / len};
}

void GivinUpCover::onEvent(const SDL_Event& e, int w, int h) {
    if (w <= 0 || h <= 0) return;

    if (e.type == SDL_KEYDOWN) {
        if (e.key.keysym.sym == SDLK_c) {
            resetCamera();
        } else if (e.key.keysym.sym == SDLK_g) {
            triggerGlitch(1.0f, 0.42f);
            spawnPulse(objPos_.x, objPos_.y, objPos_.z, 1.15f);
            objVel_.z -= 1.6f;
        }
        return;
    }

    if (e.type == SDL_MOUSEWHEEL) {
        camDistTarget_ = std::clamp(camDistTarget_ - e.wheel.preciseY * 0.24f, 1.05f, 5.20f);
        return;
    }

    const Camera cam = buildCamera(false);
    auto intersectZ0 = [&](float px, float py, Vec2& out) -> bool {
        const Vec3 D = screenRay(cam, px, py, w, h);
        if (std::abs(D.z) < 0.04f) return false;
        const float t = (objPos_.z - cam.pos.z) / D.z;
        if (t <= 0.0f || t > 14.0f) return false;
        out.x = std::clamp(cam.pos.x + t * D.x, -1.15f, 1.15f);
        out.y = std::clamp(cam.pos.y + t * D.y, -1.15f, 1.15f);
        return true;
    };

    if (e.type == SDL_MOUSEBUTTONDOWN) {
        if (e.button.button == SDL_BUTTON_RIGHT) {
            const Uint32 now = e.button.timestamp ? e.button.timestamp : SDL_GetTicks();
            const int dcx = e.button.x - lastRightClickX_;
            const int dcy = e.button.y - lastRightClickY_;
            const bool doubleClick = (e.button.clicks >= 2) ||
                (lastRightClickMs_ != 0 && (now - lastRightClickMs_) <= 380 &&
                 (dcx * dcx + dcy * dcy) <= 400);
            if (doubleClick) {
                resetCamera();
                lastRightClickMs_ = 0;
            } else {
                orbiting_ = true;
                lastMouseX_ = e.button.x;
                lastMouseY_ = e.button.y;
                lastRightClickMs_ = now;
                lastRightClickX_ = e.button.x;
                lastRightClickY_ = e.button.y;
            }
            return;
        }

        if (e.button.button == SDL_BUTTON_LEFT) {
            Vec2 hit{};
            if (intersectZ0(static_cast<float>(e.button.x), static_cast<float>(e.button.y), hit)) {
                spawnPulse(hit.x, hit.y, objPos_.z + 0.04f, 1.15f);
                triggerGlitch(0.90f, 0.34f);

                // Sharp dimensional recoil kick away from cursor click.
                objVel_.z -= 1.45f;
                objVel_.x += (objPos_.x - hit.x) * 2.2f;
                objVel_.y += (objPos_.y - hit.y) * 2.2f;

                grabbed_ = true;
                grabTarget_ = {hit.x * 0.55f, hit.y * 0.55f, 0.0f};
            }
        }
        return;
    }

    if (e.type == SDL_MOUSEMOTION) {
        if (orbiting_) {
            if ((e.motion.state & SDL_BUTTON_RMASK) == 0) {
                orbiting_ = false;
            } else {
                const int dx = e.motion.x - lastMouseX_;
                const int dy = e.motion.y - lastMouseY_;
                lastMouseX_ = e.motion.x;
                lastMouseY_ = e.motion.y;
                if (dx * dx + dy * dy > 9) {
                    lastRightClickMs_ = 0;
                }
                camYawTarget_ -= static_cast<float>(dx) * 0.0065f;
                camPitchTarget_ = std::clamp(camPitchTarget_ + static_cast<float>(dy) * 0.0060f, -1.35f, 1.35f);
                return;
            }
        }
        if (grabbed_) {
            if ((e.motion.state & SDL_BUTTON_LMASK) == 0) {
                grabbed_ = false;
                return;
            }
            Vec2 hit{};
            if (intersectZ0(static_cast<float>(e.motion.x), static_cast<float>(e.motion.y), hit)) {
                grabTarget_ = {hit.x * 0.58f, hit.y * 0.58f, 0.0f};
            }
        }
        return;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        grabbed_ = false;
    }
}

void GivinUpCover::update(const Frame& f) {
    const float dt = std::clamp(f.dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    time_ += dt;
    stepped12_ = std::floor(time_ * 12.0f) / 12.0f;

    // Smooth audio channels + bass transient trigger.
    const float bassJump = f.audio.bass - prevBass_;
    prevBass_ = f.audio.bass;
    smoothBass_ = approach(smoothBass_, f.audio.bass, f.audio.bass > smoothBass_ ? 16.0f : 6.0f, dt);
    smoothMid_ = approach(smoothMid_, f.audio.mid, f.audio.mid > smoothMid_ ? 14.0f : 6.0f, dt);
    smoothTreble_ = approach(smoothTreble_, f.audio.treble, f.audio.treble > smoothTreble_ ? 16.0f : 7.0f, dt);
    smoothLevel_ = approach(smoothLevel_, f.audio.level, 10.0f, dt);

    // Smooth 60 FPS camera orbit & zoom.
    camYaw_ = approach(camYaw_, camYawTarget_, 11.0f, dt);
    camPitch_ = approach(camPitch_, camPitchTarget_, 11.0f, dt);
    camDist_ = approach(camDist_, camDistTarget_, 10.0f, dt);

    // Spring-damper physics on the 3D spider.
    const Vec3 goal = grabbed_ ? grabTarget_ : Vec3{0.0f, 0.025f * std::sin(time_ * 1.4f), 0.0f};
    const float stiffness = grabbed_ ? 92.0f : 56.0f;
    const float damping = grabbed_ ? 11.5f : 7.8f;

    objVel_.x += ((goal.x - objPos_.x) * stiffness - objVel_.x * damping) * dt;
    objVel_.y += ((goal.y - objPos_.y) * stiffness - objVel_.y * damping) * dt;
    objVel_.z += ((goal.z - objPos_.z) * stiffness - objVel_.z * damping) * dt;

    objPos_.x += objVel_.x * dt;
    objPos_.y += objVel_.y * dt;
    objPos_.z += objVel_.z * dt;

    // Dynamic 3D tilt proportional to position offset + velocity + idle hover.
    const float targetPitch = -objPos_.y * 0.45f + 0.04f * std::cos(time_ * 1.1f);
    const float targetYaw = objPos_.x * 0.55f + objVel_.x * 0.08f + 0.06f * std::sin(time_ * 0.9f);
    const float targetRoll = -objPos_.x * 0.14f - objVel_.x * 0.04f;
    objRot_.x = approach(objRot_.x, targetPitch, 14.0f, dt);
    objRot_.y = approach(objRot_.y, targetYaw, 14.0f, dt);
    objRot_.z = approach(objRot_.z, targetRoll, 14.0f, dt);

    // Spider-Verse glitch director (random gusts or strong bass hits).
    nextGlitchIn_ -= dt;
    if (nextGlitchIn_ <= 0.0f) {
        nextGlitchIn_ = lerpf(1.45f, 3.60f, rand01());
        triggerGlitch(lerpf(0.55f, 0.95f, rand01()), lerpf(0.18f, 0.36f, rand01()));
    } else if (bassJump > 0.14f && glitchTimer_ <= 0.02f) {
        triggerGlitch(clamp01(0.55f + bassJump * 1.5f), 0.24f);
    }

    if (glitchTimer_ > 0.0f) {
        glitchTimer_ = std::max(0.0f, glitchTimer_ - dt);
        if (glitchTimer_ <= 0.0f) glitchStrength_ = 0.0f;
    }

    const float targetGlitch = (glitchTimer_ > 0.0f) ? glitchStrength_ : 0.0f;
    glitchAmt_ = approach(glitchAmt_, targetGlitch, 24.0f, dt);
    spiderSense_ = std::max(0.0f, spiderSense_ - dt * 2.2f);
    glitchSeed_ = 1.0f + std::fmod(stepped12_ * 13.37f, 100.0f);

    // Periodic appearing/disappearing shader sweep:
    // 0.0 -> 2.8s: base cover shader; 2.8s -> 5.0s: alternate Spider-Verse shader sweeps across & vanishes.
    sweepClock_ += dt;
    if (sweepClock_ >= 5.2f) {
        sweepClock_ -= 5.2f;
        sweepStyle_ = (sweepStyle_ % 3) + 1;
    }

    // Update click shockwave rings.
    for (auto& p : pulses_) {
        if (!p.active) continue;
        p.age += dt;
        if (p.age >= p.maxAge) {
            p.active = false;
        }
    }
}

void GivinUpCover::draw(const Frame& f) {
    if (f.w <= 0 || f.h <= 0) return;
    if (!prog_ && !loadShader()) return;

    const Camera cam = buildCamera(f.preview);

    // Sweep phase in [0, 1] during the 2.8s..5.0s window, 0 outside.
    float sweepPhase = 0.0f;
    if (sweepClock_ > 2.8f && sweepClock_ < 5.0f) {
        sweepPhase = (sweepClock_ - 2.8f) / 2.2f;
    }

    // Reveal deeper 3D multiverse shards as camera orbits/zooms away from front cover view.
    const float angReveal = clamp01((std::abs(cam.forward.x) + std::abs(cam.forward.y)) * 1.35f);
    const float zoomReveal = smoothstep(2.35f, 1.50f, camDist_);
    const float orbitReveal = std::max(angReveal, zoomReveal);

    const float speed = std::sqrt(objVel_.x * objVel_.x + objVel_.y * objVel_.y + objVel_.z * objVel_.z);
    const float dynGlitch = std::max(glitchAmt_, clamp01(speed * 0.28f));

    float pABuf[kMaxPulses * 4]{};
    float pBBuf[kMaxPulses * 4]{};
    int pCount = 0;
    for (const auto& p : pulses_) {
        if (!p.active) continue;
        pABuf[pCount * 4 + 0] = p.origin.x;
        pABuf[pCount * 4 + 1] = p.origin.y;
        pABuf[pCount * 4 + 2] = p.origin.z;
        pABuf[pCount * 4 + 3] = clamp01(p.age / p.maxAge);

        pBBuf[pCount * 4 + 0] = p.styleId;
        pBBuf[pCount * 4 + 1] = p.intensity;
        if (++pCount >= kMaxPulses) break;
    }

    gl::UseProgram(prog_);
    gl::Uniform2f(u_.res, static_cast<float>(f.w), static_cast<float>(f.h));
    gl::Uniform3f(u_.camPos, cam.pos.x, cam.pos.y, cam.pos.z);
    gl::Uniform3f(u_.camFwd, cam.forward.x, cam.forward.y, cam.forward.z);
    gl::Uniform3f(u_.camRight, cam.right.x, cam.right.y, cam.right.z);
    gl::Uniform3f(u_.camUp, cam.up.x, cam.up.y, cam.up.z);
    gl::Uniform1f(u_.tanHalfFov, cam.tanHalfFov);

    gl::Uniform3f(u_.objPos, objPos_.x, objPos_.y, objPos_.z);
    gl::Uniform3f(u_.objRot, objRot_.x, objRot_.y, objRot_.z);
    gl::Uniform4f(u_.time, time_, stepped12_, dynGlitch, glitchSeed_);
    gl::Uniform4f(u_.audio, smoothBass_, smoothMid_, smoothTreble_, smoothLevel_);
    gl::Uniform4f(u_.style, sweepPhase, static_cast<float>(sweepStyle_), orbitReveal, spiderSense_);

    gl::Uniform1i(u_.pulseCount, pCount);
    if (pCount > 0) {
        gl::Uniform4fv(u_.pulseA, pCount, pABuf);
        gl::Uniform4fv(u_.pulseB, pCount, pBBuf);
    }

    gl::drawFullscreen();
}

} // namespace lc
