#include "import/xbox/texture.h"

#include <algorithm>

namespace fsw::import::xbox {
namespace {
// D3D format mapping FUN_10460120 (FSW.dll). The native texture store uses 128 for opaque.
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


size_t ImageBytes(uint32_t packed) {
    const FormatWord f(packed);
    const unsigned type = f.format();
    if ((packed & 255) != 0x29 || !f.levels() || f.levels() > 1 + std::max(f.logWidth(), f.logHeight()) ||
        f.logWidth() > 12 || f.logHeight() > 12 ||
        (type != kFormatA4R4G4B4 && type != kFormatA8R8G8B8 && type != kFormatDXT1 && type != kFormatDXT5)) return 0;
    const size_t step = type >= kFormatDXT1 ? 4 : 1;
    const size_t bytes = type == kFormatDXT5 ? 16 : type == kFormatDXT1 ? 8 : type == kFormatA8R8G8B8 ? 4 : 2;
    size_t total = 0, w = size_t(1) << f.logWidth(), h = size_t(1) << f.logHeight();
    for (unsigned level = 0; level < f.levels(); ++level) {
        total += (w + step - 1) / step * ((h + step - 1) / step) * bytes;
        w = std::max<size_t>(1, w / 2);
        h = std::max<size_t>(1, h / 2);
    }
    return total;
}

uint32_t SwizzleIndex(unsigned x, unsigned y, unsigned z, unsigned width, unsigned height, unsigned depth) {
    uint32_t index = 0, shift = 0;
    for (unsigned bit = 1; bit < width || bit < height || bit < depth; bit *= 2) {
        if (bit < width) index |= uint32_t(bool(x & bit)) << shift++;
        if (bit < height) index |= uint32_t(bool(y & bit)) << shift++;
        if (bit < depth) index |= uint32_t(bool(z & bit)) << shift++;
    }
    return index;
}

bool DecodeImage(Bytes data, uint32_t packed, render::TextureImage& out, bool swizzled) {
    const size_t total = ImageBytes(packed);
    if (!total || data.size() < total) return false;
    const FormatWord f(packed);
    const int type = int(f.format());
    render::TextureImage image;
    int w = image.width = 1 << f.logWidth(), h = image.height = 1 << f.logHeight();
    for (unsigned level = 0; level < f.levels(); ++level) {
        const int step = type >= 12 ? 4 : 1;
        const int bytes = type == 15 ? 16 : type == 12 ? 8 : type == 6 ? 4 : 2;
        const size_t size = size_t((w + step - 1) / step) * ((h + step - 1) / step) * bytes;
        auto& pixels = image.levels.emplace_back(size_t(w) * h);
        auto* p = data.data();
        for (int y = 0; y < h; y += step) {
            for (int x = 0; x < w; x += step, p += bytes) {
                auto* dst = pixels.data() + size_t(y) * w + x;
                if (type >= 12) block(p, type == 15, dst, w, std::min(4, w - x), std::min(4, h - y));
                else if (type == 6) {
                    const auto* src = swizzled ? data.data() + 4 * size_t(SwizzleIndex(x, y, 0, w, h, 1)) : p;
                    *dst = rgba(src[2], src[1], src[0], src[3]);
                }
                else *dst = rgba((p[1] & 15) * 17, (p[0] >> 4) * 17, (p[0] & 15) * 17, (p[1] >> 4) * 17);
            }
        }
        data = data.subspan(size);
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    out = std::move(image);
    return true;
}

bool DecodeVolume(Bytes data, uint32_t packed, Volume& out, bool swizzled) {
    const FormatWord f(packed);
    if ((packed & 0xffff) != 0x0039 || f.levels() != 1 || f.logWidth() > 9 || f.logHeight() > 9 || f.logDepth() > 9) return false;
    Volume v;
    v.width = 1u << f.logWidth();
    v.height = 1u << f.logHeight();
    v.depth = 1u << f.logDepth();
    const size_t size = size_t(v.width) * v.height * v.depth;
    if (data.size() < size) return false;
    if (!swizzled) {
        v.texels.assign(data.begin(), data.begin() + std::ptrdiff_t(size));
        out = std::move(v);
        return true;
    }
    v.texels.resize(size);
    auto* dst = v.texels.data();
    for (unsigned z = 0; z < v.depth; ++z)
        for (unsigned y = 0; y < v.height; ++y)
            for (unsigned x = 0; x < v.width; ++x) *dst++ = data[SwizzleIndex(x, y, z, v.width, v.height, v.depth)];
    out = std::move(v);
    return true;
}
}  // namespace fsw::import::xbox
