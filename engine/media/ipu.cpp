// PS2 IPU: IDEC + CSC. See ipu.h. Tables from ISO/IEC 13818-2 (B-1, B-2, B-12, B-13, B-14, B-15, 7-6, 7-2/7-3).
#include "media/ipu.h"
#include "media/yuv_fast.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace MMI {

const uint8_t kIpuZigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
const uint8_t kIpuAlternate[64] = {
    0,  8,  16, 24, 1,  9,  2,  10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3,  11,
    4,  12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5,  13, 6,  14, 21, 29, 36, 44,
    52, 60, 37, 45, 53, 61, 22, 30, 7,  15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63};

// The default intra quantiser matrix of ISO/IEC 13818-2 (6.3.11), by raster position.
[[maybe_unused]] static const uint8_t kDefaultIntraRaster[64] = {
    8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34,
    34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32,
    35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};

const uint8_t kIpuDefaultIntraMatrix[64] = {
    8,  16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26,
    27, 27, 27, 29, 29, 29, 34, 34, 34, 29, 29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38,
    37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83};

// Table 7-6: quantiser_scale for q_scale_type = 1.
static const uint8_t kNonLinearQ[32] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  10, 12, 14, 16, 18, 20, 22,
                                        24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112};

// ---------------------------------------------------------------------------------------------------------------
// Bit reader
uint32_t IpuBits::Peek(int n) const {
    // Gather 40 bits starting at the byte holding m_bit (enough for n <= 32 at any bit offset).
    size_t byte = m_bit >> 3;
    uint64_t v = 0;
    for (int i = 0; i < 5; ++i) {
        v <<= 8;
        if (byte + i < m_size) v |= m_data[byte + i];
    }
    const int shift = 40 - int(m_bit & 7) - n;
    return n == 0 ? 0 : uint32_t((v >> shift) & ((uint64_t(1) << n) - 1));
}

