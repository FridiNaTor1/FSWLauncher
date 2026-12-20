#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>
#include <span>

namespace fsw::media {
class Bink {
public:
    Bink();
    ~Bink();
    static bool available();
    // Loose Bink/XMV movies or an XMV member from the current shell.
    bool open(const std::filesystem::path& path, std::span<const uint8_t> embedded = {});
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
