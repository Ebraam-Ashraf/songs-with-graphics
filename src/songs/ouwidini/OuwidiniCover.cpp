#include "songs/ouwidini/OuwidiniCover.hpp"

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

inline float approach(float cur, float target, float speed, float dt) {
    return target + (cur - target) * std::exp(-speed * dt);
}

} // namespace

OuwidiniCover::OuwidiniCover()
    : Song("Ouwidini", "George Wassouf", "src/songs/ouwidini/sound.mp3", {24, 178, 128, 255}) {}

OuwidiniCover::~OuwidiniCover() {
    if (prog_ && gl::DeleteProgram) {
        gl::DeleteProgram(prog_);
        prog_ = 0;
    }
    if (imgTex_) {
        glDeleteTextures(1, &imgTex_);
        imgTex_ = 0;
    }
}

bool OuwidiniCover::loadResources() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/ouwidini/shader.frag", &err);
    if (!next) {
        SDL_Log("OuwidiniCover shader load failed: %s", err.c_str());
        return false;
    }
    if (prog_) gl::DeleteProgram(prog_);
    prog_ = next;

    u_.res = gl::GetUniformLocation(prog_, "uRes");
    u_.flow = gl::GetUniformLocation(prog_, "uFlow");
    u_.audio = gl::GetUniformLocation(prog_, "uAudio");
    u_.rippleCount = gl::GetUniformLocation(prog_, "uRippleCount");
    u_.rippleA = gl::GetUniformLocation(prog_, "uRippleA");
    u_.rippleB = gl::GetUniformLocation(prog_, "uRippleB");
    u_.imgTex = gl::GetUniformLocation(prog_, "uImgTex");

    if (!imgTex_) {
        imgTex_ = gl::loadTexture("src/songs/ouwidini/assets/george (1).png", &imgW_, &imgH_);
    }
    return true;
}

void OuwidiniCover::onOpen() {
    if (!prog_ || !imgTex_) loadResources();
    time_ = 0.0f;
    drainPhase_ = 0.0f;
    smoothBass_ = 0.0f;
    smoothMid_ = 0.0f;
    smoothTreble_ = 0.0f;
    dragging_ = false;
    nextRipple_ = 0;
    for (auto& rp : ripples_) rp.active = false;
}

void OuwidiniCover::onClose() {
    dragging_ = false;
}

void OuwidiniCover::onReload() {
    std::string err;
    GLuint next = gl::loadFragmentShader("src/songs/ouwidini/shader.frag", &err);
    if (next) {
        if (prog_) gl::DeleteProgram(prog_);
        prog_ = next;
        u_.res = gl::GetUniformLocation(prog_, "uRes");
        u_.flow = gl::GetUniformLocation(prog_, "uFlow");
        u_.audio = gl::GetUniformLocation(prog_, "uAudio");
        u_.rippleCount = gl::GetUniformLocation(prog_, "uRippleCount");
        u_.rippleA = gl::GetUniformLocation(prog_, "uRippleA");
        u_.rippleB = gl::GetUniformLocation(prog_, "uRippleB");
        u_.imgTex = gl::GetUniformLocation(prog_, "uImgTex");
        SDL_Log("OuwidiniCover: reloaded shader.frag");
    }
}

void OuwidiniCover::spawnRipple(float x, float y, float amp, float speed, float freq) {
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

void OuwidiniCover::onEvent(const SDL_Event& e, int w, int h) {
    if (w <= 0 || h <= 0) return;

    auto toNorm = [&](int px, int py, float& ox, float& oy) {
        const float invHalfH = 2.0f / static_cast<float>(h);
        ox = (static_cast<float>(px) - 0.49f * static_cast<float>(w)) * invHalfH;
        oy = (static_cast<float>(py) - 0.50f * static_cast<float>(h)) * invHalfH;
    };

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        float x = 0.0f, y = 0.0f;
        toNorm(e.button.x, e.button.y, x, y);
        spawnRipple(x, y, 1.0f, 0.85f, 26.0f);
        dragging_ = true;
        lastX_ = x;
        lastY_ = y;
        return;
    }

    if (e.type == SDL_MOUSEMOTION && dragging_) {
        if ((e.motion.state & SDL_BUTTON_LMASK) == 0) {
            dragging_ = false;
            return;
        }
        float x = 0.0f, y = 0.0f;
        toNorm(e.motion.x, e.motion.y, x, y);
        const float dx = x - lastX_;
        const float dy = y - lastY_;
        if (dx * dx + dy * dy >= 0.06f * 0.06f) {
            spawnRipple(x, y, 0.65f, 0.80f, 28.0f);
            lastX_ = x;
            lastY_ = y;
        }
        return;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        dragging_ = false;
    }
}

void OuwidiniCover::update(const Frame& f) {
    const float dt = std::clamp(f.dt, 0.0f, 0.05f);
    if (dt <= 0.0f) return;

    time_ += dt;
    smoothBass_ = approach(smoothBass_, f.audio.bass, f.audio.bass > smoothBass_ ? 14.0f : 5.0f, dt);
    smoothMid_ = approach(smoothMid_, f.audio.mid, f.audio.mid > smoothMid_ ? 12.0f : 5.0f, dt);
    smoothTreble_ = approach(smoothTreble_, f.audio.treble, f.audio.treble > smoothTreble_ ? 14.0f : 6.0f, dt);

    const float drainSpeed = f.preview
        ? 0.065f
        : (f.playing ? (0.085f + 0.065f * smoothBass_) : 0.045f);
    drainPhase_ += dt * drainSpeed;

    for (auto& rp : ripples_) {
        if (!rp.active) continue;
        rp.age += dt;
        if (rp.age >= rp.maxAge) {
            rp.active = false;
        }
    }
}

void OuwidiniCover::draw(const Frame& f) {
    if (f.w <= 0 || f.h <= 0) return;
    if (!prog_ && !loadResources()) return;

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

    const float imgAspect = (imgH_ > 0) ? (static_cast<float>(imgW_) / static_cast<float>(imgH_)) : 1.0f;
    const float hasImg = (imgTex_ != 0) ? 1.0f : 0.0f;

    gl::UseProgram(prog_);
    gl::Uniform2f(u_.res, static_cast<float>(f.w), static_cast<float>(f.h));
    gl::Uniform4f(u_.flow, time_, drainPhase_, imgAspect, hasImg);
    gl::Uniform4f(u_.audio, smoothBass_, smoothMid_, smoothTreble_, f.preview ? 1.0f : 0.0f);
    gl::Uniform1i(u_.rippleCount, rCount);
    if (rCount > 0) {
        gl::Uniform4fv(u_.rippleA, rCount, rABuf);
        gl::Uniform4fv(u_.rippleB, rCount, rBBuf);
    }

    gl::ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, imgTex_);
    gl::Uniform1i(u_.imgTex, 0);

    gl::drawFullscreen();
}

} // namespace lc
