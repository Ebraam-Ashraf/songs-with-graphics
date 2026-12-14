#pragma once

#include "core/GL.hpp"
#include "core/Song.hpp"

#include <SDL.h>
#include <array>
#include <cstddef>
#include <cstdint>

namespace lc {

// Metro Boomin & Don Toliver — Givin' Up (Not the One)
// Interactive 3D Spider-Man: Across the Spider-Verse multiverse emblem:
// sculpted 3D spider SDF, appearing/disappearing comic & 2099 shaders,
// 12 FPS glitch tears, Ben-Day halftones, 3D CMYK echoes, and orbit world.
class GivinUpCover final : public Song {
public:
    GivinUpCover();
    ~GivinUpCover() override;

    void onOpen() override;
    void onClose() override;
    void onReload() override;
    void onEvent(const SDL_Event& e, int w, int h) override;
    void update(const Frame& f) override;
    void draw(const Frame& f) override;

private:
    static constexpr int kMaxPulses = 4;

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

    struct Pulse {
        Vec3 origin{};
        float age = 0.0f;
        float maxAge = 1.65f;
        float styleId = 1.0f;
        float intensity = 1.0f;
        bool active = false;
    };

    struct Uniforms {
        GLint res = -1;
        GLint camPos = -1;
        GLint camFwd = -1;
        GLint camRight = -1;
        GLint camUp = -1;
        GLint tanHalfFov = -1;
        GLint objPos = -1;
        GLint objRot = -1;
        GLint time = -1;
        GLint audio = -1;
        GLint style = -1;
        GLint pulseCount = -1;
        GLint pulseA = -1;
        GLint pulseB = -1;
    };

    bool loadShader();
    void resetCamera();
    Camera buildCamera(bool preview) const;
    Vec3 screenRay(const Camera& cam, float px, float py, int w, int h) const;
    void spawnPulse(float x, float y, float z, float intensity = 1.0f);
    void triggerGlitch(float strength, float duration);
    float rand01();

    GLuint prog_ = 0;
    Uniforms u_{};

    // 3D Orbit camera state.
    float camYaw_ = 0.0f;
    float camPitch_ = 0.0f;
    float camDist_ = 2.65f;
    float camYawTarget_ = 0.0f;
    float camPitchTarget_ = 0.0f;
    float camDistTarget_ = 2.65f;

    // 3D Spider spring-damper transform.
    Vec3 objPos_{};
    Vec3 objVel_{};
    Vec3 grabTarget_{};
    Vec3 objRot_{};
    bool grabbed_ = false;

    // Orbit mouse tracking & double-right-click reset.
    bool orbiting_ = false;
    int lastMouseX_ = 0;
    int lastMouseY_ = 0;
    Uint32 lastRightClickMs_ = 0;
    int lastRightClickX_ = 0;
    int lastRightClickY_ = 0;

    // Spider-Verse glitch & appearing/disappearing shader state.
    float time_ = 0.0f;
    float stepped12_ = 0.0f;
    float glitchTimer_ = 0.0f;
    float nextGlitchIn_ = 1.6f;
    float glitchStrength_ = 0.0f;
    float glitchAmt_ = 0.0f;
    float glitchSeed_ = 1.0f;
    float spiderSense_ = 0.0f;

    // Automatic periodic shader transformation sweep.
    float sweepClock_ = 0.0f;
    int sweepStyle_ = 1;

    // 4-slot multiverse pulse waves.
    std::array<Pulse, kMaxPulses> pulses_{};
    std::size_t nextPulse_ = 0;
    int nextPulseStyle_ = 1;

    // Smoothed audio reactivity.
    float smoothBass_ = 0.0f;
    float smoothMid_ = 0.0f;
    float smoothTreble_ = 0.0f;
    float smoothLevel_ = 0.0f;
    float prevBass_ = 0.0f;

    std::uint32_t rngState_ = 0x5A17C0DEu;
};

} // namespace lc
