#include "songs/let-it-happen/LetItHappen.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace lc {

namespace {

// Downstream diagonal unit vector (top-left -> bottom-right, +s).
// The ball travels up-left (-s).
constexpr float kDirX = 0.6051f;
constexpr float kDirY = 0.7961f;
// Perpendicular unit normal pointing up-right (+n).
constexpr float kNormX = 0.7961f;
constexpr float kNormY = -0.6051f;

// Ball home position, radius, and resting vertical center.
constexpr float kHomeX = 0.06f;
constexpr float kHomeY = 0.28f;
constexpr float kBallR = 0.245f;
constexpr float kBallRestZ = kBallR * 0.56f;
constexpr float kBallGrabR = kBallR * 1.25f;

// Camera defaults: top-down (pitch ~ 89.7 deg) matches classic 2D Currents framing.
constexpr float kDefaultYaw = 0.0f;
constexpr float kDefaultPitch = 1.565f;
constexpr float kDefaultDist = 2.38f;
constexpr float kTanHalfFov = 0.42f;
constexpr float kArenaMaxR = 2.20f;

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

inline float wrapAngle(float a) {
    constexpr float kPi = 3.14159265358979323846f;
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

inline std::uint32_t hash2i(int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline float hash01(int x, int y) {
    return static_cast<float>(hash2i(x, y) & 0xFFFFu) * (1.0f / 65535.0f);
}

inline void clampArena(float& x, float& y) {
    const float r2 = x * x + y * y;
    if (r2 > kArenaMaxR * kArenaMaxR) {
        const float s = kArenaMaxR / std::sqrt(r2);
        x *= s;
        y *= s;
    }
}

} // namespace

LetItHappen::LetItHappen()
    : Song("Let It Happen", "Tame Impala", "src/songs/let-it-happen/sound.mp3", {214, 92, 160, 255}) {}

LetItHappen::~LetItHappen() {
    if (prog_ && gl::DeleteProgram) {
        gl::DeleteProgram(prog_);
        prog_ = 0;
    }
}

bool LetItHappen::loadShader() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/let-it-happen/shader.frag", &err);
    if (!next) {
        SDL_Log("LetItHappen shader reload failed: %s", err.c_str());
        return false;
    }
    if (prog_) gl::DeleteProgram(prog_);
    prog_ = next;

    u_.res = gl::GetUniformLocation(prog_, "uRes");
    u_.camPos = gl::GetUniformLocation(prog_, "uCamPos");
    u_.camForward = gl::GetUniformLocation(prog_, "uCamForward");
    u_.camRight = gl::GetUniformLocation(prog_, "uCamRight");
    u_.camDown = gl::GetUniformLocation(prog_, "uCamDown");
    u_.tanHalfFov = gl::GetUniformLocation(prog_, "uTanHalfFov");
    u_.home = gl::GetUniformLocation(prog_, "uHome");
    u_.ball = gl::GetUniformLocation(prog_, "uBall");
    u_.flow = gl::GetUniformLocation(prog_, "uFlow");
    u_.audio = gl::GetUniformLocation(prog_, "uAudio");
    u_.vortexCount = gl::GetUniformLocation(prog_, "uVortexCount");
    u_.vortices = gl::GetUniformLocation(prog_, "uVortices");
    u_.rippleCount = gl::GetUniformLocation(prog_, "uRippleCount");
    u_.rippleA = gl::GetUniformLocation(prog_, "uRippleA");
    u_.rippleB = gl::GetUniformLocation(prog_, "uRippleB");
    return true;
}

void LetItHappen::onOpen() {
    if (!prog_) loadShader();

    worldS_ = 0.0f;
    speed_ = 0.42f * 0.78f;
    screenS_ = 0.0f;
    screenVel_ = 0.0f;
    rollAngle_ = 0.0f;
    shedAccum_ = 0.0f;
    trailAccum_ = 0.0f;
    smoothBass_ = 0.0f;
    smoothMid_ = 0.0f;
    smoothTreble_ = 0.0f;
    bassPrev_ = 0.0f;
    time_ = 0.0f;
    nextSide_ = 1;
    shedCount_ = 0;
    nextVortex_ = 0;
    nextRipple_ = 0;
    for (auto& v : vortices_) v.active = false;
    for (auto& rp : ripples_) rp.active = false;

    camYaw_ = camYawTarget_ = kDefaultYaw;
    camPitch_ = camPitchTarget_ = kDefaultPitch;
    camDist_ = camDistTarget_ = kDefaultDist;
    orbiting_ = false;
    lastRightClickMs_ = 0;
    grabbed_ = false;
    paintingWater_ = false;

    for (int i = 0; i < 55; ++i) {
        stepPhysics(0.05f, 0.22f, 0.18f, 0.14f, 0.20f, false, true);
    }

    screenS_ = 0.44f;
    screenVel_ = -0.32f;
    ballX_ = kHomeX + screenS_ * kDirX;
    ballY_ = kHomeY + screenS_ * kDirY;
    ballZ_ = kBallRestZ;
    ballVx_ = screenVel_ * kDirX;
    ballVy_ = screenVel_ * kDirY;
    ballVz_ = 0.0f;
}

void LetItHappen::onClose() {
    orbiting_ = false;
    grabbed_ = false;
    paintingWater_ = false;
    camYaw_ = camYawTarget_ = kDefaultYaw;
    camPitch_ = camPitchTarget_ = kDefaultPitch;
    camDist_ = camDistTarget_ = kDefaultDist;
    lastRightClickMs_ = 0;
}

void LetItHappen::resetCamera() {
    camYaw_ = wrapAngle(camYaw_);
    camYawTarget_ = kDefaultYaw;
    camPitchTarget_ = kDefaultPitch;
    camDistTarget_ = kDefaultDist;
    orbiting_ = false;
    lastRightClickMs_ = 0;
}

void LetItHappen::onReload() {
    if (loadShader()) {
        SDL_Log("LetItHappen: reloaded shader.frag");
    }
}

LetItHappen::Camera LetItHappen::buildCamera(bool preview) const {
    const float yaw = preview ? kDefaultYaw : camYaw_;
    const float pitch = preview ? kDefaultPitch : camPitch_;
    const float dist = preview ? kDefaultDist : camDist_;

    const float tilt = smoothstep(1.48f, 0.85f, pitch);
    const Vec3 target{
        lerpf(0.0f, kHomeX, tilt),
        lerpf(0.0f, kHomeY, tilt),
        lerpf(0.0f, 0.08f, tilt),
    };

    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float sy = std::sin(yaw);
    const float cy = std::cos(yaw);

    const Vec3 pos{
        target.x + dist * cp * sy,
        target.y + dist * cp * cy,
        target.z + dist * sp,
    };

    const float fx = target.x - pos.x;
    const float fy = target.y - pos.y;
    const float fz = target.z - pos.z;
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    const Vec3 forward{fx / fl, fy / fl, fz / fl};

    const float rx = -forward.y;
    const float ry = forward.x;
    const float rl = std::sqrt(rx * rx + ry * ry);
    const Vec3 right = rl > 1e-6f ? Vec3{rx / rl, ry / rl, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};

    const float dx = right.y * forward.z;
    const float dy = -right.x * forward.z;
    const float dz = right.x * forward.y - right.y * forward.x;
    const float dl = std::sqrt(dx * dx + dy * dy + dz * dz);
    const Vec3 down{dx / dl, dy / dl, dz / dl};

    return Camera{pos, forward, right, down, kTanHalfFov};
}

LetItHappen::Vec3 LetItHappen::screenRay(const Camera& cam, float px, float py, int w, int h) const {
    const float invHalfH = 2.0f / static_cast<float>(std::max(1, h));
    const float xNdc = (px + 0.5f - 0.5f * static_cast<float>(w)) * invHalfH;
    const float yNdc = (py + 0.5f - 0.5f * static_cast<float>(h)) * invHalfH;
    const float u = xNdc * cam.tanHalfFov;
    const float v = yNdc * cam.tanHalfFov;
    const float dx = cam.forward.x + cam.right.x * u + cam.down.x * v;
    const float dy = cam.forward.y + cam.right.y * u + cam.down.y * v;
    const float dz = cam.forward.z + cam.right.z * u + cam.down.z * v;
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    return {dx / len, dy / len, dz / len};
}

void LetItHappen::onEvent(const SDL_Event& e, int w, int h) {
    if (w <= 0 || h <= 0) return;

    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_c) {
        resetCamera();
        return;
    }

