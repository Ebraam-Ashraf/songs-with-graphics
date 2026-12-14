#pragma once

#include "core/GL.hpp"
#include "core/Song.hpp"

#include <array>
#include <cstddef>

namespace lc {

// Tame Impala — Let It Happen (Currents).
// CPU simulates 3D ball grab/throw physics, von Karman vortex shedding,
// circular water ripples, and 3D orbit camera; GLSL fragment shader renders
// full-resolution 3D raytraced waves, streamlines, shadows, and chrome reflections.
class LetItHappen final : public Song {
public:
    LetItHappen();
    ~LetItHappen() override;

    void onOpen() override;
    void onClose() override;
    void onReload() override;
    void onEvent(const SDL_Event& e, int w, int h) override;
    void update(const Frame& f) override;
    void draw(const Frame& f) override;

private:
    struct Vec3 {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct Camera {
        Vec3 pos;
        Vec3 forward;
        Vec3 right;
        Vec3 down;
        float tanHalfFov = 0.42f;
    };

    struct Vortex {
        float worldS = 0.0f;
        float n = 0.0f;
        float vn = 0.0f;
        float gamma = 0.0f;
        float sigma0 = 0.06f;
        float age = 0.0f;
        float maxAge = 5.0f;
        bool active = false;
    };

    struct Ripple {
        float x = 0.0f;
        float y = 0.0f;
        float amp = 0.0f;
        float speed = 1.15f;
        float freq = 26.0f;
        float age = 0.0f;
        float maxAge = 2.6f;
        bool active = false;
    };

    struct Uniforms {
        GLint res = -1;
        GLint camPos = -1;
        GLint camForward = -1;
        GLint camRight = -1;
        GLint camDown = -1;
        GLint tanHalfFov = -1;
        GLint home = -1;
        GLint ball = -1;
        GLint flow = -1;
        GLint audio = -1;
        GLint vortexCount = -1;
        GLint vortices = -1;
        GLint rippleCount = -1;
        GLint rippleA = -1;
        GLint rippleB = -1;
    };

    static constexpr int kMaxVortices = 32;
    static constexpr int kMaxRipples = 16;

    bool loadShader();
    void resetCamera();
    Camera buildCamera(bool preview) const;
    Vec3 screenRay(const Camera& cam, float px, float py, int w, int h) const;

    void stepPhysics(float dt, float bass, float mid, float treble, float level, bool playing, bool preview);
    void spawnVortexPair(float bass, float mid, float level);
    void spawnRipple(float x, float y, float amp, float speed = 1.15f, float freq = 26.0f);
    void spawnWaterVortex(float x, float y, float strength);

    GLuint prog_ = 0;
    Uniforms u_{};

    // 3D camera state.
    float camYaw_ = 0.0f;
    float camYawTarget_ = 0.0f;
    float camPitch_ = 1.565f;
    float camPitchTarget_ = 1.565f;
    float camDist_ = 2.38f;
    float camDistTarget_ = 2.38f;
    bool orbiting_ = false;
    int lastMouseX_ = 0;
    int lastMouseY_ = 0;
    Uint32 lastRightClickMs_ = 0;
    int lastRightClickX_ = 0;
    int lastRightClickY_ = 0;

    // 3D ball physics state.
    float ballX_ = 0.06f;
    float ballY_ = 0.28f;
    float ballZ_ = 0.1372f;
    float ballVx_ = 0.0f;
    float ballVy_ = 0.0f;
    float ballVz_ = 0.0f;
    float rollAngle_ = 0.0f;
    bool grabbed_ = false;
    float grabTargetX_ = 0.06f;
    float grabTargetY_ = 0.28f;
    float throwVx_ = 0.0f;
    float throwVy_ = 0.0f;
    float trailAccum_ = 0.0f;

    // Water drag state.
    bool paintingWater_ = false;
    float lastWaterX_ = 0.0f;
    float lastWaterY_ = 0.0f;

    // Flow and audio state.
    float worldS_ = 0.0f;
    float speed_ = 0.35f;
    float screenS_ = 0.0f;
    float screenVel_ = 0.0f;
    float shedAccum_ = 0.0f;
    float smoothBass_ = 0.0f;
    float smoothMid_ = 0.0f;
    float smoothTreble_ = 0.0f;
    float bassPrev_ = 0.0f;
    float time_ = 0.0f;
    int nextSide_ = 1;
    int shedCount_ = 0;

    std::array<Vortex, kMaxVortices> vortices_{};
    std::size_t nextVortex_ = 0;
    std::array<Ripple, kMaxRipples> ripples_{};
    std::size_t nextRipple_ = 0;
};

} // namespace lc
