#pragma once

#include "core/GL.hpp"
#include "core/Song.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace lc {

// Pink Floyd — Have a Cigar (Wish You Were Here).
// Clean studio handshake photograph with real-time 2D GPU Navier-Stokes
// combustion fire, open-air gusting wind, permanent flames on the right-hand
// man, and mouse-clicked fires that burn for 3 seconds and die out.
class HaveACigarCover final : public Song {
public:
    HaveACigarCover();
    ~HaveACigarCover() override;

    void onOpen() override;
    void onClose() override;
    void onReload() override;
    void onEvent(const SDL_Event& e, int w, int h) override;
    void update(const Frame& f) override;
    void draw(const Frame& f) override;

private:
    static constexpr int kSimW = 288;
    static constexpr int kSimH = 384;
    static constexpr int kJacobiIters = 18;
    static constexpr int kMaxClickFires = 16;

    struct ClickFire {
        float u = 0.5f;
        float v = 0.5f;
        float age = 0.0f;
        float maxAge = 3.0f;
        float size = 1.0f;
        float seed = 0.0f;
        bool active = false;
    };

    struct RectF {
        float x = 0.0f;
        float y = 0.0f;
        float w = 1.0f;
        float h = 1.0f;
    };

    struct RenderTarget {
        GLuint fbo = 0;
        GLuint tex = 0;
    };

    struct CompUniforms {
        GLint res = -1;
        GLint imgRect = -1;
        GLint wind = -1;
        GLint audio = -1;
        GLint imgTex = -1;
        GLint stateTex = -1;
        GLint velTex = -1;
    };

    struct SimProg {
        GLuint prog = 0;
        GLint texel = -1;
        GLint dt = -1;
        GLint wind = -1;
        GLint audio = -1;
        GLint vorticity = -1;
        GLint clickCount = -1;
        GLint clickA = -1;
        GLint clickB = -1;
        GLint tex0 = -1;
        GLint tex1 = -1;
        GLint tex2 = -1;
    };

    bool loadResources();
    bool initFluid();
    void destroyFluid();
    bool createTarget(RenderTarget& rt, GLenum internalFmt, GLenum fmt);
    void destroyTarget(RenderTarget& rt);
    bool compileSimProg(SimProg& sp, const char* fragSrc);
    void clearFluid();
    void stepFluid(float dt);
    void packClickUniforms(float* aBuf, float* bBuf, int& outCount) const;

    RectF computeImgRect(int w, int h, bool preview) const;
    void spawnFire(float u, float v, float size);
    float rand01();

    // Final composite shader + photograph texture.
    GLuint compProg_ = 0;
    CompUniforms compU_{};
    GLuint imgTex_ = 0;
    int imgW_ = 0;
    int imgH_ = 0;

    // 2D Navier-Stokes simulation targets & programs.
    bool fluidReady_ = false;
    RenderTarget vel_[2]{};
    RenderTarget state_[2]{};
    RenderTarget stateTmp_{};
    RenderTarget curl_{};
    RenderTarget div_{};
    RenderTarget press_[2]{};
    int velIdx_ = 0;
    int stateIdx_ = 0;
    int pressIdx_ = 0;

    SimProg curlProg_{};
    SimProg forcesProg_{};
    SimProg advectVelProg_{};
    SimProg divProg_{};
    SimProg jacobiProg_{};
    SimProg gradSubProg_{};
    SimProg advectStateFwdProg_{};
    SimProg maccormackStateProg_{};
    SimProg combustSplatProg_{};

    // Random gusting wind state.
    float windX_ = 0.55f;
    float windTarget_ = 0.55f;
    float windGust_ = 0.40f;
    float gustTarget_ = 0.40f;
    float windTimer_ = 0.0f;
    float windPhase_ = 0.0f;
    std::uint32_t rngState_ = 0x9E3779B9u;

    // Audio & simulation clock.
    float time_ = 0.0f;
    float simAccum_ = 0.0f;
    float smoothBass_ = 0.0f;
    float smoothMid_ = 0.0f;
    float smoothTreble_ = 0.0f;

    // Interactive 3-second click fires.
    std::array<ClickFire, kMaxClickFires> clickFires_{};
    std::size_t nextFire_ = 0;
    bool dragging_ = false;
    float lastU_ = 0.0f;
    float lastV_ = 0.0f;
};

} // namespace lc
