#include "import/gpu_texture.h"

#include <algorithm>
#include <cstring>

namespace fswth::import {
namespace gpu = fsw::gpu;

unsigned TexelBytes(_D3DFORMAT format) {
    switch (format) {
    case D3DFMT_DXT1: case D3DFMT_DXT3: case D3DFMT_DXT5: return 0;
    case D3DFMT_L8: case D3DFMT_P8: case D3DFMT_LIN_L8: case D3DFMT_A8: case D3DFMT_LIN_A8: return 1;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_LIN_A8R8G8B8: case D3DFMT_LIN_X8R8G8B8:
    case D3DFMT_LIN_D24S8: case D3DFMT_V16U16: return 4;
    default: return 2;
    }
}

bool IsLinear(_D3DFORMAT format) {
    switch (format) {
    case D3DFMT_LIN_R5G6B5: case D3DFMT_LIN_A8R8G8B8: case D3DFMT_LIN_L8: case D3DFMT_LIN_X1R5G5B5:
    case D3DFMT_LIN_X8R8G8B8: case D3DFMT_LIN_A8: case D3DFMT_LIN_D24S8: case D3DFMT_LIN_D16: case D3DFMT_YUY2: return true;
    default: return false;
    }
}

gpu::Format GpuFormat(_D3DFORMAT format) {
    return format == D3DFMT_DXT1 ? gpu::Format::BC1 : format == D3DFMT_DXT3 ? gpu::Format::BC2
         : format == D3DFMT_DXT5 ? gpu::Format::BC3 : gpu::Format::BGRA8;
}

// The console's formats without colour or alpha read as white.
void ConvertTexels(_D3DFORMAT format, const uint8_t* in, int width, int height, uint32_t pitch, const uint8_t* palette, uint8_t* out) {
    const auto put = [&out](int r, int g, int b, int a) {
        out[0] = uint8_t(b), out[1] = uint8_t(g), out[2] = uint8_t(r), out[3] = uint8_t(a);
        out += 4;
    };
    const auto five = [](int v) { return (v & 31) << 3 | (v & 31) >> 2; };
    const auto six = [](int v) { return (v & 63) << 2 | (v & 63) >> 4; };
    const bool two = TexelBytes(format) == 2;
    for (int y = 0; y < height; ++y, in += pitch)
        for (int x = 0; x < width; ++x) {
            const int v16 = two ? in[x * 2] | in[x * 2 + 1] << 8 : 0;
            switch (format) {
            case D3DFMT_A8R8G8B8: case D3DFMT_LIN_A8R8G8B8: put(in[x * 4 + 2], in[x * 4 + 1], in[x * 4], in[x * 4 + 3]); break;
            case D3DFMT_X8R8G8B8: case D3DFMT_LIN_X8R8G8B8: put(in[x * 4 + 2], in[x * 4 + 1], in[x * 4], 255); break;
            case D3DFMT_A1R5G5B5: put(five(v16 >> 10), five(v16 >> 5), five(v16), v16 & 0x8000 ? 255 : 0); break;
            case D3DFMT_LIN_X1R5G5B5: put(five(v16 >> 10), five(v16 >> 5), five(v16), 255); break;
            case D3DFMT_A4R4G4B4: put((v16 >> 8 & 15) * 17, (v16 >> 4 & 15) * 17, (v16 & 15) * 17, (v16 >> 12) * 17); break;
            case D3DFMT_R5G6B5: case D3DFMT_LIN_R5G6B5: put(five(v16 >> 11), six(v16 >> 5), five(v16), 255); break;
            case D3DFMT_L8: case D3DFMT_LIN_L8: put(in[x], in[x], in[x], 255); break;
            case D3DFMT_A8: case D3DFMT_LIN_A8: put(255, 255, 255, in[x]); break;
            case D3DFMT_G8B8: put(in[x * 2], in[x * 2 + 1], in[x * 2], in[x * 2 + 1]); break;
            case D3DFMT_P8: {
                static constexpr uint8_t kNone[4]{};
                const uint8_t* c = palette ? palette + in[x] * 4 : kNone;
                put(c[2], c[1], c[0], c[3]);
                break;
            }
            case D3DFMT_V16U16: put(in[x * 4 + 3], in[x * 4 + 1], 255, 255); break;
            case D3DFMT_YUY2: {
                const uint8_t* pair = in + (x & ~1) * 2;
                const int c = 298 * (in[x * 2] - 16), d = pair[1] - 128, e = pair[3] - 128;
                const auto cut = [](int v) { return std::clamp((v + 128) >> 8, 0, 255); };
                put(cut(c + 409 * e), cut(c - 100 * d - 208 * e), cut(c + 516 * d), 255);
                break;
            }
            default: put(255, 255, 255, 255); break;
            }
        }
}

bool ReadTexture(const WldPak& pak, uint32_t surface, GpuTexture& out) {
    using namespace fsw::import::xbox;
    out = {};
    const Bytes record = pak.record(SURFACE, surface);
    if (record.empty()) return false;
    out.width = int(U32(record, 0x18)), out.height = int(U32(record, 0x1c));
    const int texture = pak.surfaceTexture(surface);
    uint32_t packed = 0;
    Bytes data;
    if (texture < 0 || !pak.textureInfo(uint32_t(texture), &packed, &data)) return false;
    const FormatWord word(packed);
    out.format = _D3DFORMAT(word.format());
    // Textures addressed by texels keep their size elsewhere; all others have it as powers of two
    gpu::TextureInfo& info = out.info;
    info.width = out.width = word.logWidth() ? 1 << word.logWidth() : out.width;
    info.height = out.height = word.logHeight() ? 1 << word.logHeight() : out.height;
    info.levels = std::max(1, int(word.levels()));
    info.format = GpuFormat(out.format);
    out.pixels.resize(gpu::TextureSize(info));
    const size_t texel = TexelBytes(out.format);
    std::vector<uint8_t> rows;
    size_t from = 0, to = 0;
    for (int i = 0; i < info.levels; ++i) {
        const auto w = unsigned(std::max(info.width >> i, 1)), h = unsigned(std::max(info.height >> i, 1));
        const size_t size = gpu::LevelSize(info, i), bytes = texel ? size_t(w) * h * texel : size;
        if (from + bytes > data.size()) break;
        if (!texel) {
            std::memcpy(&out.pixels[to], &data[from], size);
        } else {
            const uint8_t* source = &data[from];
            if (!pak.pc() && !IsLinear(out.format)) {
                rows.resize(bytes);
                for (unsigned y = 0, n = 0; y < h; ++y)
                    for (unsigned x = 0; x < w; ++x, ++n) std::memcpy(&rows[n * texel], source + SwizzleIndex(x, y, 0, w, h, 1) * texel, texel);
                source = rows.data();
            }
            ConvertTexels(out.format, source, int(w), int(h), uint32_t(w * texel), nullptr, &out.pixels[to]);
        }
        from += bytes, to += size;
    }
    return true;
}
}  // namespace fswth::import
