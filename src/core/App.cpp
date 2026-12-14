#include "core/App.hpp"

#include "songs/Songs.hpp"

#include <SDL_image.h>
#include <SDL_mixer.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace lc {

namespace {

constexpr int kCardSize = 240;
constexpr int kCardGap = 32;
constexpr int kHeaderH = 128;
constexpr int kCardTextH = 58;
constexpr int kMargin = 48;
constexpr float kHideAfter = 2.5f;
constexpr std::size_t kMaxTextCache = 256;

constexpr const char* kUiVert = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPos;
uniform vec2 uScreen;
uniform vec4 uRect;
out vec2 vLocal;
void main() {
    vec2 px = uRect.xy + aPos * uRect.zw;
    vec2 ndc = vec2(px.x / uScreen.x * 2.0 - 1.0, 1.0 - px.y / uScreen.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vLocal = aPos;
}
)GLSL";

constexpr const char* kUiFrag = R"GLSL(
#version 330 core
in vec2 vLocal;
uniform vec4 uRect;
uniform vec4 uColorTop;
uniform vec4 uColorBot;
uniform vec4 uBorderColor;
uniform vec4 uParams; // x = radius, y = border
uniform int uMode;    // 0 = rect/gradient/circle, 1 = text, 2 = play triangle
uniform sampler2D uTex;
out vec4 fragColor;

float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdTriangle(vec2 p, vec2 a, vec2 b, vec2 c) {
    vec2 e0 = b - a, e1 = c - b, e2 = a - c;
    vec2 v0 = p - a, v1 = p - b, v2 = p - c;
    vec2 pq0 = v0 - e0 * clamp(dot(v0, e0) / dot(e0, e0), 0.0, 1.0);
    vec2 pq1 = v1 - e1 * clamp(dot(v1, e1) / dot(e1, e1), 0.0, 1.0);
    vec2 pq2 = v2 - e2 * clamp(dot(v2, e2) / dot(e2, e2), 0.0, 1.0);
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    vec2 d = min(min(vec2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)),
                     vec2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))),
                     vec2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}

void main() {
    if (uMode == 1) {
        vec4 texel = texture(uTex, vLocal);
        fragColor = vec4(uColorTop.rgb, uColorTop.a * texel.a);
        return;
    }

    if (uMode == 2) {
        vec2 p = vLocal * uRect.zw;
        float d = sdTriangle(p, vec2(0.35, 0.24) * uRect.zw,
                                vec2(0.35, 0.76) * uRect.zw,
                                vec2(0.76, 0.50) * uRect.zw);
        float a = 1.0 - smoothstep(-0.75, 0.75, d);
        fragColor = vec4(uColorTop.rgb, uColorTop.a * a);
        return;
    }

    vec4 col = mix(uColorTop, uColorBot, vLocal.y);
    float radius = uParams.x;
    float border = uParams.y;
    if (radius <= 0.0 && border <= 0.0) {
        fragColor = col;
        return;
    }

    vec2 halfSize = 0.5 * uRect.zw;
    vec2 p = (vLocal - 0.5) * uRect.zw;
    float r = min(radius, min(halfSize.x, halfSize.y));
    float d = sdRoundedBox(p, halfSize, r);
    float outerA = 1.0 - smoothstep(-0.75, 0.75, d);
    if (border > 0.0) {
        float innerA = 1.0 - smoothstep(-0.75, 0.75, d + border);
        vec4 outCol = mix(uBorderColor, col, innerA);
        fragColor = vec4(outCol.rgb, outCol.a * outerA);
    } else {
        fragColor = vec4(col.rgb, col.a * outerA);
    }
}
)GLSL";

