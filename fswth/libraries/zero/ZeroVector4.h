#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class ZeroVector4 : public ZeroVector3 {
public:
    ZeroVector4(const ZeroVector3 &v, float w_ = 1.0f) : ZeroVector3(v), w(w_) {}
    ZeroVector4(float x_, float y_, float z_, float w_ = 1.0f) : ZeroVector3(x_, y_, z_), w(w_) {}
    ZeroVector4() : w(0.0f) {}
    ZeroVector4 &Get() { return *this; }
    void Set(const ZeroVector3 &v, float w_) {
        ZeroVector3::Set(v);
        w = w_;
    }
    ZeroVector4 &Set(const float x_, const float y_, const float z_, const float w_) {
        ZeroVector3::Set(x_, y_, z_);
        w = w_;
        return *this;
    }
    ZeroVector4 &Set(const ZeroVector4 &v) { return *this = v; }
    ZeroVector4 Scale(float s) const { return ZeroVector4(x * s, y * s, z * s, w * s); }
    uint32_t HashState() const { return FloatBits(w + z + y + x); }
    bool AlmostEqual(const ZeroVector4 &v, float epsilon) const {
        return NearlyEquals(v, epsilon) && Zero_abs(w - v.w) <= epsilon;
    }
    const float &operator[](int i) const { return i == 3 ? w : Floats()[i]; }
    float &operator[](int i) { return i == 3 ? w : Floats()[i]; }
    ZeroVector4 &operator=(const ZeroVector3 &v) {
        ZeroVector3::Set(v);
        w = 1.0f;
        return *this;
    }

    float w;
};

// The result of these is a position: w is 1
inline ZeroVector4 operator+(const ZeroVector3 &a, const ZeroVector4 &b) {
    return ZeroVector4(b.x + a.x, b.y + a.y, b.z + a.z, 1.0f);
}
inline ZeroVector4 operator+(const ZeroVector4 &a, const ZeroVector3 &b) {
    return ZeroVector4(a.x + b.x, a.y + b.y, a.z + b.z, 1.0f);
}
inline ZeroVector4 operator+(const ZeroVector4 &a, const ZeroVector4 &b) {
    return ZeroVector4(a.x + b.x, a.y + b.y, a.z + b.z, 1.0f);
}
inline ZeroVector4 operator-(const ZeroVector3 &a, const ZeroVector4 &b) {
    return ZeroVector4(a.x - b.x, a.y - b.y, a.z - b.z, 1.0f);
}
inline ZeroVector4 operator-(const ZeroVector4 &a, const ZeroVector3 &b) {
    return ZeroVector4(a.x - b.x, a.y - b.y, a.z - b.z, 1.0f);
}
inline ZeroVector4 operator-(const ZeroVector4 &a, const ZeroVector4 &b) {
    return ZeroVector4(a.x - b.x, a.y - b.y, a.z - b.z, 1.0f);
}
inline ZeroVector4 CrossProduct(const ZeroVector4 &a, const ZeroVector4 &b) { return ZeroVector4(a.Cross(b), 1.0f); }

}  // namespace fswth
