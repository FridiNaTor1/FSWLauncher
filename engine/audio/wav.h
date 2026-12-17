#pragma once
// 16-bit PCM WAV files for the audio tools and the runtime's --audio-wav capture.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace fsw::audio {

// The 44-byte RIFF header of a 16-bit PCM file with `dataBytes` of samples.
std::vector<uint8_t> WavHeader(int channels, int rate, uint32_t dataBytes);
bool WriteWav(const std::filesystem::path& path, const int16_t* pcm, size_t samples, int channels, int rate);

// A WAV written while it is produced; the sizes are fixed up by Close (or the destructor).
class WavWriter {
public:
    WavWriter() = default;
    ~WavWriter() { Close(); }
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;
    bool Open(const std::filesystem::path& path, int channels, int rate);
    bool Write(const int16_t* pcm, size_t samples);
    bool Close();
    bool IsOpen() const { return m_file != nullptr; }
    uint64_t Samples() const { return m_bytes / 2; }

private:
    std::FILE* m_file = nullptr;
    int m_channels = 2, m_rate = 48000;
    uint64_t m_bytes = 0;
};

}  // namespace fsw::audio