// ---------------------------------------------------------------------------------------------------------------
// VLC tables, built once into direct lookup tables indexed by the next `bits` bits.
namespace {

struct Vlc {
    const char* code;
    int16_t a, b;  // value(s)
};

enum : int16_t { kEOB = -1, kESC = -2, kInvalid = -3 };

struct Lut {
    int bits = 0;
    int conflicts = 0;  // codes that are a prefix of another (a table typo); IpuTablesSelfCheck reports them
    std::vector<uint8_t> len;    // 0 = invalid
    std::vector<int16_t> a, b;
    void Build(const Vlc* t, size_t n, int width) {
        bits = width;
        len.assign(size_t(1) << width, 0);
        a.assign(len.size(), kInvalid);
        b.assign(len.size(), 0);
        for (size_t i = 0; i < n; ++i) {
            const int l = int(std::strlen(t[i].code));
            uint32_t c = 0;
            for (int k = 0; k < l; ++k) c = c << 1 | uint32_t(t[i].code[k] == '1');
            const int free = width - l;
            for (uint32_t s = 0; s < (1u << free); ++s) {
                const size_t idx = (size_t(c) << free) | s;
                if (len[idx] != 0) conflicts++;
                len[idx] = uint8_t(l);
                a[idx] = t[i].a;
                b[idx] = t[i].b;
            }
        }
    }
    // Decodes one code; false when the bits match no code.
    bool Decode(IpuBits& bits_, int16_t* va, int16_t* vb) const {
        const uint32_t idx = bits_.Peek(bits);
        if (len[idx] == 0) return false;
        bits_.Skip(len[idx]);
        *va = a[idx];
        *vb = b[idx];
        return true;
    }
};

// B-1 macroblock_address_increment (stuffing and escape are handled before the lookup).
const Vlc kMbai[] = {
    {"1", 1, 0},           {"011", 2, 0},         {"010", 3, 0},         {"0011", 4, 0},
    {"0010", 5, 0},        {"00011", 6, 0},       {"00010", 7, 0},       {"0000111", 8, 0},
    {"0000110", 9, 0},     {"00001011", 10, 0},   {"00001010", 11, 0},   {"00001001", 12, 0},
    {"00001000", 13, 0},   {"00000111", 14, 0},   {"00000110", 15, 0},   {"0000010111", 16, 0},
    {"0000010110", 17, 0}, {"0000010101", 18, 0}, {"0000010100", 19, 0}, {"0000010011", 20, 0},
    {"0000010010", 21, 0}, {"00000100011", 22, 0}, {"00000100010", 23, 0}, {"00000100001", 24, 0},
    {"00000100000", 25, 0}, {"00000011111", 26, 0}, {"00000011110", 27, 0}, {"00000011101", 28, 0},
    {"00000011100", 29, 0}, {"00000011011", 30, 0}, {"00000011010", 31, 0}, {"00000011001", 32, 0},
    {"00000011000", 33, 0},
};

// B-12 / B-13 dct_dc_size_luminance / chrominance.
const Vlc kDcLuma[] = {
    {"100", 0, 0},     {"00", 1, 0},       {"01", 2, 0},        {"101", 3, 0},
    {"110", 4, 0},     {"1110", 5, 0},     {"11110", 6, 0},     {"111110", 7, 0},
    {"1111110", 8, 0}, {"11111110", 9, 0}, {"111111110", 10, 0}, {"111111111", 11, 0},
};
const Vlc kDcChroma[] = {
    {"00", 0, 0},        {"01", 1, 0},         {"10", 2, 0},          {"110", 3, 0},
    {"1110", 4, 0},      {"11110", 5, 0},      {"111110", 6, 0},      {"1111110", 7, 0},
    {"11111110", 8, 0},  {"111111110", 9, 0},  {"1111111110", 10, 0}, {"1111111111", 11, 0},
};

// Codes 16 bits and longer than 7 common to B-14 and B-15 (from "0000 0001 xxxx" on, plus the 13..16 bit codes).
#define FSW_DCT_LONG_CODES                                                                                         \
    {"000000011101", 0, 8}, {"000000011000", 0, 9}, {"000000010011", 0, 10}, {"000000010000", 0, 11},            \
    {"000000011011", 1, 5}, {"000000010100", 2, 4}, {"000000011100", 3, 3}, {"000000010010", 4, 3},              \
    {"000000011110", 6, 2}, {"000000010101", 7, 2}, {"000000010001", 8, 2}, {"000000011111", 17, 1},             \
    {"000000011010", 18, 1}, {"000000011001", 19, 1}, {"000000010111", 20, 1}, {"000000010110", 21, 1},          \
    {"0000000011010", 0, 12}, {"0000000011001", 0, 13}, {"0000000011000", 0, 14}, {"0000000010111", 0, 15},      \
    {"0000000010110", 1, 6}, {"0000000010101", 1, 7}, {"0000000010100", 2, 5}, {"0000000010011", 3, 4},          \
    {"0000000010010", 5, 3}, {"0000000010001", 9, 2}, {"0000000010000", 10, 2}, {"0000000011111", 22, 1},        \
    {"0000000011110", 23, 1}, {"0000000011101", 24, 1}, {"0000000011100", 25, 1}, {"0000000011011", 26, 1},      \
    {"00000000011111", 0, 16}, {"00000000011110", 0, 17}, {"00000000011101", 0, 18}, {"00000000011100", 0, 19},  \
    {"00000000011011", 0, 20}, {"00000000011010", 0, 21}, {"00000000011001", 0, 22}, {"00000000011000", 0, 23},  \
    {"00000000010111", 0, 24}, {"00000000010110", 0, 25}, {"00000000010101", 0, 26}, {"00000000010100", 0, 27},  \
    {"00000000010011", 0, 28}, {"00000000010010", 0, 29}, {"00000000010001", 0, 30}, {"00000000010000", 0, 31},  \
    {"000000000011000", 0, 32}, {"000000000010111", 0, 33}, {"000000000010110", 0, 34},                         \
    {"000000000010101", 0, 35}, {"000000000010100", 0, 36}, {"000000000010011", 0, 37},                         \
    {"000000000010010", 0, 38}, {"000000000010001", 0, 39}, {"000000000010000", 0, 40},                         \
    {"000000000011111", 1, 8}, {"000000000011110", 1, 9}, {"000000000011101", 1, 10},                           \
    {"000000000011100", 1, 11}, {"000000000011011", 1, 12}, {"000000000011010", 1, 13},                         \
    {"000000000011001", 1, 14}, {"0000000000010011", 1, 15}, {"0000000000010010", 1, 16},                       \
    {"0000000000010001", 1, 17}, {"0000000000010000", 1, 18}, {"0000000000010100", 6, 3},                       \
    {"0000000000011010", 11, 2}, {"0000000000011001", 12, 2}, {"0000000000011000", 13, 2},                      \
    {"0000000000010111", 14, 2}, {"0000000000010110", 15, 2}, {"0000000000010101", 16, 2},                      \
    {"0000000000011111", 27, 1}, {"0000000000011110", 28, 1}, {"0000000000011101", 29, 1},                      \
    {"0000000000011100", 30, 1}, {"0000000000011011", 31, 1}

// B-14 (DCT coefficients table zero) for intra blocks: "10" is end of block, "11s" run 0 level 1 (the "1s" first
// coefficient form applies to non-intra blocks only). Values: run, level; the sign bit follows each code.
const Vlc kDctB14[] = {
    {"10", kEOB, 0},      {"11", 0, 1},         {"011", 1, 1},        {"0100", 0, 2},       {"0101", 2, 1},
    {"00101", 0, 3},      {"00111", 3, 1},      {"00110", 4, 1},      {"000110", 1, 2},     {"000111", 5, 1},
    {"000101", 6, 1},     {"000100", 7, 1},     {"0000110", 0, 4},    {"0000100", 2, 2},    {"0000111", 8, 1},
    {"0000101", 9, 1},    {"000001", kESC, 0},  {"00100110", 0, 5},   {"00100001", 0, 6},   {"00100101", 1, 3},
    {"00100100", 3, 2},   {"00100111", 10, 1},  {"00100011", 11, 1},  {"00100010", 12, 1},  {"00100000", 13, 1},
    {"0000001010", 0, 7}, {"0000001100", 1, 4}, {"0000001011", 2, 3}, {"0000001111", 4, 2}, {"0000001001", 5, 2},
    {"0000001110", 14, 1}, {"0000001101", 15, 1}, {"0000001000", 16, 1},
    FSW_DCT_LONG_CODES,
};

// B-15 (DCT coefficients table one), used for intra blocks when intra_vlc_format = 1.
const Vlc kDctB15[] = {
    {"0110", kEOB, 0},     {"10", 0, 1},          {"010", 1, 1},         {"110", 0, 2},         {"00101", 2, 1},
    {"0111", 0, 3},        {"00111", 3, 1},       {"000110", 4, 1},      {"00110", 1, 2},       {"000111", 5, 1},
    {"0000110", 6, 1},     {"0000100", 7, 1},     {"11100", 0, 4},       {"0000111", 2, 2},     {"0000101", 8, 1},
    {"1111000", 9, 1},     {"000001", kESC, 0},   {"11101", 0, 5},       {"000101", 0, 6},      {"1111001", 1, 3},
    {"00100110", 3, 2},    {"1111010", 10, 1},    {"00100001", 11, 1},   {"00100101", 12, 1},   {"00100100", 13, 1},
    {"000100", 0, 7},      {"00100111", 1, 4},    {"11111100", 2, 3},    {"11111101", 4, 2},    {"000000100", 5, 2},
    {"000000101", 14, 1},  {"000000111", 15, 1},  {"0000001101", 16, 1}, {"1111011", 0, 8},     {"1111100", 0, 9},
    {"00100011", 0, 10},   {"00100010", 0, 11},   {"00100000", 1, 5},    {"0000001100", 2, 4},  {"11111010", 0, 12},
    {"11111011", 0, 13},   {"11111110", 0, 14},   {"11111111", 0, 15},
    // the 12..16 bit codes of B-14 from "0000 0001" on, minus the ones B-15 moved to short codes
    {"000000011100", 3, 3}, {"000000010010", 4, 3}, {"000000011110", 6, 2}, {"000000010101", 7, 2},
    {"000000010001", 8, 2}, {"000000011111", 17, 1}, {"000000011010", 18, 1}, {"000000011001", 19, 1},
    {"000000010111", 20, 1}, {"000000010110", 21, 1},
    {"0000000010110", 1, 6}, {"0000000010101", 1, 7}, {"0000000010100", 2, 5}, {"0000000010011", 3, 4},
    {"0000000010010", 5, 3}, {"0000000010001", 9, 2}, {"0000000010000", 10, 2}, {"0000000011111", 22, 1},
    {"0000000011110", 23, 1}, {"0000000011101", 24, 1}, {"0000000011100", 25, 1}, {"0000000011011", 26, 1},
    {"00000000011111", 0, 16}, {"00000000011110", 0, 17}, {"00000000011101", 0, 18}, {"00000000011100", 0, 19},
    {"00000000011011", 0, 20}, {"00000000011010", 0, 21}, {"00000000011001", 0, 22}, {"00000000011000", 0, 23},
    {"00000000010111", 0, 24}, {"00000000010110", 0, 25}, {"00000000010101", 0, 26}, {"00000000010100", 0, 27},
    {"00000000010011", 0, 28}, {"00000000010010", 0, 29}, {"00000000010001", 0, 30}, {"00000000010000", 0, 31},
    {"000000000011000", 0, 32}, {"000000000010111", 0, 33}, {"000000000010110", 0, 34}, {"000000000010101", 0, 35},
    {"000000000010100", 0, 36}, {"000000000010011", 0, 37}, {"000000000010010", 0, 38}, {"000000000010001", 0, 39},
    {"000000000010000", 0, 40}, {"000000000011111", 1, 8}, {"000000000011110", 1, 9}, {"000000000011101", 1, 10},
    {"000000000011100", 1, 11}, {"000000000011011", 1, 12}, {"000000000011010", 1, 13}, {"000000000011001", 1, 14},
    {"0000000000010011", 1, 15}, {"0000000000010010", 1, 16}, {"0000000000010001", 1, 17},
    {"0000000000010000", 1, 18}, {"0000000000010100", 6, 3}, {"0000000000011010", 11, 2},
    {"0000000000011001", 12, 2}, {"0000000000011000", 13, 2}, {"0000000000010111", 14, 2},
    {"0000000000010110", 15, 2}, {"0000000000010101", 16, 2}, {"0000000000011111", 27, 1},
    {"0000000000011110", 28, 1}, {"0000000000011101", 29, 1}, {"0000000000011100", 30, 1},
    {"0000000000011011", 31, 1},
};

struct Tables {
    Lut mbai, dcLuma, dcChroma, b14, b15;
    double idct[8][8];  // idct[x][u] = C(u) / 2 * cos((2x + 1) u pi / 16)
    float idctT[8][8];  // idctT[u][x] = float(idct[x][u])
    Tables() {
        mbai.Build(kMbai, std::size(kMbai), 11);
        dcLuma.Build(kDcLuma, std::size(kDcLuma), 9);
        dcChroma.Build(kDcChroma, std::size(kDcChroma), 10);
        b14.Build(kDctB14, std::size(kDctB14), 16);
        b15.Build(kDctB15, std::size(kDctB15), 16);
        const double pi = 3.14159265358979323846;
        for (int x = 0; x < 8; ++x)
            for (int u = 0; u < 8; ++u)
                idct[x][u] = (u == 0 ? std::sqrt(0.5) : 1.0) * 0.5 * std::cos((2 * x + 1) * u * pi / 16.0);
        for (int x = 0; x < 8; ++x)
            for (int u = 0; u < 8; ++u) idctT[u][x] = float(idct[x][u]);
    }
};

const Tables& T() {
    static const Tables t;
    return t;
}

}  // namespace

