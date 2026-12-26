#pragma once
// Packed vertex attributes both of Pandemic's Xbox games store (the ZeroVertexRecord writers of the PC / Xbox builds):
// signed 16-bit positions and texture coordinates with a range the render descriptor's codec word selects, byte
// normals, two weights with three bones.
#include <cmath>

#include "import/xbox/bytes.h"

namespace fsw::import::xbox {
// Position range: 2^(selector - 5), the codec's third nibble pair (bits 16..19 of the codec word).
inline float PositionScale(unsigned selector) { return std::ldexp(1.f, int(selector & 15) - 5) / 65535.f; }
// Signed 16-bit values as the GPU normalises them (NORMSHORT): the two ends map to +/- the range.
inline float PackedPosition(int16_t v, float scale) { return float(2 * v + 1) * scale; }

// Texture coordinates: a two-bit selector per coordinate set gives scale and bias.
struct UvCodec { float scale, bias; };
inline UvCodec PackedUvCodec(unsigned selector) {
    constexpr float scale[] = {1, 32.0f / 65535, 1.0f / 65535, 0};
    constexpr float bias[] = {0, 16.0f / 65535, 32768.0f / 65535, 0};
    return {scale[selector & 3], bias[selector & 3]};
}

inline float PackedNormal(uint8_t v) { return (2 * v) / 255.f - 1.f; }
}  // namespace fsw::import::xbox
