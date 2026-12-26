#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::vita {
// One aligned record per imported 2D texture. The shared ABGR palette
// precedes either swizzled texels or rows aligned to eight pixels.
// Format 17 packs carry them in the level's .fswl stream (prepared/gxm.h).
// A PC / Xbox level's record (vita/pc/<pak stem>, PcTextureCache) may
// instead keep the release's own DXT1 / DXT5 blocks for the GPU's UBC1 /
// UBC3 formats: `format` names it, the blocks are in the swizzled (Morton)
// block order sceGxmTextureInitSwizzled reads, every level in sequence, no
// palette. `bits` is then the format's bits per texel (4 or 8).
struct Texture {
    enum Format : uint32_t { Linear = 0, Ubc1 = 1, Ubc3 = 3 };
    uint32_t magic = 0x324d5847, index = 0, levels = 0, width = 0, height = 0;
    uint32_t bits = 0;
    uint32_t format = Linear;
    // Lowest alpha across the levels plus one. UBC uses GS units
    // (0..128), the other formats use the shader value (0..255).
    uint32_t minAlpha = 0;
    // The PC format word (import/pc/pak.h) of the stored levels (dropped top levels already taken out of its
    // size and level count), for a CPU decode of a block record; 0 for linear records.
    uint32_t packed = 0;
    // Top levels the launcher left out to keep the level in the Vita's texture budget (the material keeps the
    // original's texel space).
    uint32_t dropped = 0;
    uint32_t swizzled = 0;  // Linear format only. UBC blocks are always swizzled.
    // Use only mip 1 for a short particle burst when requested.
    uint32_t particleMip = 0;
    uint32_t reserved[4]{};
    size_t paletteBytes() const { return format == Linear ? (bits == 4 ? 64 : bits == 8 ? 1024 : 0) : 0; }
    static size_t blockBytes(uint32_t format, unsigned width, unsigned height, unsigned level) {
        const size_t bx = (std::max(1u, width >> level) + 3) / 4, by = (std::max(1u, height >> level) + 3) / 4;
        return bx * by * (format == Ubc1 ? 8 : 16);
    }
    size_t bytes() const {
        if (magic != Texture{}.magic || !width || !height || width > 4096 || height > 4096 || !levels || levels > 13)
            return 0;
        if (swizzled && (swizzled != 1 || format != Linear || !minAlpha || minAlpha > 256 ||
                         (width & (width - 1)) || (height & (height - 1)))) return 0;
        if (particleMip && (particleMip != 1 || format == Linear || levels < 2 ||
                            width != height || width < 64 || width > 256 || dropped)) return 0;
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
            const auto w = std::max(1u, width >> i), h = std::max(1u, height >> i);
            const auto row = swizzled ? w : (w + 7) & ~7u;
            n += (size_t(row) * h * bits + 7) / 8;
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
inline bool pcParticleMips = true;

// Interleave the shorter axis inside the square, then step through
// consecutive squares along the longer axis. Both sides are powers of two.
template<class Visit>
inline void walkSwizzled(unsigned w, unsigned h, Visit visit) {
    const unsigned side = std::min(w, h);
    const unsigned xMask = 0xaaaaaaaau & (side * side - 1);
    const unsigned yMask = 0x55555555u & (side * side - 1);
    unsigned row = 0;
    for (unsigned y = 0; y < h; ++y) {
        unsigned col = 0;
        for (unsigned x = 0; x < w; ++x) {
            visit(x, y, row | col);
            col = ((col | yMask) + 1) & ~yMask;
        }
        row = ((row | xMask) + 1) & ~xMask;
    }
}

// A CPU caller or swizzle_textures=0 needs the original padded rows.
inline void linearize(Texture& info, std::vector<uint8_t>& data) {
    info.swizzled = 0;
    std::vector<uint8_t> rows(info.bytes());
    std::memcpy(rows.data(), data.data(), info.paletteBytes());
    auto* out = rows.data() + info.paletteBytes();
    const auto* in = data.data() + info.paletteBytes();
    unsigned w = info.width, h = info.height;
    for (unsigned level = 0; level < info.levels; ++level) {
        const unsigned pitch = (w + 7) & ~7u;
        walkSwizzled(w, h, [&](unsigned x, unsigned y, size_t a) {
            const size_t b = y * pitch + x;
            if (info.bits == 4) {
                out[b / 2] |= uint8_t(((in[a / 2] >> (4 * (a & 1))) & 15) << (4 * (b & 1)));
            } else {
                const unsigned bytes = info.bits / 8;
                std::memcpy(out + b * bytes, in + a * bytes, bytes);
            }
        });
        in += (size_t(w) * h * info.bits + 7) / 8;
        out += size_t(pitch) * h * info.bits / 8;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    data = std::move(rows);
}

// Apply the same mip ceiling to checked level records and standalone files.
// The caller must consume both the skipped prefix and the unused tail.
inline size_t limitTexture(Texture& info, unsigned limit, bool particleMips = false) {
    const bool burst = particleMips && info.particleMip;
    size_t skip = 0;
    while (info.format != Texture::Linear && info.levels > 1 &&
           ((burst && !skip) || (limit && std::max(info.width, info.height) > limit))) {
        info.particleMip = 0;
        skip += Texture::blockBytes(info.format, info.width, info.height, 0);
        info.width = std::max(1u, info.width / 2);
        info.height = std::max(1u, info.height / 2);
        --info.levels;
        ++info.dropped;
        const auto w = (info.packed >> 20) & 15, h = (info.packed >> 24) & 15;
        info.packed = (info.packed & 0xf000ffff) | (info.levels << 16) |
                      ((w ? w - 1 : 0) << 20) | ((h ? h - 1 : 0) << 24);
    }
    if (burst) {
        info.levels = 1;
        info.packed = (info.packed & ~0xf0000u) | 0x10000u;
    }
    return skip;
}

inline bool readTexture(std::istream& input, Texture& info, std::vector<uint8_t>& data,
                        unsigned limit = 0, bool keepSwizzled = false, bool particleMips = false) {
    if (!input.read(reinterpret_cast<char*>(&info), sizeof info)) return false;
    const size_t size = info.bytes();
    if (!size) return false;
    const bool burst = particleMips && info.particleMip;
    const size_t skip = limitTexture(info, limit, particleMips);
    // Keep small skips in the buffered stream. The next record starts
    // after the original chain, including its padding.
    if (burst && skip <= 65536) {
        if (!input.ignore(std::streamsize(skip)) || input.eof()) return false;
    } else if (skip && !input.seekg(std::streamoff(skip), std::ios::cur)) return false;
    data.resize(burst ? info.bytes() : size - skip);
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size())) return false;
    const size_t rest = size - skip - data.size() + (64 - size % 64) % 64;
    if (!input.ignore(std::streamsize(rest)) || input.eof()) return false;
    if (info.swizzled && !keepSwizzled) linearize(info, data);
    return true;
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
// The hardware decoder writes lines of a multiple of 32 pixels only: a film 720 wide gets lines of 736
// (SCE_AVCDEC_ERROR_UNSUPPORT_IMAGE_SIZE with its first picture otherwise, on the console; an emulator takes any)
constexpr uint32_t decodedPitch(uint32_t width) { return (width + 31) & ~31u; }
static_assert(decodedPitch(640) == 640 && decodedPitch(720) == 736);

inline bool readAccessUnit(std::istream& index, std::istream& video, std::vector<uint8_t>& unit) {
    uint32_t size;
    if (!index.read(reinterpret_cast<char*>(&size), sizeof size) || !size || size > 8 * 1024 * 1024)
        return false;
    unit.resize(size);
    return bool(video.read(reinterpret_cast<char*>(unit.data()), size));
}
}
