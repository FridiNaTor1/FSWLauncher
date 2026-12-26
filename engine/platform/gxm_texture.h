#pragma once

#include "render/compact_texture.h"
#include "platform/vita_formats.h"
#include <algorithm>
#include <bit>
#include <cstring>

namespace fsw::gxm {

// The pack stores consecutive levels. GXM linear mip chains keep the
// eight-texel row alignment but advance to the next level by the area
// of the enclosing power-of-two rectangle. Expand only on upload so
// existing packs and the alpha scan still use the compact layout.
inline bool PadLinearMips(const render::PreparedTexture& data, unsigned w, unsigned h,
                          size_t levels, std::vector<uint8_t>& out) {
    if (!w || !h || w > 4096 || h > 4096 || !levels || levels > 13 ||
        data.offset > data.bytes.size() || data.format ||
        (data.bits != 4 && data.bits != 8 && data.bits != 16 && data.bits != 32)) return false;
    unsigned pw = std::bit_ceil(w), ph = std::bit_ceil(h);
    size_t source = data.offset, size = source;
    for (size_t i = 0; i < levels; ++i) {
        size += size_t(std::max(8u, pw >> i)) * std::max(1u, ph >> i) * data.bits / 8;
    }
    out.assign(size, 0);
    std::copy_n(data.bytes.begin(), source, out.begin());
    size_t dest = source;
    for (size_t i = 0; i < levels; ++i) {
        const size_t bytes = size_t((w + 7) & ~7u) * h * data.bits / 8;
        if (bytes > data.bytes.size() - source) return false;
        std::memcpy(out.data() + dest, data.bytes.data() + source, bytes);
        source += bytes;
        dest += size_t(std::max(8u, pw >> i)) * std::max(1u, ph >> i) * data.bits / 8;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    return true;
}

// A 2x2 block is four consecutive texels in column order. Increment
// the interleaved block coordinates by carrying through the other
// axis's bits. Above the square, only the longer axis advances.
template<unsigned Bits>
inline void SwizzleLevel(const uint8_t* src, uint8_t* dst, unsigned w, unsigned h) {
    const unsigned row = ((w + 7) & ~7u) * Bits / 8;
    if (w == 1 || h == 1) {
        if (w > 1) std::memcpy(dst, src, w * Bits / 8);
        else if constexpr (Bits == 4) {
            if (h == 1) dst[0] = src[0] & 15;
            else for (unsigned y = 0; y < h; y += 2)
                dst[y / 2] = uint8_t((src[y * row] & 15) | (src[(y + 1) * row] << 4));
        } else {
            for (unsigned y = 0; y < h; ++y)
                std::memcpy(dst + y * (Bits / 8), src + y * row, Bits / 8);
        }
        return;
    }
    const unsigned side = std::min(w, h) / 2;
    const unsigned square = side * side - 1;
    const unsigned xMask = 0xaaaaaaaau & square;
    const unsigned yMask = 0x55555555u & square;
    unsigned yBlock = 0;
    for (unsigned y = 0; y < h; y += 2, src += 2 * row) {
        unsigned xBlock = 0;
        for (unsigned x = 0; x < w; x += 2) {
            const auto* a = src + x * Bits / 8;
            const auto* b = a + row;
            auto* out = dst + (xBlock | yBlock) * (Bits / 2);
            if constexpr (Bits == 4) {
                out[0] = uint8_t((*a & 15) | (*b << 4));
                out[1] = uint8_t((*a >> 4) | (*b & 0xf0));
            } else {
                constexpr unsigned bytes = Bits / 8;
                std::memcpy(out, a, bytes);
                std::memcpy(out + bytes, b, bytes);
                std::memcpy(out + 2 * bytes, a + bytes, bytes);
                std::memcpy(out + 3 * bytes, b + bytes, bytes);
            }
            xBlock = ((xBlock | yMask) + 1) & ~yMask;
        }
        yBlock = ((yBlock | xMask) + 1) & ~xMask;
    }
}

inline void SwizzleLevel(const uint8_t* src, uint8_t* dst, unsigned w, unsigned h, unsigned bits) {
    switch (bits) {
    case 4: SwizzleLevel<4>(src, dst, w, h); break;
    case 8: SwizzleLevel<8>(src, dst, w, h); break;
    case 16: SwizzleLevel<16>(src, dst, w, h); break;
    case 32: SwizzleLevel<32>(src, dst, w, h); break;
    }
}

// Read the coverage used to compare an outline font with its original
// bitmap. The texture may already be in GXM order when the CPU visits it.
inline bool TextureCoverage(const render::PreparedTexture& data, unsigned w, unsigned h,
                            std::vector<uint8_t>& out) {
    vita::Texture t;
    t.width = w;
    t.height = h;
    t.levels = 1;
    t.bits = data.bits;
    t.swizzled = data.swizzled;
    t.minAlpha = data.minAlpha;
    const auto n = t.bytes();
    if (data.format || !n || n > data.bytes.size() || data.offset != t.paletteBytes()) return false;
    const auto* palette = data.bytes.data();
    const auto* pixels = palette + data.offset;
    out.resize(size_t(w) * h);
    auto sample = [&](unsigned x, unsigned y, size_t i) {
        uint8_t alpha = 0;
        if (t.bits == 32) alpha = pixels[4 * i + 3];
        else if (t.bits == 16) alpha = (pixels[2 * i + 1] & 128) ? 128 : 0;
        else if (t.bits == 8) alpha = palette[pixels[i] * 4 + 3];
        else alpha = palette[((pixels[i / 2] >> ((i & 1) * 4)) & 15) * 4 + 3];
        out[y * w + x] = alpha;
    };
    if (data.swizzled) {
        vita::walkSwizzled(w, h, sample);
    } else {
        const unsigned pitch = (w + 7) & ~7u;
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; ++x) sample(x, y, y * pitch + x);
    }
    return true;
}

// Smallest alpha over the texels of every level (palette entries the
// pixels use), in draw.fp units. Rows are padded to eight pixels.
inline unsigned MinAlpha(const render::PreparedTexture& data, unsigned width, unsigned height, size_t levels) {
    const uint8_t* palette = data.bytes.data();
    const uint8_t* p = data.bytes.data() + data.offset;
    const uint8_t* end = data.bytes.data() + data.bytes.size();
    unsigned lowest = 255;
    unsigned w = width, h = height;
    for (size_t level = 0; level < levels && lowest; ++level) {
        const size_t row = size_t((w + 7) & ~7u) * data.bits / 8;
        if (p + row * h > end) return 0;
        for (unsigned y = 0; y < h && lowest; ++y, p += row) {
            for (unsigned x = 0; x < w; ++x) {
                unsigned a;
                if (data.bits == 4) a = palette[((p[x / 2] >> ((x & 1) * 4)) & 15) * 4 + 3];
                else if (data.bits == 8) a = palette[p[x] * 4 + 3];
                else if (data.bits == 16) a = (p[x * 2 + 1] & 0x80) ? 128 : 0;
                else a = p[x * 4 + 3];
                lowest = std::min(lowest, a);
            }
        }
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    return lowest;
}

// Linear rows (padded to eight pixels) to the swizzled layout: Morton
// order over the square part with y in the even bits and x in the odd
// ones, the longer side's extra bits above it, levels in sequence (the
// order Vita3K decodes commercial games' textures with; same order as the
// self-test's layout check).
inline size_t SwizzledBytes(unsigned width, unsigned height, size_t levels, unsigned bits) {
    size_t n = 0;
    for (size_t l = 0; l < levels; ++l)
        n += (size_t(std::max(1u, width >> l)) * std::max(1u, height >> l) * bits + 7) / 8;
    return n;
}
inline void Swizzle(const uint8_t* src, uint8_t* dst, unsigned width, unsigned height, size_t levels, unsigned bits) {
    unsigned w = width, h = height;
    for (size_t level = 0; level < levels; ++level) {
        SwizzleLevel(src, dst, w, h, bits);
        src += size_t((w + 7) & ~7u) * h * bits / 8;
        dst += (size_t(w) * h * bits + 7) / 8;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
}

// Packed linear rows. Place the whole result at a
// 64-byte boundary so the optional leading palette is directly bindable.
struct LinearTexture : render::PreparedTexture {

    bool pack(const render::TextureImage& image) {
        *this = {};
        if (image.width <= 0 || image.width > 4096 || image.height <= 0 || image.height > 4096 ||
            image.levels.empty() || image.levels.size() > 13) return false;
        unsigned w = image.width, h = image.height;
        size_t pixels = 0;
        for (const auto& level : image.levels) {
            if (!image.compact && level.size() != w * h) return false;
            pixels += ((w + 7) & ~7u) * h;
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
        }
        render::CompactTexture local;
        if (!image.compact) local.encode(image);
        const auto& compact = image.compact ? *image.compact : local;
        if (image.compact && (compact.lengths.size() != image.levels.size() ||
                              (compact.stride != 1 && compact.stride != 2))) return false;
        if (compact.stride == 1 && (compact.palette.empty() || compact.palette.size() > 256)) return false;
        bits = compact.stride * 8;
        if (bits == 8 && compact.palette.size() <= 16) bits = 4;
        offset = bits == 4 ? 64 : bits == 8 ? 1024 : 0;
        bytes.resize(offset + pixels * bits / 8);
        if (offset) std::memcpy(bytes.data(), compact.palette.data(), compact.palette.size() * 4);
        auto* dst = bytes.data() + offset;
        size_t source = 0, mip = 0;
        w = image.width;
        h = image.height;
        for (const auto& level : image.levels) {
            if (bits != 32) {
                const size_t length = (w * h * compact.stride + 3) & ~size_t(3);
                if (compact.lengths[mip++] != length || source + length > compact.bytes.size()) return false;
            }
            const unsigned row = ((w + 7) & ~7u) * bits / 8;
            for (unsigned y = 0; y < h; ++y) {
                if (bits == 32) {
                    std::memcpy(dst, level.data() + y * w, w * 4);
                } else if (bits == 4) {
                    for (unsigned x = 0; x < w; ++x)
                        dst[x / 2] |= compact.bytes[source + x] << ((x & 1) * 4);
                } else {
                    std::memcpy(dst, compact.bytes.data() + source, w * compact.stride);
                }
                dst += row;
                source += w * compact.stride;
            }
            source = (source + 3) & ~size_t(3);
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
        }
        return true;
    }
};

}  // namespace fsw::gxm
