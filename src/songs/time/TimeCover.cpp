#include "songs/time/TimeCover.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace lc {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kSqrt3Half = 0.86602540378f;

constexpr float kHomeX = 0.0f;
constexpr float kHomeY = -0.02f;
constexpr float kPrismR = 0.54f;
constexpr float kPrismHalfZ = 0.28f;

// Fixed constant white light source hitting left face at ~(-0.22, +0.16) at 45 deg.
constexpr float kSrcX = -2.731f;
constexpr float kSrcY = -0.513f;
constexpr float kSrcDirX = 0.9659258f;  // cos(15 deg)
constexpr float kSrcDirY = 0.2588190f;  // sin(15 deg)

// Camera defaults: front-on from +z looking toward (0, 0, 0).
constexpr float kDefaultYaw = 0.0f;
constexpr float kDefaultPitch = 0.0f;
constexpr float kDefaultDist = 2.38f;
constexpr float kTanHalfFov = 0.42f;

inline float clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

inline float smoothstep(float e0, float e1, float x) {
    const float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

inline float approach(float cur, float target, float speed, float dt) {
    return target + (cur - target) * std::exp(-speed * dt);
}

inline float wrapAngle(float a) {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

inline float dot2(float ax, float ay, float bx, float by) {
    return ax * bx + ay * by;
}

bool refract2D(float dx, float dy, float nx, float ny, float eta, float& ox, float& oy) {
    // Expects unit direction (dx, dy) and unit normal (nx, ny) pointing AGAINST (dx, dy).
    const float cosI = -(dx * nx + dy * ny);
    const float sin2T = eta * eta * (1.0f - cosI * cosI);
    if (sin2T > 1.0f) return false; // Total Internal Reflection
    const float cosT = std::sqrt(std::max(0.0f, 1.0f - sin2T));
    ox = eta * dx + (eta * cosI - cosT) * nx;
    oy = eta * dy + (eta * cosI - cosT) * ny;
    const float len = std::sqrt(ox * ox + oy * oy);
    if (len > 1e-6f) {
        ox /= len;
        oy /= len;
    }
    return true;
}

void reflect2D(float dx, float dy, float nx, float ny, float& ox, float& oy) {
    const float d = dx * nx + dy * ny;
    ox = dx - 2.0f * d * nx;
    oy = dy - 2.0f * d * ny;
    const float len = std::sqrt(ox * ox + oy * oy);
    if (len > 1e-6f) {
        ox /= len;
        oy /= len;
    }
}

bool intersectRaySegment(float ox, float oy, float dx, float dy,
                         float ax, float ay, float bx, float by,
                         float& outT) {
    const float sx = bx - ax;
    const float sy = by - ay;
    const float denom = dx * sy - dy * sx;
    if (std::abs(denom) < 1e-7f) return false;
    const float qx = ax - ox;
    const float qy = ay - oy;
    const float t = (qx * sy - qy * sx) / denom;
    const float u = (qx * dy - qy * dx) / denom;
    if (t > 1e-4f && u >= -1e-3f && u <= 1.001f) {
        outT = t;
        return true;
    }
    return false;
}

} // namespace

TimeCover::TimeCover()
    : Song("Time", "Pink Floyd", "src/songs/time/sound.mp3", {220, 72, 130, 255}) {}

TimeCover::~TimeCover() {
    if (prog_ && gl::DeleteProgram) {
        gl::DeleteProgram(prog_);
        prog_ = 0;
    }
}

bool TimeCover::loadShader() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/time/shader.frag", &err);
    if (!next) {
        SDL_Log("TimeCover shader reload failed: %s", err.c_str());
        return false;
    }
    if (prog_) gl::DeleteProgram(prog_);
    prog_ = next;

    u_.res = gl::GetUniformLocation(prog_, "uRes");
    u_.camPos = gl::GetUniformLocation(prog_, "uCamPos");
    u_.camForward = gl::GetUniformLocation(prog_, "uCamForward");
    u_.camRight = gl::GetUniformLocation(prog_, "uCamRight");
    u_.camUp = gl::GetUniformLocation(prog_, "uCamUp");
    u_.tanHalfFov = gl::GetUniformLocation(prog_, "uTanHalfFov");

    u_.prismPose = gl::GetUniformLocation(prog_, "uPrismPose");
    u_.prismHalfZ = gl::GetUniformLocation(prog_, "uPrismHalfZ");
    u_.whiteStart = gl::GetUniformLocation(prog_, "uWhiteStart");
    u_.whiteEnd = gl::GetUniformLocation(prog_, "uWhiteEnd");
    u_.hitPrism = gl::GetUniformLocation(prog_, "uHitPrism");
    u_.reflStart = gl::GetUniformLocation(prog_, "uReflStart");
    u_.reflDir = gl::GetUniformLocation(prog_, "uReflDir");
    u_.reflStrength = gl::GetUniformLocation(prog_, "uReflStrength");

    u_.entry = gl::GetUniformLocation(prog_, "uEntry");
    u_.exit1 = gl::GetUniformLocation(prog_, "uExit1");
    u_.exit2 = gl::GetUniformLocation(prog_, "uExit2");
    u_.outPos = gl::GetUniformLocation(prog_, "uOutPos");
    u_.outDir = gl::GetUniformLocation(prog_, "uOutDir");
    u_.rayFlags = gl::GetUniformLocation(prog_, "uRayFlags");

    u_.audio = gl::GetUniformLocation(prog_, "uAudio");
    u_.tilt = gl::GetUniformLocation(prog_, "uTilt");
    return true;
}

