#pragma once
// MMI::TEXTURE (Bolt3d, `[inferred] after Bolt3d/Node.cpp / TEXTURE`, SLES_531.14) and its GS upload
// (`GifDma_LoadTexture` 0x3d7618), plus the decode of a texture into RGBA through the GS memory model.
//
// The original keeps a TEXTURE per texture (0x50 bytes): size, type, mip count, the GS register images
// (`SetPS2Regs` 0x3ca110: MIPTBP1 +0x10, MIPTBP2 +0x18, TEX0 +0x20 without the VRAM base), the pixel data (+0x28)
// and the CLUT (+0x48) in main memory. `PS2RENDER::RequestTextureUpload` 0x4e0a98 places it in VRAM and
// `GifDma_LoadTexture` sends it there; `LAYER::Render` 0x4e1f30 adds the VRAM block to TBP0 / CBP / MIPTBP.
// The port keeps the same fields; the "VRAM" a texture is decoded from is a private GS memory model with the
// texture at block 0 (`DecodeTexture`), and the native renderer caches the RGBA result (engine/render).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "import/ps2/gs_memory.h"

namespace MMI {

// TEXTURE::type (+8), index of `TextureType2SceType` 0x500ad0.
enum TextureType : uint8_t {
    TT_CT32 = 0, TT_CT16 = 2, TT_T8 = 3, TT_T4 = 4,
    TT_PAGE_CT32 = 8, TT_PAGE_CT32B = 9,  // render textures, page-aligned (render targets)
    TT_PAGE_CT16 = 10, TT_PAGE_CT16B = 11,
    TT_CT16S = 12, TT_T8H = 13,
};
// `TextureType2SceType` 0x500ad0: GS PSM per type (-1 = none).
int TextureTypeToPsm(int type);
// Page size in pixels per type (0x500b08 width, 0x500b18 height): used by FillPS2Fields for types 8..11.
int TexturePageWidth(int type);
int TexturePageHeight(int type);

// TEXTURE::flags (+0)
enum TextureFlags : uint32_t {
    TF_PRESWIZZLED = 0x40,  // data is the GS memory image of the texture, uploaded as PSMCT32 (see GifDmaLoadTexture)
    TF_NOT_POW2 = 0x80,     // FillPS2Fields: width or height is not a power of two (TW/TH = 10)
    TF_DATA_EXTERNAL = 0x100,
    TF_OWNS_CLUT = 0x200,
    TF_NO_RENDER_WAIT = 0x400,
};

struct TEXTURE {
    uint32_t flags = 0;          // +0x00
    uint16_t width = 0;          // +0x04
    uint16_t height = 0;         // +0x06
    uint8_t type = 0xff;         // +0x08
    uint8_t alpha = 0x80;        // +0x09 TEXA.TA1 for 16-bit types (LAYER::Render)
    uint8_t mips = 0;            // +0x0a mip level count
    uint8_t twth = 0;            // +0x0b TW << 4 | TH (0xaa when not a power of two)
    uint32_t vramBlock = 0;      // +0x0c VRAMNODE (the port: unused, textures are decoded, not placed)
    uint64_t miptbp1 = 0;        // +0x10 MIPTBP1 without the VRAM base
    uint64_t miptbp2 = 0;        // +0x18
    uint64_t tex0 = 0;           // +0x20 TEX0 without TBP0 / CBP base
    const uint8_t* pixels = nullptr;  // +0x28
    int16_t blocks = 0;          // +0x2c VRAM size in 256-byte blocks (CLUT included)
    uint16_t tbw = 0;            // +0x2e
    uint16_t mipTbp[6] = {};     // +0x30 block offset of mip level i + 1
    uint16_t mipTbw[6] = {};     // +0x3c buffer width of mip level i + 1
    const uint8_t* clut = nullptr;  // +0x48
    std::string name;            // +0x4c
    // port: the bytes `pixels` / `clut` point into (bounds for the decoder); 0 = unknown
    size_t pixelBytes = 0, clutBytes = 0;
};

void FillPS2Fields(TEXTURE& t);  // 0x3ca220

// The texture record of a level .pak (`_Texture`, 0x20 bytes, table at WldHeader+0x88, count +0x100):
//   +0x04 offset of the data in the pak's texture block (CLUT first for T8 / T4, then the pixels)
//   +0x08 the LAYER CreatePS2Texture made (runtime), +0x0c bits 8..15 type, 16..19 mip count, 20..23 log2 width,
//   24..27 log2 height; +0x14 u16 cumulative block offset of each mip level after the first (the last = the size);
//   +0x1a LAYER L (mip LOD), +0x1b 1 = data is the GS memory image, +0x1c LAYER K (-0x50 is read as -0x40).
struct PakTexture {
    uint32_t dataOffset = 0;
    uint32_t packed = 0;
    uint16_t sizes[4] = {};  // +0x14.. (mip count <= 4 reads up to +0x1a, as the original)
    uint8_t lodL = 0;
    uint8_t preswizzled = 0;
    int32_t lodK = 0;
    static PakTexture Read(const uint8_t* rec);  // 0x20 bytes, little endian
    int Type() const { return int(packed >> 8 & 0xff); }
    int Mips() const { return int(packed >> 16 & 0xf); }
    int Log2Width() const { return int(packed >> 20 & 0xf); }
    int Log2Height() const { return int(packed >> 24 & 0xf); }
};
// The LAYER fields CreatePS2Texture sets besides the TEXTURE (LAYER +0x48 filter, +0x50 L, +0x4e K).
struct LayerSetup {
    int filter = 5;  // LINEAR_MIPMAP_LINEAR for TEX1 MMIN
    uint8_t l = 0;
    int16_t k = 0;
};
// CreatePS2Texture 0x401b50: the TEXTURE of a pak texture whose data is in `texBlock` (`texBytes` long; the
// original's FUN_0016b078 passes the loaded texture block). Sets `error` when the record points outside it.
struct CreatedTexture {
    TEXTURE tex;
    LayerSetup layer;
    std::string error;
};
CreatedTexture CreatePS2Texture(const PakTexture& rec, const uint8_t* texBlock, size_t texBytes);
void SetPS2Regs(TEXTURE& t);     // 0x3ca110

// One GIF image transfer of GifDma_LoadTexture: BITBLTBUF destination, TRXREG size, the source bytes.
struct GsUpload {
    uint32_t dbp = 0, dbw = 0, dpsm = 0;
    int dx = 0, dy = 0;  // TRXPOS destination
    int w = 0, h = 0;
    const uint8_t* src = nullptr;
    size_t bytes = 0;
};
// The transfers GifDma_LoadTexture 0x3d7618 sends for this texture placed at VRAM block `bp` (CLUT, then each
// mip level). Empty if the type is not uploadable.
std::vector<GsUpload> GifDmaLoadTexture(const TEXTURE& t, uint32_t bp);

// The GS registers the texture is drawn with when placed at block `bp` (LAYER::Render 0x4e1f30): TBP0 and CBP of
// TEX0 and the MIPTBP bases offset by `bp`.
uint64_t PlacedTex0(const TEXTURE& t, uint32_t bp);
uint64_t PlacedMiptbp1(const TEXTURE& t, uint32_t bp);
uint64_t PlacedMiptbp2(const TEXTURE& t, uint32_t bp);

struct DecodedLevel {
    int width = 0, height = 0;
    std::vector<uint32_t> rgba;  // R | G << 8 | B << 16 | A << 24, raw GS values (alpha 0x80 = 1.0)
};
struct DecodedTexture {
    std::vector<DecodedLevel> levels;
    std::string error;  // non-empty: not decodable (why)
};
// Uploads the texture into `scratch` at block 0 exactly as the original's GIF transfers do and reads every mip level
// back with the texture's TEX0 / MIPTBP (TEXA for 16-bit types: TA0 0, TA1 = TEXTURE::alpha, AEM 0).
// A mounted texture override (notes/ASSETS.md section 3, key = TextureKey) replaces the result unless
// `allowOverride` is false (the asset extractor); its levels then have the override's own size.
DecodedTexture DecodeTexture(const TEXTURE& t, fsw::gs::LocalMemory& scratch, bool allowOverride = true);
// The same with the importer's own scratch memory (one per thread), for callers outside the importer.
DecodedTexture DecodeTexture(const TEXTURE& t, bool allowOverride = true);
// The override key of a texture: SHA-256 over size, type, mip count, layout, TEXA alpha and the bytes
// GifDma_LoadTexture uploads (CLUT and every level). False when the texture is not uploadable.
bool TextureKey(const TEXTURE& t, uint8_t key[32]);
void ReleaseTextureScratch();

}  // namespace MMI