    if (e.type == SDL_MOUSEWHEEL) {
        camDistTarget_ = std::clamp(camDistTarget_ - e.wheel.preciseY * 0.22f, 1.35f, 4.4f);
        return;
    }

    const Camera cam = buildCamera(false);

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
            const Vec3 D = screenRay(cam, static_cast<float>(e.button.x), static_cast<float>(e.button.y), w, h);

            const float ocx = cam.pos.x - ballX_;
            const float ocy = cam.pos.y - ballY_;
            const float ocz = cam.pos.z - ballZ_;
            const float b = ocx * D.x + ocy * D.y + ocz * D.z;
            const float c = ocx * ocx + ocy * ocy + ocz * ocz - kBallGrabR * kBallGrabR;
            const float disc = b * b - c;

            if (disc >= 0.0f && (-b - std::sqrt(disc)) > 0.0f) {
                grabbed_ = true;
                throwVx_ = 0.0f;
                throwVy_ = 0.0f;
                if (std::abs(D.z) > 1e-3f) {
                    const float tPlane = (ballZ_ - cam.pos.z) / D.z;
                    if (tPlane > 0.0f && tPlane < 10.0f) {
                        grabTargetX_ = cam.pos.x + tPlane * D.x;
                        grabTargetY_ = cam.pos.y + tPlane * D.y;
                        clampArena(grabTargetX_, grabTargetY_);
                        return;
                    }
                }
                grabTargetX_ = ballX_;
                grabTargetY_ = ballY_;
                return;
            }