// ISO/IEC 13818-2 Annex A inverse DCT (the separable 2-D form of the defining equation, rounded to the nearest
// integer, saturated to -256..255).
void IpuIdctReference(const int16_t in[64], int16_t out[64]) {
    const auto& c = T().idct;
    double tmp[64];
    // Rows of zero coefficients add exact zeros, so they are left out (same result, most rows of a block are zero).
    int rows[8], nrows = 0;
    for (int v = 0; v < 8; ++v) {  // rows of coefficients: horizontal transform
        int last = -1;
        for (int u = 0; u < 8; ++u)
            if (in[v * 8 + u]) last = u;
        if (last < 0) continue;
        rows[nrows++] = v;
        for (int x = 0; x < 8; ++x) {
            double s = 0;
            for (int u = 0; u <= last; ++u) s += c[x][u] * in[v * 8 + u];
            tmp[v * 8 + x] = s;
        }
    }
    // Work across contiguous columns without changing summation order.
    for (int y = 0; y < 8; ++y) {
        double sums[8]{};
        for (int i = 0; i < nrows; ++i) {
            const int v = rows[i];
            for (int x = 0; x < 8; ++x) sums[x] += c[y][v] * tmp[v * 8 + x];
        }
        for (int x = 0; x < 8; ++x) {
            const double biased = sums[x] + 0.5;
            const int truncated = int(biased);
            const int r = truncated - (biased < truncated); // floor, including negative fractions
            out[y * 8 + x] = int16_t(std::clamp(r, -256, 255));
        }
    }
}

