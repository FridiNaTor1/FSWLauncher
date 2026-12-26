#pragma once
#include "render/display_list.h"
#include <algorithm>
#include <array>

namespace fsw::render {

// Recover a shared palette across all levels after importer-side texel edits.
// Fallback is the original RGBA whenever a colour cannot round-trip.
struct CompactTexture {
    std::vector<uint32_t> palette;
    std::vector<uint8_t> bytes;
    std::vector<size_t> lengths;
    unsigned stride = 4;

    void encode(const TextureImage& image) {
        *this = {};
        if (image.dynamic || image.levels.empty()) return;
        // The palette can only hold 256 colours. Keep a half-full table
        // of one-based indices so repeated texels need no node allocations.
        // Insertion order still determines the exact palette and mip bytes.
        std::array<uint16_t, 512> slots{};
        auto lookup = [&](uint32_t colour) -> uint16_t& {
            unsigned i = (colour * 0x9e3779b1u) >> 23;
            while (slots[i] && palette[slots[i] - 1] != colour) i = (i + 1) & 511;
            return slots[i];
        };
        size_t texels = 0;
        bool fits16 = true;
        bool any = false;
        uint32_t last = 0;  // texels come in runs: the previous colour is already in the palette
        for (auto& mip : image.levels) {
            texels += mip.size();
            for (uint32_t c : mip) {
                if (any && c == last) continue;
                any = true;
                last = c;
                if ((c & 0x070707) || (c >> 24 && (c >> 24) != 128)) fits16 = false;
                if (palette.size() <= 256) {
                    auto& slot = lookup(c);
                    if (!slot) {
                        palette.push_back(c);
                        slot = uint16_t(palette.size());
                    }
                }
                if (!fits16 && palette.size() > 256) {
                    palette.clear();
                    return;
                }
            }
        }
        if (palette.size() <= 256 && texels + palette.size() * 4 < texels * (fits16 ? 2 : 4)) stride = 1;
        else {
            palette.clear();
            if (!fits16) return;
            stride = 2;
        }
        bytes.reserve(texels * stride + 3 * image.levels.size());
        for (auto& mip : image.levels) {
            uint32_t last = 0;
            uint8_t index = 0;
            bool any = false;
            for (uint32_t c : mip) {
                if (stride == 1) {
                    if (!any || c != last) index = uint8_t(lookup(c) - 1);
                    any = true;
                    last = c;
                    bytes.push_back(index);
                } else {
                    unsigned v = ((c >> 3) & 31) | ((c >> 6) & 992) | ((c >> 9) & 31744) | ((c >> 16) & 32768);
                    bytes.push_back(uint8_t(v));
                    bytes.push_back(uint8_t(v >> 8));
                }
            }
            lengths.push_back((mip.size() * stride + 3) & ~size_t(3));
            while (bytes.size() % 4) bytes.push_back(0);
        }
    }
};

// How many texels `levels` levels of a compact texture hold: 0 for direct colour and for data that is too short.
inline size_t CompactTexels(const CompactTexture& data, int width, int height, int levels) {
    if (data.stride != 1 && data.stride != 2) return 0;
    size_t at = 0, count = 0;
    for (int l = 0; l < levels && size_t(l) < data.lengths.size(); ++l) {
        const size_t texels = size_t(std::max(1, width >> l)) * size_t(std::max(1, height >> l));
        if (at + texels * data.stride > data.bytes.size()) return 0;
        at += data.lengths[l];
        count += texels;
    }
    return count;
}

// The RGBA texels a compact texture stands for (every level, one after the other): the palette entries, or the
// 16-bit colour's 5-bit channels (<< 3) and alpha bit (0x80). Exactly the colours encode() was given.
// `out` holds CompactTexels() texels (it may be mapped upload memory: written once, in order, never read).
inline void ExpandCompact(const CompactTexture& data, int width, int height, int levels, uint32_t* out) {
    if (!CompactTexels(data, width, height, levels)) return;
    size_t at = 0;
    for (int l = 0; l < levels && size_t(l) < data.lengths.size(); ++l) {
        const size_t texels = size_t(std::max(1, width >> l)) * size_t(std::max(1, height >> l));
        const uint8_t* in = data.bytes.data() + at;
        if (data.stride == 1) {
            for (size_t i = 0; i < texels; ++i) *out++ = in[i] < data.palette.size() ? data.palette[in[i]] : 0;
        } else {
            for (size_t i = 0; i < texels; ++i) {
                const unsigned v = in[2 * i] | unsigned(in[2 * i + 1]) << 8;
                *out++ = (v & 31) << 3 | ((v >> 5) & 31) << 11 | ((v >> 10) & 31) << 19 | (v >> 15) << 31;
            }
        }
        at += data.lengths[l];
    }
}
inline std::vector<uint32_t> ExpandCompact(const CompactTexture& data, int width, int height, int levels) {
    std::vector<uint32_t> out(CompactTexels(data, width, height, levels));
    ExpandCompact(data, width, height, levels, out.data());
    return out;
}

}  // namespace fsw::render
