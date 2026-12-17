#include "import/ps2/gs_memory.h"

#include <cstring>

namespace fsw::gs {
namespace {
// Block arrangement inside a page (GS User's Manual): [block row][block column] -> block number.
// 32-bit and 8-bit modes: 8 x 4 blocks (CT32 blocks 8x8 pixels, T8 blocks 16x16); 16-bit and 4-bit modes: 4 x 8
// blocks (CT16 16x8, T4 32x16).
constexpr uint8_t kBlock32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23},
                                    {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
constexpr uint8_t kBlockZ32[4][8] = {{24, 25, 28, 29, 8, 9, 12, 13}, {26, 27, 30, 31, 10, 11, 14, 15},
                                     {16, 17, 20, 21, 0, 1, 4, 5}, {18, 19, 22, 23, 2, 3, 6, 7}};
constexpr uint8_t kBlock16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15},
                                    {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
constexpr uint8_t kBlock16S[8][4] = {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27},
                                     {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}};
constexpr uint8_t kBlockZ16[8][4] = {{24, 26, 16, 18}, {25, 27, 17, 19}, {28, 30, 20, 22}, {29, 31, 21, 23},
                                     {8, 10, 0, 2}, {9, 11, 1, 3}, {12, 14, 4, 6}, {13, 15, 5, 7}};
constexpr uint8_t kBlockZ16S[8][4] = {{24, 26, 8, 10}, {25, 27, 9, 11}, {16, 18, 0, 2}, {17, 19, 1, 3},
                                      {28, 30, 12, 14}, {29, 31, 13, 15}, {20, 22, 4, 6}, {21, 23, 5, 7}};
// A column (64 bytes = 16 words) of a 32-bit block holds 8 x 2 pixels; word order of (x, y&1):
constexpr uint8_t kColumnWord[2][8] = {{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}};

constexpr uint32_t kMask = LocalMemory::kBytes - 1;

// 32-bit modes: byte address of the pixel's word.
uint32_t addr32(const uint8_t (*blocks)[8], uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t page = (x >> 6) + (y >> 5) * bw;
    const uint32_t block = blocks[(y >> 3) & 3][(x >> 3) & 7];
    const uint32_t col = (y >> 1) & 3;
    const uint32_t word = kColumnWord[y & 1][x & 7];
    return ((bp + page * 32 + block) * 256 + col * 64 + word * 4) & kMask;
}
// 16-bit modes: byte address of the halfword. A column holds 16 x 2 pixels: x & 7 picks the word as in 32-bit
// modes, x & 8 the halfword.
uint32_t addr16(const uint8_t (*blocks)[4], uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t page = (x >> 6) + (y >> 6) * bw;
    const uint32_t block = blocks[(y >> 3) & 7][(x >> 4) & 3];
    const uint32_t col = (y >> 1) & 3;
    const uint32_t word = kColumnWord[y & 1][x & 7];
    return ((bp + page * 32 + block) * 256 + col * 64 + word * 4 + ((x >> 3) & 1) * 2) & kMask;
}
// 8- and 4-bit modes: a column holds 16 x 4 (8-bit) / 32 x 4 (4-bit) pixels in its 16 words. Rows 0-1 use the
// even byte / nibble lanes, rows 2-3 the odd ones; each group of 8 pixels of a row takes one lane of 8 words in the
// 32-bit column order, and in rows 2-3 of even columns (rows 0-1 of odd columns) the two halves of those 8 words
// are swapped. Returns (word byte address, lane): lane = byte (8-bit) or nibble (4-bit) index within the word.
inline void columnLane(uint32_t x, uint32_t y, uint32_t* word, uint32_t* lane) {
    const uint32_t r = y & 3;
    const uint32_t colOdd = (y >> 2) & 1;
    uint32_t p = x & 7;
    const bool swap = colOdd ? (r < 2) : (r >= 2);
    if (swap) p ^= 4;
    *word = kColumnWord[r & 1][p];
    *lane = ((x >> 3) & 3) * 2 + (r >= 2 ? 1 : 0);  // 8-bit: x>>3 is 0..1 -> lanes 0..3; 4-bit: 0..3 -> 0..7
}
uint32_t addr8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t page = (x >> 7) + (y >> 6) * (bw >> 1);
    const uint32_t block = kBlock32[(y >> 4) & 3][(x >> 4) & 7];
    const uint32_t col = (y >> 2) & 3;
    uint32_t word, lane;
    columnLane(x & 15, y & 15, &word, &lane);
    return ((bp + page * 32 + block) * 256 + col * 64 + word * 4 + lane) & kMask;
}
uint32_t addr4(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {  // nibble address
    const uint32_t page = (x >> 7) + (y >> 7) * (bw >> 1);
    const uint32_t block = kBlock16[(y >> 4) & 7][(x >> 5) & 3];
    const uint32_t col = (y >> 2) & 3;
    uint32_t word, lane;
    columnLane(x & 31, y & 15, &word, &lane);
    return ((((bp + page * 32 + block) * 256 + col * 64 + word * 4) & kMask) << 1) + lane;
}
}  // namespace

