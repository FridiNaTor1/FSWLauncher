#pragma once
// Makes and unpacks the texture records of vita_formats.h. The launcher makes them for both games.
#include "platform/gxm_texture.h"
#include "platform/vita_formats.h"
#include "render/display_list.h"

#include <span>

namespace fsw::vita {
// The texels with a palette or 16 bits where that loses nothing; swizzled when both sides are powers of two.
inline bool packImage(const render::TextureImage& image, Texture& info, std::vector<uint8_t>& bytes) {
    gxm::LinearTexture linear;
    if (!linear.pack(image)) return false;
    info.width = image.width;
    info.height = image.height;
    info.levels = image.levels.size();
    info.bits = linear.bits;
    if (info.bytes() != linear.bytes.size() || info.paletteBytes() != linear.offset) return false;
    info.minAlpha = gxm::MinAlpha(linear, info.width, info.height, info.levels) + 1;
    bytes = std::move(linear.bytes);
    if (!std::has_single_bit(info.width) || !std::has_single_bit(info.height)) return true;
    info.swizzled = 1;
    const size_t offset = linear.offset;
    std::vector<uint8_t> gpu(info.bytes());
    std::copy_n(bytes.begin(), offset, gpu.begin());
    gxm::Swizzle(bytes.data() + offset, gpu.data() + offset, info.width, info.height, info.levels, info.bits);
    bytes = std::move(gpu);
    return true;
}

// Blocks from rows into the order the GPU reads (or back); `info` has the size, the levels and the format.
inline bool orderBlocks(const Texture& info, std::span<const uint8_t> from, std::vector<uint8_t>& to, bool swizzle) {
    if (info.format == Texture::Linear || info.bytes() != from.size()) return false;
    to.resize(from.size());
    for (size_t l = 0, at = 0; l < info.levels; ++l) {
        SwizzleBlocks(from.data() + at, to.data() + at, std::max(1u, info.width >> l), std::max(1u, info.height >> l),
                      info.format == Texture::Ubc1 ? 8 : 16, swizzle);
        at += Texture::blockBytes(info.format, info.width, info.height, unsigned(l));
    }
    return true;
}

// The texels of a record without blocks: R | G << 8 | B << 16 | A << 24, all levels, without the rows' padding.
inline bool expandImage(Texture info, std::vector<uint8_t> data, std::vector<uint32_t>& out) {
    if (info.format != Texture::Linear || !info.bytes() || info.bytes() != data.size()) return false;
    if (info.swizzled) linearize(info, data);
    const uint8_t* in = data.data() + info.paletteBytes();
    const auto palette = [&](unsigned i) {
        uint32_t c;
        std::memcpy(&c, data.data() + 4 * i, 4);
        return c;
    };
    out.clear();
    for (unsigned l = 0, w = info.width, h = info.height; l < info.levels; ++l, w = std::max(1u, w / 2), h = std::max(1u, h / 2)) {
        const size_t row = size_t((w + 7) & ~7u) * info.bits / 8;
        for (unsigned y = 0; y < h; ++y, in += row)
            for (unsigned x = 0; x < w; ++x) {
                if (info.bits == 32) {
                    uint32_t c;
                    std::memcpy(&c, in + 4 * x, 4);
                    out.push_back(c);
                } else if (info.bits == 16) {
                    const unsigned v = in[2 * x] | unsigned(in[2 * x + 1]) << 8;
                    out.push_back((v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | (v >> 15) << 31);
                } else {
                    out.push_back(palette(info.bits == 8 ? in[x] : in[x / 2] >> (x & 1) * 4 & 15));
                }
            }
    }
    return true;
}
}  // namespace fsw::vita