// The same IDCT in single precision with the result of the double one. The float sums differ from the exact
// transform by at most 2.01 * gamma(9) * sum(|C(y,v)| |C(x,u)| |F(v,u)|) <= 2.7e-7 * sum|F| (gamma(9) = 9u / (1 - 9u),
// u = 2^-24, the tables' own rounding counted as one more term; |C| <= 1/2), the double reference by far less. Where
// every output is further than 1e-6 * (sum|F| + 1) from a rounding edge, both round the same way; a block with a value
// closer than that (rare: an exact .5 needs a sum|F| divisible by 4 at the DC alone) is done again in double.
void IpuIdct(const int16_t in[64], int16_t out[64]) {
    int rows[8], nrows = 0, last[8];
    int sum = 0;
    for (int v = 0; v < 8; ++v) {
        last[v] = -1;
        for (int u = 0; u < 8; ++u)
            if (in[v * 8 + u]) last[v] = u, sum += std::abs(int(in[v * 8 + u]));
        if (last[v] >= 0) rows[nrows++] = v;
    }
    if (nrows == 0) {
        std::memset(out, 0, 64 * sizeof(int16_t));
        return;
    }
    const auto& c = T().idct;
    if (nrows == 1 && rows[0] == 0 && last[0] == 0) {
        // DC alone: every output is C(0)/2 * (C(0)/2 * F(0,0)), the reference's two products (the rest add zeros)
        const double biased = c[0][0] * (c[0][0] * in[0]) + 0.5;
        const int truncated = int(biased);
        const int16_t r = int16_t(std::clamp(truncated - (biased < truncated), -256, 255));
        for (int i = 0; i < 64; ++i) out[i] = r;
        return;
    }
    const auto& t = T().idctT;
    const float edge = 1e-6f * float(sum + 1);
    alignas(16) float tmp[8][8];
    alignas(16) float est[8][8];
#ifdef __ARM_NEON
    for (int i = 0; i < nrows; ++i) {
        const int v = rows[i];
        float32x4_t lo = vdupq_n_f32(0), hi = vdupq_n_f32(0);
        for (int u = 0; u <= last[v]; ++u) {
            const float f = in[v * 8 + u];
            lo = vmlaq_n_f32(lo, vld1q_f32(t[u]), f);
            hi = vmlaq_n_f32(hi, vld1q_f32(t[u] + 4), f);
        }
        vst1q_f32(tmp[v], lo);
        vst1q_f32(tmp[v] + 4, hi);
    }
    for (int y = 0; y < 8; ++y) {
        float32x4_t lo = vdupq_n_f32(0), hi = vdupq_n_f32(0);
        for (int i = 0; i < nrows; ++i) {
            const int v = rows[i];
            const float k = t[v][y];
            lo = vmlaq_n_f32(lo, vld1q_f32(tmp[v]), k);
            hi = vmlaq_n_f32(hi, vld1q_f32(tmp[v] + 4), k);
        }
        vst1q_f32(est[y], lo);
        vst1q_f32(est[y] + 4, hi);
    }
#else
    for (int i = 0; i < nrows; ++i) {
        const int v = rows[i];
        for (int x = 0; x < 8; ++x) tmp[v][x] = 0;
        for (int u = 0; u <= last[v]; ++u) {
            const float f = in[v * 8 + u];
            for (int x = 0; x < 8; ++x) tmp[v][x] += t[u][x] * f;
        }
    }
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) est[y][x] = 0;
        for (int i = 0; i < nrows; ++i) {
            const int v = rows[i];
            for (int x = 0; x < 8; ++x) est[y][x] += t[v][y] * tmp[v][x];
        }
    }