            if (D.z < -0.02f) {
                const float tWater = -cam.pos.z / D.z;
                if (tWater > 0.0f && tWater <= 8.0f) {
                    float hx = cam.pos.x + tWater * D.x;
                    float hy = cam.pos.y + tWater * D.y;
                    clampArena(hx, hy);
                    paintingWater_ = true;
                    lastWaterX_ = hx;
                    lastWaterY_ = hy;
                    spawnRipple(hx, hy, 1.0f, 1.18f, 26.0f);
                    spawnWaterVortex(hx, hy, 0.095f);
                }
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
                camPitchTarget_ = std::clamp(camPitchTarget_ + static_cast<float>(dy) * 0.0060f, 0.24f, 1.565f);
                return;
            }
        }

        if ((e.motion.state & SDL_BUTTON_LMASK) == 0) {
            grabbed_ = false;
            paintingWater_ = false;
            return;
        }

        const Vec3 D = screenRay(cam, static_cast<float>(e.motion.x), static_cast<float>(e.motion.y), w, h);

        if (grabbed_ && D.z < -0.02f) {
            const float targetZ = kBallRestZ + 0.14f;
            const float tPlane = (targetZ - cam.pos.z) / D.z;
            if (tPlane > 0.0f && tPlane <= 10.0f) {
                grabTargetX_ = cam.pos.x + tPlane * D.x;
                grabTargetY_ = cam.pos.y + tPlane * D.y;
                clampArena(grabTargetX_, grabTargetY_);
            }
        } else if (paintingWater_ && D.z < -0.02f) {
            const float tWater = -cam.pos.z / D.z;
            if (tWater > 0.0f && tWater <= 8.0f) {
                float hx = cam.pos.x + tWater * D.x;
                float hy = cam.pos.y + tWater * D.y;
                clampArena(hx, hy);
                const float ddx = hx - lastWaterX_;
                const float ddy = hy - lastWaterY_;
                if (ddx * ddx + ddy * ddy >= 0.07f * 0.07f) {
                    spawnRipple(hx, hy, 0.70f, 1.10f, 28.0f);
                    const float sign = (ddx * kNormX + ddy * kNormY) >= 0.0f ? 1.0f : -1.0f;
                    spawnWaterVortex(hx, hy, sign * 0.075f);
                    lastWaterX_ = hx;
                    lastWaterY_ = hy;
                }
            }
        }
        return;
    }

    if (e.type == SDL_MOUSEBUTTONUP) {
        if (e.button.button == SDL_BUTTON_RIGHT) {
            orbiting_ = false;
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            if (grabbed_) {
                grabbed_ = false;
                ballVx_ = std::clamp(throwVx_, -6.5f, 6.5f);
                ballVy_ = std::clamp(throwVy_, -6.5f, 6.5f);
                const float spd = std::sqrt(ballVx_ * ballVx_ + ballVy_ * ballVy_);
                ballVz_ = std::min(2.4f, 0.28f * spd);
                spawnRipple(ballX_, ballY_, 0.85f, 1.25f, 24.0f);
            }
            paintingWater_ = false;
        }
    }
}

