#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {

// x front, y up, z right (left-handed)
class ZeroVector3 {
public:
    inline ZeroVector3(const ZeroVector3a &v);
    explicit ZeroVector3(const float *p) : x(p[0]), y(p[1]), z(p[2]) {}
    ZeroVector3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    ZeroVector3() : x(0.0f), y(0.0f), z(0.0f) {}
    ZeroVector3(const ZeroVector3 &) = default;
    ZeroVector3 &operator=(const ZeroVector3 &) = default;
    inline void operator=(const ZeroVector3a &v);
    const float *Floats() const { return &x; }
    float *Floats() { return &x; }
    float operator[](const int i) const { return Floats()[i]; }
    float &operator[](const int i) { return Floats()[i]; }
    float &Front() { return x; }
    float &Right() { return z; }
    float &Up() { return y; }
    ZeroVector3 &operator+=(const ZeroVector3 &v) { return Add(v); }
    ZeroVector3 &operator-=(const ZeroVector3 &v) { return Sub(v); }
    ZeroVector3 &operator*=(const float s) { return Scale(s); }
    ZeroVector3 &operator*=(const ZeroVector3 &v) { return Mul(v); }
    ZeroVector3 &operator/=(const float s) { return Scale(1.0f / s); }
    ZeroVector3 &operator/=(const ZeroVector3 &v) { return Div(v); }
    ZeroVector3 ComponentsProduct(const ZeroVector3 &v) const { return ZeroVector3(x * v.x, y * v.y, z * v.z); }
    float Dot(const ZeroVector3 &v) const { return z * v.z + y * v.y + x * v.x; }
    float DotXZ(const ZeroVector3 &v) const { return z * v.z + x * v.x; }
    float operator^(const ZeroVector3 &v) const { return Dot(v); }
    ZeroVector3 Cross(const ZeroVector3 &v) const {
        return ZeroVector3(y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x);
    }
    ZeroVector3 operator%(const ZeroVector3 &v) const { return Cross(v); }
    inline ZeroVector3 operator*(const ZeroMatrix &m) const;  // ZeroMatrix.h
    ZeroVector3 GetAbs() const { return ZeroVector3(Zero_abs(x), Zero_abs(y), Zero_abs(z)); }
    ZeroVector3 &Abs() { return *this = GetAbs(); }
    ZeroVector3 GetInterpolate(const ZeroVector3 &v, const float t) const {
        return ZeroVector3(x + (v.x - x) * t, y + (v.y - y) * t, z + (v.z - z) * t);
    }
    ZeroVector3 &Interpolate(const ZeroVector3 &v, const float t) { return *this = GetInterpolate(v, t); }
    ZeroVector3 GetScale(float s) const { return ZeroVector3(x * s, y * s, z * s); }
    ZeroVector3 &Scale(float s) { return Set(x * s, y * s, z * s); }
    ZeroVector3 GetReciprocal() const { return ZeroVector3(1.0f / x, 1.0f / y, 1.0f / z); }
    ZeroVector3 &Reciprocal() { return *this = GetReciprocal(); }
    bool NearlyEquals(const ZeroVector3 &v, float epsilon) const {
        return Zero_abs(x - v.x) <= epsilon && Zero_abs(y - v.y) <= epsilon && Zero_abs(z - v.z) <= epsilon;
    }
    bool NearlyEqualsXZ(const ZeroVector3 &v, float epsilon) const {
        return Zero_abs(x - v.x) <= epsilon && Zero_abs(z - v.z) <= epsilon;
    }
    ZeroVector3 &Get() { return *this; }
    ZeroVector3 &Set(const float x_, const float y_, const float z_) {
        x = x_;
        y = y_;
        z = z_;
        return *this;
    }
    ZeroVector3 &Set(const ZeroVector3 &v) { return *this = v; }
    ZeroVector3 &Add(const ZeroVector3 &v) { return Set(x + v.x, y + v.y, z + v.z); }
    ZeroVector3 &Sub(const ZeroVector3 &v) { return Set(x - v.x, y - v.y, z - v.z); }
    ZeroVector3 &Mul(const ZeroVector3 &v) { return Set(x * v.x, y * v.y, z * v.z); }
    ZeroVector3 &Div(const ZeroVector3 &v) { return Set(x / v.x, y / v.y, z / v.z); }
    ZeroVector3 &RotateY(const float theta) {
        const float s = Zero_sin(theta), c = Zero_cos(theta), x0 = x;
        x = z * s + c * x;
        z = c * z - s * x0;
        return *this;
    }
    ZeroVector3 GetRotateY(const float theta) const { return ZeroVector3(*this).RotateY(theta); }
    ZeroVector3 &SetLength(const float s) {
        const float l = Zero_sqrt(x * x + y * y + z * z);
        return Scale((l == 0.0f ? 0.0f : 1.0f / l) * s);
    }
    float GetLength() const { return Zero_sqrt(GetLengthSq()); }
    float GetInvLengthFast() const { return Zero_invsqrt(GetLengthSq()); }
    float GetLengthSq() const { return z * z + y * y + x * x; }
    float GetLengthXZ() const { return Zero_sqrt(GetLengthXZSq()); }
    float GetLengthXZSq() const { return z * z + x * x; }
    float operator!() { return GetLength(); }
    ZeroVector3 &operator|=(const float s) { return SetLength(s); }
    ZeroVector3 &LimitLength(float MaxLen) {
        if (MaxLen <= 0.0f)
            return Set(0.0f, 0.0f, 0.0f);
        const float sq = x * x + y * y + z * z;
        return MaxLen * MaxLen < sq ? Scale(Zero_invsqrt(sq) * MaxLen) : *this;
    }
    bool IsLongerThan(float Len) const { return GetLengthSq() > Len * Len; }
    bool IsLongerThan(const ZeroVector3 &v) const { return GetLengthSq() > v.GetLengthSq(); }
    bool IsShorterThan(float Len) const { return x * x + y * y + z * z < Len * Len; }
    bool IsShorterThan(const ZeroVector3 &v) const { return GetLengthSq() < v.GetLengthSq(); }
    // A zero vector stays zero
    ZeroVector3 &Normalize() {
        const float l = Zero_sqrt(x * x + y * y + z * z);
        return Scale(l == 0.0f ? 0.0f : 1.0f / l);
    }
    // These two don't check for a zero vector
    ZeroVector3 &NormalizeFast() { return Scale(Zero_invsqrt(x * x + y * y + z * z)); }
    ZeroVector3 &NormalizeFastest() { return NormalizeFast(); }
    // Scales all three so that the length on the ground is 1
    ZeroVector3 &NormalizeXZ() {
        const float l = GetLengthXZ();
        return Scale(l == 0.0f ? 0.0f : 1.0f / l);
    }
    // (The two add the squares in another order, so their results can differ in the last bit.)
    ZeroVector3 GetNormalize() const {
        const float l = GetLength();
        return GetScale(l == 0.0f ? 0.0f : 1.0f / l);
    }
    // The direction on the ground
    ZeroVector3 GetNormalizeXZ() const {
        const float l = GetLengthXZ(), s = l == 0.0f ? 0.0f : 1.0f / l;
        return ZeroVector3(x * s, 0.0f, z * s);
    }
    float Distance(const ZeroVector3 &v) const { return Zero_sqrt(DistanceSq(v)); }
    float DistanceSq(const ZeroVector3 &v) const {
        const float dx = x - v.x, dy = y - v.y, dz = z - v.z;
        return dy * dy + dx * dx + dz * dz;
    }
    float DistanceXZ(const ZeroVector3 &v) const { return Zero_sqrt(DistanceXZSq(v)); }
    float DistanceXZSq(const ZeroVector3 &v) const {
        const float dx = x - v.x, dz = z - v.z;
        return dx * dx + dz * dz;
    }
    uint32_t HashState() const { return FloatBits(z + y + x); }