#endif
    for (int i = 0; i < 64; ++i) {
        const float biased = est[i >> 3][i & 7] + 0.5f;
        const int truncated = int(biased);
        const int r = truncated - (biased < float(truncated));
        const float frac = biased - float(r);
        if (frac < edge || frac > 1.0f - edge) {
            IpuIdctReference(in, out);
            return;
        }
        out[i] = int16_t(std::clamp(r, -256, 255));
    }
}

namespace {

inline uint8_t Clamp8(int v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

// One row of a reconstructed block, saturated to unsigned samples.
inline void StoreRow(uint8_t* dst, const int16_t* src) {
#ifdef __ARM_NEON
    vst1_u8(dst, vqmovun_s16(vld1q_s16(src)));
#else
    for (int i = 0; i < 8; ++i) dst[i] = Clamp8(src[i]);
#endif
}

}  // namespace

int IpuTablesSelfCheck() {
    const Tables& t = T();
    return t.mbai.conflicts + t.dcLuma.conflicts + t.dcChroma.conflicts + t.b14.conflicts + t.b15.conflicts;
}

// ---------------------------------------------------------------------------------------------------------------
IpuCore::IpuCore() { Init(); }

void IpuCore::Init() {
    SetIntraMatrix(kIpuDefaultIntraMatrix);
    m_th0 = m_th1 = 0;
}

void IpuCore::SetIntraMatrix(const uint8_t m[64]) {
    for (int i = 0; i < 64; ++i) m_iqRaster[kIpuZigzag[i]] = m[i];
}

bool IpuCore::DecodeBlock(IpuBits& bits, const IpuCtrl& ctrl, int comp, int qscale, int16_t blk[64]) {
    const Tables& t = T();
    std::memset(blk, 0, 64 * sizeof(int16_t));
    // DC
    int16_t size, unused;
    if (!(comp == 0 ? t.dcLuma : t.dcChroma).Decode(bits, &size, &unused)) return false;
    int diff = 0;
    if (size > 0) {
        const int v = int(bits.Get(size));
        diff = v < (1 << (size - 1)) ? v - (1 << size) + 1 : v;
    }
    m_dcPred[comp] += diff;
    int sum = blk[0] = int16_t(std::clamp(m_dcPred[comp] * (1 << (3 - ctrl.idp)), -2048, 2047));
    // AC
    const uint8_t* scan = ctrl.as ? kIpuAlternate : kIpuZigzag;
    const Lut& lut = ctrl.ivf ? t.b15 : t.b14;
    int i = 0;
    for (;;) {
        int16_t run, level;
        if (!lut.Decode(bits, &run, &level)) return false;
        if (run == kEOB) break;
        int lv;
        if (run == kESC) {
            run = int16_t(bits.Get(6));
            if (ctrl.mp1) {
                lv = int(int8_t(bits.Get(8)));
                if (lv == 0) lv = int(bits.Get(8));
                else if (lv == -128) lv = int(bits.Get(8)) - 256;
            } else {
                lv = int(bits.Get(12));
                if (lv & 0x800) lv -= 0x1000;
            }
        } else {
            lv = bits.Get(1) ? -level : level;
        }
        i += run + 1;
        if (i > 63) return false;
        const int pos = scan[i];
        int val = (2 * lv * int(m_iqRaster[pos]) * qscale) / 32;
        if (ctrl.mp1 && (val & 1) == 0 && val != 0) val += val > 0 ? -1 : 1;  // MPEG-1 oddification
        val = std::clamp(val, -2048, 2047);
        blk[pos] = int16_t(val);
        sum += val;
        if (bits.Overrun()) return false;
    }
    if (!ctrl.mp1 && (sum & 1) == 0) blk[63] ^= 1;  // mismatch control (7.4.4)
    return true;
}

int IpuCore::Idec(IpuBits& bits, const IpuCtrl& ctrl, const IpuIdecCmd& cmd, uint8_t* out, int maxMBs,
                  int rasterWidth, bool columnMajor) {
    const int pitch = rasterWidth ? rasterWidth : 16;
    if (pitch < 16 || pitch % 16 || maxMBs % (pitch / 16)) return -1;
    const int across = pitch / 16, down = maxMBs / across;
    int mx = 0, my = 0;
    const Tables& t = T();
    const int dcReset = 1 << (7 + ctrl.idp);
    m_dcPred[0] = m_dcPred[1] = m_dcPred[2] = dcReset;
    int qsc = cmd.qsc;
    int count = 0;
    while (count < maxMBs) {
        if (count > 0) {
            // macroblock_address_increment, with stuffing / escapes; a start code ends the command
            int inc = 0;
            for (;;) {
                const uint32_t b11 = bits.Peek(11);
                if (b11 == 0x0f) { bits.Skip(11); continue; }       // macroblock_stuffing
                if (b11 == 0x08) { bits.Skip(11); inc += 33; continue; }  // macroblock_escape
                break;
            }
            if (bits.Peek(23) == 0) break;
            int16_t v, unused;
            if (!t.mbai.Decode(bits, &v, &unused)) return -1;
            inc += v;
            if (inc > 1) m_dcPred[0] = m_dcPred[1] = m_dcPred[2] = dcReset;  // skipped macroblocks reset DC prediction
        }
        // macroblock_type (B-2, I picture): 1 = intra, 01 = intra + quant
        bool quant;
        if (bits.Get(1)) quant = false;
        else if (bits.Get(1)) quant = true;
        else return -1;
        const bool fieldDct = cmd.dtd ? bits.Get(1) != 0 : false;
        if (quant) qsc = int(bits.Get(5));
        const int qscale = ctrl.qst ? kNonLinearQ[qsc] : qsc * 2;

        int16_t coef[64], pix[64];
        uint8_t y[256], cb[64], cr[64];
        for (int b = 0; b < 6; ++b) {
            const int comp = b < 4 ? 0 : b - 3;
            if (!DecodeBlock(bits, ctrl, comp, qscale, coef)) return -1;
            IpuIdct(coef, pix);
            if (b < 4) {
                const int bx = (b & 1) * 8;
                for (int r = 0; r < 8; ++r) {
                    const int row = fieldDct ? (b >> 1) + r * 2 : (b >> 1) * 8 + r;
                    StoreRow(y + row * 16 + bx, pix + r * 8);
                }
            } else {
                uint8_t* dst = b == 4 ? cb : cr;
                for (int k = 0; k < 64; k += 8) StoreRow(dst + k, pix + k);
            }
        }
        if (bits.Overrun()) return -1;
        if (yuvSink) {
            uint8_t* s = yuvSink + size_t(count) * 384;
            std::memcpy(s, y, 256);
            std::memcpy(s + 256, cb, 64);
            std::memcpy(s + 320, cr, 64);
        }
        // A pitch of 16 also describes a contiguous stream of macroblocks.
        const size_t origin = (size_t(my) * pitch + mx) * 16;
        if (cmd.ofm) CscRgb16(y, cb, cr, cmd.dte, out + origin * 2, pitch);
        else CscRgb32(y, cb, cr, out + origin * 4, pitch);
        if (columnMajor) {
            if (++my == down) { my = 0; ++mx; }
        } else if (++mx == across) {
            mx = 0;
            ++my;
        }
        ++count;
    }
    return count;
}

// Colour conversion. The IPU's CSC (EE User's Manual 8.3): ITU-R BT.601 studio-range YCbCr to full-range RGB,
//   R = 1.164 (Y - 16) + 1.596 (Cr - 128)
//   G = 1.164 (Y - 16) - 0.391 (Cb - 128) - 0.813 (Cr - 128)
//   B = 1.164 (Y - 16) + 2.018 (Cb - 128)
// each 4:2:0 chroma sample serving a 2x2 pixel square, Y below 16 taken as 16 (seen in the reference: a dark pixel
// with Cr > 128 keeps its red), results saturated to 0..255. Alpha from the thresholds: all
// of R, G, B below TH0 -> A = 0 and RGB = 0, below TH1 -> A = 0x40 (RGB32) / 0 (RGB16), else A = 0x80 / 1.
static inline void Csc(int y, int cb, int cr, int* r, int* g, int* b) {
    // Each channel is clamped to a byte immediately afterwards. Round
    // positive fractions as lround does, including values just below
    // a half. Negative results all saturate to black.
    const auto channel = [](double v) {
        const int whole = int(v);
        return whole + (v - whole >= 0.5);
    };
    const double yy = 1.164 * (y < 16 ? 0 : y - 16);
    *r = channel(yy + 1.596 * (cr - 128));
    *g = channel(yy - 0.391 * (cb - 128) - 0.813 * (cr - 128));
    *b = channel(yy + 2.018 * (cb - 128));
}

void IpuCsc(int y, int cb, int cr, uint8_t* r, uint8_t* g, uint8_t* b) {
    int R, G, B;
    Csc(y, cb, cr, &R, &G, &B);
    *r = Clamp8(R);
    *g = Clamp8(G);
    *b = Clamp8(B);
}

void IpuCore::CscRgb32(const uint8_t y[256], const uint8_t cb[64], const uint8_t cr[64], uint8_t* out, int pitch) const {
    const FastYuvToRgba& csc = FastYuvToRgba::Shared();
    if (!m_th0 && !m_th1) {
        csc.rows({16, 16, y, cb, cr, 16, 8}, out, 0, 16, pitch);
        return;
    }
    for (int py = 0; py < 16; ++py)
        for (int px = 0; px < 16; ++px) {
            const int ci = (py >> 1) * 8 + (px >> 1);
            uint8_t R, G, B, A;
            csc.pixel(y[py * 16 + px], cb[ci], cr[ci], &R, &G, &B);
            if (R < m_th0 && G < m_th0 && B < m_th0) R = G = B = A = 0;
            else if (R < m_th1 && G < m_th1 && B < m_th1) A = 0x40;
            else A = 0x80;
            uint8_t* o = out + (py * pitch + px) * 4;
            o[0] = R; o[1] = G; o[2] = B; o[3] = A;
        }
}

// The 4x4 dither matrix the IPU adds before truncating to 5 bits (DTE).
const int kIpuDither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};

