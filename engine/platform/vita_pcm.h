#pragma once
#include "audio/sound_data.h"
#include <filesystem>
#include <fstream>

namespace fsw::vita {
// Prepared movie tracks are already in mixer order, stereo signed 16-bit at 48 kHz.
// A full intro track would occupy more than 60 MiB of the mission heap.
class MoviePcm final : public audio::StreamSource {
    std::ifstream file;
public:
    explicit MoviePcm(const std::filesystem::path& path) : file(path, std::ios::binary) {}
    bool valid() const { return file.is_open(); }
    int Channels() const override { return 2; }
    size_t Read(int16_t* out, size_t frames) override {
        file.read(reinterpret_cast<char*>(out), std::streamsize(frames * 4));
        return size_t(file.gcount()) / 4;
    }
    bool Rewind() override {
        file.clear();
        return bool(file.seekg(0));
    }
};
}
