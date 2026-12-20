// See overrides.h.
#include "assets/overrides.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "assets/languages.h"
#include "assets/vfs.h"
#include "platform/sha256.h"

namespace fsw::assets {

void Sha256Of(const void* data, size_t size, uint8_t out[32]) {
    Sha256 h;
    h.update(data, size);
    h.digest(out);
}

bool FindTextureOverride(const uint8_t key[32], int levels, TextureLevels* out) {
    if (!HasAssets(kTextureOverride)) return false;
    const auto payload = FindAsset(kTextureOverride, key);
    if (payload.size() < sizeof(TextureHeader) + 8) return false;
    TextureHeader h;
    std::memcpy(&h, payload.data(), sizeof h);
    if (std::memcmp(h.magic, "FSWT", 4) != 0 || h.levels < 1) return false;
    uint32_t w, hgt;
    std::memcpy(&w, payload.data() + sizeof h, 4);
    std::memcpy(&hgt, payload.data() + sizeof h + 4, 4);
    const size_t first = sizeof h + 8 * size_t(h.levels);
    if (!w || !hgt || w > 16384 || hgt > 16384 || payload.size() < first + size_t(w) * hgt * 4) return false;
    out->width = int(w);
    out->height = int(hgt);
    out->levels.clear();
    std::vector<uint32_t> level(size_t(w) * hgt);
    const uint8_t* p = payload.data() + first;
    for (size_t i = 0; i < level.size(); ++i, p += 4)
        level[i] = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t((p[3] + 1) / 2) << 24;
    out->levels.push_back(std::move(level));
    // The importers' level count: each level half the previous one, a 2 x 2 box.
    int lw = int(w), lh = int(hgt);
    for (int l = 1; l < std::max(1, levels); ++l) {
        const int nw = std::max(1, lw / 2), nh = std::max(1, lh / 2);
        const auto& src = out->levels.back();
        std::vector<uint32_t> dst(size_t(nw) * nh);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                unsigned sum[4] = {};
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        const uint32_t c = src[size_t(std::min(lh - 1, y * 2 + dy)) * lw + std::min(lw - 1, x * 2 + dx)];
                        for (int k = 0; k < 4; ++k) sum[k] += (c >> (8 * k)) & 255;
                    }
                uint32_t c = 0;
                for (int k = 0; k < 4; ++k) c |= ((sum[k] + 2) / 4) << (8 * k);
                dst[size_t(y) * nw + x] = c;
            }
        out->levels.push_back(std::move(dst));
        lw = nw, lh = nh;
    }
    return true;
}

bool FindSoundOverride(const uint8_t key[32], SoundPcm* out) {
    if (!HasAssets(kSoundOverride)) return false;
    // the active language's speech first (language packages, notes/ASSETS.md section 9)
    std::vector<uint8_t> payload;
    if (HasAssets(kLanguageSoundOverride)) {
        if (const std::string code = AssetLanguage(); !code.empty()) {
            uint8_t languageKey[32];
            LanguageSoundKey(code, key, languageKey);
            payload = FindAsset(kLanguageSoundOverride, languageKey);
        }
    }
    if (payload.empty()) payload = FindAsset(kSoundOverride, key);
    if (payload.size() < sizeof(SoundHeader)) return false;
    SoundHeader h;
    std::memcpy(&h, payload.data(), sizeof h);
    if (std::memcmp(h.magic, "FSWS", 4) != 0 || (h.channels != 1 && h.channels != 2) || !h.rate ||
        payload.size() != sizeof h + size_t(h.frames) * h.channels * 2) return false;
    out->rate = int(h.rate);
    out->channels = int(h.channels);
    out->pcm.resize(size_t(h.frames) * h.channels);
    std::memcpy(out->pcm.data(), payload.data() + sizeof h, out->pcm.size() * 2);
    return true;
}

