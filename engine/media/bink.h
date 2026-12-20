#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>
#include <span>

namespace MMI { struct YuvFrame; }
namespace fsw::media {
class Bink {
public:
    Bink();
    ~Bink();
    static bool available();
    // Loose Bink/XMV movies or an XMV member from the current shell.
    bool open(const std::filesystem::path& path, std::span<const uint8_t> embedded = {}, int xmvRate = 0);
    // Planar movie samples without an RGB round trip. Valid until the next read.
    bool nextYuv(MMI::YuvFrame& out);
    bool next();
    bool rewind();
    int width = 0, height = 0, frame = -1, frames = 0;
    double fps = 0;
    std::vector<uint32_t> pixels;
    std::vector<int16_t> pcm;  // interleaved stereo, 48 kHz
private:
    struct Decoder;
    std::unique_ptr<Decoder> decoder;
};
}  // namespace fsw::media