void TimeCover::onOpen() {
    if (!prog_) loadShader();

    prismX_ = kHomeX;
    prismY_ = kHomeY;
    prismVx_ = 0.0f;
    prismVy_ = 0.0f;
    prismAngle_ = 0.0f;
    prismAngVel_ = 0.0f;

    grabbed_ = false;
    spinning_ = false;
    keyQ_ = false;
    keyE_ = false;
    throwVel_ = {};

    camYaw_ = camYawTarget_ = kDefaultYaw;
    camPitch_ = camPitchTarget_ = kDefaultPitch;
    camDist_ = camDistTarget_ = kDefaultDist;
    orbiting_ = false;
    lastRightClickMs_ = 0;

    smoothBass_ = 0.0f;
    smoothMid_ = 0.0f;
    smoothTreble_ = 0.0f;
    time_ = 0.0f;
}

void TimeCover::onClose() {
    grabbed_ = false;
    spinning_ = false;
    orbiting_ = false;
    keyQ_ = false;
    keyE_ = false;
    camYaw_ = camYawTarget_ = kDefaultYaw;
    camPitch_ = camPitchTarget_ = kDefaultPitch;
    camDist_ = camDistTarget_ = kDefaultDist;
    lastRightClickMs_ = 0;
}

void TimeCover::resetCamera() {
    camYaw_ = wrapAngle(camYaw_);
    camYawTarget_ = kDefaultYaw;
    camPitchTarget_ = kDefaultPitch;
    camDistTarget_ = kDefaultDist;
    orbiting_ = false;
    lastRightClickMs_ = 0;
}

void TimeCover::onReload() {
    if (loadShader()) {
        SDL_Log("TimeCover: reloaded shader.frag");
    }
}

TimeCover::Camera TimeCover::buildCamera(bool preview) const {
    const float yaw = preview ? kDefaultYaw : camYaw_;
    const float pitch = preview ? kDefaultPitch : camPitch_;
    const float dist = preview ? kDefaultDist : camDist_;

    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float sy = std::sin(yaw);
    const float cy = std::cos(yaw);

    const Vec3 pos{
        dist * cp * sy,
        dist * sp,
        dist * cp * cy,
    };

    const float fl = std::sqrt(pos.x * pos.x + pos.y * pos.y + pos.z * pos.z);
    const Vec3 forward{-pos.x / fl, -pos.y / fl, -pos.z / fl};

    // worldUp = (0, 1, 0) -> right = normalize(cross(forward, worldUp))
    const float rx = -forward.z;
    const float ry = 0.0f;
    const float rz = forward.x;
    const float rl = std::sqrt(rx * rx + rz * rz);
    const Vec3 right = rl > 1e-6f ? Vec3{rx / rl, ry, rz / rl} : Vec3{1.0f, 0.0f, 0.0f};

    // up = normalize(cross(right, forward))
    const float ux = right.y * forward.z - right.z * forward.y;
    const float uy = right.z * forward.x - right.x * forward.z;
    const float uz = right.x * forward.y - right.y * forward.x;
    const float ul = std::sqrt(ux * ux + uy * uy + uz * uz);
    const Vec3 up{ux / ul, uy / ul, uz / ul};

    return Camera{pos, forward, right, up, kTanHalfFov};
}

