// The farthest corner on the vector unit of the PS Vita, four corners at a time. That unit takes every number below 1.2e-38 for 0,
// the rest of the processor doesn't, and the result has to be the same to the bit everywhere. So it is only asked with numbers of
// which no such small one can come: each is 0 or between 2^-51 and 2^60, then a product of two is 0 or at least 2^-102, and the sum
// of such products, a multiple of 2^-125. With others the plain code goes over the corners.
#pragma once
#include <algorithm>
#include <cfloat>
#include <cstdint>

#include "fswth/libraries/physics/Math.h"

#if defined(__ARM_NEON) && defined(__arm__)
#include <arm_neon.h>
#endif

namespace fswth {

#if defined(__ARM_NEON) && defined(__arm__)
namespace fours {
// All bits where a number is fit for it
inline uint32x4_t Fit(float32x4_t v) {
    constexpr uint32_t kLow = (127 - 51) << 23, kHigh = (127 + 60) << 23;
    const uint32x4_t size = vreinterpretq_u32_f32(vabsq_f32(v));
    return vorrq_u32(vcltq_u32(vsubq_u32(size, vdupq_n_u32(kLow)), vdupq_n_u32(kHigh - kLow)), vceqq_u32(size, vdupq_n_u32(0)));
}
// (the compiler makes four comparisons on the other unit of a > b, since it thinks of the small numbers as well)
inline uint32x4_t Greater(float32x4_t a, float32x4_t b) {
    uint32x4_t r;
    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b));
    return r;
}
inline uint32x4_t Equal(float32x4_t a, float32x4_t b) {
    uint32x4_t r;
    __asm__("vceq.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b));
    return r;
}
inline uint32x2_t AllOf(uint32x4_t v) {
    const uint32x2_t two = vand_u32(vget_low_u32(v), vget_high_u32(v));
    return vpmin_u32(two, two);
}
inline float32x4_t Three(const hkVector4 &v) { return vsetq_lane_f32(1.0f, vld1q_f32(&v.x), 3); }

// Of sixteen corners, all x, then all y, then all z: x * v.x + y * v.y + z * v.z, in this order. So many at once because each
// step has to wait for the one before
inline float32x4x4_t Dots(const float *p, float32x4_t v) {
    const float32x4x2_t x0 = vld1q_f32_x2(p), x1 = vld1q_f32_x2(p + 8), y0 = vld1q_f32_x2(p + 16), y1 = vld1q_f32_x2(p + 24);
    const float32x4x2_t z0 = vld1q_f32_x2(p + 32), z1 = vld1q_f32_x2(p + 40);
    const float32x2_t xy = vget_low_f32(v), z = vget_high_f32(v);
    float32x4_t a = vmulq_lane_f32(x0.val[0], xy, 0), b = vmulq_lane_f32(x0.val[1], xy, 0);
    float32x4_t c = vmulq_lane_f32(x1.val[0], xy, 0), d = vmulq_lane_f32(x1.val[1], xy, 0);
    a = vmlaq_lane_f32(a, y0.val[0], xy, 1), b = vmlaq_lane_f32(b, y0.val[1], xy, 1);
    c = vmlaq_lane_f32(c, y1.val[0], xy, 1), d = vmlaq_lane_f32(d, y1.val[1], xy, 1);
    a = vmlaq_lane_f32(a, z0.val[0], z, 0), b = vmlaq_lane_f32(b, z0.val[1], z, 0);
    c = vmlaq_lane_f32(c, z1.val[0], z, 0), d = vmlaq_lane_f32(d, z1.val[1], z, 0);
    return {{a, b, c, d}};
}

// Which corner is the first in line of those with the greatest number: of several fours the first one, of one four the last corner
struct Search {
    float32x4_t most = vdupq_n_f32(-FLT_MAX);
    uint32x4_t four = vdupq_n_u32(0);  // where, times four

    void next(float32x4_t d, uint32x4_t at) {
        four = vbslq_u32(Greater(d, most), at, four);
        most = vmaxq_f32(most, d);
    }
    // 4 * four + 3 - corner
    uint32x2_t result() const {
        static constexpr uint32_t kBack[4] = {3, 2, 1, 0};
        const float32x2_t two = vpmax_f32(vget_low_f32(most), vget_high_f32(most));
        const uint32x4_t is = Equal(most, vdupq_lane_f32(vpmax_f32(two, two), 0));
        const uint32x4_t key = vornq_u32(vorrq_u32(four, vld1q_u32(kBack)), is);
        const uint32x2_t least = vpmin_u32(vget_low_u32(key), vget_high_u32(key));
        return vpmin_u32(least, least);
    }
};
}  // namespace fours

