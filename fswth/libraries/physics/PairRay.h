// A segment and two boxes at a time, on the processor's vector unit: what a tree of boxes asks at each of its nodes, for its two
// children. The answers are hkBoxRay's to the bit. The one difference there could be is the PS Vita's, whose vector unit takes
// every number below 1.2e-38 for 0 while the rest of the processor doesn't. So it is only asked with numbers of which no such small
// one can come: each is 0 or between 2^-60 and 2^60, then a difference of two is 0 or at least 2^-83, and that times the inverse of
// a way, between 2^-40 and 2^60, at least 2^-123. For others there is hkBoxRay.
#pragma once
#include <cstdint>
#include <cstring>

#include "fswth/libraries/physics/Math.h"

#if defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace fswth {

class hkPairRay {
public:
#if defined(__ARM_NEON) || defined(__SSE2__)
    static constexpr bool kThere = true;
#else
    static constexpr bool kThere = false;
#endif

    explicit hkPairRay(const hkBoxRay &ray) {
        for (int i = 0; i < 3; i++) {
            m_from[i] = ray.from()[i];
            m_inverse[i] = ray.inverse()[i];  // (0 for no way along an axis, which doesn't fit)
            m_bFits &= FitsBox(m_from[i]) && Between(Bits(m_inverse[i]), 127 - 40, 127 + 60);
        }
    }

    // Else: hkBoxRay
    bool fits() const { return kThere && m_bFits; }
    // A box whose sides do, too
    static bool Fits(const float *low, const float *high) {
        return FitsBox(low[0]) && FitsBox(low[1]) && FitsBox(low[2]) && FitsBox(high[0]) && FitsBox(high[1]) && FitsBox(high[2]);
    }
    static bool Fits(const hkAabb &box) { return Fits(&box.m_min.x, &box.m_max.x); }

    // Two boxes, by their corners. Bit 0 and 1: entered with t in 0 .. fMax, and for those where. (Reads a fourth number after
    // each corner, whatever it is.)
    unsigned enters(const float *low0, const float *high0, const float *low1, const float *high1, float fMax, float (&t)[2]) const {
#if defined(__ARM_NEON)
        const float32x4_t from = vld1q_f32(m_from), inverse = vld1q_f32(m_inverse);
        const float32x4_t a0 = vmulq_f32(vsubq_f32(vld1q_f32(low0), from), inverse), a1 = vmulq_f32(vsubq_f32(vld1q_f32(high0), from), inverse);
        const float32x4_t b0 = vmulq_f32(vsubq_f32(vld1q_f32(low1), from), inverse), b1 = vmulq_f32(vsubq_f32(vld1q_f32(high1), from), inverse);
        const auto most = [](float32x4_t v) { return vmax_f32(vget_low_f32(v), vdup_lane_f32(vget_high_f32(v), 0)); };
        const auto least = [](float32x4_t v) { return vmin_f32(vget_low_f32(v), vdup_lane_f32(vget_high_f32(v), 0)); };
        const float32x2_t in = vmax_f32(vpmax_f32(most(vminq_f32(a0, a1)), most(vminq_f32(b0, b1))), vdup_n_f32(0));
        const float32x2_t out = vmin_f32(vpmin_f32(least(vmaxq_f32(a0, a1)), least(vmaxq_f32(b0, b1))), vdup_n_f32(fMax));
        vst1_f32(t, in);
        const uint32x2_t is = vand_u32(NotGreater(in, out), vcreate_u32(0x0000000200000001));
        return vget_lane_u32(vpadd_u32(is, is), 0);
#elif defined(__SSE2__)
        const __m128 from = _mm_load_ps(m_from), inverse = _mm_load_ps(m_inverse);
        const auto way = [&](const float *p) { return _mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(p), from), inverse); };
        const __m128 a0 = way(low0), a1 = way(high0), b0 = way(low1), b1 = way(high1);
        const __m128 na = _mm_min_ps(a0, a1), nb = _mm_min_ps(b0, b1), fa = _mm_max_ps(a0, a1), fb = _mm_max_ps(b0, b1);
        // x of both, y of both; z of both
        const __m128 in = _mm_max_ps(_mm_max_ps(_mm_unpacklo_ps(na, nb), _mm_movehl_ps(_mm_setzero_ps(), _mm_unpacklo_ps(na, nb))),
                _mm_max_ps(_mm_unpackhi_ps(na, nb), _mm_setzero_ps()));
        const __m128 out = _mm_min_ps(_mm_min_ps(_mm_unpacklo_ps(fa, fb), _mm_shuffle_ps(_mm_unpacklo_ps(fa, fb), _mm_unpacklo_ps(fa, fb), 0xee)),
                _mm_min_ps(_mm_unpackhi_ps(fa, fb), _mm_set1_ps(fMax)));
        _mm_storel_pi(reinterpret_cast<__m64 *>(t), in);
        return static_cast<unsigned>(_mm_movemask_ps(_mm_cmple_ps(in, out))) & 3;
#else
        return 0;
#endif
    }

private:
    static uint32_t Bits(float f) {
        uint32_t bits;
        std::memcpy(&bits, &f, sizeof bits);
        return bits;
    }
    // Its power of two in low .. high - 1
    static bool Between(uint32_t bits, uint32_t low, uint32_t high) { return (bits >> 23 & 0xff) - low < high - low; }
    static bool FitsBox(float f) {
        const uint32_t bits = Bits(f);
        return !(bits << 1) || Between(bits, 127 - 60, 127 + 60);
    }
#if defined(__ARM_NEON)
    static uint32x2_t NotGreater(float32x2_t a, float32x2_t b) {
#if defined(__arm__)
        // (the compiler makes two comparisons on the other unit of a <= b, since it thinks of the small numbers as well)
        uint32x2_t r;
        __asm__("vcge.f32 %P0, %P2, %P1" : "=w"(r) : "w"(a), "w"(b));
        return r;
#else
        return vcle_f32(a, b);
#endif
    }
#endif

    alignas(16) float m_from[4] = {0, 0, 0, 1}, m_inverse[4] = {};  // (the fourth: what the boxes have there comes to nothing)
    bool m_bFits = true;
};

}  // namespace fswth
