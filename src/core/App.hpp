#pragma once

#include "core/Audio.hpp"
#include "core/GL.hpp"
#include "core/Song.hpp"

#include <SDL.h>
#include <SDL_ttf.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace lc {

class App {
public:
    App();
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    void run();

private:
    struct TextEntry {
        GLuint tex = 0;
        int w = 0;
        int h = 0;
    };

    void initUiShader();
    void openSong(int index);
    void closeSong();
    void toggleFullscreen();

    void handleEvent(const SDL_Event& e);
    void update(float dt);
    void draw();

    void drawLibrary(int w, int h);
    void drawPlayer(int w, int h);

    SDL_Point toPixels(int x, int y) const;
    SDL_Point drawableSize() const;
    SDL_Rect cardRect(int index, int w) const;
    int hitCard(int px, int py, int w) const;

    void drawBox(const SDL_Rect& rect, SDL_Color top, SDL_Color bot, float radius = 0.0f,
                 float border = 0.0f, SDL_Color borderColor = {0, 0, 0, 0});
    void drawPlayTriangle(const SDL_Rect& rect, SDL_Color color);
    void drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int align = 0);
    void clearTextCache();

    bool audioOpen_ = false;
    bool ttfOpen_ = false;
    SDL_Window* window_ = nullptr;
    SDL_GLContext glCtx_ = nullptr;

    GLuint uiProg_ = 0;
    GLuint uiVao_ = 0;
    GLuint uiVbo_ = 0;
    GLint uScreen_ = -1;
    GLint uRect_ = -1;
    GLint uColorTop_ = -1;
    GLint uColorBot_ = -1;
    GLint uBorderColor_ = -1;
    GLint uParams_ = -1;
    GLint uMode_ = -1;
    GLint uTex_ = -1;
    int uiScreenW_ = 1;
    int uiScreenH_ = 1;

    TTF_Font* fontSmall_ = nullptr;
    TTF_Font* fontMed_ = nullptr;
    TTF_Font* fontLarge_ = nullptr;
    std::unordered_map<std::string, TextEntry> textCache_;

    std::unique_ptr<Audio> audio_;
    std::vector<std::unique_ptr<Song>> songs_;

    bool running_ = false;
    int active_ = -1;
    bool hasAudio_ = false;
    float time_ = 0.0f;
    float songClock_ = 0.0f;
    float dt_ = 0.0f;

    int hovered_ = -1;
    float scroll_ = 0.0f;
    float scrollTarget_ = 0.0f;

    float overlay_ = 1.0f;
    float idle_ = 0.0f;
    bool hudPinned_ = false;
    SDL_Point mouse_{};
};

} // namespace lc
