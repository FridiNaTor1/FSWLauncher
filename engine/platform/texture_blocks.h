#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

namespace fsw::textures {
// Supply whole DXT5 blocks whose valid texels have all been checked
// for alpha 255, across all retained mips. Preserve block order so
// the caller can choose the upload layout independently.
inline bool encodeOpaqueDxt1(std::span<const uint8_t> src, std::span<uint8_t> dst) {
    if (src.empty() || src.size() % 16 || dst.size() != src.size() / 2) return false;
    for (std::size_t i = 0; i < src.size(); i += 16) {
        const auto* colour = src.data() + i + 8;
        auto* block = dst.data() + i / 2;
        const unsigned a = colour[0] | colour[1] << 8;
        const unsigned b = colour[2] | colour[3] << 8;
        // DXT5 always interpolates four colours. DXT1 does so only with
        // descending endpoints. Swap the endpoint indices and the two
        // interpolants together. Equal endpoints can use index 0.
        std::memcpy(block, colour + (a < b ? 2 : 0), 2);
        std::memcpy(block + 2, colour + (a < b ? 0 : 2), 2);
        for (int j = 4; j < 8; ++j)
            block[j] = a == b ? 0 : uint8_t(colour[j] ^ (a < b ? 0x55 : 0));
    }
    return true;
}

// Four by four opaque texels (R, G, B, unused) as a DXT1 block: the ends on the texels' main axis, then moved to where
// the indices fit best.
inline void encodeDxt1Block(const std::array<std::array<float, 3>, 16>& in, uint8_t* out) {
    using Colour = std::array<float, 3>;
    Colour mean{}, axis{1, 1, 1};
    for (const auto& c : in) for (int k = 0; k < 3; ++k) mean[k] += c[k] / 16;
    float covariance[3][3]{};
    for (const auto& c : in)
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) covariance[i][j] += (c[i] - mean[i]) * (c[j] - mean[j]);
    for (int round = 0; round < 8; ++round) {
        Colour next{};
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) next[i] += covariance[i][j] * axis[j];
        const float most = std::max({std::fabs(next[0]), std::fabs(next[1]), std::fabs(next[2])});
        if (most < 1e-6f) break;
        for (int i = 0; i < 3; ++i) axis[i] = next[i] / most;
    }
    Colour ends[2] = {mean, mean};
    float low = 1e9f, high = -1e9f;
    const float length = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
    for (const auto& c : in) {
        const float t = ((c[0] - mean[0]) * axis[0] + (c[1] - mean[1]) * axis[1] + (c[2] - mean[2]) * axis[2]) / length;
        low = std::min(low, t), high = std::max(high, t);
    }
    for (int k = 0; k < 3; ++k) ends[0][k] = mean[k] + axis[k] * high, ends[1][k] = mean[k] + axis[k] * low;
    const auto pack = [](const Colour& c) {
        const auto part = [](float v, int most) { return unsigned(std::clamp(int(std::lround(v * float(most) / 255)), 0, most)); };
        return part(c[0], 31) << 11 | part(c[1], 63) << 5 | part(c[2], 31);
    };
    const auto unpack = [](unsigned v) {
        const unsigned r = v >> 11, g = v >> 5 & 63, b = v & 31;
        return Colour{float(r << 3 | r >> 2), float(g << 2 | g >> 4), float(b << 3 | b >> 2)};
    };
    float best = 1e18f;
    for (int round = 0; round < 3; ++round) {
        unsigned a = pack(ends[0]), b = pack(ends[1]);
        if (a < b) std::swap(a, b);
        const Colour p = unpack(a), q = unpack(b);
        Colour table[4] = {p, q};
        for (int k = 0; k < 3; ++k) table[2][k] = (2 * p[k] + q[k]) / 3, table[3][k] = (p[k] + 2 * q[k]) / 3;
        uint32_t bits = 0;
        float error = 0;
        // for the ends that fit the indices best: weights of the first end 1, 0, 2/3, 1/3
        static constexpr float weights[4] = {1, 0, 2.f / 3, 1.f / 3};
        float aa = 0, ab = 0, bb = 0;
        Colour ax{}, bx{};
        for (int i = 0; i < 16; ++i) {
            float near = 1e18f;
            int index = 0;
            for (int n = 0; n < (a == b ? 1 : 4); ++n) {
                float d = 0;
                for (int k = 0; k < 3; ++k) d += (in[i][k] - table[n][k]) * (in[i][k] - table[n][k]);
                if (d < near) near = d, index = n;
            }
            error += near;
            bits |= uint32_t(index) << 2 * i;
            const float w = weights[index], v = 1 - w;
            aa += w * w, ab += w * v, bb += v * v;
            for (int k = 0; k < 3; ++k) ax[k] += w * in[i][k], bx[k] += v * in[i][k];
        }
        if (error < best) {
            best = error;
            const uint8_t block[8] = {uint8_t(a), uint8_t(a >> 8), uint8_t(b), uint8_t(b >> 8), uint8_t(bits), uint8_t(bits >> 8),
                                      uint8_t(bits >> 16), uint8_t(bits >> 24)};
            std::memcpy(out, block, 8);
        }
        const float det = aa * bb - ab * ab;
        if (std::fabs(det) < 1e-4f) break;
        for (int k = 0; k < 3; ++k) ends[0][k] = (ax[k] * bb - bx[k] * ab) / det, ends[1][k] = (bx[k] * aa - ax[k] * ab) / det;
    }
}

// Rows of R, G, B, A (which is left out); both sides are multiples of four.
inline std::vector<uint8_t> encodeDxt1(std::span<const uint8_t> rgba, unsigned width, unsigned height) {
    std::vector<uint8_t> out(std::size_t(width) * height / 2);
    auto* block = out.data();
    for (unsigned y = 0; y < height; y += 4)
        for (unsigned x = 0; x < width; x += 4, block += 8) {
            std::array<std::array<float, 3>, 16> in;
            for (unsigned i = 0; i < 16; ++i)
                for (unsigned k = 0; k < 3; ++k) in[i][k] = rgba[(std::size_t(y + i / 4) * width + x + i % 4) * 4 + k];
            encodeDxt1Block(in, block);
        }
    return out;
}

// Half the size, every texel the mean of four.
inline std::vector<uint8_t> halve(std::span<const uint8_t> rgba, unsigned width, unsigned height) {
    std::vector<uint8_t> out(std::size_t(width / 2) * (height / 2) * 4);
    for (unsigned y = 0; y < height / 2; ++y)
        for (unsigned x = 0; x < width / 2; ++x)
            for (unsigned k = 0; k < 4; ++k) {
                const auto* p = rgba.data() + (std::size_t(y) * 2 * width + x * 2) * 4 + k;
                out[(std::size_t(y) * (width / 2) + x) * 4 + k] = uint8_t((p[0] + p[4] + p[width * 4] + p[width * 4 + 4] + 2) / 4);
            }
    return out;
}
}  // namespace fsw::textures
