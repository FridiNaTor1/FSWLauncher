#pragma once

namespace fsw {
inline constexpr int minTickRate = 30;
constexpr bool validTickRate(unsigned hz) {
    return hz == minTickRate || hz == 50 || hz == 60;
}

// ZeroTime measures integer milliseconds. At 30 Hz the longest
// interval is 34 ms, so 48 kHz stereo needs room for 1,632 pairs.
inline constexpr int maxTickMs = (1000 + minTickRate - 1) / minTickRate;
}