    float x;
    float y;
    float z;
};

struct alignas(16) ZeroVector3a : public ZeroVector3 {
    ZeroVector3a(const ZeroVector3 &v) : ZeroVector3(v), _Padding(0.0f) {}
    ZeroVector3a() : _Padding(0.0f) {}
    void operator=(const ZeroVector3 &v) { ZeroVector3::operator=(v); }

    float _Padding;
};

inline ZeroVector3::ZeroVector3(const ZeroVector3a &v) : x(v.x), y(v.y), z(v.z) {}
inline void ZeroVector3::operator=(const ZeroVector3a &v) { Set(v.x, v.y, v.z); }

inline ZeroVector3 Normalize(const ZeroVector3 &v) { return ZeroVector3(v).Normalize(); }
inline ZeroVector3 NormalizeXZ(const ZeroVector3 &v) { return ZeroVector3(v).NormalizeXZ(); }
inline float Magnitude(const ZeroVector3 &v) { return v.GetLength(); }
inline float Distance(const ZeroVector3 &a, const ZeroVector3 &b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return Zero_sqrt(dz * dz + dx * dx + dy * dy);
}
inline ZeroVector3 operator+(const ZeroVector3 &a, const ZeroVector3 &b) {
    return ZeroVector3(a.x + b.x, a.y + b.y, a.z + b.z);
}
inline ZeroVector3 operator-(const ZeroVector3 &a, const ZeroVector3 &b) {
    return ZeroVector3(a.x - b.x, a.y - b.y, a.z - b.z);
}
inline ZeroVector3 operator-(const ZeroVector3 &a) { return ZeroVector3(0.0f - a.x, 0.0f - a.y, 0.0f - a.z); }
inline ZeroVector3 operator*(const ZeroVector3 &a, float s) { return a.GetScale(s); }
inline ZeroVector3 operator*(float s, const ZeroVector3 &a) { return a.GetScale(s); }
inline ZeroVector3 operator/(const ZeroVector3 &a, float s) { return a.GetScale(1.0f / s); }
inline bool operator==(const ZeroVector3 &a, const ZeroVector3 &b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
inline bool operator!=(const ZeroVector3 &a, const ZeroVector3 &b) { return !(a == b); }

}  // namespace fswth
