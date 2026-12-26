#pragma once
#include <bit>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroTrig.h"
#include "scene/det_math.h"

namespace fswth {

void SatisfyStickConstraint(ZeroVector3 &a, ZeroVector3 &b, float fWantedLength);
void CalcNormal(ZeroVector3 &outNormal, const ZeroVector3 &a, const ZeroVector3 &b, const ZeroVector3 &c);
int64_t ZeroCpuTimeStamp();
int ZeroSetRounding(unsigned int Round);
int ZeroSetPrecision(unsigned int mask);
int ZeroGetCtrlWord();
void ZeroSetCtrlWord(unsigned int mask);
unsigned int ZeroSetFloatExceptionsMask(unsigned int mask);
float a_mod(float x, float Period);
void GetMinMax(ZeroVector3 &Min, ZeroVector3 &Max, const float *VertexArray, int StrideInBytes, int VertexCount);
float CircularInterpolation(float p0, float p1, float period, float t);

// The original used the x87 instructions; these give its floats, and the same bits on every platform, as lockstep needs.
inline float Zero_atan2(float x, float y) { return static_cast<float>(trig::Atan2(x, y)); }  // x is the sine side
inline float Zero_asin(float x) { return static_cast<float>(trig::Atan2(x, std::sqrt((1.0 - x) * (1.0 + x)))); }
inline float Zero_acos(float x) { return static_cast<float>(trig::Atan2(std::sqrt((1.0 - x) * (1.0 + x)), x)); }
inline float Zero_sin(float ang) { return static_cast<float>(trig::Sin(ang)); }
inline float Zero_cos(float ang) { return static_cast<float>(trig::Cos(ang)); }
inline float Zero_tan(float ang) { return static_cast<float>(trig::Sin(ang) / trig::Cos(ang)); }
inline float Zero_sqrt(float x) { return std::sqrt(x); }
inline float Zero_abs(float x) { return x < 0.0f ? 0.0f - x : x; }
// 1 / sqrt(x). The original's estimate (rsqrtss, in most places with one Newton step) differs between processors.
inline float Zero_invsqrt(float x) { return 1.0f / std::sqrt(x); }
// What the HashState functions mix in for a float
inline uint32_t FloatBits(float x) { return std::bit_cast<uint32_t>(x); }

extern float idM[3][3];

}  // namespace fswth
