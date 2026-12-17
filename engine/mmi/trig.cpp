#include "mmi/trig.h"

#include <cmath>

namespace MMI {

namespace {

constexpr float kHalfPi = 1.57079637f;  // 0x3fc90fdb
constexpr float kPi = 3.14159274f;      // 0x40490fdb

// FUN_003ca6b8: mula / madda / madd of the four coefficients at 0x500b28, then * x + x
float AsinSeries(float x) {
    const float x2 = x * x, x4 = x2 * x2, x6 = x4 * x2, x8 = x4 * x4;
    const float acc = 0.166666672f * x2 + 0.075000003f * x4 + 0.0446428582f * x6 + 0.0303819440f * x8;
    return acc * x + x;
}

float SinPoly(float t) {
    const float inv2pi = 0.159154937f;  // the LOI -0.159155 of the microcode, negated twice
    const float u = t * inv2pi;
    float x = std::fabs((u - std::floor(u)) - 0.5f) - 0.25f;
    const float x2 = x * x, x4 = x2 * x2, x8 = x4 * x4;
    return -41.3417f * x * x2 + -76.575f * x * x2 * x4 + 81.6022f * x * x4 + 6.28319f * x + 39.7107f * x * x8;
}

}  // namespace

float TrigAsin(float x) {
    const bool neg = x < 0.0f;
    if (neg) x = -x;
    float r;
    if (x <= 0.707106769f) r = AsinSeries(x);
    else r = kHalfPi - AsinSeries(std::sqrt(1.0f - x * x));
    return neg ? -r : r;
}

float TrigAcos(float x) {
    const bool neg = x < 0.0f;
    if (neg) x = -x;
    float r;
    if (x <= 0.707106769f) r = kHalfPi - AsinSeries(x);
    else r = AsinSeries(std::sqrt(1.0f - x * x));
    return neg ? kPi - r : r;
}

void Vu0SinCos(float a, float* s, float* c) {
    if (s) *s = SinPoly(std::fabs(a - kHalfPi));
    if (c) *c = SinPoly(std::fabs(a));
}

}  // namespace MMI