bool inRect(const SDL_Rect& r, int x, int y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

float approach(float cur, float target, float speed, float dt) {
    return target + (cur - target) * std::exp(-speed * dt);
}

SDL_Color fade(SDL_Color c, float alpha) {
    c.a = static_cast<Uint8>(std::clamp(c.a * alpha, 0.0f, 255.0f));
    return c;
}

SDL_Color mixColor(SDL_Color a, SDL_Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto m = [t](Uint8 x, Uint8 y) {
        return static_cast<Uint8>(std::lround(x + (y - x) * t));
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

std::string formatTime(double sec) {
    const int total = sec > 0.0 ? static_cast<int>(std::floor(sec)) : 0;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", total / 60, total % 60);
    return buf;
}

TTF_Font* openDefaultFont(int size) {
    static const char* kCandidates[] = {
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
    };
    for (const char* path : kCandidates) {
        if (TTF_Font* f = TTF_OpenFont(path, size)) {
            TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
            return f;
        }
    }
    throw std::runtime_error(std::string("Failed to open system font: ") + TTF_GetError());
}

} // namespace

App::App() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0) {
        throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
    }

    if (TTF_Init() != 0) {
        SDL_Quit();
        throw std::runtime_error(std::string("TTF_Init: ") + TTF_GetError());
    }
    ttfOpen_ = true;

    if ((IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG) & IMG_INIT_PNG) == 0) {
        SDL_Log("IMG_Init: %s", IMG_GetError());
    }

    Mix_Init(MIX_INIT_MP3 | MIX_INIT_OGG | MIX_INIT_FLAC);
    if (Mix_OpenAudio(44100, AUDIO_S16SYS, 2, 1024) == 0) {
        audioOpen_ = true;
    } else {
        SDL_Log("Mix_OpenAudio failed (continuing muted): %s", Mix_GetError());
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    window_ = SDL_CreateWindow("Living Covers", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               1280, 820, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window_) {
        throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
    }
    SDL_SetWindowMinimumSize(window_, 640, 480);

    glCtx_ = SDL_GL_CreateContext(window_);
    if (!glCtx_) {
        throw std::runtime_error(std::string("SDL_GL_CreateContext: ") + SDL_GetError());
    }
    SDL_GL_MakeCurrent(window_, glCtx_);
    SDL_GL_SetSwapInterval(1);

    if (!gl::init()) {
        throw std::runtime_error("Failed to initialize OpenGL 3.3 Core");
    }
    SDL_Log("OpenGL %s | %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    initUiShader();

    fontSmall_ = openDefaultFont(14);
    fontMed_ = openDefaultFont(18);
    fontLarge_ = openDefaultFont(32);

    audio_ = std::make_unique<Audio>();
    songs_ = loadSongs();
    for (auto& s : songs_) {
        s->onOpen();
    }
}

App::~App() {
    if (active_ >= 0 && active_ < static_cast<int>(songs_.size())) {
        songs_[active_]->onClose();
    }
    songs_.clear();

    clearTextCache();
    if (uiProg_ && gl::DeleteProgram) gl::DeleteProgram(uiProg_);
    if (uiVbo_ && gl::DeleteBuffers) gl::DeleteBuffers(1, &uiVbo_);
    if (uiVao_ && gl::DeleteVertexArrays) gl::DeleteVertexArrays(1, &uiVao_);
    gl::shutdown();

    if (fontSmall_) TTF_CloseFont(fontSmall_);
    if (fontMed_) TTF_CloseFont(fontMed_);
    if (fontLarge_) TTF_CloseFont(fontLarge_);

    audio_.reset();
    if (audioOpen_) Mix_CloseAudio();
    Mix_Quit();
    IMG_Quit();

    if (glCtx_) SDL_GL_DeleteContext(glCtx_);
    if (window_) SDL_DestroyWindow(window_);
    if (ttfOpen_) TTF_Quit();
    SDL_Quit();
}

void App::initUiShader() {
    std::string err;
    uiProg_ = gl::compileProgram(kUiVert, kUiFrag, &err);
    if (!uiProg_) {
        throw std::runtime_error("UI shader failed: " + err);
    }

    uScreen_ = gl::GetUniformLocation(uiProg_, "uScreen");
    uRect_ = gl::GetUniformLocation(uiProg_, "uRect");
    uColorTop_ = gl::GetUniformLocation(uiProg_, "uColorTop");
    uColorBot_ = gl::GetUniformLocation(uiProg_, "uColorBot");
    uBorderColor_ = gl::GetUniformLocation(uiProg_, "uBorderColor");
    uParams_ = gl::GetUniformLocation(uiProg_, "uParams");
    uMode_ = gl::GetUniformLocation(uiProg_, "uMode");
    uTex_ = gl::GetUniformLocation(uiProg_, "uTex");

    static constexpr float kQuad[12] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        1.0f, 1.0f,
        0.0f, 0.0f,
        1.0f, 1.0f,
        0.0f, 1.0f,
    };
    gl::GenVertexArrays(1, &uiVao_);
    gl::GenBuffers(1, &uiVbo_);
    gl::BindVertexArray(uiVao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, uiVbo_);
    gl::BufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    gl::BindVertexArray(0);
}

