#pragma once
// Little-endian reads from a file image an Xbox / PC importer holds in memory. Every read is bounds checked by the
// caller's size test (Fits) or by Get, which gives 0 past the end.
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace fsw::import::xbox {
using Bytes = std::span<const uint8_t>;

inline bool Fits(Bytes b, uint64_t at, uint64_t size) { return at <= b.size() && size <= b.size() - at; }
// The part [at, at + size), or an empty view when it does not fit.
inline Bytes Sub(Bytes b, uint64_t at, uint64_t size) { return Fits(b, at, size) ? b.subspan(at, size) : Bytes{}; }

inline uint16_t U16(Bytes b, size_t at) { return Fits(b, at, 2) ? uint16_t(b[at] | b[at + 1] << 8) : uint16_t(0); }
inline uint32_t U32(Bytes b, size_t at) {
    if (!Fits(b, at, 4)) return 0;
    return b[at] | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
inline int32_t I32(Bytes b, size_t at) { return int32_t(U32(b, at)); }
inline int16_t I16(Bytes b, size_t at) { return int16_t(U16(b, at)); }
inline float F32(Bytes b, size_t at) { return std::bit_cast<float>(U32(b, at)); }
}  // namespace fsw::import::xbox