void LetItHappen::update(const Frame& f) {
    stepPhysics(f.dt, f.audio.bass, f.audio.mid, f.audio.treble, f.audio.level, f.playing, f.preview);
}

void LetItHappen::spawnRipple(float x, float y, float amp, float speed, float freq) {
    Ripple& rp = ripples_[nextRipple_];
    nextRipple_ = (nextRipple_ + 1) % ripples_.size();
    rp.x = x;
    rp.y = y;
    rp.amp = amp;
    rp.speed = speed;
    rp.freq = freq;
    rp.age = 0.0f;
    rp.maxAge = 2.6f;
    rp.active = true;
}

void LetItHappen::spawnWaterVortex(float x, float y, float strength) {
    const float homeX = kHomeX + screenS_ * kDirX;
    const float homeY = kHomeY + screenS_ * kDirY;
    const float dx = x - homeX;
    const float dy = y - homeY;
    const float sRel = dx * kDirX + dy * kDirY;
    const float nRel = dx * kNormX + dy * kNormY;

    Vortex& v = vortices_[nextVortex_];
    nextVortex_ = (nextVortex_ + 1) % vortices_.size();
    v.worldS = worldS_ + sRel;
    v.n = nRel;
    v.vn = 0.0f;
    v.gamma = strength;
    v.sigma0 = 0.075f;
    v.age = 0.0f;
    v.maxAge = 3.8f;
    v.active = true;
}

