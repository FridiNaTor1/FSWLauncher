// GS memory model and MMI::TEXTURE: arrangement tables (GS User's Manual values), transfer round trips, the
// pre-swizzled upload rectangles, CLUT arrangement, FillPS2Fields / SetPS2Regs / CreatePS2Texture register values.
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <set>
#include <vector>

#include "import/ps2/gs_memory.h"
#include "import/ps2/texture.h"

using namespace fsw::gs;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

static void Arrangement() {
    // PSMCT32: blocks of 8x8 in a 64x32 page, block numbers row by row 0 1 4 5 16 17 20 21 / 2 3 6 7 ...
    const int blk32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23},
                             {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
    for (int by = 0; by < 4; ++by)
        for (int bx = 0; bx < 8; ++bx) CHECK(LocalMemory::address(PSMCT32, 0, 1, bx * 8, by * 8) == uint32_t(blk32[by][bx]) * 256);
    // inside a block: 4 columns of 8x2; word order in a column 0 1 4 5 8 9 12 13 / 2 3 6 7 10 11 14 15
    CHECK(LocalMemory::address(PSMCT32, 0, 1, 1, 0) == 4);
    CHECK(LocalMemory::address(PSMCT32, 0, 1, 2, 0) == 16);
    CHECK(LocalMemory::address(PSMCT32, 0, 1, 0, 1) == 8);
    CHECK(LocalMemory::address(PSMCT32, 0, 1, 0, 2) == 64);
    // pages: the next page to the right with bw 2, below with bw 1
    CHECK(LocalMemory::address(PSMCT32, 0, 2, 64, 0) == 8192);
    CHECK(LocalMemory::address(PSMCT32, 0, 1, 0, 32) == 8192);
    CHECK(LocalMemory::address(PSMCT32, 3, 1, 0, 0) == 3 * 256);
    // PSMT4: 32x16 blocks in a 128x128 page, 0 2 8 10 / 1 3 9 11 / 4 6 12 14 / 5 7 13 15 / 16 ...
    const int blk4[4][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}};
    for (int by = 0; by < 4; ++by)
        for (int bx = 0; bx < 4; ++bx)
            CHECK(LocalMemory::address(PSMT4, 0, 2, bx * 32, by * 16) == uint32_t(blk4[by][bx]) * 512);  // nibbles
    CHECK(LocalMemory::address(PSMT4, 0, 2, 0, 64) == 16 * 512);
    // PSMT8 blocks 16x16 in a 128x64 page, same block order as PSMCT32
    for (int by = 0; by < 4; ++by)
        for (int bx = 0; bx < 8; ++bx) CHECK(LocalMemory::address(PSMT8, 0, 2, bx * 16, by * 16) == uint32_t(blk32[by][bx]) * 256);

    // every mode: one page is a bijection onto its 8 KiB
    struct M { uint32_t psm, pw, ph; };
    for (M m : {M{PSMCT32, 64, 32}, M{PSMCT16, 64, 64}, M{PSMCT16S, 64, 64}, M{PSMT8, 128, 64}, M{PSMT4, 128, 128}}) {
        std::set<uint32_t> seen;
        const int bpp = LocalMemory::bitsPerPixel(m.psm);
        const uint32_t bw = m.pw / 64;
        bool inPage = true;
        for (uint32_t y = 0; y < m.ph; ++y)
            for (uint32_t x = 0; x < m.pw; ++x) {
                uint32_t a = LocalMemory::address(m.psm, 0, bw, x, y);
                if (bpp == 16) a >>= 1;
                else if (bpp == 32) a >>= 2;
                // (PSMT4: nibble address; PSMT8: byte address)
                inPage = inPage && a < uint32_t(8192 * 8 / bpp);
                seen.insert(a);
            }
        CHECK(inPage);
        CHECK(seen.size() == size_t(m.pw * m.ph));
    }
}

static void RoundTrip() {
    LocalMemory mem;
    for (uint32_t psm : {uint32_t(PSMCT32), uint32_t(PSMCT16), uint32_t(PSMT8), uint32_t(PSMT4)}) {
        const int w = 96, h = 40, bpp = LocalMemory::bitsPerPixel(psm);
        std::vector<uint8_t> src(size_t(w) * h * bpp / 8);
        for (size_t i = 0; i < src.size(); ++i) src[i] = uint8_t(i * 7 + 3);
        mem.clear();
        CHECK(mem.upload(0x20, 4, psm, 8, 4, w, h, src.data(), src.size()));
        bool ok = true;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                uint32_t want = 0;
                if (bpp == 32) std::memcpy(&want, &src[i * 4], 4);
                else if (bpp == 16) want = uint32_t(src[i * 2]) | uint32_t(src[i * 2 + 1]) << 8;
                else if (bpp == 8) want = src[i];
                else want = (src[i / 2] >> ((i & 1) * 4)) & 0xf;
                ok = ok && mem.readPixel(psm, 0x20, 4, uint32_t(x + 8), uint32_t(y + 4)) == want;
            }
        CHECK(ok);
    }
    CHECK(!mem.upload(0, 1, PSMCT32, 0, 0, 8, 8, nullptr, 0));
}