TimeCover::Vec3 TimeCover::screenRay(const Camera& cam, float px, float py, int w, int h) const {
    const float invHalfH = 2.0f / static_cast<float>(std::max(1, h));
    const float xNdc = (px + 0.5f - 0.5f * static_cast<float>(w)) * invHalfH;
    const float yNdc = (0.5f * static_cast<float>(h) - (py + 0.5f)) * invHalfH;
    const float u = xNdc * cam.tanHalfFov;
    const float v = yNdc * cam.tanHalfFov;
    const float dx = cam.forward.x + cam.right.x * u + cam.up.x * v;
    const float dy = cam.forward.y + cam.right.y * u + cam.up.y * v;
    const float dz = cam.forward.z + cam.right.z * u + cam.up.z * v;
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    return {dx / len, dy / len, dz / len};
}

bool TimeCover::hitPrism3D(const Camera& cam, const Vec3& D) const {
    // Transform ray into prism local coordinates.
    const float ox = cam.pos.x - prismX_;
    const float oy = cam.pos.y - prismY_;
    const float oz = cam.pos.z;

    const float ca = std::cos(-prismAngle_);
    const float sa = std::sin(-prismAngle_);
    const float lox = ox * ca - oy * sa;
    const float loy = ox * sa + oy * ca;
    const float ldx = D.x * ca - D.y * sa;
    const float ldy = D.x * sa + D.y * ca;

    float tMin = 0.0f;
    float tMax = 1e9f;

    auto clipPlane = [&](float nx, float ny, float nz, float d) -> bool {
        const float denom = nx * ldx + ny * ldy + nz * D.z;
        const float num = d - (nx * lox + ny * loy + nz * oz);
        if (std::abs(denom) < 1e-6f) return num >= 0.0f;
        const float t = num / denom;
        if (denom > 0.0f) tMax = std::min(tMax, t);
        else tMin = std::max(tMin, t);
        return tMin <= tMax;
    };

    const float padR = kPrismR * 1.12f;
    const float halfR = 0.5f * padR;
    const float halfZ = kPrismHalfZ * 1.10f;

    if (!clipPlane(-kSqrt3Half, 0.5f, 0.0f, halfR)) return false;
    if (!clipPlane(0.0f, -1.0f, 0.0f, halfR)) return false;
    if (!clipPlane(kSqrt3Half, 0.5f, 0.0f, halfR)) return false;
    if (!clipPlane(0.0f, 0.0f, 1.0f, halfZ)) return false;
    if (!clipPlane(0.0f, 0.0f, -1.0f, halfZ)) return false;
    return tMax > 0.0f;
}

