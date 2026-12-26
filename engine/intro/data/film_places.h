// Where the words of words.png lie on the plate. Written by tools/intro/textures.py; do not edit by hand.
#pragma once

namespace fsw::intro {
struct Place { float x, y, step; };  // the picture's corner, and the size of a texel
inline constexpr Place kPandemic{28.940f, 951.832f, 0.879531f};
inline constexpr Place kWarrior{-433.356f, 953.003f, 1.226549f};
inline constexpr Place kSpy{787.406f, 1131.205f, 0.530447f};
inline constexpr Place kPowered{126.970f, 905.480f, 0.666094f};
}  // namespace fsw::intro
