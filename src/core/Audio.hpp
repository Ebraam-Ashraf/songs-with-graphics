#pragma once

#include "core/Song.hpp"

#include <SDL_mixer.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace lc {

class Audio {
public:
    static constexpr int kFftSize = 1024;

    Audio();
    ~Audio();

    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool load(const std::string& path);
    void unload();

    void play();
    void togglePause();
    void stop();
    void seek(double sec);

    void setVolume(float v);
    float volume() const { return volume_; }

    bool isLoaded() const { return music_ != nullptr; }
    bool isPlaying() const;
    bool isFinished() const;

    double position() const;
    double duration() const;

    void update(float dt);
    AudioInfo info() const { return info_; }

private:
    static void postMix(void* udata, Uint8* stream, int len);
    void feed(const std::int16_t* samples, int count);
    float rangeEnergy(float loHz, float hiHz) const;

    Mix_Music* music_ = nullptr;
    bool started_ = false;
    float volume_ = 0.8f;

    bool analyzerEnabled_ = false;
    int sampleRate_ = 44100;
    int channels_ = 2;

    mutable std::mutex mutex_;
    std::array<float, kFftSize> ring_{};
    std::size_t writePos_ = 0;

    std::array<float, kFftSize / 2> magnitudes_{};
    AudioInfo info_{};
};

} // namespace lc
