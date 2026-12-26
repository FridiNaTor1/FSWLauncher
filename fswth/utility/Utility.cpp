#include "fswth/utility/Utility.h"

#include <cmath>

#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/unported.h"

namespace fswth {

// into 0..2 pi
static float Wrap(float angle) {
    return angle - std::floor(angle * 0.15915494f) * PI2;
}

float SubtractAngles(float x, float y) {
    const float z = x - y;
    if (z > 3.1415927f)
        return fsw::scene::det::Fmod(z + 3.1415927f, PI2) - 3.1415927f;
    if (z < -3.1415927f)
        return fsw::scene::det::Fmod(z - 3.1415927f, PI2) + 3.1415927f;
    return z;
}

bool endson(const char *str1, const char *str2) {
    UNPORTED_RETURN("endson", bool);  // no caller in the original
}

float CCWVectorAngleDiff(ZeroVector3 &v1, ZeroVector3 &v2) {
    return Wrap(VectorAngle2D(v2) - VectorAngle2D(v1));
}

float CWVectorAngleDiff(ZeroVector3 &v1, ZeroVector3 &v2) {
    return Wrap(VectorAngle2D(v1) - VectorAngle2D(v2));
}

void AngleNormalize(float &angle) {
    angle = Wrap(angle);
}

float VectorAngle2D(const ZeroVector3 &v) {
    return Wrap(-Zero_atan2(v.z, v.x));
}

bool TestRayLine2D(ZeroVector3 &RayO, ZeroVector3 &RayD, ZeroVector3 &LineA, ZeroVector3 &LineB, float &outT) {
    const float ox = RayO.x - LineA.x, oz = RayO.z - LineA.z;
    const float lx = LineB.x - LineA.x, lz = LineB.z - LineA.z;
    const float dDotN = RayD.z * lx - RayD.x * lz, oDotN = lx * oz - lz * ox;
    if (std::signbit(dDotN) == std::signbit(oDotN))
        return false;
    if (Zero_abs(dDotN) <= 0.001f) {
        if (Zero_abs(oDotN) > 0.001f)
            return false;
        outT = 0.0f;
        return true;
    }
    const float t = 0.0f - oDotN / dDotN;
    const float along = (RayD.z * t + oz) * lz + (RayD.x * t + ox) * lx;
    if (along < 0.0f || along > lz * lz + lx * lx)
        return false;
    outT = t;
    return true;
}

bool Test_LineSegments2D(ZeroVector3 &Line1A, ZeroVector3 &Line1B, ZeroVector3 &Line2A, ZeroVector3 &Line2B,
        ZeroVector3 &outIP) {
    const auto near0 = [](float x) { return Zero_abs(x) <= 0.001f; };
    // each segment must reach both sides of the other one's line
    const auto sameSide = [near0](float a, float b) {
        return !near0(a) && !near0(b) && ((a < 0.0f && b < 0.0f) || (a >= 0.0f && b >= 0.0f));
    };
    const auto within = [](float x, float a, float b) {
        return a < b ? x > a - 0.001f && x < b + 0.001f : x < a + 0.001f && x > b - 0.001f;
    };
    ZeroVector3 n12(Line1B.z - Line1A.z, 0.0f, Line1A.x - Line1B.x);
    n12.Normalize();
    const float c12 = 0.0f - Line1A.Dot(n12);
    ZeroVector3 n34(Line2B.z - Line2A.z, 0.0f, Line2A.x - Line2B.x);
    n34.Normalize();
    const float c34 = 0.0f - Line2A.Dot(n34);
    const float d1 = Line1A.Dot(n34) + c34, d2 = Line1B.Dot(n34) + c34;
    const float d3 = Line2A.Dot(n12) + c12, d4 = Line2B.Dot(n12) + c12;
    if ((near0(d1) && near0(d2)) || sameSide(d1, d2) || sameSide(d3, d4))
        return false;
    outIP.z = (n34.x * c12 - n12.x * c34) / (n34.z * n12.x - n12.z * n34.x);
    if (near0(n12.x))
        outIP.x = ((0.0f - c34) - outIP.z * n34.z) / n34.x;
    else
        outIP.x = ((0.0f - c12) - outIP.z * n12.z) / n12.x;
    return within(outIP.x, Line1A.x, Line1B.x) && within(outIP.z, Line1A.z, Line1B.z) &&
        within(outIP.x, Line2A.x, Line2B.x) && within(outIP.z, Line2A.z, Line2B.z);
}

bool RectangleOverlap(ZeroVector3 &tl1, ZeroVector3 &br1, ZeroVector3 &tl2, ZeroVector3 &br2,
        ZeroVector3 &overlapTL, ZeroVector3 &overlapBR) {
    if (br2.x < tl1.x || br1.x < tl2.x || br2.z < tl1.z || br1.z < tl2.z) {
        overlapTL = overlapBR = ZeroVector3();
        return false;
    }
    overlapTL = ZeroVector3(tl1.x > tl2.x ? tl1.x : tl2.x, 0.0f, tl1.z > tl2.z ? tl1.z : tl2.z);
    overlapBR = ZeroVector3(br1.x < br2.x ? br1.x : br2.x, 0.0f, br1.z < br2.z ? br1.z : br2.z);
    return true;
}

bool WorldToScreen(ZeroCamera *pCamera, ZeroVector3 &point, ZeroVector3 &outPoint) {
    UNPORTED_RETURN("WorldToScreen", bool);  // no caller in the original
}

}  // namespace fswth
