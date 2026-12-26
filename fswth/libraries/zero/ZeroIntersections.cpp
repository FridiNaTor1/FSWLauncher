#include "fswth/libraries/zero/ZeroIntersections.h"

#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static const float MODELER_EDGE_PADDING = 1.05f;
ZeroAABB *g_pCurrentZeroAABB;

RayStruct::RayStruct(const ZeroVector3 &p0, const ZeroVector3 &p1) {
    l0 = p0;
    l1 = p1;
    l1l0 = p1 - p0;
}

bool RayStruct::PlaneClip(const ZeroVector3 &normal, const ZeroVector3 &origin, float &t0, float &t1) {
    // l1l0 is scaled in place, as in the original
    const float d0 = normal.Dot(l1l0.Scale(t0) + l0 - origin);
    const float d1 = normal.Dot(l1l0.Scale(t1) + l0 - origin);
    if (d0 < 0.0f && d1 < 0.0f)
        return false;
    if (d0 < 0.0f && d1 >= 0.0f)
        t0 = normal.Dot(origin - l0) / l1l0.Dot(normal);
    else if (d0 >= 0.0f && d1 < 0.0f)
        t1 = normal.Dot(origin - l0) / l1l0.Dot(normal);
    return t0 < t1 - 0.0001f;
}

void RayStruct::PlaneClipPerimeter(const ZeroVector3 &normal, const ZeroVector3 &origin, float &t0, float &t1) {
    const float d0 = normal.Dot(l1l0.Scale(t0) + l0 - origin);
    const float d1 = normal.Dot(l1l0.Scale(t1) + l0 - origin);
    if (d0 > 0.0f && d1 > 0.0f) {
        t0 = 1.0f;
        t1 = 0.0f;
    } else if (d0 >= 0.0f && d1 < 0.0f) {
        t0 = normal.Dot(origin - l0) / l1l0.Dot(normal);
    } else if (d0 < 0.0f && d1 >= 0.0f) {
        t1 = normal.Dot(origin - l0) / l1l0.Dot(normal);
    }
}

bool ZeroLinesIntersect(const ZeroVector3 &p0, const ZeroVector3 &p1, float &t, const ZeroVector3 &q0,
        const ZeroVector3 &q1, float &s, float distToEdgeTolerance) {
    const ZeroVector3 p01 = p1 - p0, q01 = q1 - q0;
    const ZeroVector3 n = q01.Cross(p01);
    const float lengthSq = n.GetLengthSq();
    if (lengthSq < 0.0001f)
        return false;
    const ZeroVector3 p0q0 = p0 - q0;
    const float inv = 1.0f / lengthSq;
    s = n.Dot(p0q0.Cross(p01)) * inv;
    if (s < distToEdgeTolerance || s > 1.0f - distToEdgeTolerance)
        return false;
    t = n.Dot(p0q0.Cross(q01)) * inv;
    return t <= 1.0f - distToEdgeTolerance && t >= distToEdgeTolerance;
}

bool ZeroPointToPolygonDistance(const ZeroVector3 &p, const int *index, int indexCount, const float *vertex,
        int strideInBytes, float bailDistance, ZeroVector3 &out) {
    UNPORTED_RETURN("ZeroPointToPolygonDistance", bool);  // no caller in the original
}

void ZeroPointRayDistance(const ZeroVector3 &p, const ZeroVector3 &l0, const ZeroVector3 &l1,
        ZeroVector3 &pointp0p1) {
    const ZeroVector3 l10 = l1 - l0, pl0 = p - l0;
    const float t = pl0.z * l10.z + pl0.y * l10.y + pl0.x * l10.x;
    if (t < 0.0f) {
        pointp0p1 = l0;
        return;
    }
    const float lengthSq = l10.z * l10.z + l10.y * l10.y + l10.x * l10.x;
    pointp0p1 = t > lengthSq ? l1 : l10 * (t / lengthSq) + l0;
}

void ZeroRayRayDistance(const ZeroVector3 &p0, const ZeroVector3 &p1, const ZeroVector3 &q0, const ZeroVector3 &q1,
        ZeroVector3 &pointp0p1, ZeroVector3 &pointq0q1) {
    const ZeroVector3 p10 = p1 - p0, q10 = q1 - q0, p0q0 = p0 - q0;
    const float a = p10.Dot(p10), b = q10.Dot(q10), c = 0.0f - p10.Dot(q10);
    const float d = 0.0f - p0q0.Dot(p10), e = p0q0.Dot(q10);
    const float det = b * a - c * c;
    if (Zero_abs(det) < 0.0001f) {
        pointp0p1 = p0;
        ZeroPointRayDistance(p0, q0, q1, pointq0q1);
        return;
    }
    const float inv = 1.0f / det;
    const float t = (d * b - e * c) * inv, s = (e * a - d * c) * inv;
    const bool pOut = t < 0.0f || t > 1.0f, qOut = s < 0.0f || s > 1.0f;
    const ZeroVector3 &p = t > 1.0f ? p1 : p0, &q = s > 1.0f ? q1 : q0;
    if (pOut && qOut) {
        // both nearest points lie past an end: the nearer of the two ends to the other line
        ZeroVector3 onQ, onP;
        ZeroPointRayDistance(p, q0, q1, onQ);
        ZeroPointRayDistance(q, p0, p1, onP);
        if ((q - onP).GetLengthSq() <= (p - onQ).GetLengthSq()) {
            pointp0p1 = onP;
            pointq0q1 = q;
        } else {
            pointp0p1 = p;
            pointq0q1 = onQ;
        }
    } else if (pOut) {
        pointp0p1 = p;
        ZeroPointRayDistance(p, q0, q1, pointq0q1);
    } else if (qOut) {
        ZeroPointRayDistance(q, p0, p1, pointp0p1);
        pointq0q1 = q;
    } else {
        pointp0p1 = p0 + p10 * t;
        pointq0q1 = q0 + q10 * s;
    }
}

bool ZeroRayPolygonDistance(const ZeroVector3 &r0, const ZeroVector3 &r1, const int *index, int indexCount,
        const float *vertex, int strideInBytes, ZeroVector3 &pointInLine, ZeroVector3 &pointInPolygon) {
    UNPORTED_RETURN("ZeroRayPolygonDistance", bool);  // no caller in the original
}

bool ZeroRayPolygonIntersect(const ZeroVector3 &ray_p0, const ZeroVector3 &ray_p1, const int *index, int indexCount,
        const float *vertex, int strideInBytes, float &tout, ZeroVector3 &unNormalizedNormal) {
    UNPORTED_RETURN("ZeroRayPolygonIntersect", bool);  // no game code asks for rays through meshes
}

bool ZeroRayPolygonIntersectValidateTwins(const ZeroVector3 &ray_p0, const ZeroVector3 &ray_p1, const int *index,
        int indexCount, const float *vertex, int strideInBytes, float &tout, ZeroVector3 &unNormalizedNormal,
        IntersectionPolygon *pTestPoly) {
    UNPORTED_RETURN("ZeroRayPolygonIntersectValidateTwins", bool);  // no caller in the original
}

bool ValidToRayTest(IntersectionPolygon *pTestPoly, IntersectionPolygon *pCurrPoly, ZeroVector3, ZeroVector3,
        ZeroVector3) {
    UNPORTED_RETURN("ValidToRayTest", bool);  // no caller in the original
}

bool IntersectionPolysEqual(IntersectionPolygon *pTestPoly, IntersectionPolygon *pCurrPoly) {
    UNPORTED_RETURN("IntersectionPolysEqual", bool);  // no caller in the original
}

}  // namespace fswth
