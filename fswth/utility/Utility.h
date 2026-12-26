#pragma once
#include "fswth/fwd.h"

namespace fswth {

float SubtractAngles(float x, float y);
bool endson(const char *str1, const char *str2);
float CCWVectorAngleDiff(ZeroVector3 &v1, ZeroVector3 &v2);
float CWVectorAngleDiff(ZeroVector3 &v1, ZeroVector3 &v2);
void AngleNormalize(float &angle);
float VectorAngle2D(const ZeroVector3 &v);
bool TestRayLine2D(ZeroVector3 &RayO, ZeroVector3 &RayD, ZeroVector3 &LineA, ZeroVector3 &LineB, float &outT);
bool Test_LineSegments2D(ZeroVector3 &Line1A, ZeroVector3 &Line1B, ZeroVector3 &Line2A, ZeroVector3 &Line2B,
        ZeroVector3 &outIP);
bool RectangleOverlap(ZeroVector3 &tl1, ZeroVector3 &br1, ZeroVector3 &tl2, ZeroVector3 &br2,
        ZeroVector3 &overlapTL, ZeroVector3 &overlapBR);
bool WorldToScreen(ZeroCamera *pCamera, ZeroVector3 &point, ZeroVector3 &outPoint);

}  // namespace fswth
