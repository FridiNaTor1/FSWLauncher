#include "import/ps2/texture.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "assets/overrides.h"
#include "assets/vfs.h"
#include "platform/sha256.h"

namespace MMI {
namespace {
// TextureType2SceType 0x500ad0 and the page sizes 0x500b08 / 0x500b18 (SLES_531.14 .data).
constexpr int kSceType[14] = {0x00, -1, 0x02, 0x13, 0x14, -1, -1, -1, 0x00, 0x00, 0x02, 0x02, 0x0a, 0x1b};
constexpr uint8_t kPageW[16] = {64, 0, 64, 128, 128, 0, 0, 0, 64, 64, 64, 64, 64, 128, 0, 0};
constexpr uint8_t kPageH[16] = {32, 0, 64, 64, 128, 0, 0, 0, 32, 32, 64, 64, 64, 64, 0, 0};

int log2floor(int v) {  // FUN_003c9fc0
    int n = 0;
    for (; v > 1; v >>= 1) ++n;
    return n;
}
// C division toward zero as the original's `(n + 0x7f) >> 7` for negative n
int divTrunc(int n, int shift) { return (n < 0 ? n + (1 << shift) - 1 : n) >> shift; }
}  // namespace

int TextureTypeToPsm(int type) { return (type >= 0 && type < 14) ? kSceType[type] : -1; }
int TexturePageWidth(int type) { return (type >= 0 && type < 16) ? kPageW[type] : 0; }
int TexturePageHeight(int type) { return (type >= 0 && type < 16) ? kPageH[type] : 0; }

void SetPS2Regs(TEXTURE& t) {
    t.miptbp1 = uint64_t(t.mipTbp[0]) | uint64_t(t.mipTbw[0]) << 14 | uint64_t(t.mipTbp[1]) << 20 |
                uint64_t(t.mipTbw[1]) << 34 | uint64_t(t.mipTbp[2]) << 40 | uint64_t(t.mipTbw[2]) << 54;
    // As the original: levels 4..6 read +0x38/+0x44, +0x3a/+0x46, +0x3c/+0x48 (one entry past level 3's, and the
    // last pair overlaps mipTbw[0] and the CLUT pointer). The pointer half has no meaning here: 0.
    t.miptbp2 = uint64_t(t.mipTbp[4]) | uint64_t(t.mipTbw[4]) << 14 | uint64_t(t.mipTbp[5]) << 20 |
                uint64_t(t.mipTbw[5]) << 34 | uint64_t(t.mipTbw[0]) << 40;
    const int cbp = t.type == TT_T4 ? t.blocks - 1 : t.blocks - 4;
    // (the original shifts the signed CBP into place, so a texture without CLUT and fewer than 4 blocks gets all
    // CLUT fields set; the GS ignores them for non-palette formats. The port keeps CBP to its 14 bits.)
    uint64_t v = uint64_t(t.tbw) << 14 | uint64_t(uint32_t(TextureTypeToPsm(t.type)) & 0x3f) << 20 |
                 uint64_t(t.twth >> 4) << 26 | uint64_t(t.twth & 0xf) << 30 | (uint64_t(uint32_t(cbp) & 0x3fff) << 37);
    if (t.clut) v |= uint64_t(2) << 61;  // CLD 2: load the CLUT and keep CBP0
    t.tex0 = v;
}

void FillPS2Fields(TEXTURE& t) {
    uint32_t w = t.width, h = t.height;
    if (t.type >= 8 && t.type < 12) {
        const uint32_t pw = kPageW[t.type], ph = kPageH[t.type];
        if ((w & (pw - 1)) != 0 || (h & (ph - 1)) != 0) {
            w = (t.width - 1 + pw) & ~(pw - 1);
            h = (t.height - 1 + ph) & ~(ph - 1);
        }
    }
    if ((w & (w - 1)) == 0 && (h & (h - 1)) == 0) {
        t.twth = uint8_t(log2floor(int(w)) << 4 | log2floor(int(h)));
    } else {
        t.twth = 0xaa;
        t.flags |= TF_NOT_POW2;
    }
    for (uint16_t& v : t.mipTbw) v = 0;
    const int n = int(w * h);
    switch (t.type) {
    case TT_PAGE_CT16: case TT_PAGE_CT16B: case TT_CT16S: t.blocks = int16_t(divTrunc(n, 7)); break;
    case TT_PAGE_CT32: case TT_PAGE_CT32B: case TT_T8H: t.blocks = int16_t(divTrunc(n, 6)); break;
    default: break;
    }
    if (t.clut) t.blocks = int16_t(t.blocks + (t.type == TT_T4 ? 1 : 4));
    auto bufferWidth = [&](uint32_t width, uint16_t* out) {
        switch (t.type) {
        case TT_CT32: case TT_CT16: case TT_PAGE_CT32: case TT_PAGE_CT32B: case TT_PAGE_CT16: case TT_PAGE_CT16B:
        case TT_CT16S: *out = uint16_t((width + 0x3f) >> 6); break;
        case TT_T8: case TT_T4: case TT_T8H: *out = uint16_t(((width + 0x7f) >> 7) << 1); break;
        default: break;
        }
    };
    uint32_t mw = w;
    for (int i = 0; i + 1 < int(t.mips) && i < 6; ++i) {
        mw >>= 1;
        bufferWidth(mw, &t.mipTbw[i]);
    }
    bufferWidth(w, &t.tbw);
    SetPS2Regs(t);
}

PakTexture PakTexture::Read(const uint8_t* r) {
    auto u32 = [&](int o) { return uint32_t(r[o]) | uint32_t(r[o + 1]) << 8 | uint32_t(r[o + 2]) << 16 | uint32_t(r[o + 3]) << 24; };
    PakTexture t;
    t.dataOffset = u32(4);
    t.packed = u32(0xc);
    for (int i = 0; i < 4; ++i) t.sizes[i] = uint16_t(r[0x14 + 2 * i] | r[0x15 + 2 * i] << 8);
    t.lodL = r[0x1a];
    t.preswizzled = r[0x1b];
    t.lodK = int32_t(u32(0x1c));
    return t;
}

CreatedTexture CreatePS2Texture(const PakTexture& rec, const uint8_t* texBlock, size_t texBytes) {
    CreatedTexture out;
    TEXTURE& t = out.tex;
    const int mips = rec.Mips();
    if (rec.preswizzled) t.flags = TF_PRESWIZZLED;
    t.width = uint16_t(1u << rec.Log2Width());
    t.height = uint16_t(1u << rec.Log2Height());
    t.mips = uint8_t(mips);
    t.type = uint8_t(rec.Type());
    if (rec.dataOffset > texBytes) {
        out.error = "data offset outside the texture block";
        return out;
    }
    const uint8_t* data = texBlock + rec.dataOffset;
    // The original points the CLUT at the data for every type (so FillPS2Fields counts CLUT blocks and
    // GifDma_LoadTexture uploads a CLUT for every pak texture); the pixels follow the CLUT only for T8 / T4.
    const size_t clutBytes = t.type == TT_T4 ? 0x40 : 0x400;  // what GifDma_LoadTexture sends (8 x 2 / 16 x 16)
    const size_t skip = t.type == TT_T8 ? 0x400 : t.type == TT_T4 ? 0x80 : 0;
    if (rec.dataOffset + std::max(clutBytes, skip) > texBytes) {
        out.error = "CLUT outside the texture block";
        return out;
    }
    t.clut = data;
    t.clutBytes = clutBytes;
    t.pixels = data + skip;
    t.pixelBytes = texBytes - rec.dataOffset - skip;
    int i = 0;
    for (; i + 1 < mips && i < 4; ++i) t.mipTbp[i] = rec.sizes[i];
    int16_t blocks = int16_t(rec.sizes[(mips >= 2 ? std::min(mips - 1, 3) : 0)]);
    if (t.type == TT_T8) blocks = int16_t(blocks + 4);
    else if (t.type == TT_T4) blocks = int16_t(blocks + 1);
    t.blocks = blocks;
    out.layer.filter = 5;
    out.layer.l = rec.lodL;
    out.layer.k = int16_t(rec.lodK == -0x50 ? -0x40 : rec.lodK);
    FillPS2Fields(t);
    return out;
}

std::vector<GsUpload> GifDmaLoadTexture(const TEXTURE& t, uint32_t bp) {
    std::vector<GsUpload> out;
    const int W = t.width, H = t.height;
    auto add = [&](uint32_t dbp, uint32_t dbw, uint32_t psm, int w, int h, const uint8_t* src, size_t bytes) {
        out.push_back({dbp & 0x3fff, dbw & 0x3f, psm, 0, 0, w, h, src, bytes});
    };
    switch (t.type) {
    case TT_PAGE_CT32: case TT_PAGE_CT16: {  // 16 x 16 tiles at (x, y), row after row
        const bool ct16 = t.type == TT_PAGE_CT16;
        const size_t tile = ct16 ? 0x200 : 0x400;
        const uint8_t* p = t.pixels;
        for (int y = 0; y < H; y += 16)
            for (int x = 0; x < W; x += 16) {
                out.push_back({bp & 0x3fff, uint32_t((W + 0x3f) >> 6), ct16 ? uint32_t(fsw::gs::PSMCT16) : 0u, x, y, 16, 16, p, tile});
                p += tile;
            }
        return out;
    }
    case TT_PAGE_CT32B: case TT_PAGE_CT16B: {  // 16-pixel wide columns of the full height
        const bool ct16 = t.type == TT_PAGE_CT16B;
        const size_t col = size_t(H >> 4) * (ct16 ? 0x200 : 0x400);
        const uint8_t* p = t.pixels;
        for (int x = 0; x < W; x += 16) {
            out.push_back({bp & 0x3fff, uint32_t((W + 0x3f) >> 6), ct16 ? uint32_t(fsw::gs::PSMCT16) : 0u, x, 0, 16, H, p, col});
            p += col;
        }
        return out;
    }
    default: break;
    }
    if (t.clut) {
        const int cbp = int16_t(uint16_t(t.blocks + int(bp))) - (t.type == TT_T4 ? 1 : 4);
        if (t.type == TT_T4) add(uint32_t(cbp), 1, fsw::gs::PSMCT32, 8, 2, t.clut, 0x40);
        else add(uint32_t(cbp), 1, fsw::gs::PSMCT32, 16, 16, t.clut, 0x400);
    }
    if (t.flags & TF_PRESWIZZLED) {
        // The data is the texture's VRAM image: each mip level goes up as a PSMCT32 rectangle whose blocks are the
        // ones the real PSM reads (T8: (W/16*8) x (H/16*8); T4 and CT16 transposed: (H/16*8) x (W/32*8) /
        // (H/8*8) x (W/16*8)), at TBP0 + mipTbp[level - 1].
        int bw8 = 0, bh8 = 0;
        switch (t.type) {
        case TT_CT16: bw8 = (H + 7) >> 3; bh8 = (W + 15) >> 4; break;
        case TT_CT32: bw8 = (W + 7) >> 3; bh8 = (H + 7) >> 3; break;
        case TT_T8: bw8 = (W + 15) >> 4; bh8 = (H + 15) >> 4; break;
        case TT_T4: bw8 = (H + 15) >> 4; bh8 = (W + 31) >> 5; break;
        default: break;
        }
        const uint8_t* p = t.pixels;
        for (int level = 0; level < t.mips; ++level) {
            const uint32_t dbp = level == 0 ? bp : bp + t.mipTbp[level - 1];
            const size_t bytes = size_t(bw8) * size_t(bh8) * 0x100;
            add(dbp, uint32_t((bw8 + 7) >> 3), fsw::gs::PSMCT32, bw8 * 8, bh8 * 8, p, bytes);
            p += bytes;
            bw8 = (bw8 + 1) >> 1;
            bh8 = (bh8 + 1) >> 1;
        }
        return out;
    }
    switch (t.type) {
    case TT_CT32: add(bp, uint32_t((W + 0x3f) >> 6), fsw::gs::PSMCT32, W, H, t.pixels, size_t(W) * H * 4); break;
    case TT_CT16: add(bp, uint32_t((W + 0x3f) >> 6), fsw::gs::PSMCT16, W, H, t.pixels, size_t(W) * H * 2); break;
    case TT_T8: add(bp, uint32_t(((W + 0x7f) >> 6) & 0x7fe), fsw::gs::PSMT8, W, H, t.pixels, size_t(W) * H); break;
    case TT_T4: add(bp, uint32_t(((W + 0x7f) >> 6) & 0x7fe), fsw::gs::PSMT4, W, H, t.pixels, size_t(W) * H / 2); break;
    case TT_T8H: add(bp, uint32_t(((W + 0x7f) >> 6) & 0x7fe), fsw::gs::PSMT8H, W, H, t.pixels, size_t(W) * H); break;
    default: break;
    }
    return out;
}

uint64_t PlacedTex0(const TEXTURE& t, uint32_t bp) {
    return t.tex0 + uint64_t(bp) + (uint64_t(bp) << 37);
}
uint64_t PlacedMiptbp1(const TEXTURE& t, uint32_t bp) {
    return t.miptbp1 + uint64_t(bp) * 0x100001 + (uint64_t(bp) << 40);
}
uint64_t PlacedMiptbp2(const TEXTURE& t, uint32_t bp) {
    return t.miptbp2 + uint64_t(bp) * 0x100001 + (uint64_t(bp) << 40);
}

bool TextureKey(const TEXTURE& t, uint8_t key[32]) {
    const std::vector<GsUpload> ups = GifDmaLoadTexture(t, 0);
    if (ups.empty() || TextureTypeToPsm(t.type) < 0) return false;
    fsw::Sha256 h;
    const uint8_t head[12] = {'F', 'S', 'W', 'T', 'E', 'X', '1', 0, uint8_t(t.width), uint8_t(t.width >> 8),
                              uint8_t(t.height), uint8_t(t.height >> 8)};
    const uint8_t info[4] = {t.type, t.mips, uint8_t(t.flags & TF_PRESWIZZLED ? 1 : 0), t.alpha};
    h.update(head, sizeof head);
    h.update(info, sizeof info);
    for (const GsUpload& u : ups) {
        if (!u.src) return false;
        h.update(u.src, u.bytes);
    }
    h.digest(key);
    return true;
}

DecodedTexture DecodeTexture(const TEXTURE& t, fsw::gs::LocalMemory& mem, bool allowOverride) {
    using namespace fsw::gs;
    DecodedTexture r;
    const int psm = TextureTypeToPsm(t.type);
    if (psm < 0 || t.width == 0 || t.height == 0) {
        r.error = "type " + std::to_string(t.type) + " has no GS format";
        return r;
    }
    const std::vector<GsUpload> ups = GifDmaLoadTexture(t, 0);
    if (ups.empty()) {
        r.error = "no upload for type " + std::to_string(t.type);
        return r;
    }
    // notes/ASSETS.md section 3: a mounted texture override replaces the decoded levels (its own size)
    uint8_t key[32];
    fsw::assets::TextureLevels over;
    if (allowOverride && fsw::assets::HasAssets(fsw::assets::kTextureOverride) && TextureKey(t, key) &&
        fsw::assets::FindTextureOverride(key, t.mips ? t.mips : 1, &over)) {
        int w = over.width, h = over.height;
        for (auto& level : over.levels) {
            r.levels.push_back({w, h, std::move(level)});
            w = std::max(1, w / 2), h = std::max(1, h / 2);
        }
        return r;
    }
    mem.clear();
    for (const GsUpload& u : ups) {
        // every transfer must lie in the CLUT or the pixel data (both point into the same texture data; for a
        // non-palette pak texture they start at the same byte)
        auto inside = [&](const uint8_t* lo, size_t limit) {
            return lo && limit && u.src >= lo && size_t(u.src - lo) + u.bytes <= limit;
        };
        const bool unbounded = !t.clutBytes && !t.pixelBytes;
        if (!u.src || (!unbounded && !inside(t.clut, t.clutBytes) && !inside(t.pixels, t.pixelBytes))) {
            r.error = "data outside the texture block";
            return r;
        }
        if (!mem.upload(u.dbp, u.dbw, u.dpsm, u.dx, u.dy, u.w, u.h, u.src, u.bytes)) {
            r.error = "upload failed";
            return r;
        }
    }
    const Tex0 tex0 = Tex0::decode(PlacedTex0(t, 0));
    const Texa texa{0, t.alpha, false};
    const int levels = t.mips ? t.mips : 1;
    for (int level = 0; level < levels; ++level) {
        Tex0 lt = tex0;
        if (level > 0) {
            const uint64_t m = level <= 3 ? PlacedMiptbp1(t, 0) : PlacedMiptbp2(t, 0);
            const int k = (level - 1) % 3;
            lt.tbp0 = uint32_t(bits(m, k * 20, 14));
            lt.tbw = uint32_t(bits(m, k * 20 + 14, 6));
        }
        DecodedLevel l;
        l.width = std::max(1, int(t.width) >> level);
        l.height = std::max(1, int(t.height) >> level);
        l.rgba = mem.decode(lt, texa, l.width, l.height);
        r.levels.push_back(std::move(l));
    }
    return r;
}

static thread_local std::unique_ptr<fsw::gs::LocalMemory> scratch;

void ReleaseTextureScratch() { scratch.reset(); }

DecodedTexture DecodeTexture(const TEXTURE& t, bool allowOverride) {
    if (!scratch) scratch = std::make_unique<fsw::gs::LocalMemory>();
    return DecodeTexture(t, *scratch, allowOverride);
}

}  // namespace MMI