void IpuCore::CscRgb16(const uint8_t y[256], const uint8_t cb[64], const uint8_t cr[64], bool dither,
                       uint8_t* out, int pitch) const {
    const FastYuvToRgba& csc = FastYuvToRgba::Shared();
    for (int py = 0; py < 16; ++py)
        for (int px = 0; px < 16; ++px) {
            const int ci = (py >> 1) * 8 + (px >> 1);
            uint8_t r, g, b;
            csc.pixel(y[py * 16 + px], cb[ci], cr[ci], &r, &g, &b);
            int R = r, G = g, B = b, A;
            if (R < m_th0 && G < m_th0 && B < m_th0) R = G = B = A = 0;
            else if (R < m_th1 && G < m_th1 && B < m_th1) A = 0;
            else A = 1;
            if (dither) {
                const int d = kIpuDither[py & 3][px & 3];
                R = Clamp8(R + d); G = Clamp8(G + d); B = Clamp8(B + d);
            }
            const uint16_t v = uint16_t((R >> 3) | (G >> 3) << 5 | (B >> 3) << 10 | A << 15);
            out[(py * pitch + px) * 2] = uint8_t(v);
            out[(py * pitch + px) * 2 + 1] = uint8_t(v >> 8);
        }
}

void IpuMacroblocksToRaster(const uint8_t* mbs, int width, int height, int bpp, uint8_t* out, bool columnMajor) {
    const int mbw = width / 16, mbh = height / 16;
    for (int my = 0; my < mbh; ++my)
        for (int mx = 0; mx < mbw; ++mx) {
            const int index = columnMajor ? mx * mbh + my : my * mbw + mx;
            const uint8_t* src = mbs + size_t(index) * 256 * bpp;
            for (int r = 0; r < 16; ++r)
                std::memcpy(out + (size_t(my * 16 + r) * width + mx * 16) * bpp, src + r * 16 * bpp, 16 * bpp);
        }
}

