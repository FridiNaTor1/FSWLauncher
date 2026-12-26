#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>
#include <span>

#include "media/movie.h"

namespace MMI { struct YuvFrame; }
namespace fsw::media {
class Bink : public Movie {
public:
    Bink();
    ~Bink() override;
    static bool available();
    // Loose Bink/XMV movies or a movie packed into the current shell (Bink by its signature, else XMV).
    bool open(const std::filesystem::path& path, std::span<const uint8_t> embedded = {}, int xmvRate = 0);
    // Planar movie samples without an RGB round trip. Valid until the next read.
    bool nextYuv(MMI::YuvFrame& out);
    bool next() override;
    bool rewind() override;
    // Set before open: the centre track of a movie with five sound tracks, 1 as recorded, 4 without strong
    // language (Ten Hammers in English with CAudioOptions::_bProfanity off).
    int centreTrack = 1;
private:
    struct Decoder;
    std::unique_ptr<Decoder> decoder;
};
}  // namespace fsw::media
