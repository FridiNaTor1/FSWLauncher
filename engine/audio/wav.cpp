#include "audio/wav.h"


namespace fsw::audio {

std::vector<uint8_t> WavHeader(int channels, int rate, uint32_t dataBytes) {
    std::vector<uint8_t> h;
    h.reserve(44);
    auto tag = [&](const char* s) { h.insert(h.end(), s, s + 4); };
    auto u32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) h.push_back(uint8_t(v >> (8 * i)));
    };
    auto u16 = [&](uint16_t v) {
        h.push_back(uint8_t(v));
        h.push_back(uint8_t(v >> 8));
    };
    tag("RIFF");
    u32(36 + dataBytes);
    tag("WAVE");
    tag("fmt ");
    u32(16);
    u16(1);
    u16(uint16_t(channels));
    u32(uint32_t(rate));
    u32(uint32_t(rate * channels * 2));
    u16(uint16_t(channels * 2));
    u16(16);
    tag("data");
    u32(dataBytes);
    return h;
}

bool WriteWav(const std::filesystem::path& path, const int16_t* pcm, size_t samples, int channels, int rate) {
    WavWriter w;
    if (!w.Open(path, channels, rate)) return false;
    if (!w.Write(pcm, samples)) return false;
    return w.Close();
}

bool WavWriter::Open(const std::filesystem::path& path, int channels, int rate) {
    Close();
#ifdef _WIN32
    m_file = _wfopen(path.c_str(), L"wb");
#else
    m_file = std::fopen(path.c_str(), "wb");
#endif
    if (!m_file) return false;
    m_channels = channels;
    m_rate = rate;
    m_bytes = 0;
    const std::vector<uint8_t> h = WavHeader(channels, rate, 0);
    return std::fwrite(h.data(), 1, h.size(), m_file) == h.size();
}

bool WavWriter::Write(const int16_t* pcm, size_t samples) {
    if (!m_file) return false;
    // (little-endian hosts: every supported platform)
    const size_t n = std::fwrite(pcm, 2, samples, m_file);
    m_bytes += uint64_t(n) * 2;
    return n == samples;
}

bool WavWriter::Close() {
    if (!m_file) return true;
    const uint32_t bytes = m_bytes > 0xffffffd0u ? 0xffffffd0u : uint32_t(m_bytes);
    const std::vector<uint8_t> h = WavHeader(m_channels, m_rate, bytes);
    bool ok = std::fseek(m_file, 0, SEEK_SET) == 0 && std::fwrite(h.data(), 1, h.size(), m_file) == h.size();
    ok = std::fclose(m_file) == 0 && ok;
    m_file = nullptr;
    return ok;
}

}  // namespace fsw::audio