// The pre-swizzled uploads: the PSMCT32 rectangle GifDmaLoadTexture sends covers exactly the bytes the real PSM
// reads (as a set of addresses), for T8 / T4 / CT16 of several sizes.
static void PreswizzleRects() {
    for (int type : {MMI::TT_T8, MMI::TT_T4, MMI::TT_CT16, MMI::TT_CT32})
        for (int lw : {4, 5, 7, 9})
            for (int lh : {3, 5, 7, 8}) {
                MMI::TEXTURE t;
                t.type = uint8_t(type);
                t.flags = MMI::TF_PRESWIZZLED;
                t.width = uint16_t(1 << lw);
                t.height = uint16_t(1 << lh);
                t.mips = 1;
                static std::vector<uint8_t> dummy(1 << 20);
                t.pixels = dummy.data();
                t.pixelBytes = dummy.size();
                MMI::FillPS2Fields(t);
                const auto ups = MMI::GifDmaLoadTexture(t, 0);
                CHECK(ups.size() == 1);
                if (ups.size() != 1) continue;
                const MMI::GsUpload& u = ups[0];
                CHECK(u.dpsm == PSMCT32);
                std::set<uint32_t> rect, tex;
                for (int y = 0; y < u.h; ++y)
                    for (int x = 0; x < u.w; ++x) rect.insert(LocalMemory::address(PSMCT32, u.dbp, u.dbw, uint32_t(x), uint32_t(y)) >> 2);
                const Tex0 t0 = Tex0::decode(MMI::PlacedTex0(t, 0));
                const int bpp = LocalMemory::bitsPerPixel(t0.psm);
                for (int y = 0; y < t.height; ++y)
                    for (int x = 0; x < t.width; ++x) {
                        const uint32_t a = LocalMemory::address(t0.psm, t0.tbp0, t0.tbw, uint32_t(x), uint32_t(y));
                        tex.insert(bpp == 4 ? a >> 3 : a >> 2);  // the word each texel is in
                    }
                if (!(tex.size() <= rect.size() && std::includes(rect.begin(), rect.end(), tex.begin(), tex.end()))) {
                    std::fprintf(stderr, "  type %d %dx%d: texture words outside the uploaded rectangle\n", type, t.width, t.height);
                    ++g_failures;
                }
            }
}

static void Clut() {
    LocalMemory mem;
    // CSM1, PSMT8: entry i at ((i & 7) | (i & 0x10) >> 1, (i & 0xe0) >> 4 | (i & 8) >> 3) of a 16x16 PSMCT32 CLUT
    std::vector<uint32_t> clut(256);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) clut[size_t(y) * 16 + x] = uint32_t(x | y << 8 | 0x55 << 16 | 0x80u << 24);
    CHECK(mem.upload(0x100, 1, PSMCT32, 0, 0, 16, 16, clut.data(), clut.size() * 4));
    Tex0 t;
    t.psm = PSMT8;
    t.cbp = 0x100;
    const Texa texa;
    auto at = [&](uint32_t i) { const uint32_t v = mem.clutEntry(t, texa, i); return std::pair<uint32_t, uint32_t>(v & 0xff, (v >> 8) & 0xff); };
    CHECK(at(0) == std::make_pair(0u, 0u));
    CHECK(at(7) == std::make_pair(7u, 0u));
    CHECK(at(8) == std::make_pair(0u, 1u));
    CHECK(at(16) == std::make_pair(8u, 0u));
    CHECK(at(24) == std::make_pair(8u, 1u));
    CHECK(at(32) == std::make_pair(0u, 2u));
    CHECK(at(255) == std::make_pair(15u, 15u));
    // PSMT4, CSA 0: 8x2
    t.psm = PSMT4;
    CHECK(at(9) == std::make_pair(1u, 1u));
    // 16-bit texel expansion with TEXA
    Texa a{0x11, 0x80, false};
    CHECK(expand16(0x8000 | 31, a) == (0xf8u | 0x80u << 24));
    CHECK(expand16(0, a) == (0x11u << 24));
    a.aem = true;
    CHECK(expand16(0, a) == 0);
}