void TimeCover::onEvent(const SDL_Event& e, int w, int h) {
    if (w <= 0 || h <= 0) return;

    if (e.type == SDL_KEYDOWN) {
        if (e.key.keysym.sym == SDLK_c) {
            resetCamera();
        } else if (e.key.keysym.sym == SDLK_q) {
            keyQ_ = true;
        } else if (e.key.keysym.sym == SDLK_e) {
            keyE_ = true;
        }
        return;
    }

    if (e.type == SDL_KEYUP) {
        if (e.key.keysym.sym == SDLK_q) keyQ_ = false;
        else if (e.key.keysym.sym == SDLK_e) keyE_ = false;
        return;
    }

    if (e.type == SDL_MOUSEWHEEL) {
        camDistTarget_ = std::clamp(camDistTarget_ - e.wheel.preciseY * 0.22f, 1.35f, 4.5f);
        return;
    }

    const Camera cam = buildCamera(false);

    auto intersectZ0 = [&](float px, float py, Vec2& out) -> bool {
        const Vec3 D = screenRay(cam, px, py, w, h);
        if (std::abs(D.z) < 0.04f) return false;
        const float t = -cam.pos.z / D.z;
        if (t <= 0.0f || t > 12.0f) return false;
        out.x = std::clamp(cam.pos.x + t * D.x, -2.0f, 2.0f);
        out.y = std::clamp(cam.pos.y + t * D.y, -1.4f, 1.4f);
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
            Vec2 hitZ0{};
            const bool validPlane = intersectZ0(static_cast<float>(e.button.x), static_cast<float>(e.button.y), hitZ0);

            if (hitPrism3D(cam, D) && validPlane) {
                grabbed_ = true;
                throwVel_ = {};
                grabTarget_ = hitZ0;

                const float wx = hitZ0.x - prismX_;
                const float wy = hitZ0.y - prismY_;
                const float ca = std::cos(-prismAngle_);
                const float sa = std::sin(-prismAngle_);
                grabLocalOffset_.x = wx * ca - wy * sa;
                grabLocalOffset_.y = wx * sa + wy * ca;
            } else if (validPlane) {
                spinning_ = true;
                spinLastCursorAng_ = std::atan2(hitZ0.y - prismY_, hitZ0.x - prismX_);
                spinTargetAngle_ = prismAngle_;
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
                camPitchTarget_ = std::clamp(camPitchTarget_ + static_cast<float>(dy) * 0.0060f, -1.25f, 1.25f);
                return;
            }
        }

        if ((e.motion.state & SDL_BUTTON_LMASK) == 0) {
            grabbed_ = false;
            spinning_ = false;
            return;
        }

        Vec2 hitZ0{};
        if (grabbed_ && intersectZ0(static_cast<float>(e.motion.x), static_cast<float>(e.motion.y), hitZ0)) {
            grabTarget_ = hitZ0;
        } else if (spinning_ && intersectZ0(static_cast<float>(e.motion.x), static_cast<float>(e.motion.y), hitZ0)) {
            const float curAng = std::atan2(hitZ0.y - prismY_, hitZ0.x - prismX_);
            const float delta = wrapAngle(curAng - spinLastCursorAng_);
            spinLastCursorAng_ = curAng;
            spinTargetAngle_ += delta;
        }
        return;
    }

    if (e.type == SDL_MOUSEBUTTONUP) {
        if (e.button.button == SDL_BUTTON_RIGHT) {
            orbiting_ = false;
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            if (grabbed_) {
                grabbed_ = false;
                prismVx_ = std::clamp(throwVel_.x, -6.0f, 6.0f);
                prismVy_ = std::clamp(throwVel_.y, -6.0f, 6.0f);
                const float rx = grabLocalOffset_.x * std::cos(prismAngle_) - grabLocalOffset_.y * std::sin(prismAngle_);
                const float ry = grabLocalOffset_.x * std::sin(prismAngle_) + grabLocalOffset_.y * std::cos(prismAngle_);
                prismAngVel_ += std::clamp((rx * prismVy_ - ry * prismVx_) * 1.4f, -6.0f, 6.0f);
            }
            spinning_ = false;
        }
    }
}

