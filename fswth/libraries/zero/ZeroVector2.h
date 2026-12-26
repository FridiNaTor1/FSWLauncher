#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {

class ZeroVector2 {
public:
    ZeroVector2(const float *p) : x(p[0]), y(p[1]) {}
    ZeroVector2(float x_, float y_) : x(x_), y(y_) {}
    constexpr ZeroVector2() : x(0.0f), y(0.0f) {}
    // Not (&x)[i]: that is x alone to Clang, whatever i is, and it drops what was written to the others
    const float *Floats() const { return &x; }
    float *Floats() { return &x; }
    float operator[](const int i) const { return Floats()[i]; }
    float &operator[](const int i) { return Floats()[i]; }
    ZeroVector2 &operator+=(const ZeroVector2 &v) { return Add(v); }
    ZeroVector2 &operator-=(const ZeroVector2 &v) { return Sub(v); }
    ZeroVector2 &operator*=(const float s) { return Scale(s); }
    ZeroVector2 &operator*=(const ZeroVector2 &v) { return Mul(v); }
    ZeroVector2 &operator/=(const float s) { return Scale(1.0f / s); }
    ZeroVector2 &operator/=(const ZeroVector2 &v) { return Div(v); }
    ZeroVector2 ComponentsProduct(const ZeroVector2 &v) const { return ZeroVector2(x * v.x, y * v.y); }
    float Dot(const ZeroVector2 &v) const { return x * v.x + y * v.y; }
    ZeroVector2 GetAbs() const { return ZeroVector2(Zero_abs(x), Zero_abs(y)); }
    ZeroVector2 &Abs() { return *this = GetAbs(); }
    ZeroVector2 GetInterpolate(const ZeroVector2 &v, const float t) const {
        return ZeroVector2(x + (v.x - x) * t, y + (v.y - y) * t);
    }
    ZeroVector2 &Interpolate(const ZeroVector2 &v, const float t) { return *this = GetInterpolate(v, t); }
    ZeroVector2 GetScale(float s) const { return ZeroVector2(x * s, y * s); }
    ZeroVector2 &Scale(float s) { return Set(x * s, y * s); }
    ZeroVector2 GetReciprocal() const { return ZeroVector2(1.0f / x, 1.0f / y); }
    ZeroVector2 &Reciprocal() { return *this = GetReciprocal(); }
    bool NearlyEquals(const ZeroVector2 &v, float epsilon) const {
        return Zero_abs(x - v.x) <= epsilon && Zero_abs(y - v.y) <= epsilon;
    }
    ZeroVector2 &Get() { return *this; }
    ZeroVector2 &Set(const float x_, const float y_) {
        x = x_;
        y = y_;
        return *this;
    }
    ZeroVector2 &Set(const ZeroVector2 &v) { return *this = v; }
    ZeroVector2 &Add(const ZeroVector2 &v) { return Set(x + v.x, y + v.y); }
    ZeroVector2 &Sub(const ZeroVector2 &v) { return Set(x - v.x, y - v.y); }
    ZeroVector2 &Mul(const ZeroVector2 &v) { return Set(x * v.x, y * v.y); }
    ZeroVector2 &Div(const ZeroVector2 &v) { return Set(x / v.x, y / v.y); }
    ZeroVector2 &SetLength(const float s) {
        const float l = GetLength();
        return Scale((l == 0.0f ? 0.0f : 1.0f / l) * s);
    }
    float GetLength() const { return Zero_sqrt(GetLengthSq()); }
    float GetLengthSq() const { return y * y + x * x; }
    float operator!() { return GetLength(); }
    ZeroVector2 &operator|=(const float s) { return SetLength(s); }
    bool IsLongerThan(float Len) const { return GetLengthSq() > Len * Len; }
    bool IsLongerThan(const ZeroVector2 &v) const { return GetLengthSq() > v.GetLengthSq(); }
    bool IsShorterThan(float Len) const { return GetLengthSq() < Len * Len; }
    bool IsShorterThan(const ZeroVector2 &v) const { return GetLengthSq() < v.GetLengthSq(); }
    ZeroVector2 &Normalize() { return SetLength(1.0f); }
    ZeroVector2 &NormalizeFast() { return Scale(Zero_invsqrt(GetLengthSq())); }
    ZeroVector2 GetNormalize() const { return ZeroVector2(*this).Normalize(); }
    float Distance(const ZeroVector2 &v) const { return Zero_sqrt(DistanceSq(v)); }
    float DistanceSq(const ZeroVector2 &v) const { return ZeroVector2(x - v.x, y - v.y).GetLengthSq(); }
    uint32_t HashState() const { return FloatBits(y + x); }

    float x;
    float y;
    static const ZeroVector2 ZERO;
};

inline const ZeroVector2 ZeroVector2::ZERO;

inline ZeroVector2 Normalize(const ZeroVector2 &v) { return v.GetNormalize(); }
inline ZeroVector2 operator+(const ZeroVector2 &a, const ZeroVector2 &b) { return ZeroVector2(a.x + b.x, a.y + b.y); }
inline ZeroVector2 operator-(const ZeroVector2 &a, const ZeroVector2 &b) { return ZeroVector2(a.x - b.x, a.y - b.y); }
inline ZeroVector2 operator-(const ZeroVector2 &a) { return ZeroVector2(0.0f - a.x, 0.0f - a.y); }
inline ZeroVector2 operator*(const ZeroVector2 &a, float s) { return a.GetScale(s); }
inline ZeroVector2 operator*(float s, const ZeroVector2 &a) { return a.GetScale(s); }
inline bool operator==(const ZeroVector2 &a, const ZeroVector2 &b) { return a.x == b.x && a.y == b.y; }
inline bool operator!=(const ZeroVector2 &a, const ZeroVector2 &b) { return !(a == b); }

}  // namespace fswth
