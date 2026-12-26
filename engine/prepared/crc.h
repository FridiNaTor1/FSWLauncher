#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

namespace fsw::prepared {
// VitaSDK has no zlib. Match its reflected CRC-32 on the same little-endian
// records, including when the level header and texture block live apart.
inline uint32_t portableCrc(std::span<const uint8_t> bytes, uint32_t seed = 0) {
    static_assert(std::endian::native == std::endian::little);
    // Slice by eight. Table n includes the effect of n more zero bytes,
    // so only the first four lookups depend on the previous checksum.
    static constexpr auto table = [] {
        std::array<std::array<uint32_t, 256>, 8> values{};
        for (unsigned i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
            values[0][i] = c;
        }
        for (unsigned i = 0; i < 256; ++i) {
            uint32_t c = values[0][i];
            for (unsigned n = 1; n < values.size(); ++n) {
                c = values[0][c & 255] ^ (c >> 8);
                values[n][i] = c;
            }
        }
        return values;
    }();
    uint32_t c = ~seed;
    while (bytes.size() >= 8) {
        uint32_t lo, hi;
        std::memcpy(&lo, bytes.data(), 4);
        std::memcpy(&hi, bytes.data() + 4, 4);
        bytes = bytes.subspan(8);
        lo ^= c;
        c = table[7][lo & 255] ^ table[6][(lo >> 8) & 255] ^ table[5][(lo >> 16) & 255] ^ table[4][lo >> 24] ^
            table[3][hi & 255] ^ table[2][(hi >> 8) & 255] ^ table[1][(hi >> 16) & 255] ^ table[0][hi >> 24];
    }
    for (uint8_t b : bytes) c = table[0][(c ^ b) & 255] ^ (c >> 8);
    return ~c;
}
}  // namespace fsw::prepared