void App::run() {
    running_ = true;
    Uint64 prev = SDL_GetPerformanceCounter();
    const double freq = static_cast<double>(SDL_GetPerformanceFrequency());

    while (running_) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            handleEvent(e);
        }

        const Uint64 now = SDL_GetPerformanceCounter();
        dt_ = std::min(0.1f, static_cast<float>((now - prev) / freq));
        prev = now;

        update(dt_);
        draw();
        SDL_GL_SwapWindow(window_);
    }
}

void App::openSong(int index) {
    if (index < 0 || index >= static_cast<int>(songs_.size())) return;
    if (active_ >= 0 && active_ < static_cast<int>(songs_.size())) {
        songs_[active_]->onClose();
    }
    active_ = index;
    Song& song = *songs_[active_];
    song.onOpen();
    hasAudio_ = audio_->load(song.audioPath());
    if (hasAudio_) audio_->play();
    songClock_ = 0.0f;
    overlay_ = 1.0f;
    idle_ = 0.0f;
    hudPinned_ = false;
    SDL_ShowCursor(SDL_ENABLE);
    SDL_SetWindowTitle(window_, ("Living Covers - " + song.title()).c_str());
}

void App::closeSong() {
    if (active_ < 0) return;
    songs_[active_]->onClose();
    audio_->unload();
    hasAudio_ = false;
    active_ = -1;
    hudPinned_ = false;
    SDL_ShowCursor(SDL_ENABLE);
    SDL_SetWindowTitle(window_, "Living Covers");
}

void App::toggleFullscreen() {
    const bool fs = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
    SDL_SetWindowFullscreen(window_, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

void App::handleEvent(const SDL_Event& e) {
    if (e.type == SDL_QUIT) {
        running_ = false;
        return;
    }

    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        const auto sym = e.key.keysym.sym;
        const bool ctrl = (e.key.keysym.mod & KMOD_CTRL) != 0;
        if (sym == SDLK_F11 || sym == SDLK_f) {
            toggleFullscreen();
            return;
        }
        if (ctrl && sym == SDLK_q) {
            running_ = false;
            return;
        }
    }

    const SDL_Point sz = drawableSize();

    if (active_ < 0) {
        switch (e.type) {
        case SDL_MOUSEMOTION:
            mouse_ = toPixels(e.motion.x, e.motion.y);
            hovered_ = hitCard(mouse_.x, mouse_.y, sz.x);
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) {
                mouse_ = toPixels(e.button.x, e.button.y);
                if (const int hit = hitCard(mouse_.x, mouse_.y, sz.x); hit >= 0) {
                    openSong(hit);
                }
            }
            break;
        case SDL_MOUSEWHEEL:
            scrollTarget_ -= e.wheel.preciseY * 70.0f;
            break;
        case SDL_KEYDOWN:
            if (e.key.keysym.sym == SDLK_ESCAPE) running_ = false;
            break;
        default:
            break;
        }
        return;
    }

    switch (e.type) {
    case SDL_MOUSEMOTION: {
        SDL_Event ev = e;
        const SDL_Point px = toPixels(e.motion.x, e.motion.y);
        ev.motion.x = px.x;
        ev.motion.y = px.y;
        mouse_ = px;
        songs_[active_]->onEvent(ev, sz.x, sz.y);
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        SDL_Event ev = e;
        const SDL_Point px = toPixels(e.button.x, e.button.y);
        ev.button.x = px.x;
        ev.button.y = px.y;
        mouse_ = px;
        songs_[active_]->onEvent(ev, sz.x, sz.y);
        break;
    }
    case SDL_MOUSEWHEEL:
        songs_[active_]->onEvent(e, sz.x, sz.y);
        break;
    case SDL_KEYDOWN:
        switch (e.key.keysym.sym) {
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
            closeSong();
            break;
        case SDLK_SPACE:
            audio_->togglePause();
            idle_ = 0.0f;
            break;
        case SDLK_LEFT:
            audio_->seek(audio_->position() - 5.0);
            idle_ = 0.0f;
            break;
        case SDLK_RIGHT:
            audio_->seek(audio_->position() + 5.0);
            idle_ = 0.0f;
            break;
        case SDLK_UP:
            audio_->setVolume(audio_->volume() + 0.1f);
            idle_ = 0.0f;
            break;
        case SDLK_DOWN:
            audio_->setVolume(audio_->volume() - 0.1f);
            idle_ = 0.0f;
            break;
        case SDLK_r:
            if (hasAudio_) audio_->play();
            songs_[active_]->onOpen();
            songClock_ = 0.0f;
            idle_ = 0.0f;
            break;
        case SDLK_l:
            if (!e.key.repeat) {
                songs_[active_]->onReload();
                idle_ = 0.0f;
            }
            break;
        case SDLK_h:
            if (!e.key.repeat) {
                hudPinned_ = !hudPinned_;
                if (hudPinned_) {
                    idle_ = 0.0f;
                } else {
                    idle_ = kHideAfter;
                    overlay_ = 0.0f;
                }
            }
            break;
        default:
            songs_[active_]->onEvent(e, sz.x, sz.y);
            break;
        }
        break;
    case SDL_KEYUP:
        songs_[active_]->onEvent(e, sz.x, sz.y);
        break;
    default:
        break;
    }
}