bool DecodeIPUFrame(IpuCore& ipu, const uint8_t* data, size_t size, int width, int height, bool rgb32, uint8_t* out,
                    uint8_t* mbOrder, bool columnMajor) {
    if (size < 1 || width <= 0 || height <= 0 || (width & 15) || (height & 15)) return false;
    const int mbs = (width / 16) * (height / 16);
    const int bpp = rgb32 ? 4 : 2;
    // BOLTIPUStreamKick: sceIpuInit, then the frame's first byte sets IPU_CTRL and the IDEC flags.
    ipu.Init();
    const uint8_t hdr = data[0];
    IpuBits bits(data, size);
    bits.Skip(8);  // IDEC FB = 8
    IpuIdecCmd cmd;
    cmd.qsc = 1;
    cmd.dtd = (hdr >> 2) & 1;
    cmd.ofm = !rgb32;
    cmd.dte = !rgb32;
    const auto ctrl = IpuCtrl::FromHeaderByte(hdr);
    if (!mbOrder) return ipu.Idec(bits, ctrl, cmd, out, mbs, width, columnMajor) == mbs;
    if (ipu.Idec(bits, ctrl, cmd, mbOrder, mbs) != mbs) return false;
    IpuMacroblocksToRaster(mbOrder, width, height, bpp, out, columnMajor);
    return true;
}

}  // namespace MMI
