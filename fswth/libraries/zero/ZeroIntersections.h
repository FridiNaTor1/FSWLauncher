#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct RayStruct {
    RayStruct(const ZeroVector3 &p0, const ZeroVector3 &p1);
    bool PlaneClip(const ZeroVector3 &normal, const ZeroVector3 &origin, float &t0, float &t1);
    void PlaneClipPerimeter(const ZeroVector3 &normal, const ZeroVector3 &origin, float &t0, float &t1);

    ZeroVector3 l0;
    ZeroVector3 l1;
    ZeroVector3 l1l0;
};

bool ZeroLinesIntersect(const ZeroVector3 &p0, const ZeroVector3 &p1, float &t, const ZeroVector3 &q0,
        const ZeroVector3 &q1, float &s, float distToEdgeTolerance);
bool ZeroPointToPolygonDistance(const ZeroVector3 &p, const int *index, int indexCount, const float *vertex,
        int strideInBytes, float bailDistance, ZeroVector3 &out);
void ZeroPointRayDistance(const ZeroVector3 &p, const ZeroVector3 &l0, const ZeroVector3 &l1, ZeroVector3 &pointp0p1);
void ZeroRayRayDistance(const ZeroVector3 &p0, const ZeroVector3 &p1, const ZeroVector3 &q0, const ZeroVector3 &q1,
        ZeroVector3 &pointp0p1, ZeroVector3 &pointq0q1);
bool ZeroRayPolygonDistance(const ZeroVector3 &r0, const ZeroVector3 &r1, const int *index, int indexCount,
        const float *vertex, int strideInBytes, ZeroVector3 &pointInLine, ZeroVector3 &pointInPolygon);
bool ZeroRayPolygonIntersect(const ZeroVector3 &ray_p0, const ZeroVector3 &ray_p1, const int *index, int indexCount,
        const float *vertex, int strideInBytes, float &tout, ZeroVector3 &unNormalizedNormal);
bool ZeroRayPolygonIntersectValidateTwins(const ZeroVector3 &ray_p0, const ZeroVector3 &ray_p1, const int *index,
        int indexCount, const float *vertex, int strideInBytes, float &tout, ZeroVector3 &unNormalizedNormal,
        IntersectionPolygon *pTestPoly);
bool ValidToRayTest(IntersectionPolygon *pTestPoly, IntersectionPolygon *pCurrPoly, ZeroVector3, ZeroVector3,
        ZeroVector3);
bool IntersectionPolysEqual(IntersectionPolygon *pTestPoly, IntersectionPolygon *pCurrPoly);

extern ZeroAABB *g_pCurrentZeroAABB;

}  // namespace fswth