void App::update(float dt) {
    time_ += dt;
    audio_->update(dt);

    const SDL_Point sz = drawableSize();
    if (active_ < 0) {
        const int cols = std::max(1, (sz.x - 2 * kMargin + kCardGap) / (kCardSize + kCardGap));
        const int rows = static_cast<int>((songs_.size() + static_cast<std::size_t>(cols) - 1) / static_cast<std::size_t>(cols));
        const int totalH = kHeaderH + rows * (kCardSize + kCardTextH + kCardGap) + 32;
        const float maxScroll = static_cast<float>(std::max(0, totalH - sz.y));
        scrollTarget_ = std::clamp(scrollTarget_, 0.0f, maxScroll);
        scroll_ = approach(scroll_, scrollTarget_, 14.0f, dt);
        return;
    }

    songClock_ += dt;
    idle_ += dt;
    const bool visible = hudPinned_ || !hasAudio_ || !audio_->isPlaying() || idle_ < kHideAfter;
    overlay_ = approach(overlay_, visible ? 1.0f : 0.0f, visible ? 14.0f : 4.0f, dt);
    SDL_ShowCursor(SDL_ENABLE);
}

void App::draw() {
    const SDL_Point sz = drawableSize();
    uiScreenW_ = std::max(1, sz.x);
    uiScreenH_ = std::max(1, sz.y);
    if (active_ < 0) {
        drawLibrary(uiScreenW_, uiScreenH_);
    } else {
        drawPlayer(uiScreenW_, uiScreenH_);
    }
}

void App::drawLibrary(int w, int h) {
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(14.0f / 255.0f, 13.0f / 255.0f, 20.0f / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const std::string countText = std::to_string(songs_.size()) + (songs_.size() == 1 ? " song" : " songs");
    drawText(fontLarge_, "Living Covers", kMargin, 36, {240, 238, 246, 255});
    drawText(fontSmall_, countText, kMargin, 80, {150, 146, 166, 255});
    drawText(fontSmall_, "F fullscreen  |  Esc quit", w - kMargin, 50, {105, 102, 120, 255}, 2);

    const AudioInfo ai = audio_->info();
    for (int i = 0; i < static_cast<int>(songs_.size()); ++i) {
        const SDL_Rect rect = cardRect(i, w);
        if (rect.y + rect.h + kCardTextH < 0 || rect.y > h) continue;

        Song& song = *songs_[i];
        const SDL_Color accent = song.accent();
        const bool hover = (i == hovered_);

        const SDL_Color top = mixColor({24, 23, 31, 255}, accent, 0.30f);
        drawBox(rect, top, {20, 19, 27, 255});

        const int glY = h - (rect.y + rect.h);
        glViewport(rect.x, glY, rect.w, rect.h);
        glEnable(GL_SCISSOR_TEST);
        glScissor(rect.x, glY, rect.w, rect.h);
        glDisable(GL_BLEND);

        const Frame pf{dt_, time_, 0.0, 0.0, false, true, rect.w, rect.h, ai};
        song.update(pf);
        song.draw(pf);

        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, w, h);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        const SDL_Color borderCol = hover
            ? SDL_Color{accent.r, accent.g, accent.b, 225}
            : SDL_Color{255, 255, 255, 28};
        drawBox(rect, {0, 0, 0, 0}, {0, 0, 0, 0}, 0.0f, hover ? 2.0f : 1.0f, borderCol);

        if (hover) {
            const int pr = 26;
            const SDL_Rect playBox{rect.x + rect.w / 2 - pr, rect.y + rect.h / 2 - pr, pr * 2, pr * 2};
            drawBox(playBox, {255, 255, 255, 225}, {255, 255, 255, 225}, static_cast<float>(pr));
            drawPlayTriangle(playBox, {18, 16, 24, 255});
        }

        drawText(fontMed_, song.title(), rect.x, rect.y + rect.h + 10,
                 hover ? SDL_Color{255, 255, 255, 255} : SDL_Color{235, 233, 242, 255});
        drawText(fontSmall_, song.artist(), rect.x, rect.y + rect.h + 36, {145, 142, 162, 255});
    }
}

