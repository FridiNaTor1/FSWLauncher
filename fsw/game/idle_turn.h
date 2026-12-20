#pragma once

namespace fsw::game {

// ProcessIdle in CCivilian (0x100a00) and CSoldier selects adjacent quarter-turn clips.
// Each caller has its own threshold for starting a turn.
struct IdleTurn {
    int first, second;
    float weight;
};

inline IdleTurn SelectIdleTurn(float d) {
    constexpr float pi = 3.1415927f, halfPi = 1.5707964f;
    if (d < -halfPi) return {4, 2, (d + pi) / halfPi};
    if (d < -.01f) return {2, 1, (d + halfPi) / halfPi};
    if (d > halfPi) return {3, 5, (d - halfPi) / halfPi};
    if (d > .01f) return {1, 3, d / halfPi};
    return {0, 0, 0};
}

}  // namespace fsw::game
