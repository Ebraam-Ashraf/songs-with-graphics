#pragma once

#include "core/GL.hpp"
#include "core/Song.hpp"

#include <array>

namespace lc {

// Pink Floyd — Time (The Dark Side of the Moon).
// 3D crystal prism with fixed constant white light beam, real-time Snell's Law
// dispersion + Total Internal Reflection, mouse grab/throw/spin with elastic
// return to home, and 3D orbit/zoom camera.
class TimeCover final : public Song {
public:
    TimeCover();
    ~TimeCover() override;

    void onOpen() override;
    void onClose() override;
    void onReload() override;
    void onEvent(const SDL_Event& e, int w, int h) override;
    void update(const Frame& f) override;
    void draw(const Frame& f) override;

private:
    static constexpr int kNumRays = 7;

    struct Vec2 {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct Vec3 {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct Camera {
        Vec3 pos;
        Vec3 forward;
        Vec3 right;
        Vec3 up;
        float tanHalfFov = 0.42f;
    };

    struct RayTrace {
        bool hitPrism = false;
        Vec2 whiteStart;
        Vec2 whiteEnd;
        Vec2 reflStart;
        Vec2 reflDir;
        float reflStrength = 0.0f;

        Vec2 pEntry;
        std::array<Vec2, kNumRays> pExit1{};
        std::array<int, kNumRays> exitFace1{};
        std::array<bool, kNumRays> hasTir{};
        std::array<Vec2, kNumRays> pExit2{};
        std::array<Vec2, kNumRays> outPos{};
        std::array<Vec2, kNumRays> outDir{};
        std::array<bool, kNumRays> exited{};
    };

    struct Uniforms {
        GLint res = -1;
        GLint camPos = -1;
        GLint camForward = -1;
        GLint camRight = -1;
        GLint camUp = -1;
        GLint tanHalfFov = -1;

        GLint prismPose = -1;
        GLint prismHalfZ = -1;
        GLint whiteStart = -1;
        GLint whiteEnd = -1;
        GLint hitPrism = -1;
        GLint reflStart = -1;
        GLint reflDir = -1;
        GLint reflStrength = -1;

        GLint entry = -1;
        GLint exit1 = -1;
        GLint exit2 = -1;
        GLint outPos = -1;
        GLint outDir = -1;
        GLint rayFlags = -1;

        GLint audio = -1;
        GLint tilt = -1;
    };

    bool loadShader();
    void resetCamera();
    Camera buildCamera(bool preview) const;
    Vec3 screenRay(const Camera& cam, float px, float py, int w, int h) const;
    bool hitPrism3D(const Camera& cam, const Vec3& D) const;
    RayTrace traceOptics() const;

    GLuint prog_ = 0;
    Uniforms u_{};

    // Prism physics state (in z = 0 optical plane).
    float prismX_ = 0.0f;
    float prismY_ = -0.02f;
    float prismVx_ = 0.0f;
    float prismVy_ = 0.0f;
    float prismAngle_ = 0.0f;
    float prismAngVel_ = 0.0f;

    // Grab / spin interaction state.
    bool grabbed_ = false;
    bool spinning_ = false;
    Vec2 grabLocalOffset_{};
    Vec2 grabTarget_{};
    Vec2 throwVel_{};
    float spinLastCursorAng_ = 0.0f;
    float spinTargetAngle_ = 0.0f;
    bool keyQ_ = false;
    bool keyE_ = false;

    // 3D camera state (front-on default looking from +z toward origin).
    float camYaw_ = 0.0f;
    float camYawTarget_ = 0.0f;
    float camPitch_ = 0.0f;
    float camPitchTarget_ = 0.0f;
    float camDist_ = 2.38f;
    float camDistTarget_ = 2.38f;
    bool orbiting_ = false;
    int lastMouseX_ = 0;
    int lastMouseY_ = 0;
    Uint32 lastRightClickMs_ = 0;
    int lastRightClickX_ = 0;
    int lastRightClickY_ = 0;

    // Audio & clock.
    float smoothBass_ = 0.0f;
    float smoothMid_ = 0.0f;
    float smoothTreble_ = 0.0f;
    float time_ = 0.0f;
};

} // namespace lc
