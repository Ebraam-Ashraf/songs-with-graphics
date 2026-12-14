#pragma once

#include "core/GL.hpp"
#include "core/Song.hpp"

#include <array>
#include <cstddef>

namespace lc {

// George Wassouf — Ouwidini.
// 2D GPU-accelerated draining concentric-square water background with
// interactive mouse click/drag ripples and the transparent portrait on top.
class OuwidiniCover final : public Song {
public:
    OuwidiniCover();
    ~OuwidiniCover() override;

    void onOpen() override;
    void onClose() override;
    void onReload() override;
    void onEvent(const SDL_Event& e, int w, int h) override;
    void update(const Frame& f) override;
    void draw(const Frame& f) override;

private:
    static constexpr int kMaxRipples = 16;

    struct Ripple {
        float x = 0.0f;
        float y = 0.0f;
        float amp = 0.0f;
        float speed = 0.85f;
        float freq = 26.0f;
        float age = 0.0f;
        float maxAge = 2.6f;
        bool active = false;
    };

    struct Uniforms {
        GLint res = -1;
        GLint flow = -1;
        GLint audio = -1;
        GLint rippleCount = -1;
        GLint rippleA = -1;
        GLint rippleB = -1;
        GLint imgTex = -1;
    };

    bool loadResources();
    void spawnRipple(float x, float y, float amp, float speed = 0.85f, float freq = 26.0f);

    GLuint prog_ = 0;
    Uniforms u_{};
    GLuint imgTex_ = 0;
    int imgW_ = 0;
    int imgH_ = 0;

    float time_ = 0.0f;
    float drainPhase_ = 0.0f;
    float smoothBass_ = 0.0f;
    float smoothMid_ = 0.0f;
    float smoothTreble_ = 0.0f;

    std::array<Ripple, kMaxRipples> ripples_{};
    std::size_t nextRipple_ = 0;
    bool dragging_ = false;
    float lastX_ = 0.0f;
    float lastY_ = 0.0f;
};

} // namespace lc