LocalMemory::LocalMemory() : mem_(kBytes, 0) {}
void LocalMemory::clear() { std::memset(mem_.data(), 0, mem_.size()); }

int LocalMemory::bitsPerPixel(uint32_t psm) {
    switch (psm) {
    case PSMCT32: case PSMZ32: case PSMT8H: case PSMT4HL: case PSMT4HH: return 32;
    case PSMCT24: case PSMZ24: return 24;
    case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S: return 16;
    case PSMT8: return 8;
    case PSMT4: return 4;
    default: return 0;
    }
}

uint32_t LocalMemory::address(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    switch (psm) {
    case PSMCT32: case PSMCT24: case PSMT8H: case PSMT4HL: case PSMT4HH: return addr32(kBlock32, bp, bw, x, y);
    case PSMZ32: case PSMZ24: return addr32(kBlockZ32, bp, bw, x, y);
    case PSMCT16: return addr16(kBlock16, bp, bw, x, y);
    case PSMCT16S: return addr16(kBlock16S, bp, bw, x, y);
    case PSMZ16: return addr16(kBlockZ16, bp, bw, x, y);
    case PSMZ16S: return addr16(kBlockZ16S, bp, bw, x, y);
    case PSMT8: return addr8(bp, bw, x, y);
    case PSMT4: return addr4(bp, bw, x, y);
    default: return 0;
    }
}

uint32_t LocalMemory::readPixel(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const {
    const uint32_t a = address(psm, bp, bw, x, y);
    const uint8_t* m = mem_.data();
    switch (psm) {
    case PSMCT32: case PSMZ32: {
        uint32_t v;
        std::memcpy(&v, m + a, 4);
        return v;
    }
    case PSMCT24: case PSMZ24: return uint32_t(m[a]) | uint32_t(m[a + 1]) << 8 | uint32_t(m[a + 2]) << 16;
    case PSMT8H: return m[a + 3];
    case PSMT4HL: return m[a + 3] & 0xf;
    case PSMT4HH: return m[a + 3] >> 4;
    case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S: return uint32_t(m[a]) | uint32_t(m[a + 1]) << 8;
    case PSMT8: return m[a];
    case PSMT4: return (m[a >> 1] >> ((a & 1) * 4)) & 0xf;
    default: return 0;
    }
}

void LocalMemory::writePixel(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t v) {
    const uint32_t a = address(psm, bp, bw, x, y);
    uint8_t* m = mem_.data();
    switch (psm) {
    case PSMCT32: case PSMZ32: std::memcpy(m + a, &v, 4); break;
    case PSMCT24: case PSMZ24: m[a] = uint8_t(v); m[a + 1] = uint8_t(v >> 8); m[a + 2] = uint8_t(v >> 16); break;
    case PSMT8H: m[a + 3] = uint8_t(v); break;
    case PSMT4HL: m[a + 3] = uint8_t((m[a + 3] & 0xf0) | (v & 0xf)); break;
    case PSMT4HH: m[a + 3] = uint8_t((m[a + 3] & 0x0f) | (v & 0xf) << 4); break;
    case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S: m[a] = uint8_t(v); m[a + 1] = uint8_t(v >> 8); break;
    case PSMT8: m[a] = uint8_t(v); break;
    case PSMT4: {
        uint8_t& b = m[a >> 1];
        b = (a & 1) ? uint8_t((b & 0x0f) | (v & 0xf) << 4) : uint8_t((b & 0xf0) | (v & 0xf));
        break;
    }
    default: break;
    }
}

bool LocalMemory::upload(uint32_t dbp, uint32_t dbw, uint32_t dpsm, int dx, int dy, int w, int h, const void* src,
                         size_t srcBytes) {
    // the transfer's pixel size: as stored, except PSMT8H / PSMT4HL / PSMT4HH, which travel as 8 / 4-bit indices
    // (GS manual, host -> local transmission formats) into the high bits of 32-bit pixels
    int bpp = bitsPerPixel(dpsm);
    if (dpsm == PSMT8H) bpp = 8;
    else if (dpsm == PSMT4HL || dpsm == PSMT4HH) bpp = 4;
    if (bpp == 0 || w <= 0 || h <= 0) return false;
    if (size_t(w) * size_t(h) * size_t(bpp) / 8 > srcBytes) return false;
    const uint8_t* s = static_cast<const uint8_t*>(src);
    size_t bit = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t v = 0;
            const size_t byte = bit >> 3;
            switch (bpp) {
            case 32: std::memcpy(&v, s + byte, 4); break;
            case 24: v = uint32_t(s[byte]) | uint32_t(s[byte + 1]) << 8 | uint32_t(s[byte + 2]) << 16; break;
            case 16: v = uint32_t(s[byte]) | uint32_t(s[byte + 1]) << 8; break;
            case 8: v = s[byte]; break;
            case 4: v = (s[byte] >> (bit & 4)) & 0xf; break;
            }
            bit += size_t(bpp);
            writePixel(dpsm, dbp, dbw, uint32_t(dx + x), uint32_t(dy + y), v);
        }
    return true;
}