void App::drawPlayer(int w, int h) {
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    Song& song = *songs_[active_];
    const Frame f{dt_, songClock_, audio_->position(), audio_->duration(), audio_->isPlaying(),
                  false, w, h, audio_->info()};
    song.update(f);
    song.draw(f);

    const float a = overlay_;
    if (a < 0.01f) return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    drawBox({0, 0, w, 92}, {0, 0, 0, static_cast<Uint8>(140 * a)}, {0, 0, 0, 0});
    drawBox({0, h - 165, w, 165}, {0, 0, 0, 0}, {0, 0, 0, static_cast<Uint8>(195 * a)});

    drawText(fontSmall_, "Mouse: Drag object / Right-drag orbit / Scroll zoom",
             kMargin, 28, fade({195, 192, 212, 255}, a));
    drawText(fontSmall_, "Space play  |  Arrows seek/vol  |  C cam  |  R reset  |  L reload  |  H hud  |  Esc back",
             w - kMargin, 28, fade({165, 162, 182, 255}, a), 2);

    const int titleY = h - 134;
    const std::string statusTag = audio_->isPlaying() ? "" : "  [PAUSED]";
    drawText(fontLarge_, song.title(), kMargin, titleY, fade({245, 243, 250, 255}, a));
    drawText(fontMed_, song.artist() + statusTag, kMargin, titleY + 38, fade({175, 172, 192, 255}, a));

    const int volPct = static_cast<int>(std::lround(audio_->volume() * 100.0f));
    drawText(fontSmall_, "Vol " + std::to_string(volPct) + "%", w - kMargin, titleY + 42,
             fade({175, 172, 192, 255}, a), 2);

    const SDL_Rect barRect{kMargin, h - 48, w - 2 * kMargin, 4};
    if (!hasAudio_) {
        drawText(fontSmall_, "No audio file found: " + song.audioPath(), kMargin, barRect.y - 6,
                 fade(song.accent(), a));
        return;
    }

    const double dur = audio_->duration();
    const double pos = audio_->position();
    const double frac = dur > 0.0 ? std::clamp(pos / dur, 0.0, 1.0) : 0.0;

    drawBox(barRect, {255, 255, 255, static_cast<Uint8>(55 * a)},
            {255, 255, 255, static_cast<Uint8>(55 * a)}, 2.0f);
    SDL_Rect filled = barRect;
    filled.w = std::max(barRect.h, static_cast<int>(std::lround(barRect.w * frac)));
    const SDL_Color barCol = fade(mixColor(song.accent(), {255, 255, 255, 255}, 0.2f), a);
    drawBox(filled, barCol, barCol, 2.0f);

    drawText(fontSmall_, formatTime(pos), kMargin, barRect.y + 10, fade({170, 168, 185, 255}, a));
    drawText(fontSmall_, formatTime(dur), w - kMargin, barRect.y + 10, fade({170, 168, 185, 255}, a), 2);
}

SDL_Point App::toPixels(int x, int y) const {
    int ww = 0, wh = 0;
    SDL_GetWindowSize(window_, &ww, &wh);
    const SDL_Point px = drawableSize();
    if (ww <= 0 || wh <= 0) return {x, y};
    return {x * px.x / ww, y * px.y / wh};
}