static void Registers() {
    MMI::TEXTURE t;
    t.type = MMI::TT_T8;
    t.width = 128;
    t.height = 64;
    t.mips = 3;
    t.mipTbp[0] = 32;
    t.mipTbp[1] = 40;
    t.blocks = 46;
    static const uint8_t clut[0x400] = {};
    t.clut = clut;
    MMI::FillPS2Fields(t);
    CHECK(t.twth == 0x76);
    CHECK(t.tbw == 2);
    CHECK(t.mipTbw[0] == 2 && t.mipTbw[1] == 2 && t.mipTbw[2] == 0);
    CHECK(t.blocks == 50);  // FillPS2Fields adds the CLUT's 4 blocks
    const Tex0 t0 = Tex0::decode(t.tex0);
    CHECK(t0.psm == PSMT8 && t0.tbw == 2 && t0.tw == 7 && t0.th == 6 && t0.cbp == 46 && t0.cld == 2 && t0.tbp0 == 0);
    const Tex0 p0 = Tex0::decode(MMI::PlacedTex0(t, 0x1000));
    CHECK(p0.tbp0 == 0x1000 && p0.cbp == 0x1000 + 46);
    const uint64_t m1 = MMI::PlacedMiptbp1(t, 0x1000);
    CHECK(bits(m1, 0, 14) == 0x1000 + 32 && bits(m1, 14, 6) == 2 && bits(m1, 20, 14) == 0x1000 + 40);
    // not a power of two
    MMI::TEXTURE n;
    n.type = MMI::TT_CT32;
    n.width = 100;
    n.height = 64;
    MMI::FillPS2Fields(n);
    CHECK(n.twth == 0xaa && (n.flags & MMI::TF_NOT_POW2));
    // page types round up to whole pages and count their blocks
    MMI::TEXTURE p;
    p.type = MMI::TT_PAGE_CT32;
    p.width = 640;
    p.height = 448;
    MMI::FillPS2Fields(p);
    CHECK(p.blocks == 640 * 448 / 64 && p.tbw == 10);
}

static void PakRecord() {
    // _Texture: T4 64x32, 2 mips, data at 0x100 of the block, sizes {8, 10}, L 1, preswizzled, K -0x50
    uint8_t rec[0x20] = {};
    rec[4] = 0x00; rec[5] = 0x01;
    const uint32_t packed = uint32_t(MMI::TT_T4) << 8 | 2u << 16 | 6u << 20 | 5u << 24;
    for (int i = 0; i < 4; ++i) rec[0xc + i] = uint8_t(packed >> (8 * i));
    rec[0x14] = 8; rec[0x16] = 10;
    rec[0x1a] = 1; rec[0x1b] = 1;
    const int32_t k = -0x50;
    std::memcpy(rec + 0x1c, &k, 4);
    std::vector<uint8_t> block(0x1000);
    const MMI::CreatedTexture c = MMI::CreatePS2Texture(MMI::PakTexture::Read(rec), block.data(), block.size());
    CHECK(c.error.empty());
    CHECK(c.tex.width == 64 && c.tex.height == 32 && c.tex.mips == 2 && c.tex.type == MMI::TT_T4);
    CHECK(c.tex.flags & MMI::TF_PRESWIZZLED);
    CHECK(c.tex.clut == block.data() + 0x100 && c.tex.pixels == block.data() + 0x180);
    CHECK(c.tex.mipTbp[0] == 8);
    CHECK(c.tex.blocks == 10 + 1 + 1);  // record size + CLUT (CreatePS2Texture) + CLUT again (FillPS2Fields)
    CHECK(c.layer.l == 1 && c.layer.k == -0x40 && c.layer.filter == 5);
    const auto ups = MMI::GifDmaLoadTexture(c.tex, 0);
    CHECK(ups.size() == 3);  // CLUT, level 0, level 1
    if (ups.size() == 3) {
        CHECK(ups[0].w == 8 && ups[0].h == 2 && ups[0].dbp == 11);
        CHECK(ups[1].w == 16 && ups[1].h == 16 && ups[1].dbp == 0);  // T4 64x32: (32/16*8) x (64/32*8)
        CHECK(ups[2].dbp == 8 && ups[2].w == 8 && ups[2].h == 8);
    }
    // outside the block
    const MMI::CreatedTexture bad = MMI::CreatePS2Texture(MMI::PakTexture::Read(rec), block.data(), 0x120);
    CHECK(!bad.error.empty());
}

int main() {
    Arrangement();
    RoundTrip();
    PreswizzleRects();
    Clut();
    Registers();
    PakRecord();
    if (g_failures == 0) std::puts("texture_tests: ok");
    return g_failures;
}
