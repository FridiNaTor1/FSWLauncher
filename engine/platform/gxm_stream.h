#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

namespace fsw::gxm {
// Fresh GPU storage never aliases the decoded picture. Alpha is the high
// byte of ABGR, so the least unsigned pixel also has the least alpha.
// Reduce during the copy without reading back from uncached video memory.
inline unsigned CopyDynamic(uint32_t* dst, const uint32_t* src, unsigned w, unsigned h) {
    const unsigned stride = (w + 7) & ~7u;
    uint32_t least = UINT32_MAX;
#ifdef __ARM_NEON
    auto lanes = vdupq_n_u32(UINT32_MAX);
#endif
    for (unsigned y = 0; y < h; ++y, src += w, dst += stride) {
        unsigned x = 0;
#ifdef __ARM_NEON
        for (; x + 4 <= w; x += 4) {
            const auto pixels = vld1q_u32(src + x);
            vst1q_u32(dst + x, pixels);
            lanes = vminq_u32(lanes, pixels);
        }
#endif
        for (; x < w; ++x) {
            const uint32_t pixel = src[x];
            dst[x] = pixel;
            least = std::min(least, pixel);
        }
        if (stride != w) std::memset(dst + w, 0, (stride - w) * sizeof(*dst));
    }
#ifdef __ARM_NEON
    auto pair = vmin_u32(vget_low_u32(lanes), vget_high_u32(lanes));
    least = std::min(least, vget_lane_u32(vpmin_u32(pair, pair), 0));
#endif
    return least >> 24;
}
}