SDL_Point App::drawableSize() const {
    SDL_Point p{};
    SDL_GL_GetDrawableSize(window_, &p.x, &p.y);
    return p;
}

SDL_Rect App::cardRect(int index, int w) const {
    const int cols = std::max(1, (w - 2 * kMargin + kCardGap) / (kCardSize + kCardGap));
    const int col = index % cols;
    const int row = index / cols;
    return {kMargin + col * (kCardSize + kCardGap),
            kHeaderH + row * (kCardSize + kCardTextH + kCardGap) - static_cast<int>(std::lround(scroll_)),
            kCardSize, kCardSize};
}

int App::hitCard(int px, int py, int w) const {
    for (int i = 0; i < static_cast<int>(songs_.size()); ++i) {
        SDL_Rect r = cardRect(i, w);
        r.h += kCardTextH;
        if (inRect(r, px, py)) return i;
    }
    return -1;
}

void App::drawBox(const SDL_Rect& rect, SDL_Color top, SDL_Color bot, float radius,
                  float border, SDL_Color borderColor) {
    if (rect.w <= 0 || rect.h <= 0) return;
    gl::UseProgram(uiProg_);
    gl::Uniform2f(uScreen_, static_cast<float>(uiScreenW_), static_cast<float>(uiScreenH_));
    gl::Uniform4f(uRect_, static_cast<float>(rect.x), static_cast<float>(rect.y),
                  static_cast<float>(rect.w), static_cast<float>(rect.h));
    gl::Uniform4f(uColorTop_, top.r / 255.0f, top.g / 255.0f, top.b / 255.0f, top.a / 255.0f);
    gl::Uniform4f(uColorBot_, bot.r / 255.0f, bot.g / 255.0f, bot.b / 255.0f, bot.a / 255.0f);
    gl::Uniform4f(uBorderColor_, borderColor.r / 255.0f, borderColor.g / 255.0f,
                  borderColor.b / 255.0f, borderColor.a / 255.0f);
    gl::Uniform4f(uParams_, radius, border, 0.0f, 0.0f);
    gl::Uniform1i(uMode_, 0);
    gl::BindVertexArray(uiVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void App::drawPlayTriangle(const SDL_Rect& rect, SDL_Color color) {
    if (rect.w <= 0 || rect.h <= 0) return;
    gl::UseProgram(uiProg_);
    gl::Uniform2f(uScreen_, static_cast<float>(uiScreenW_), static_cast<float>(uiScreenH_));
    gl::Uniform4f(uRect_, static_cast<float>(rect.x), static_cast<float>(rect.y),
                  static_cast<float>(rect.w), static_cast<float>(rect.h));
    gl::Uniform4f(uColorTop_, color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f);
    gl::Uniform1i(uMode_, 2);
    gl::BindVertexArray(uiVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void App::drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int align) {
    if (text.empty() || !font) return;
    const std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(font)) + "|" + text;
    auto it = textCache_.find(key);
    if (it == textCache_.end()) {
        if (textCache_.size() >= kMaxTextCache) clearTextCache();
        SDL_Surface* raw = TTF_RenderUTF8_Blended(font, text.c_str(), {255, 255, 255, 255});
        if (!raw) return;
        SDL_Surface* rgba = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
        SDL_FreeSurface(raw);
        if (!rgba) return;

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rgba->pitch / 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

        TextEntry entry{tex, rgba->w, rgba->h};
        SDL_FreeSurface(rgba);
        it = textCache_.emplace(key, entry).first;
    }

    const TextEntry& e = it->second;
    if (align == 1) x -= e.w / 2;
    else if (align == 2) x -= e.w;

    gl::UseProgram(uiProg_);
    gl::Uniform2f(uScreen_, static_cast<float>(uiScreenW_), static_cast<float>(uiScreenH_));
    gl::Uniform4f(uRect_, static_cast<float>(x), static_cast<float>(y),
                  static_cast<float>(e.w), static_cast<float>(e.h));
    gl::Uniform4f(uColorTop_, color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f);
    gl::Uniform1i(uMode_, 1);
    gl::ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, e.tex);
    gl::Uniform1i(uTex_, 0);
    gl::BindVertexArray(uiVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void App::clearTextCache() {
    for (auto& [k, e] : textCache_) {
        if (e.tex) glDeleteTextures(1, &e.tex);
    }
    textCache_.clear();
}

} // namespace lc
