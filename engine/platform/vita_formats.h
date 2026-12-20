#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::vita {
// One aligned record per imported 2D texture. Data matches gxm::LinearTexture
// exactly, including the shared ABGR palette and eight-pixel row alignment.
// A PC / Xbox level's record (vita/pc/<pak stem>.gxm, PcTextureCache) may
// instead keep the release's own DXT1 / DXT5 blocks for the GPU's UBC1 /
// UBC3 formats: `format` names it, the blocks are in the swizzled (Morton)
// block order sceGxmTextureInitSwizzled reads, every level in sequence, no
// palette. `bits` is then the format's bits per texel (4 or 8).
struct Texture {
    enum Format : uint32_t { Linear = 0, Ubc1 = 1, Ubc3 = 3 };
    uint32_t magic = 0x324d5847, index = 0, levels = 0, width = 0, height = 0;
    uint32_t bits = 0;
    uint32_t format = Linear;
    // The lowest texel alpha of every level in GS units (0..128) plus one; 0 = not recorded.
    uint32_t minAlpha = 0;
    // The PC format word (import/pc/pak.h) of the stored levels (dropped top levels already taken out of its
    // size and level count), for a CPU decode of a block record; 0 for linear records.
    uint32_t packed = 0;
    // Top levels the launcher left out to keep the level in the Vita's texture budget (the material keeps the
    // original's texel space).
    uint32_t dropped = 0;
    uint32_t reserved[6]{};
    size_t paletteBytes() const { return format == Linear ? (bits == 4 ? 64 : bits == 8 ? 1024 : 0) : 0; }
    static size_t blockBytes(uint32_t format, unsigned width, unsigned height, unsigned level) {
        const size_t bx = (std::max(1u, width >> level) + 3) / 4, by = (std::max(1u, height >> level) + 3) / 4;
        return bx * by * (format == Ubc1 ? 8 : 16);
    }
    size_t bytes() const {
        if (magic != Texture{}.magic || !width || !height || width > 4096 || height > 4096 || !levels || levels > 13)
            return 0;
        if (format != Linear) {
            if ((format != Ubc1 || bits != 4) && (format != Ubc3 || bits != 8)) return 0;
            if (width & (width - 1) || height & (height - 1)) return 0;
            size_t n = 0;
            for (unsigned i = 0; i < levels; ++i) n += blockBytes(format, width, height, i);
            return n;
        }
        if (bits != 4 && bits != 8 && bits != 16 && bits != 32) return 0;
        size_t n = paletteBytes();
        for (unsigned i = 0; i < levels; ++i) {
            auto row = (std::max(1u, width >> i) + 7) & ~7u;
            n += row * std::max(1u, height >> i) * bits / 8;
        }
        return n;
    }
};
static_assert(sizeof(Texture) == 64);

// One level's 4x4 blocks between row order and the swizzled order of a
// block record (Morton order over the square part with the block row in the
// even bits and the column in the odd ones, the longer side's extra bits
// above it: Vita3K's resolve_z_order_compressed_image and the texel order of
// gxm_resources' Swizzle). `toSwizzled` false reverses it.
inline void SwizzleBlocks(const uint8_t* src, uint8_t* dst, unsigned width, unsigned height, unsigned blockBytes,
                          bool toSwizzled) {
    const unsigned bx = (width + 3) / 4, by = (height + 3) / 4, side = std::min(bx, by);
    unsigned k = 0;
    while ((1u << k) < side) ++k;
    auto spread = [](uint32_t v) {
        uint32_t r = 0;
        for (unsigned b = 0; b < 16; ++b) r |= ((v >> b) & 1) << (2 * b);
        return r;
    };
    for (unsigned y = 0; y < by; ++y)
        for (unsigned x = 0; x < bx; ++x) {
            const uint32_t at = spread(x & (side - 1)) << 1 | spread(y & (side - 1)) |
                                (bx > by ? (x >> k) << (2 * k) : by > bx ? (y >> k) << (2 * k) : 0);
            const size_t linear = size_t(y) * bx + x;
            if (toSwizzled) std::memcpy(dst + size_t(at) * blockBytes, src + linear * blockBytes, blockBytes);
            else std::memcpy(dst + linear * blockBytes, src + size_t(at) * blockBytes, blockBytes);
        }
}

// Optional runtime ceiling on the longer dimension of PC/Xbox mip chains.
// Keep the full chain on the card so changing fsw.ini needs no new export.
inline unsigned pcTextureLimit = 0;

inline bool readTexture(std::istream& input, Texture& info, std::vector<uint8_t>& data,
                        unsigned limit = 0) {
    if (!input.read(reinterpret_cast<char*>(&info), sizeof info)) return false;
    const size_t size = info.bytes();
    if (!size) return false;
    size_t skip = 0;
    while (limit && info.format != Texture::Linear && info.levels > 1 &&
           std::max(info.width, info.height) > limit) {
        skip += Texture::blockBytes(info.format, info.width, info.height, 0);
        info.width = std::max(1u, info.width / 2);
        info.height = std::max(1u, info.height / 2);
        --info.levels;
        ++info.dropped;
        const auto w = (info.packed >> 20) & 15, h = (info.packed >> 24) & 15;
        info.packed = (info.packed & 0xf000ffff) | (info.levels << 16) |
                      ((w ? w - 1 : 0) << 20) | ((h ? h - 1 : 0) << 24);
    }
    if (skip && !input.seekg(std::streamoff(skip), std::ios::cur)) return false;
    data.resize(size - skip);
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size())) return false;
    return bool(input.ignore((64 - size % 64) % 64)) && !input.eof();
}

inline constexpr char panelPath[] = "vita/panels.yuv";
inline constexpr char panelInfo[] = "vita/panels.idx";  // PC / Xbox reel dimensions and clock (Movie)

// The in-game IPU movies with a stream of their own (MMIVIDEF.BLT: FSWINTRO, FSWOUTRO, TRAINING1-5, FSWCONCEPT),
// prepared as AVC from the IPU's own Y / Cb / Cr samples, one picture per IPU frame: vita/video/<name up to the
// first dot>.avc / .h264 (no .pcm: their sound stays the archive's own audio stream).
inline std::string ipuMoviePath(std::string_view videoName) {
    return "vita/video/" + std::string(videoName.substr(0, videoName.find('.')));
}

// The type of the first NAL unit of an Annex B access unit (7 = sequence parameter set, 5 = IDR slice), -1 when
// the bytes hold no start code.
inline int firstNalType(const uint8_t* p, size_t n) {
    for (size_t i = 0; i + 3 < n; ++i)
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1) return p[i + 3] & 31;
    return -1;
}

// .avc index followed by one uint32 byte count per Annex B access unit in
// .h264. .pcm is signed 16-bit interleaved stereo at 48 kHz.
struct Movie {
    uint32_t magic = 0x31435641, width = 0, height = 0, frames = 0;
    uint32_t rate = 0, scale = 0;
    int32_t audioDelayUs = 0;
    bool valid() const {
        return magic == Movie{}.magic && width && height && width <= 2048 && height <= 2048 &&
               frames && rate && scale;
    }
};
static_assert(sizeof(Movie) == 28);

inline bool readAccessUnit(std::istream& index, std::istream& video, std::vector<uint8_t>& unit) {
    uint32_t size;
    if (!index.read(reinterpret_cast<char*>(&size), sizeof size) || !size || size > 8 * 1024 * 1024)
        return false;
    unit.resize(size);
    return bool(video.read(reinterpret_cast<char*>(unit.data()), size));
}
}
