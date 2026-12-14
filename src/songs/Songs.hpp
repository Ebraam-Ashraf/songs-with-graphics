#pragma once

#include "core/Song.hpp"
#include "songs/givin-up/GivinUpCover.hpp"
#include "songs/have-a-cigar/HaveACigarCover.hpp"
#include "songs/let-it-happen/LetItHappen.hpp"
#include "songs/ouwidini/OuwidiniCover.hpp"
#include "songs/time/TimeCover.hpp"

#include <memory>
#include <vector>

namespace lc {

inline std::vector<std::unique_ptr<Song>> loadSongs() {
    std::vector<std::unique_ptr<Song>> songs;
    songs.push_back(std::make_unique<LetItHappen>());
    songs.push_back(std::make_unique<TimeCover>());
    songs.push_back(std::make_unique<OuwidiniCover>());
    songs.push_back(std::make_unique<HaveACigarCover>());
    songs.push_back(std::make_unique<GivinUpCover>());
    return songs;
}

} // namespace lc
