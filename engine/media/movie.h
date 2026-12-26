#pragma once
// What the players of movies need of one, whatever its file is.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fsw::media {
class Movie {
public:
    virtual ~Movie() = default;
    // The next picture into `pixels`; false at the end or when it can't be read.
    virtual bool next() = 0;
    virtual bool rewind() = 0;
    // The picture's Y, Cb and Cr (gpu::Format::Film) in place of `pixels`, or null
    virtual const uint8_t* planes() const { return nullptr; }
    // The sound, stereo at 48 kHz: how long it is, and `count` samples from `from` on, valid until the next call
    virtual size_t samples() const { return pcm.size() / 2; }
    virtual const int16_t* soundAt(size_t from, size_t /*count*/) { return pcm.data() + 2 * from; }
    int width = 0, height = 0, frame = -1, frames = 0;
    double fps = 0;
    std::vector<uint32_t> pixels;  // red in the lowest byte
    std::vector<int16_t> pcm;      // interleaved stereo, 48 kHz
};
}  // namespace fsw::media