void TimeCover::update(const Frame& f) {
    float dt = std::clamp(f.dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    time_ += dt;
    smoothBass_ = approach(smoothBass_, f.audio.bass, f.audio.bass > smoothBass_ ? 14.0f : 5.0f, dt);
    smoothMid_ = approach(smoothMid_, f.audio.mid, f.audio.mid > smoothMid_ ? 12.0f : 5.0f, dt);
    smoothTreble_ = approach(smoothTreble_, f.audio.treble, f.audio.treble > smoothTreble_ ? 14.0f : 6.0f, dt);

    if (!f.preview) {
        camYaw_ = approach(camYaw_, camYawTarget_, 11.0f, dt);
        camPitch_ = approach(camPitch_, camPitchTarget_, 11.0f, dt);
        camDist_ = approach(camDist_, camDistTarget_, 11.0f, dt);
    }

    if (f.preview) {
        prismX_ = kHomeX;
        prismY_ = kHomeY;
        prismAngle_ = 0.0f;
        prismVx_ = prismVy_ = prismAngVel_ = 0.0f;
        return;
    }

    if (keyQ_) prismAngVel_ += 4.5f * dt;
    if (keyE_) prismAngVel_ -= 4.5f * dt;

    if (grabbed_) {
        const float oldX = prismX_;
        const float oldY = prismY_;

        const float ca = std::cos(prismAngle_);
        const float sa = std::sin(prismAngle_);
        const float rx = grabLocalOffset_.x * ca - grabLocalOffset_.y * sa;
        const float ry = grabLocalOffset_.x * sa + grabLocalOffset_.y * ca;

        const float targetCx = grabTarget_.x - rx;
        const float targetCy = grabTarget_.y - ry;
        prismX_ = approach(prismX_, targetCx, 22.0f, dt);
        prismY_ = approach(prismY_, targetCy, 22.0f, dt);

        const float fx = targetCx - oldX;
        const float fy = targetCy - oldY;
        const float torque = (rx * fy - ry * fx) * 14.0f;
        prismAngVel_ += (torque - 4.0f * prismAngVel_) * dt;
        prismAngle_ = wrapAngle(prismAngle_ + prismAngVel_ * dt);

        const float ivx = (prismX_ - oldX) / dt;
        const float ivy = (prismY_ - oldY) / dt;
        throwVel_.x = approach(throwVel_.x, ivx, 20.0f, dt);
        throwVel_.y = approach(throwVel_.y, ivy, 20.0f, dt);
        prismVx_ = throwVel_.x;
        prismVy_ = throwVel_.y;
    } else if (spinning_) {
        const float ax = 6.5f * (kHomeX - prismX_) - 3.0f * prismVx_;
        const float ay = 6.5f * (kHomeY - prismY_) - 3.0f * prismVy_;
        prismVx_ += ax * dt;
        prismVy_ += ay * dt;
        prismX_ += prismVx_ * dt;
        prismY_ += prismVy_ * dt;

        const float oldAng = prismAngle_;
        prismAngle_ = approach(prismAngle_, spinTargetAngle_, 18.0f, dt);
        prismAngVel_ = (prismAngle_ - oldAng) / dt;
    } else {
        // Elastic spring always pulls prism back home to (kHomeX, kHomeY) and upright 0 rad.
        const float targetY = kHomeY + 0.012f * smoothBass_ * std::sin(time_ * 2.2f);
        const float ax = 7.2f * (kHomeX - prismX_) - 2.8f * prismVx_;
        const float ay = 7.2f * (targetY - prismY_) - 2.8f * prismVy_;
        prismVx_ += ax * dt;
        prismVy_ += ay * dt;
        prismX_ += prismVx_ * dt;
        prismY_ += prismVy_ * dt;

        const float angErr = wrapAngle(-prismAngle_);
        const float aAng = 9.0f * angErr - 3.2f * prismAngVel_;
        prismAngVel_ += aAng * dt;
        prismAngle_ = wrapAngle(prismAngle_ + prismAngVel_ * dt);
    }
}

TimeCover::RayTrace TimeCover::traceOptics() const {
    RayTrace tr;
    tr.whiteStart = {kSrcX, kSrcY};

    const float ca = std::cos(prismAngle_);
    const float sa = std::sin(prismAngle_);
    auto toWorldPos = [&](float lx, float ly) -> Vec2 {
        return {prismX_ + lx * ca - ly * sa, prismY_ + lx * sa + ly * ca};
    };
    auto toWorldDir = [&](float lx, float ly) -> Vec2 {
        return {lx * ca - ly * sa, lx * sa + ly * ca};
    };

    const Vec2 V[3] = {
        toWorldPos(0.0f, kPrismR),
        toWorldPos(-kSqrt3Half * kPrismR, -0.5f * kPrismR),
        toWorldPos(kSqrt3Half * kPrismR, -0.5f * kPrismR),
    };
    const Vec2 N[3] = {
        toWorldDir(-kSqrt3Half, 0.5f),
        toWorldDir(0.0f, -1.0f),
        toWorldDir(kSqrt3Half, 0.5f),
    };

    // 1. Intersect incoming constant white beam with the prism's 3 faces.
    int entryFace = -1;
    float bestT = 1e9f;
    for (int f = 0; f < 3; ++f) {
        if (dot2(kSrcDirX, kSrcDirY, N[f].x, N[f].y) >= -1e-4f) continue;
        const Vec2& A = V[f];
        const Vec2& B = V[(f + 1) % 3];
        float t = 0.0f;
        if (intersectRaySegment(kSrcX, kSrcY, kSrcDirX, kSrcDirY, A.x, A.y, B.x, B.y, t)) {
            if (t < bestT) {
                bestT = t;
                entryFace = f;
            }
        }
    }

    if (entryFace < 0) {
        tr.hitPrism = false;
        tr.whiteEnd = {kSrcX + kSrcDirX * 9.0f, kSrcY + kSrcDirY * 9.0f};
        return tr;
    }

    tr.hitPrism = true;
    tr.pEntry = {kSrcX + bestT * kSrcDirX, kSrcY + bestT * kSrcDirY};
    tr.whiteEnd = tr.pEntry;

    // Outer glass Fresnel reflection.
    const Vec2& Nin = N[entryFace];
    const float cosI = clamp01(-dot2(kSrcDirX, kSrcDirY, Nin.x, Nin.y));
    const float fTerm = 1.0f - cosI;
    tr.reflStrength = 0.06f + 0.55f * (fTerm * fTerm * fTerm * fTerm);
    tr.reflStart = tr.pEntry;
    reflect2D(kSrcDirX, kSrcDirY, Nin.x, Nin.y, tr.reflDir.x, tr.reflDir.y);

    // 2. Trace 7 chromatic dispersion rays (n = 1.380 .. 1.530).
    for (int i = 0; i < kNumRays; ++i) {
        const float n = 1.380f + 0.025f * static_cast<float>(i);
        float dx = 0.0f, dy = 0.0f;
        if (!refract2D(kSrcDirX, kSrcDirY, Nin.x, Nin.y, 1.0f / n, dx, dy)) {
            continue;
        }

        Vec2 curPos = tr.pEntry;
        int curFace = entryFace;

        // First internal segment inside the prism.
        int hitFace1 = -1;
        float hitT1 = 1e9f;
        for (int f = 0; f < 3; ++f) {
            if (f == curFace) continue;
            if (dot2(dx, dy, N[f].x, N[f].y) <= 1e-4f) continue;
            const Vec2& A = V[f];
            const Vec2& B = V[(f + 1) % 3];
            float t = 0.0f;
            if (intersectRaySegment(curPos.x, curPos.y, dx, dy, A.x, A.y, B.x, B.y, t)) {
                if (t < hitT1) {
                    hitT1 = t;
                    hitFace1 = f;
                }
            }
        }
        if (hitFace1 < 0) continue;

        tr.pExit1[i] = {curPos.x + hitT1 * dx, curPos.y + hitT1 * dy};
        tr.exitFace1[i] = hitFace1;

        float ox = 0.0f, oy = 0.0f;
        if (refract2D(dx, dy, -N[hitFace1].x, -N[hitFace1].y, n, ox, oy)) {
            tr.hasTir[i] = false;
            tr.pExit2[i] = tr.pExit1[i];
            tr.outPos[i] = tr.pExit1[i];
            tr.outDir[i] = {ox, oy};
            tr.exited[i] = true;
            continue;
        }

        // Total Internal Reflection off hitFace1 -> bounce inside prism!
        tr.hasTir[i] = true;
        reflect2D(dx, dy, -N[hitFace1].x, -N[hitFace1].y, dx, dy);
        curPos = tr.pExit1[i];
        curFace = hitFace1;

        for (int bounce = 0; bounce < 2; ++bounce) {
            int nextFace = -1;
            float nextT = 1e9f;
            for (int f = 0; f < 3; ++f) {
                if (f == curFace) continue;
                if (dot2(dx, dy, N[f].x, N[f].y) <= 1e-4f) continue;
                const Vec2& A = V[f];
                const Vec2& B = V[(f + 1) % 3];
                float t = 0.0f;
                if (intersectRaySegment(curPos.x, curPos.y, dx, dy, A.x, A.y, B.x, B.y, t)) {
                    if (t < nextT) {
                        nextT = t;
                        nextFace = f;
                    }
                }
            }
            if (nextFace < 0) break;

            const Vec2 hitP{curPos.x + nextT * dx, curPos.y + nextT * dy};
            if (bounce == 0) tr.pExit2[i] = hitP;

            if (refract2D(dx, dy, -N[nextFace].x, -N[nextFace].y, n, ox, oy)) {
                tr.outPos[i] = hitP;
                tr.outDir[i] = {ox, oy};
                tr.exited[i] = true;
                break;
            }
            reflect2D(dx, dy, -N[nextFace].x, -N[nextFace].y, dx, dy);
            curPos = hitP;
            curFace = nextFace;
        }
    }

    return tr;
}

void TimeCover::draw(const Frame& f) {
    if (f.w <= 0 || f.h <= 0) return;
    if (!prog_ && !loadShader()) return;

    const Camera cam = buildCamera(f.preview);
    const RayTrace tr = traceOptics();

    float exit1Buf[kNumRays * 2]{};
    float exit2Buf[kNumRays * 2]{};
    float outPosBuf[kNumRays * 2]{};
    float outDirBuf[kNumRays * 2]{};
    float flagsBuf[kNumRays * 3]{};

    for (int i = 0; i < kNumRays; ++i) {
        exit1Buf[i * 2 + 0] = tr.pExit1[i].x;
        exit1Buf[i * 2 + 1] = tr.pExit1[i].y;
        exit2Buf[i * 2 + 0] = tr.pExit2[i].x;
        exit2Buf[i * 2 + 1] = tr.pExit2[i].y;
        outPosBuf[i * 2 + 0] = tr.outPos[i].x;
        outPosBuf[i * 2 + 1] = tr.outPos[i].y;
        outDirBuf[i * 2 + 0] = tr.outDir[i].x;
        outDirBuf[i * 2 + 1] = tr.outDir[i].y;
        flagsBuf[i * 3 + 0] = tr.exited[i] ? 1.0f : 0.0f;
        flagsBuf[i * 3 + 1] = tr.hasTir[i] ? 1.0f : 0.0f;
        flagsBuf[i * 3 + 2] = static_cast<float>(tr.exitFace1[i]);
    }

    const float tilt = f.preview
        ? 0.0f
        : clamp01(smoothstep(0.05f, 0.45f, std::sqrt(camYaw_ * camYaw_ + camPitch_ * camPitch_)));

    gl::UseProgram(prog_);
    gl::Uniform2f(u_.res, static_cast<float>(f.w), static_cast<float>(f.h));
    gl::Uniform3f(u_.camPos, cam.pos.x, cam.pos.y, cam.pos.z);
    gl::Uniform3f(u_.camForward, cam.forward.x, cam.forward.y, cam.forward.z);
    gl::Uniform3f(u_.camRight, cam.right.x, cam.right.y, cam.right.z);
    gl::Uniform3f(u_.camUp, cam.up.x, cam.up.y, cam.up.z);
    gl::Uniform1f(u_.tanHalfFov, cam.tanHalfFov);

    gl::Uniform4f(u_.prismPose, prismX_, prismY_, prismAngle_, kPrismR);
    gl::Uniform1f(u_.prismHalfZ, kPrismHalfZ);
    gl::Uniform2f(u_.whiteStart, tr.whiteStart.x, tr.whiteStart.y);
    gl::Uniform2f(u_.whiteEnd, tr.whiteEnd.x, tr.whiteEnd.y);
    gl::Uniform1i(u_.hitPrism, tr.hitPrism ? 1 : 0);
    gl::Uniform2f(u_.reflStart, tr.reflStart.x, tr.reflStart.y);
    gl::Uniform2f(u_.reflDir, tr.reflDir.x, tr.reflDir.y);
    gl::Uniform1f(u_.reflStrength, tr.reflStrength);

    gl::Uniform2f(u_.entry, tr.pEntry.x, tr.pEntry.y);
    gl::Uniform2fv(u_.exit1, kNumRays, exit1Buf);
    gl::Uniform2fv(u_.exit2, kNumRays, exit2Buf);
    gl::Uniform2fv(u_.outPos, kNumRays, outPosBuf);
    gl::Uniform2fv(u_.outDir, kNumRays, outDirBuf);
    gl::Uniform3fv(u_.rayFlags, kNumRays, flagsBuf);

    gl::Uniform4f(u_.audio, smoothBass_, smoothMid_, smoothTreble_, time_);
    gl::Uniform1f(u_.tilt, tilt);

    gl::drawFullscreen();
}

} // namespace lc
