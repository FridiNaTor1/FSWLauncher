#pragma once
// The x87's sine, cosine and arc tangent: far more exact than a float, so a double that is right to about its last bit gives the
// original's floats. Only + - * / in a fixed order: the same bits on every platform, unlike the C libraries.
// The original's x87 code rounds to float at every step (ZeroSetPrecision(0) at the start of the program), so float arithmetic
// in its order gives its results. A real x87 keeps more digits of a sine until the next step; these
// round it first, which can move a result's last bit.
#include <cmath>

namespace fswth::trig {

inline double SinSeries(double x) {
    const double z = x * x;
    return x + x * z * (-1.0 / 6 + z * (1.0 / 120 + z * (-1.0 / 5040 + z * (1.0 / 362880 + z * (-1.0 / 39916800 +
            z * (1.0 / 6227020800.0 + z * (-1.0 / 1307674368000.0)))))));
}

inline double CosSeries(double x) {
    const double z = x * x;
    return 1.0 + z * (-0.5 + z * (1.0 / 24 + z * (-1.0 / 720 + z * (1.0 / 40320 + z * (-1.0 / 3628800 +
            z * (1.0 / 479001600 + z * (-1.0 / 87178291200.0 + z * (1.0 / 20922789888000.0))))))));
}

// sin(x + quarter * pi / 2)
inline double SinOf(double x, int quarter) {
    const double n = std::floor(x * 0.63661977236758134 + 0.5);
    x = (x - n * 1.5707963267341256) - n * 6.0771005065061922e-11;  // pi / 2 in two parts, the first with 33 bits
    const int q = (static_cast<int>(static_cast<long long>(n) & 3) + quarter) & 3;
    const double v = q & 1 ? CosSeries(x) : SinSeries(x);
    return q & 2 ? 0.0 - v : v;
}
inline double Sin(double x) { return SinOf(x, 0); }
inline double Cos(double x) { return SinOf(x, 1); }

// x in 0..1
inline double AtanUnit(double x) {
    if (!(x <= 1.0))
        return x;                           // not a number
    constexpr double angles[] = {0.0, 0.24497866312686414, 0.46364760900080609, 0.64350110879328437, 0.78539816339744828};
    const int i = static_cast<int>(x * 4.0 + 0.5);
    const double c = i * 0.25, t = (x - c) / (1.0 + x * c), z = t * t;
    return angles[i] + (t + t * z * (-1.0 / 3 + z * (1.0 / 5 + z * (-1.0 / 7 + z * (1.0 / 9 + z * (-1.0 / 11 +
            z * (1.0 / 13 + z * (-1.0 / 15 + z * (1.0 / 17)))))))));
}

inline double Atan2(double y, double x) {
    constexpr double kPi = 3.1415926535897931;
    const double ax = std::fabs(x), ay = std::fabs(y);
    double a = 0.0;
    if (ax != 0.0 || ay != 0.0)
        a = ay <= ax ? AtanUnit(ay / ax) : kPi / 2 - AtanUnit(ax / ay);
    if (std::signbit(x))
        a = kPi - a;
    return std::signbit(y) ? -a : a;
}

}  // namespace fswth::trig
