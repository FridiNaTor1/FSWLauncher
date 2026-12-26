#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

// Normal and distance: Evalue(point) is 0 on the plane
class ZeroPlane : public ZeroVector4 {
public:
    ZeroPlane(const ZeroVector3 &a, const ZeroVector3 &b, const ZeroVector3 &c) {
        ZeroVector3 n = (b - a).Cross(c - a);
        n.Normalize();
        ZeroVector4::Set(n, 0.0f - a.Dot(n));
    }
    // the plane through a point with a normal
    ZeroPlane(const ZeroVector3 &n, const ZeroVector3 &p) : ZeroVector4(n, 0.0f - n.Dot(p)) {}
    ZeroPlane(const ZeroVector4 &n, float d) : ZeroVector4(n.x, n.y, n.z, d) {}
    ZeroPlane(float x_, float y_, float z_, float d) : ZeroVector4(x_, y_, z_, d) {}
    ZeroPlane() {}
    float Evalue(const ZeroVector3 &p) const { return Dot(p) + w; }
    float Evalue(const float *p) const { return Evalue(ZeroVector3(p)); }
    ZeroPlane Scale(float s) const { return ZeroPlane(x * s, y * s, z * s, w * s); }
    ZeroPlane &operator*=(float s) { return *this = Scale(s); }
    ZeroPlane &operator/=(float s) { return *this = Scale(1.0f / s); }
    ZeroPlane &operator=(const ZeroVector4 &v) {
        ZeroVector4::Set(v);
        return *this;
    }
};

}  // namespace fswth
