#include "import/pc/pak.h"
#include "render/display_list.h"

#include <algorithm>

#include "assets/overrides.h"
#include "assets/vfs.h"
#include "platform/sha256.h"
#include "platform/vita_formats.h"

namespace fsw::pc {
namespace {
// D3D format mapping FUN_10460120. The native texture store uses 128 for opaque.
uint32_t rgba(unsigned r, unsigned g, unsigned b, unsigned a = 255) {
    return r | (g << 8) | (b << 16) | (((a + 1) / 2) << 24);
}
unsigned u16(const uint8_t* p) { return p[0] | (p[1] << 8); }
unsigned expand5(unsigned n) { return (n << 3) | (n >> 2); }
uint32_t rgb565(unsigned v) {
    const auto g = (v >> 5) & 63;
    return rgba(expand5(v >> 11), (g << 2) | (g >> 4), expand5(v & 31));
}
uint32_t interpolate(uint32_t a, uint32_t b, unsigned wa, unsigned wb) {
    auto channel = [&](int shift) {
        return (((a >> shift) & 255) * wa + ((b >> shift) & 255) * wb) / (wa + wb);
    };
    return rgba(channel(0), channel(8), channel(16));
}
void block(const uint8_t* p, bool dxt5, uint32_t* dst, int stride, int nx, int ny) {
    unsigned alpha[8]{};
    uint64_t selectors = 0;
    if (dxt5) {
        alpha[0] = p[0];
        alpha[1] = p[1];
        const unsigned n = alpha[0] > alpha[1] ? 7 : 5;
        alpha[7] = 255;
        for (unsigned j = 1; j < n; ++j)
            alpha[j + 1] = ((n - j) * alpha[0] + j * alpha[1]) / n;
        for (int j = 0; j < 6; ++j) selectors |= uint64_t(p[2 + j]) << (8 * j);
        p += 8;
    }
    const auto a = u16(p), b = u16(p + 2);
    uint32_t palette[4] = {rgb565(a), rgb565(b), 0, 0};
    if (a > b || dxt5) {
        palette[2] = interpolate(palette[0], palette[1], 2, 1);
        palette[3] = interpolate(palette[0], palette[1], 1, 2);
    } else {
        palette[2] = interpolate(palette[0], palette[1], 1, 1);
    }
    for (int y = 0; y < ny; ++y) {
        for (int x = 0; x < nx; ++x) {
            auto c = palette[(p[4 + y] >> (2 * x)) & 3];
            if (dxt5) {
                const unsigned a8 = alpha[(selectors >> (3 * (4 * y + x))) & 7];
                c = (c & 0xffffff) | rgba(0, 0, 0, a8);
            }
            dst[y * stride + x] = c;
        }
    }
}
}  // namespace

bool decodeImage(Bytes data, uint32_t packed, render::TextureImage& out, bool swizzled) {
    const int type = (packed >> 8) & 255, levels = (packed >> 16) & 15;
    const int logW = (packed >> 20) & 15, logH = (packed >> 24) & 15;
    if (!levels || levels > 1 + std::max(logW, logH) || logW > 12 || logH > 12 ||
        (packed & 255) != 0x29 || (type != 4 && type != 6 && type != 12 && type != 15)) return false;
    const Bytes start = data;
    render::TextureImage image;
    int w = image.width = 1 << logW, h = image.height = 1 << logH;
    for (int level = 0; level < levels; ++level) {
        const int step = type >= 12 ? 4 : 1;
        const int bytes = type == 15 ? 16 : type == 12 ? 8 : type == 6 ? 4 : 2;
        const size_t size = size_t((w + step - 1) / step) * ((h + step - 1) / step) * bytes;
        if (data.size() < size) return false;
        auto& pixels = image.levels.emplace_back(size_t(w) * h);
        auto* p = data.data();
        for (int y = 0; y < h; y += step) {
            for (int x = 0; x < w; x += step, p += bytes) {
                auto* dst = pixels.data() + y * w + x;
                if (type >= 12) block(p, type == 15, dst, w, std::min(4, w - x), std::min(4, h - y));
                else if (type == 6) {
                    const auto* src = p;
                    if (swizzled) {
                        // Morton order within each mip, skipping exhausted axes.
                        unsigned index = 0, shift = 0;
                        for (int bit = 1; bit < std::max(w, h); bit *= 2) {
                            if (bit < w) index |= unsigned(bool(x & bit)) << shift++;
                            if (bit < h) index |= unsigned(bool(y & bit)) << shift++;
                        }
                        src = data.data() + 4 * index;
                    }
                    *dst = rgba(src[2], src[1], src[0], src[3]);
                }
                else *dst = rgba((p[1] & 15) * 17, (p[0] >> 4) * 17, (p[0] & 15) * 17, (p[1] >> 4) * 17);
            }
        }
        data = data.subspan(size);
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    // notes/ASSETS.md section 3: a mounted texture override replaces the levels (its own size)
    uint8_t key[32];
    fsw::assets::TextureLevels over;
    if (fsw::assets::HasAssets(fsw::assets::kTextureOverride) && textureKey(start, packed, swizzled, key) &&
        fsw::assets::FindTextureOverride(key, levels, &over)) {
        image.width = over.width;
        image.height = over.height;
        image.levels = std::move(over.levels);
    }
    out = std::move(image);
    return true;
}

bool textureKey(Bytes data, uint32_t packed, bool swizzled, uint8_t key[32]) {
    const int type = (packed >> 8) & 255, levels = (packed >> 16) & 15;
    const int logW = (packed >> 20) & 15, logH = (packed >> 24) & 15;
    if (!levels || logW > 12 || logH > 12 || (type != 4 && type != 6 && type != 12 && type != 15)) return false;
    size_t total = 0;
    for (int level = 0, w = 1 << logW, h = 1 << logH; level < levels; ++level) {
        const int step = type >= 12 ? 4 : 1;
        const int bytes = type == 15 ? 16 : type == 12 ? 8 : type == 6 ? 4 : 2;
        total += size_t((w + step - 1) / step) * ((h + step - 1) / step) * bytes;
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    if (data.size() < total) return false;
    fsw::Sha256 h;
    const uint8_t head[13] = {'F', 'S', 'W', 'P', 'C', 'T', '1', 0, uint8_t(packed), uint8_t(packed >> 8),
                              uint8_t(packed >> 16), uint8_t(packed >> 24), uint8_t(swizzled)};
    h.update(head, sizeof head);
    h.update(data.data(), total);
    h.digest(key);
    return true;
}
bool decodePrepared(const PreparedView& v, render::TextureImage& out) {
    if (!v.width || !v.height || !v.levels || v.levels > 13 || v.width > 4096 || v.height > 4096) return false;
    if (v.format) {
        if (v.format != vita::Texture::Ubc1 && v.format != vita::Texture::Ubc3) return false;
        if (v.width & (v.width - 1) || v.height & (v.height - 1)) return false;
        unsigned logW = 0, logH = 0;
        while ((1u << logW) < v.width) ++logW;
        while ((1u << logH) < v.height) ++logH;
        const unsigned block = v.format == vita::Texture::Ubc1 ? 8 : 16;
        std::vector<uint8_t> linear(v.bytes.size());
        size_t at = 0;
        for (unsigned l = 0; l < v.levels; ++l) {
            const size_t size = vita::Texture::blockBytes(v.format, v.width, v.height, l);
            if (at + size > v.bytes.size()) return false;
            vita::SwizzleBlocks(v.bytes.data() + at, linear.data() + at, std::max(1u, v.width >> l),
                                std::max(1u, v.height >> l), block, false);
            at += size;
        }
        const uint32_t packed = 0x29 | (v.format == vita::Texture::Ubc1 ? 12u : 15u) << 8 | v.levels << 16 |
                                logW << 20 | logH << 24;
        return decodeImage(Bytes(linear.data(), at), packed, out, false);
    }
    if (v.bits != 4 && v.bits != 8 && v.bits != 16 && v.bits != 32) return false;
    render::TextureImage image;
    image.width = int(v.width);
    image.height = int(v.height);
    const uint8_t* palette = v.bytes.data();
    size_t at = v.offset;
    for (unsigned l = 0; l < v.levels; ++l) {
        const unsigned w = std::max(1u, v.width >> l), h = std::max(1u, v.height >> l);
        const size_t row = size_t((w + 7) & ~7u) * v.bits / 8;
        if (at + row * h > v.bytes.size()) return false;
        auto& texels = image.levels.emplace_back(size_t(w) * h);
        for (unsigned y = 0; y < h; ++y) {
            const uint8_t* p = v.bytes.data() + at + y * row;
            for (unsigned x = 0; x < w; ++x) {
                auto entry = [&](unsigned i) {
                    const uint8_t* e = palette + i * 4;
                    return uint32_t(e[0]) | uint32_t(e[1]) << 8 | uint32_t(e[2]) << 16 | uint32_t(e[3]) << 24;
                };
                uint32_t c;
                if (v.bits == 4) c = entry((p[x / 2] >> ((x & 1) * 4)) & 15);
                else if (v.bits == 8) c = entry(p[x]);
                else if (v.bits == 16) {
                    const unsigned s = p[2 * x] | p[2 * x + 1] << 8;
                    c = (s & 31) << 3 | ((s >> 5) & 31) << 11 | ((s >> 10) & 31) << 19 | (s & 0x8000 ? 0x80u << 24 : 0);
                } else c = uint32_t(p[4 * x]) | uint32_t(p[4 * x + 1]) << 8 | uint32_t(p[4 * x + 2]) << 16 |
                           uint32_t(p[4 * x + 3]) << 24;
                texels[size_t(y) * w + x] = c;
            }
        }
        at += row * h;
    }
    out = std::move(image);
    return true;
}

}  // namespace fsw::pc