uint32_t LocalMemory::clutEntry(const Tex0& t, const Texa& texa, uint32_t i, uint64_t texclut) const {
    uint32_t x, y, bw = 1, bp = t.cbp;
    if (t.csm == 0) {
        if (t.psm == PSMT8 || t.psm == PSMT8H) {
            // CSM1, 256 entries: 16 x 16, indices arranged in 8 x 2 groups (bits 3 and 4 swapped).
            x = (i & 7) | ((i & 0x10) >> 1);
            y = ((i & 0xe0) >> 4) | ((i & 8) >> 3);
        } else {
            // CSM1, 16 entries: 8 x 2. CSA (16-entry offset) applies to the CLUT buffer, so here to the read.
            x = i & 7;
            y = (i >> 3) & 1;
            const uint32_t csa = (t.cpsm == PSMCT32) ? (t.csa & 15) : t.csa;
            x += (csa & 1) * 8;
            y += (csa >> 1) * 2;
        }
    } else {
        // CSM2: one row at (COU * 16, COV) of a buffer CBW wide (TEXCLUT); CPSM must be CT16.
        bw = uint32_t(bits(texclut, 0, 6));
        x = uint32_t(bits(texclut, 6, 6)) * 16 + i;
        y = uint32_t(bits(texclut, 12, 10));
    }
    const uint32_t cpsm = (t.cpsm == PSMCT16 || t.cpsm == PSMCT16S) ? t.cpsm : uint32_t(PSMCT32);
    const uint32_t v = readPixel(cpsm, bp, bw, x, y);
    if (cpsm == PSMCT32) return v;
    return expand16(v, texa);  // a 16-bit palette entry expands like a PSMCT16 texel (TEXA)
}

uint32_t LocalMemory::texel(const Tex0& t, const Texa& texa, uint32_t x, uint32_t y, uint64_t texclut) const {
    switch (t.psm) {
    case PSMCT32: return readPixel(PSMCT32, t.tbp0, t.tbw, x, y);
    case PSMCT24: {
        const uint32_t v = readPixel(PSMCT24, t.tbp0, t.tbw, x, y);
        const uint32_t a = (texa.aem && v == 0) ? 0 : texa.ta0;
        return v | a << 24;
    }
    case PSMCT16: case PSMCT16S: return expand16(readPixel(t.psm, t.tbp0, t.tbw, x, y), texa);
    case PSMT8: case PSMT8H: case PSMT4: case PSMT4HL: case PSMT4HH:
        return clutEntry(t, texa, readPixel(t.psm, t.tbp0, t.tbw, x, y), texclut);
    default: return 0;
    }
}

std::vector<uint32_t> LocalMemory::decode(const Tex0& t, const Texa& texa, int w, int h, uint64_t texclut) const {
    std::vector<uint32_t> out(size_t(w) * size_t(h));
    if (t.psm == PSMT8 || t.psm == PSMT8H || t.psm == PSMT4 || t.psm == PSMT4HL || t.psm == PSMT4HH) {
        uint32_t pal[256];
        const int n = (t.psm == PSMT8 || t.psm == PSMT8H) ? 256 : 16;
        for (int i = 0; i < n; ++i) pal[i] = clutEntry(t, texa, uint32_t(i), texclut);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                out[size_t(y) * size_t(w) + size_t(x)] = pal[readPixel(t.psm, t.tbp0, t.tbw, uint32_t(x), uint32_t(y)) & (n - 1)];
        return out;
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) out[size_t(y) * size_t(w) + size_t(x)] = texel(t, texa, uint32_t(x), uint32_t(y), texclut);
    return out;
}

}  // namespace fsw::gs
