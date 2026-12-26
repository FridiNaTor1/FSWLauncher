#pragma once
#include "fswth/fwd.h"

namespace fswth {

void AIDebugDrawPolygon(ZeroCamera *pCamera, const ZeroColor &colour, ZeroVector3 *pVertexList, uint32_t vertexCt,
        bool bPleaseClose);
void AIDebugDrawCircle(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius,
        float planeModifier);
void AIDebugDrawAABox(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3, ZeroVector3);
void AIDebugDrawArc(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3, ZeroVector3, float, float, float);
void AIDebugDrawHotDog(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3 &a, ZeroVector3 &b, float radius,
        float planeModifier);
void AIDebugDrawRing(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius,
        float planeModifier);
void AIDebugDrawSphere(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius);
bool AIDebugDrawWorldToScreen(ZeroCamera *pCamera, ZeroVector3 &point, ZeroVector3 &outPoint);

}  // namespace fswth
