#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class ZeroQuaternion {
public:
    ZeroQuaternion(CLoadData *file);
    ZeroQuaternion(const ZeroMatrix &matrix);
    ZeroQuaternion(const ZeroVector3 &axis, float angle) { Set(axis, angle); }
    ZeroQuaternion(float s_, float x_, float y_, float z_) : x(x_), y(y_), z(z_), s(s_) {}
    ZeroQuaternion() : x(0.0f), y(0.0f), z(0.0f), s(1.0f) {}
    // a unit axis
    void Set(const ZeroVector3 &axis, float angle) {
        const float half = angle * 0.5f, sine = Zero_sin(half);
        Set(Zero_cos(half), sine * axis.x, sine * axis.y, sine * axis.z);
    }
    void Set(float s_, float x_, float y_, float z_) {
        x = x_;
        y = y_;
        z = z_;
        s = s_;
    }
    ZeroVector3 RotateVector(const ZeroVector3 &v) const;
    ZeroVector3 UnrotateVector(const ZeroVector3 &v) const { return GetConjugate().RotateVector(v); }
    // The turn around y
    float GetRotY() const {
        const ZeroVector3 right = RotateVector(ZeroVector3(0.0f, 0.0f, 1.0f));
        return Zero_atan2(right.x, right.z);
    }
    float GetAngle() const { return Zero_acos(s) * 2.0f; }
    ZeroVector3 GetAxis() const {
        const ZeroVector3 axis = ZeroVector3(x, y, z).GetNormalize();
        return s < 0.0f ? -axis : axis;
    }
    ZeroQuaternion &operator+=(const ZeroQuaternion &q) {
        Set(s + q.s, x + q.x, y + q.y, z + q.z);
        return *this;
    }
    ZeroQuaternion &operator-=(const ZeroQuaternion &q) {
        Set(s - q.s, x - q.x, y - q.y, z - q.z);
        return *this;
    }
    ZeroQuaternion &operator*=(const float k) { return *this = Scale(k); }
    inline ZeroQuaternion &operator*=(const ZeroQuaternion &a);
    ZeroQuaternion Scale(float k) const { return ZeroQuaternion(s * k, x * k, y * k, z * k); }
    float DotProduct(const ZeroQuaternion &q) const { return s * q.s + z * q.z + y * q.y + x * q.x; }
    ZeroQuaternion &Conjugate() { return *this = GetConjugate(); }
    ZeroQuaternion GetConjugate() const { return ZeroQuaternion(s, 0.0f - x, 0.0f - y, 0.0f - z); }
    float GetAbs() const { return Zero_sqrt(DotProduct(*this)); }
    bool IsIdentity() const { return s == 1.0f && x == 0.0f && y == 0.0f && z == 0.0f; }
    ZeroQuaternion &Normalize() { return *this = Scale(1.0f / GetAbs()); }
    ZeroQuaternion GetNormalize() { return Scale(1.0f / GetAbs()); }
    ZeroQuaternion &Negative() { return *this = GetNegative(); }
    ZeroQuaternion GetNegative() const { return Scale(-1.0f); }

    float x;
    float y;
    float z;
    float s;
};

// The short way from a to b
ZeroQuaternion Interpolate(const ZeroQuaternion &a, const ZeroQuaternion &b, float t);

// First b, then a
inline ZeroQuaternion operator*(const ZeroQuaternion &a, const ZeroQuaternion &b) {
    return ZeroQuaternion(a.s * b.s - a.x * b.x - b.y * a.y - b.z * a.z, b.z * a.y + a.x * b.s + b.x * a.s - b.y * a.z,
            b.y * a.s + b.x * a.z + a.y * b.s - b.z * a.x, b.y * a.x + b.z * a.s + a.z * b.s - b.x * a.y);
}

// The same product, added up in another order
inline ZeroQuaternion &ZeroQuaternion::operator*=(const ZeroQuaternion &a) {
    return *this = ZeroQuaternion(a.s * s - a.x * x - y * a.y - z * a.z, y * a.z + a.x * s + x * a.s - z * a.y,
                   z * a.x + y * a.s + a.y * s - x * a.z, z * a.s + x * a.y + a.z * s - y * a.x);
}

inline ZeroVector3 ZeroQuaternion::RotateVector(const ZeroVector3 &v) const {
    const ZeroQuaternion r = *this * ZeroQuaternion(0.0f, v.x, v.y, v.z) * GetConjugate();
    return ZeroVector3(r.x, r.y, r.z);
}

}  // namespace fswth
