#pragma once

#include <cmath>

// Float maths that give the same bits on every platform (crossplay: Linux / Windows x86-64 against the Vita's ARM).
// The C libraries differ in their last bits (glibc's correctly rounded sinf / atan2f against newlib's fdlibm ports),
// so simulation code that two machines run in lockstep uses these instead of std::sin / cos / atan2 / acos / asin.
// Only + - * / and sqrt (both correctly rounded by IEEE 754 everywhere), evaluated in a fixed order (the build has
// -ffp-contract=off). Cephes single-precision polynomials: about 1-2 ulp, arguments of physics size (|x| < 8192).
namespace fsw::scene::det {

inline constexpr float kPi = 3.14159265358979f;
inline constexpr float kHalfPi = 1.57079632679490f;
inline constexpr float kQuarterPi = 0.785398163397448f;

namespace detail {
// sin / cos on [-pi/4, pi/4]
inline float SinPoly(float x, float z) {
    return ((-1.9515295891e-4f * z + 8.3321608736e-3f) * z - 1.6666654611e-1f) * z * x + x;
}
inline float CosPoly(float z) {
    return ((2.443315711809948e-5f * z - 1.388731625493765e-3f) * z + 4.166664568298827e-2f) * z * z - 0.5f * z + 1.0f;
}
// the octant of |x| (j) and x reduced into [-pi/4, pi/4] (Cody-Waite, three parts of pi/4)
inline float Reduce(float x, int& j) {
    j = int(1.27323954473516f * x);
    float y = float(j);
    if (j & 1) {
        j += 1;
        y += 1.0f;
    }
    j &= 7;
    return ((x - y * 0.78515625f) - y * 2.4187564849853515625e-4f) - y * 3.77489497744594108e-8f;
}
}  // namespace detail

inline float Sin(float x) {
    bool negative = x < 0;
    if (negative) x = -x;
    int j;
    x = detail::Reduce(x, j);
    if (j > 3) {
        negative = !negative;
        j -= 4;
    }
    const float z = x * x;
    const float y = (j == 1 || j == 2) ? detail::CosPoly(z) : detail::SinPoly(x, z);
    return negative ? -y : y;
}

inline float Cos(float x) {
    if (x < 0) x = -x;
    int j;
    x = detail::Reduce(x, j);
    bool negative = false;
    if (j > 3) {
        j -= 4;
        negative = true;
    }
    if (j > 1) negative = !negative;
    const float z = x * x;
    const float y = (j == 1 || j == 2) ? detail::SinPoly(x, z) : detail::CosPoly(z);
    return negative ? -y : y;
}

inline float Atan(float x) {
    const bool negative = x < 0;
    if (negative) x = -x;
    float y = 0;
    if (x > 2.414213562373095f) {
        y = kHalfPi;
        x = -1.0f / x;
    } else if (x > 0.4142135623730950f) {
        y = kQuarterPi;
        x = (x - 1.0f) / (x + 1.0f);
    }
    const float z = x * x;
    y += (((8.05374449538e-2f * z - 1.38776856032e-1f) * z + 1.99777106478e-1f) * z - 3.33329491539e-1f) * z * x + x;
    return negative ? -y : y;
}

// atan2 with std::atan2's quadrants (y = +-0 on the negative x axis: +-pi)
inline float Atan2(float y, float x) {
    if (x == 0) return y > 0 ? kHalfPi : y < 0 ? -kHalfPi : (std::signbit(x) ? (std::signbit(y) ? -kPi : kPi) : y);
    const float a = Atan(y / x);
    if (x > 0) return a;
    return std::signbit(y) ? a - kPi : a + kPi;
}

inline float Asin(float x) {
    const bool negative = x < 0;
    float a = negative ? -x : x;
    if (a > 1.0f) return std::nanf("");
    float z;
    const bool wide = a > 0.5f;
    if (wide) {
        z = 0.5f * (1.0f - a);
        a = std::sqrt(z);
    } else {
        z = a * a;
    }
    float y = ((((4.2163199048e-2f * z + 2.4181311049e-2f) * z + 4.5470025998e-2f) * z + 7.4953002686e-2f) * z +
               1.6666752422e-1f) * z * a + a;
    if (wide) y = kHalfPi - (y + y);
    return negative ? -y : y;
}

inline float Acos(float x) {
    if (x < -0.5f) return kPi - 2.0f * Asin(std::sqrt(0.5f * (1.0f + x)));
    if (x > 0.5f) return 2.0f * Asin(std::sqrt(0.5f * (1.0f - x)));
    return kHalfPi - Asin(x);
}

inline float Hypot(float x, float y) { return std::sqrt(x * x + y * y); }
inline double Hypot(double x, double y) { return std::sqrt(x * x + y * y); }

inline float Tan(float x) { return Sin(x) / Cos(x); }

// Binary long division. Each subtraction is exact (operands within a factor of two).
// Widen before scaling so even the largest float divisor can be doubled.
inline float Fmod(float x, float y) {
    if (!std::isfinite(x) || y == 0 || std::isnan(y)) return std::nanf("");
    double r = std::fabs(x), divisor = std::fabs(y);
    if (r < divisor) return x;
    double d = divisor;
    while (d + d <= r) d += d;
    do {
        if (r >= d) r -= d;
        d *= 0.5;
    } while (d >= divisor);
    return std::signbit(x) ? -float(r) : float(r);
}

// Vehicle friction table, nonnegative base and finite exponent. Keep the
// logarithm in double precision until after multiplication by the exponent.
inline float Pow(float base, float exponent) {
    if (exponent == 0 || base == 1) return 1;
    if (base == 0) return exponent > 0 ? 0 : INFINITY;
    if (!(base > 0) || !std::isfinite(exponent)) return std::nanf("");
    if (!std::isfinite(base)) return exponent > 0 ? base : 0;

    // log(m) = 2 atanh((m - 1)/(m + 1)), |z| <= 0.172 after reduction.
    constexpr double ln2 = 0.69314718055994530942;
    double m = base;
    int e = 0;
    while (m > 1.4142135623730951) { m *= 0.5; ++e; }
    while (m < 0.7071067811865476) { m *= 2; --e; }
    const double z = (m - 1) / (m + 1);
    double p = 0;
    for (int i = 19; i >= 1; i -= 2) p = 1.0 / i + z * z * p;
    const double a = exponent * (e * ln2 + 2 * z * p);
    if (a >= 128 * ln2) return INFINITY;
    if (a <= -150 * ln2) return 0;

    // exp(a) = 2^n exp(r), |r| <= ln(2)/2.
    int n = int(a / ln2 + (a < 0 ? -0.5 : 0.5));
    const double r = a - n * ln2;
    double result = 1;
    for (int i = 12; i >= 1; --i) result = 1 + r * result / i;
    while (n > 0) { result *= 2; --n; }
    while (n < 0) { result *= 0.5; ++n; }
    return float(result);
}

}  // namespace fsw::scene::det