class hkFours {
public:
    static constexpr int kMost = 64;

    // false: not for these corners
    bool set(const hkVector4 *corners, int n) {
        if (n > kMost)
            return false;
        m_count = n;
        uint32x4_t fit = vdupq_n_u32(~0u);
        for (int i = 0; i < n || i % 16; i += 4) {
            hkVector4 last[4];
            const hkVector4 *p = corners + i;
            if (n - i < 4) {  // the last one again and again: of equals in a four the last counts, and the first four
                for (int k = 0; k < 4; k++)
                    last[k] = corners[std::min(i + k, n - 1)];
                p = last;
            }
            const float32x4x4_t v = vld4q_f32(&p->x);
            for (int k = 0; k < 3; k++) {
                vst1q_f32(m_corners + i / 16 * 48 + k * 16 + i % 16, v.val[k]);
                fit = vandq_u32(fit, fours::Fit(v.val[k]));
            }
        }
        return vget_lane_u32(fours::AllOf(fit), 0) != 0;
    }
    // Below 0: not with this way
    int farthest(const hkVector4 &way) const {
        const float32x4_t v = fours::Three(way);
        fours::Search most;
        each(v, [&](float32x4_t d, uint32x4_t at) { most.next(d, at); });
        return index(vget_lane_u32(vorn_u32(most.result(), fours::AllOf(fours::Fit(v))), 0));
    }
    // That way and the opposite one. false: not with this way
    bool ends(const hkVector4 &way, int &there, int &back) const {
        const float32x4_t v = fours::Three(way);
        fours::Search most, least;
        each(v, [&](float32x4_t d, uint32x4_t at) {
            most.next(d, at);
            least.next(vnegq_f32(d), at);
        });
        const uint32x2_t both = vorn_u32(vzip_u32(most.result(), least.result()).val[0], fours::AllOf(fours::Fit(v)));
        there = index(vget_lane_u32(both, 0));
        back = index(vget_lane_u32(both, 1));
        return there >= 0;
    }

private:
    template <typename F>
    void each(float32x4_t v, F next) const {
        const uint32x4_t four = vdupq_n_u32(4), sixteen = vdupq_n_u32(16);
        uint32x4_t at = vdupq_n_u32(0);
        const float *p = m_corners;
        for (int i = 0; i < m_count; i += 16, p += 48) {
            const float32x4x4_t d = fours::Dots(p, v);
            const uint32x4_t second = vaddq_u32(at, four), third = vaddq_u32(second, four);
            next(d.val[0], at);
            next(d.val[1], second);
            next(d.val[2], third);
            next(d.val[3], vaddq_u32(third, four));
            at = vaddq_u32(at, sixteen);
        }
    }
    int index(uint32_t key) const { return std::min(static_cast<int>(key ^ 3), m_count - 1); }

    alignas(16) float m_corners[kMost * 3];  // sixteen x, y and z, and so on
    int m_count;
};
#else
class hkFours {
public:
    bool set(const hkVector4 *, int) { return false; }
    int farthest(const hkVector4 &) const { return -1; }
    bool ends(const hkVector4 &, int &, int &) const { return false; }
};
#endif

}  // namespace fswth