void LetItHappen::stepPhysics(float dt, float bass, float mid, float treble, float level,
                              bool playing, bool preview) {
    dt = std::clamp(dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    time_ += dt;
    smoothBass_ = approach(smoothBass_, bass, bass > smoothBass_ ? 14.0f : 5.0f, dt);
    smoothMid_ = approach(smoothMid_, mid, mid > smoothMid_ ? 12.0f : 5.0f, dt);
    smoothTreble_ = approach(smoothTreble_, treble, treble > smoothTreble_ ? 14.0f : 6.0f, dt);

    if (!preview) {
        camYaw_ = approach(camYaw_, camYawTarget_, 11.0f, dt);
        camPitch_ = approach(camPitch_, camPitchTarget_, 11.0f, dt);
        camDist_ = approach(camDist_, camDistTarget_, 11.0f, dt);
    }

    const float drive = preview
        ? 0.78f
        : (playing ? (1.0f + 0.55f * smoothBass_ + 0.25f * level) : 0.22f);

    speed_ = approach(speed_, 0.42f * drive, 4.5f, dt);

    const float ds = speed_ * dt;
    worldS_ -= ds;

    if (preview) {
        screenS_ = 0.0f;
        screenVel_ = 0.0f;
    } else {
        const float bassImpulse = std::max(0.0f, bass - bassPrev_);
        screenVel_ -= bassImpulse * 0.48f;

        const float targetS = -0.10f * smoothBass_ - 0.035f * std::sin(time_ * 0.65f);
        const float accel = 11.0f * (targetS - screenS_) - 5.2f * screenVel_;
        screenVel_ += accel * dt;
        screenS_ = std::clamp(screenS_ + screenVel_ * dt, -0.22f, 0.60f);
    }
    bassPrev_ = bass;

    const float homeX = kHomeX + screenS_ * kDirX;
    const float homeY = kHomeY + screenS_ * kDirY;

    if (preview) {
        ballX_ = homeX;
        ballY_ = homeY;
        ballZ_ = kBallRestZ;
        ballVx_ = ballVy_ = ballVz_ = 0.0f;
        rollAngle_ += ds / kBallR;
    } else if (grabbed_) {
        const float oldX = ballX_;
        const float oldY = ballY_;
        ballX_ = approach(ballX_, grabTargetX_, 24.0f, dt);
        ballY_ = approach(ballY_, grabTargetY_, 24.0f, dt);
        ballZ_ = approach(ballZ_, kBallRestZ + 0.14f, 18.0f, dt);

        const float ivx = (ballX_ - oldX) / dt;
        const float ivy = (ballY_ - oldY) / dt;
        throwVx_ = approach(throwVx_, ivx, 20.0f, dt);
        throwVy_ = approach(throwVy_, ivy, 20.0f, dt);
        ballVx_ = throwVx_;
        ballVy_ = throwVy_;
        ballVz_ = 0.0f;

        const float dragSpeed = std::sqrt(ivx * ivx + ivy * ivy);
        rollAngle_ += (ds + dragSpeed * dt) / kBallR;
        trailAccum_ += dragSpeed * dt;
        if (trailAccum_ >= 0.18f) {
            trailAccum_ = 0.0f;
            spawnRipple(ballX_, ballY_, 0.40f, 1.0f, 26.0f);
        }
    } else {
        const float oldX = ballX_;
        const float oldY = ballY_;
        const float oldZ = ballZ_;

        const float ax = 7.5f * (homeX - ballX_) - 2.6f * ballVx_;
        const float ay = 7.5f * (homeY - ballY_) - 2.6f * ballVy_;
        ballVx_ += ax * dt;
        ballVy_ += ay * dt;
        ballX_ += ballVx_ * dt;
        ballY_ += ballVy_ * dt;

        if (ballZ_ > kBallRestZ + 0.005f) {
            ballVz_ -= 9.5f * dt;
        } else {
            const float az = 28.0f * (kBallRestZ - ballZ_) - 8.0f * ballVz_;
            ballVz_ += az * dt;
        }
        ballZ_ += ballVz_ * dt;

        if (oldZ > kBallRestZ && ballZ_ <= kBallRestZ && ballVz_ < -0.35f) {
            const float impact = std::clamp(-ballVz_ * 0.45f, 0.35f, 1.35f);
            spawnRipple(ballX_, ballY_, impact, 1.25f, 24.0f);
            ballVz_ = -ballVz_ * 0.30f;
            ballZ_ = kBallRestZ;
        }

        const float moveDist = std::sqrt((ballX_ - oldX) * (ballX_ - oldX) + (ballY_ - oldY) * (ballY_ - oldY));
        const float moveSpeed = moveDist / dt;
        rollAngle_ += (ds + moveDist) / kBallR;

        if (ballZ_ < kBallRestZ + 0.16f && moveSpeed > 0.6f) {
            trailAccum_ += moveDist;
            if (trailAccum_ >= 0.14f) {
                trailAccum_ = 0.0f;
                spawnRipple(ballX_, ballY_, std::min(0.65f, 0.22f * moveSpeed), 1.05f, 26.0f);
                const float sideSign = ((ballVx_ * kNormX + ballVy_ * kNormY) >= 0.0f) ? 1.0f : -1.0f;
                spawnWaterVortex(ballX_, ballY_, sideSign * std::min(0.09f, 0.03f * moveSpeed));
            }
        }
    }

    shedAccum_ += ds;
    while (shedAccum_ >= 0.175f) {
        shedAccum_ -= 0.175f;
        spawnVortexPair(smoothBass_, smoothMid_, level);
    }

    for (auto& v : vortices_) {
        if (!v.active) continue;
        v.age += dt;
        if (v.age >= v.maxAge) {
            v.active = false;
            continue;
        }
        v.worldS += 0.03f * dt;
        v.n += v.vn * dt;
    }

    for (auto& rp : ripples_) {
        if (!rp.active) continue;
        rp.age += dt;
        if (rp.age >= rp.maxAge) {
            rp.active = false;
        }
    }
}

void LetItHappen::spawnVortexPair(float bass, float mid, float level) {
    nextSide_ = -nextSide_;
    ++shedCount_;

    const float side = static_cast<float>(nextSide_);
    const float jitter = hash01(shedCount_, nextSide_ + 7) * 2.0f - 1.0f;
    const float absJ = std::abs(jitter);

    {
        Vortex& v = vortices_[nextVortex_];
        nextVortex_ = (nextVortex_ + 1) % vortices_.size();
        v.worldS = worldS_ + 0.85f * kBallR;
        v.n = side * (0.42f * kBallR + 0.04f * jitter);
        v.vn = side * (0.045f + 0.04f * mid);
        v.gamma = side * (0.095f + 0.055f * bass + 0.025f * level);
        v.sigma0 = 0.075f;
        v.age = 0.0f;
        v.maxAge = 5.5f;
        v.active = true;
    }

    {
        Vortex& v = vortices_[nextVortex_];
        nextVortex_ = (nextVortex_ + 1) % vortices_.size();
        const float nPos = side * (1.28f * kBallR + 0.35f * absJ);
        v.worldS = worldS_ + (0.55f + 0.25f * absJ) * kBallR;
        v.n = nPos;
        v.vn = (nPos < 0.0f) ? -0.095f : 0.07f;
        v.gamma = -side * (0.068f + 0.035f * mid);
        v.sigma0 = 0.060f;
        v.age = 0.0f;
        v.maxAge = 5.0f;
        v.active = true;
    }
}

void LetItHappen::draw(const Frame& f) {
    if (f.w <= 0 || f.h <= 0) return;
    if (!prog_ && !loadShader()) return;

    const Camera cam = buildCamera(f.preview);
    const float homeX = kHomeX + screenS_ * kDirX;
    const float homeY = kHomeY + screenS_ * kDirY;
    const float submerge = clamp01(1.0f - (ballZ_ - kBallRestZ) / (kBallR * 1.15f));
    const float camPitchEff = f.preview ? kDefaultPitch : camPitch_;

    float vBuf[kMaxVortices * 4]{};
    int vCount = 0;
    for (const auto& v : vortices_) {
        if (!v.active) continue;
        const float lifeT = v.age / v.maxAge;
        const float env = smoothstep(0.0f, 0.12f, lifeT) * (1.0f - smoothstep(0.55f, 1.0f, lifeT));
        if (env <= 0.001f) continue;

        const float sigma = std::sqrt(v.sigma0 * v.sigma0 + 0.0042f * v.age);
        const float sRelV = v.worldS - worldS_;
        vBuf[vCount * 4 + 0] = homeX + sRelV * kDirX + v.n * kNormX;
        vBuf[vCount * 4 + 1] = homeY + sRelV * kDirY + v.n * kNormY;
        vBuf[vCount * 4 + 2] = 1.0f / (2.0f * sigma * sigma);
        vBuf[vCount * 4 + 3] = v.gamma * env * (v.sigma0 / sigma);
        if (++vCount >= kMaxVortices) break;
    }

    float rABuf[kMaxRipples * 4]{};
    float rBBuf[kMaxRipples * 4]{};
    int rCount = 0;
    for (const auto& rp : ripples_) {
        if (!rp.active) continue;
        const float lifeFade = 1.0f - smoothstep(0.15f, 1.0f, rp.age / rp.maxAge);
        if (lifeFade <= 0.001f) continue;

        rABuf[rCount * 4 + 0] = rp.x;
        rABuf[rCount * 4 + 1] = rp.y;
        rABuf[rCount * 4 + 2] = rp.speed * rp.age;
        rABuf[rCount * 4 + 3] = rp.amp * lifeFade;

        rBBuf[rCount * 4 + 0] = rp.freq;
        rBBuf[rCount * 4 + 1] = 1.0f / (2.0f * 0.11f * 0.11f);
        if (++rCount >= kMaxRipples) break;
    }

    gl::UseProgram(prog_);
    gl::Uniform2f(u_.res, static_cast<float>(f.w), static_cast<float>(f.h));
    gl::Uniform3f(u_.camPos, cam.pos.x, cam.pos.y, cam.pos.z);
    gl::Uniform3f(u_.camForward, cam.forward.x, cam.forward.y, cam.forward.z);
    gl::Uniform3f(u_.camRight, cam.right.x, cam.right.y, cam.right.z);
    gl::Uniform3f(u_.camDown, cam.down.x, cam.down.y, cam.down.z);
    gl::Uniform1f(u_.tanHalfFov, cam.tanHalfFov);
    gl::Uniform2f(u_.home, homeX, homeY);
    gl::Uniform4f(u_.ball, ballX_, ballY_, ballZ_, kBallR);
    gl::Uniform4f(u_.flow, worldS_, rollAngle_, time_, submerge);
    gl::Uniform4f(u_.audio, smoothBass_, smoothMid_, smoothTreble_, camPitchEff);

    gl::Uniform1i(u_.vortexCount, vCount);
    if (vCount > 0) gl::Uniform4fv(u_.vortices, vCount, vBuf);
    gl::Uniform1i(u_.rippleCount, rCount);
    if (rCount > 0) {
        gl::Uniform4fv(u_.rippleA, rCount, rABuf);
        gl::Uniform4fv(u_.rippleB, rCount, rBBuf);
    }

    gl::drawFullscreen();
}

} // namespace lc
