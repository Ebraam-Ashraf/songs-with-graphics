#pragma once

#include <SDL.h>
#include <string>
#include <utility>

namespace lc {

struct AudioInfo {
    float level = 0.0f;
    float bass = 0.0f;
    float mid = 0.0f;
    float treble = 0.0f;
};

struct Frame {
    float dt = 0.0f;
    float time = 0.0f;
    double songTime = 0.0;
    double songLen = 0.0;
    bool playing = false;
    bool preview = false;
    int w = 0;
    int h = 0;
    AudioInfo audio;
};

class Song {
public:
    Song(std::string title, std::string artist, std::string audioPath,
         SDL_Color accent = {200, 120, 180, 255})
        : title_(std::move(title)),
          artist_(std::move(artist)),
          audioPath_(std::move(audioPath)),
          accent_(accent) {}

    virtual ~Song() = default;
    Song(const Song&) = delete;
    Song& operator=(const Song&) = delete;

    const std::string& title() const { return title_; }
    const std::string& artist() const { return artist_; }
    const std::string& audioPath() const { return audioPath_; }
    SDL_Color accent() const { return accent_; }

    virtual void onOpen() {}
    virtual void onClose() {}
    virtual void onReload() {}
    virtual void onEvent(const SDL_Event& /*e*/, int /*w*/, int /*h*/) {}
    virtual void update(const Frame& /*f*/) {}
    virtual void draw(const Frame& f) = 0;

private:
    std::string title_;
    std::string artist_;
    std::string audioPath_;
    SDL_Color accent_;
};

} // namespace lc
