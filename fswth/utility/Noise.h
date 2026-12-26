#pragma once
#include "fswth/fwd.h"

namespace fswth {

unsigned char Noise2D(int x, int y);
unsigned char Noise2DFast(int x, int y);
unsigned char Noise3D(int x, int y, int z);

// One octave: between the corners of cells of 2^BITS a value below 2^BITS
template<int BITS, int SIZE, int MASK, int SHIFT>
uint32_t NoiseStep(int x, int y) {
    const auto corner = [](int kx, int ky) {
        return (static_cast<uint32_t>(ky) * 0x9c7 ^ static_cast<uint32_t>(kx) * 0xb57) % 255 & MASK;
    };
    const uint32_t u = x & MASK, v = y & MASK, nu = SIZE - u, nv = SIZE - v;
    const uint32_t w00 = nu * nu * (nv * nv) >> SHIFT, w10 = nv * nv * u * u >> SHIFT;
    const uint32_t w01 = nu * nu * v * v >> SHIFT, w11 = v * v * u * u >> SHIFT;
    x >>= BITS, y >>= BITS;
    return (corner(x + 1, y + 1) * w11 + corner(x, y + 1) * w01 + corner(x + 1, y) * w10 + corner(x, y) * w00) /
           (w11 + w01 + w10 + w00);
}

}  // namespace fswth