std::vector<int16_t> ConvertPcm(const SoundPcm& in, int rate, int channels) {
    std::vector<int16_t> out;
    if (in.rate <= 0 || rate <= 0 || in.channels < 1 || channels < 1) return out;
    const size_t frames = in.pcm.size() / size_t(in.channels);
    if (!frames) return out;
    auto sample = [&](size_t f, int c) {  // channel c of frame f in the target layout
        const int16_t* p = in.pcm.data() + f * size_t(in.channels);
        if (in.channels == channels) return int(p[c]);
        if (in.channels == 1) return int(p[0]);
        return (int(p[0]) + int(p[1])) / 2;  // stereo -> mono
    };
    const size_t outFrames = std::max<size_t>(1, size_t((uint64_t(frames) * uint64_t(rate) + uint64_t(in.rate) / 2) / uint64_t(in.rate)));
    out.resize(outFrames * size_t(channels));
    for (size_t f = 0; f < outFrames; ++f) {
        const double pos = double(f) * double(in.rate) / double(rate);
        const size_t i = std::min(frames - 1, size_t(pos));
        const size_t j = std::min(frames - 1, i + 1);
        const double t = pos - double(i);
        for (int c = 0; c < channels; ++c)
            out[f * size_t(channels) + size_t(c)] = int16_t(std::lround(sample(i, c) * (1 - t) + sample(j, c) * t));
    }
    return out;
}

std::shared_ptr<const std::vector<uint8_t>> FindMemFileOverride(const uint8_t key[32]) {
    if (!HasAssets(kMemFileOverride)) return nullptr;
    static std::mutex mutex;
    static std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> cache;
    const std::string k(reinterpret_cast<const char*>(key), 32);
    std::lock_guard lock(mutex);
    if (auto it = cache.find(k); it != cache.end()) return it->second;
    auto payload = FindAsset(kMemFileOverride, key);
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    if (!payload.empty()) bytes = std::make_shared<const std::vector<uint8_t>>(std::move(payload));
    cache[k] = bytes;
    return bytes;
}

void MemFileKey(uint32_t crc, const uint8_t* data, size_t size, uint8_t key[32]) {
    Sha256 h;
    const uint8_t head[12] = {'F', 'S', 'W', 'M', 'E', 'M', '1', 0, uint8_t(crc), uint8_t(crc >> 8),
                              uint8_t(crc >> 16), uint8_t(crc >> 24)};
    h.update(head, sizeof head);
    h.update(data, size);
    h.digest(key);
}

bool ReplaceMemFile(uint32_t crc, const uint8_t** data, size_t* size) {
    if (!HasAssets(kMemFileOverride)) return false;
    uint8_t key[32];
    MemFileKey(crc, *data, *size, key);
    const auto bytes = FindMemFileOverride(key);
    if (!bytes) return false;
    *data = bytes->data();
    *size = bytes->size();
    return true;
}

std::vector<uint8_t> TexturePayload(int width, int height, const uint8_t* rgba8) {
    TextureHeader h{{'F', 'S', 'W', 'T'}, 1};
    std::vector<uint8_t> out(sizeof h + 8 + size_t(width) * height * 4);
    std::memcpy(out.data(), &h, sizeof h);
    const uint32_t dims[2] = {uint32_t(width), uint32_t(height)};
    std::memcpy(out.data() + sizeof h, dims, 8);
    std::memcpy(out.data() + sizeof h + 8, rgba8, size_t(width) * height * 4);
    return out;
}

std::vector<uint8_t> SoundPayload(int rate, int channels, const std::vector<int16_t>& pcm) {
    SoundHeader h{{'F', 'S', 'W', 'S'}, uint32_t(rate), uint32_t(channels), uint32_t(pcm.size() / size_t(channels))};
    std::vector<uint8_t> out(sizeof h + size_t(h.frames) * h.channels * 2);
    std::memcpy(out.data(), &h, sizeof h);
    std::memcpy(out.data() + sizeof h, pcm.data(), out.size() - sizeof h);
    return out;
}

}  // namespace fsw::assets
