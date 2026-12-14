#include "core/Audio.hpp"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace lc {

namespace {

constexpr float kTau = 6.28318530717958647692f;

void fft(std::vector<std::complex<float>>& data) {
    const std::size_t n = data.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const float angle = -kTau / static_cast<float>(len);
        const std::complex<float> step(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto even = data[i + k];
                const auto odd = data[i + k + len / 2] * w;
                data[i + k] = even + odd;
                data[i + k + len / 2] = even - odd;
                w *= step;
            }
        }
    }
}

float toUnit(float amp, float floorDb = -60.0f) {
    const float db = 20.0f * std::log10(amp + 1e-9f);
    return std::clamp((db - floorDb) / -floorDb, 0.0f, 1.0f);
}

float smoothVal(float current, float target, float dt) {
    const float speed = target > current ? 30.0f : 6.0f;
    return target + (current - target) * std::exp(-speed * dt);
}

} // namespace

Audio::Audio() {
    int freq = 0;
    Uint16 fmt = 0;
    int chans = 0;
    if (Mix_QuerySpec(&freq, &fmt, &chans) && fmt == AUDIO_S16SYS) {
        sampleRate_ = freq;
        channels_ = std::max(1, chans);
        analyzerEnabled_ = true;
        Mix_SetPostMix(&Audio::postMix, this);
    }
    setVolume(volume_);
}

Audio::~Audio() {
    if (analyzerEnabled_) Mix_SetPostMix(nullptr, nullptr);
    unload();
}

void Audio::postMix(void* udata, Uint8* stream, int len) {
    auto* self = static_cast<Audio*>(udata);
    self->feed(reinterpret_cast<const std::int16_t*>(stream),
               len / static_cast<int>(sizeof(std::int16_t)));
}

void Audio::feed(const std::int16_t* samples, int count) {
    std::lock_guard lock(mutex_);
    for (int i = 0; i + channels_ <= count; i += channels_) {
        float sum = 0.0f;
        for (int c = 0; c < channels_; ++c) sum += samples[i + c];
        ring_[writePos_] = sum / (32768.0f * static_cast<float>(channels_));
        writePos_ = (writePos_ + 1) % kFftSize;
    }
}

bool Audio::load(const std::string& path) {
    unload();
    music_ = Mix_LoadMUS(path.c_str());
    if (!music_) {
        if (char* base = SDL_GetBasePath()) {
            const std::string alt = std::string(base) + path;
            SDL_free(base);
            music_ = Mix_LoadMUS(alt.c_str());
        }
    }
    if (!music_) {
        SDL_Log("Audio: failed to load '%s': %s", path.c_str(), Mix_GetError());
        return false;
    }
    return true;
}

void Audio::unload() {
    stop();
    if (music_) {
        Mix_FreeMusic(music_);
        music_ = nullptr;
    }
    {
        std::lock_guard lock(mutex_);
        ring_.fill(0.0f);
        writePos_ = 0;
    }
    magnitudes_.fill(0.0f);
    info_ = {};
}

void Audio::play() {
    if (!music_) return;
    if (Mix_PlayMusic(music_, 0) == 0) started_ = true;
    else SDL_Log("Audio: play failed: %s", Mix_GetError());
}

void Audio::togglePause() {
    if (!music_) return;
    if (!started_ || isFinished()) play();
    else if (Mix_PausedMusic()) Mix_ResumeMusic();
    else Mix_PauseMusic();
}

void Audio::stop() {
    Mix_HaltMusic();
    started_ = false;
}

void Audio::seek(double sec) {
    if (!music_) return;
    sec = std::clamp(sec, 0.0, std::max(0.0, duration() - 0.1));
    const bool wasPaused = Mix_PausedMusic() != 0;
    if (!Mix_PlayingMusic()) play();
    Mix_SetMusicPosition(sec);
    if (wasPaused) Mix_PauseMusic();
}

void Audio::setVolume(float v) {
    volume_ = std::clamp(v, 0.0f, 1.0f);
    Mix_VolumeMusic(static_cast<int>(std::lround(volume_ * MIX_MAX_VOLUME)));
}

bool Audio::isPlaying() const {
    return music_ && Mix_PlayingMusic() && !Mix_PausedMusic();
}

bool Audio::isFinished() const {
    return music_ && started_ && !Mix_PlayingMusic();
}

double Audio::position() const {
    if (!music_) return 0.0;
    if (isFinished()) return duration();
    if (!Mix_PlayingMusic()) return 0.0;
    return std::max(0.0, Mix_GetMusicPosition(music_));
}

double Audio::duration() const {
    return music_ ? std::max(0.0, Mix_MusicDuration(music_)) : 0.0;
}

float Audio::rangeEnergy(float loHz, float hiHz) const {
    const float binHz = static_cast<float>(sampleRate_) / kFftSize;
    const int lo = std::max(1, static_cast<int>(loHz / binHz));
    const int hi = std::min(kFftSize / 2 - 1, static_cast<int>(hiHz / binHz));
    if (hi < lo) return 0.0f;
    float sumSq = 0.0f;
    for (int i = lo; i <= hi; ++i) sumSq += magnitudes_[i] * magnitudes_[i];
    return std::sqrt(sumSq / static_cast<float>(hi - lo + 1));
}

void Audio::update(float dt) {
    if (!analyzerEnabled_ || !isPlaying()) {
        info_.level = smoothVal(info_.level, 0.0f, dt);
        info_.bass = smoothVal(info_.bass, 0.0f, dt);
        info_.mid = smoothVal(info_.mid, 0.0f, dt);
        info_.treble = smoothVal(info_.treble, 0.0f, dt);
        return;
    }

    std::vector<std::complex<float>> buf(kFftSize);
    float sumSq = 0.0f;
    {
        std::lock_guard lock(mutex_);
        for (int i = 0; i < kFftSize; ++i) {
            const float s = ring_[(writePos_ + i) % kFftSize];
            sumSq += s * s;
            const float w = 0.5f - 0.5f * std::cos(kTau * static_cast<float>(i) / (kFftSize - 1));
            buf[i] = {s * w, 0.0f};
        }
    }

    fft(buf);
    for (int i = 0; i < kFftSize / 2; ++i) {
        magnitudes_[i] = std::abs(buf[i]) / (kFftSize / 4.0f);
    }

    info_.level = smoothVal(info_.level, toUnit(std::sqrt(sumSq / kFftSize), -48.0f), dt);
    info_.bass = smoothVal(info_.bass, toUnit(rangeEnergy(20.0f, 250.0f)), dt);
    info_.mid = smoothVal(info_.mid, toUnit(rangeEnergy(250.0f, 4000.0f)), dt);
    info_.treble = smoothVal(info_.treble, toUnit(rangeEnergy(4000.0f, 16000.0f)), dt);
}

} // namespace lc
