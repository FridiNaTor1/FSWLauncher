#pragma once
// Four floats at once: NEON where the target has it, elsewhere an array that the compiler vectorises itself (the tests
// run that form of the same code).
#include <algorithm>
#include <cmath>
#include <cstdint>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace fsw::scene {

struct F4 {
#if defined(__ARM_NEON)
    float32x4_t v;
    static F4 all(float f) { return {vdupq_n_f32(f)}; }
    static F4 load(const float* p) { return {vld1q_f32(p)}; }
    void store(float* p) const { vst1q_f32(p, v); }
    void store(int32_t* p) const { vst1q_s32(p, vcvtq_s32_f32(v)); }  // towards zero
    friend F4 operator+(F4 a, F4 b) { return {vaddq_f32(a.v, b.v)}; }
    friend F4 operator-(F4 a, F4 b) { return {vsubq_f32(a.v, b.v)}; }
    friend F4 operator*(F4 a, F4 b) { return {vmulq_f32(a.v, b.v)}; }
    friend F4 operator*(F4 a, float b) { return {vmulq_n_f32(a.v, b)}; }
    friend F4 Abs(F4 a) { return {vabsq_f32(a.v)}; }
    // v, the other way round where `sign` is below 0
    friend F4 SignOf(F4 sign, F4 v) {
        const uint32x4_t bit = vandq_u32(vreinterpretq_u32_f32(sign.v), vdupq_n_u32(0x80000000u));
        return {vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(v.v), bit))};
    }
    friend F4 Min(F4 a, F4 b) { return {vminq_f32(a.v, b.v)}; }
    friend F4 Max(F4 a, F4 b) { return {vmaxq_f32(a.v, b.v)}; }
    // 1 / v, to the last bits
    F4 inverse() const {
        float32x4_t r = vrecpeq_f32(v);
        r = vmulq_f32(r, vrecpsq_f32(v, r));
        return {vmulq_f32(r, vrecpsq_f32(v, r))};
    }
    // Lane k in all four
    template<int k>
    F4 lane() const {
        if constexpr (k < 2) return {vdupq_lane_f32(vget_low_f32(v), k)};
        else return {vdupq_lane_f32(vget_high_f32(v), k - 2)};
    }
    // Lanes 1, 2, 3, 0
    F4 next() const { return {vextq_f32(v, v, 1)}; }
    // Lanes 2, 3, 0, 1
    F4 across() const { return {vextq_f32(v, v, 2)}; }
    float least() const {
        const float32x2_t m = vpmin_f32(vget_low_f32(v), vget_high_f32(v));
        return vget_lane_f32(vpmin_f32(m, m), 0);
    }
    float most() const {
        const float32x2_t m = vpmax_f32(vget_low_f32(v), vget_high_f32(v));
        return vget_lane_f32(vpmax_f32(m, m), 0);
    }
    float first() const { return vgetq_lane_f32(v, 0); }
#else
    float v[4];
    static F4 all(float f) { return {{f, f, f, f}}; }
    static F4 load(const float* p) { return {{p[0], p[1], p[2], p[3]}}; }
    void store(float* p) const { std::copy_n(v, 4, p); }
    void store(int32_t* p) const { for (int k = 0; k < 4; ++k) p[k] = int32_t(v[k]); }
    template<class F>
    static F4 each(F&& f) { return {{f(0), f(1), f(2), f(3)}}; }
    friend F4 operator+(F4 a, F4 b) { return each([&](int k) { return a.v[k] + b.v[k]; }); }
    friend F4 operator-(F4 a, F4 b) { return each([&](int k) { return a.v[k] - b.v[k]; }); }
    friend F4 operator*(F4 a, F4 b) { return each([&](int k) { return a.v[k] * b.v[k]; }); }
    friend F4 operator*(F4 a, float b) { return each([&](int k) { return a.v[k] * b; }); }
    friend F4 Abs(F4 a) { return each([&](int k) { return std::fabs(a.v[k]); }); }
    friend F4 SignOf(F4 sign, F4 v) { return each([&](int k) { return std::signbit(sign.v[k]) ? -v.v[k] : v.v[k]; }); }
    friend F4 Min(F4 a, F4 b) { return each([&](int k) { return std::min(a.v[k], b.v[k]); }); }
    friend F4 Max(F4 a, F4 b) { return each([&](int k) { return std::max(a.v[k], b.v[k]); }); }
    F4 inverse() const { return each([&](int k) { return 1.f / v[k]; }); }
    template<int k>
    F4 lane() const { return all(v[k]); }
    F4 next() const { return {{v[1], v[2], v[3], v[0]}}; }
    F4 across() const { return {{v[2], v[3], v[0], v[1]}}; }
    float least() const { return std::min({v[0], v[1], v[2], v[3]}); }
    float most() const { return std::max({v[0], v[1], v[2], v[3]}); }
    float first() const { return v[0]; }
#endif
};

// Four points of three floats each, one after the other, as their x, y and z
struct F4x3 {
    F4 x, y, z;
    static F4x3 load(const float* p) {
#if defined(__ARM_NEON)
        const float32x4x3_t r = vld3q_f32(p);
        return {{r.val[0]}, {r.val[1]}, {r.val[2]}};
#else
        return {{{p[0], p[3], p[6], p[9]}}, {{p[1], p[4], p[7], p[10]}}, {{p[2], p[5], p[8], p[11]}}};
#endif
    }
};

// Rows become columns
inline void Transpose(F4& a, F4& b, F4& c, F4& d) {
#if defined(__ARM_NEON)
    const float32x4x2_t ab = vtrnq_f32(a.v, b.v), cd = vtrnq_f32(c.v, d.v);
    a.v = vcombine_f32(vget_low_f32(ab.val[0]), vget_low_f32(cd.val[0]));
    b.v = vcombine_f32(vget_low_f32(ab.val[1]), vget_low_f32(cd.val[1]));
    c.v = vcombine_f32(vget_high_f32(ab.val[0]), vget_high_f32(cd.val[0]));
    d.v = vcombine_f32(vget_high_f32(ab.val[1]), vget_high_f32(cd.val[1]));
#else
    F4 out[4];
    for (int k = 0; k < 4; ++k) out[k] = {{a.v[k], b.v[k], c.v[k], d.v[k]}};
    a = out[0], b = out[1], c = out[2], d = out[3];
#endif
}

// Of each argument: its lane 0 plus the sizes of the other three
inline F4 Reach(F4 a, F4 b, F4 c, F4 d) {
#if defined(__ARM_NEON)
    const float32x4x2_t ab = vtrnq_f32(a.v, b.v), cd = vtrnq_f32(c.v, d.v);
    const float32x4_t zero = vcombine_f32(vget_low_f32(ab.val[0]), vget_low_f32(cd.val[0]));
    const float32x4_t one = vcombine_f32(vget_low_f32(ab.val[1]), vget_low_f32(cd.val[1]));
    const float32x4_t two = vcombine_f32(vget_high_f32(ab.val[0]), vget_high_f32(cd.val[0]));
    const float32x4_t three = vcombine_f32(vget_high_f32(ab.val[1]), vget_high_f32(cd.val[1]));
    return {vaddq_f32(vaddq_f32(zero, vabsq_f32(one)), vaddq_f32(vabsq_f32(two), vabsq_f32(three)))};
#else
    auto sum = [](F4 f) { return f.v[0] + std::fabs(f.v[1]) + std::fabs(f.v[2]) + std::fabs(f.v[3]); };
    return {{sum(a), sum(b), sum(c), sum(d)}};
#endif
}

}  // namespace fsw::scene
