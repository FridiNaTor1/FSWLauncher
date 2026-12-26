#include "fswth/ai/AIDebug.h"

#include "fswth/debug/DebugDraw.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

// The AI's drawing for debugging: every figure ends as lines of Debug::Line. planeModifier moves a figure out of its
// plane, upwards for the lying ones. No code of the original calls them any more. They are here for the debug menu
// and own scripts.

namespace {

constexpr float ARC_STEP = 0.52359879f;  // 30 degrees
constexpr float HALF_TURN = 3.1415927f;
constexpr float VIEWPORT_EDGE_TOLERANCE = 0.01f;

}  // namespace

void AIDebugDrawPolygon(ZeroCamera *pCamera, const ZeroColor &colour, ZeroVector3 *pVertexList, uint32_t vertexCt,
        bool bPleaseClose) {
    ZeroVector3 *pVertex = pVertexList, *pLast = pVertexList + vertexCt - 1;
    for (; pVertex < pLast; ++pVertex)
        Debug::Line(pVertex[0], pVertex[1], colour, false);
    if (bPleaseClose)
        Debug::Line(*pVertex, *pVertexList, colour, false);
}

// Lies flat on the ground
void AIDebugDrawCircle(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius,
        float planeModifier) {
    ZeroVector3 points[13];
    for (int i = 0; i < 12; ++i) {
        const float angle = static_cast<float>(i) * ARC_STEP;
        points[i] = ZeroVector3(Zero_cos(angle) * radius + center.x, center.y + planeModifier,
                Zero_sin(angle) * radius + center.z);
    }
    points[12] = points[0];
    AIDebugDrawPolygon(pCamera, colour, points, 13, false);
}

void AIDebugDrawAABox(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3 extent1, ZeroVector3 extent2) {
    const ZeroVector3 &a = extent1, &b = extent2;
    // Once around at the height of a, up, once around at the height of b; then the three upright edges left
    ZeroVector3 points[10] = {{b.x, a.y, a.z}, {a.x, a.y, a.z}, {a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, a.y, a.z},
            {b.x, b.y, a.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}, {a.x, b.y, a.z}, {b.x, b.y, a.z}};
    AIDebugDrawPolygon(pCamera, colour, points, 10, true);
    points[0] = ZeroVector3(a.x, a.y, a.z);
    points[1] = ZeroVector3(a.x, b.y, a.z);
    AIDebugDrawPolygon(pCamera, colour, points, 2, false);
    points[0] = ZeroVector3(a.x, a.y, b.z);
    points[1] = ZeroVector3(a.x, b.y, b.z);
    AIDebugDrawPolygon(pCamera, colour, points, 2, false);
    points[0] = ZeroVector3(b.x, a.y, b.z);
    points[1] = ZeroVector3(b.x, b.y, b.z);
    AIDebugDrawPolygon(pCamera, colour, points, 2, false);
}

// Lies flat, half of sweepAngle to each side of alignment
void AIDebugDrawArc(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3 alignment, ZeroVector3 origin, float radius,
        float sweepAngle, float planeModifier) {
    alignment.Normalize();
    alignment = ZeroVector3(alignment.x * radius, alignment.y * radius, alignment.z * radius);
    const float step = sweepAngle * (1.0f / 6.0f);
    ZeroVector3 points[7];
    for (int i = -3; i <= 3; ++i) {
        const float angle = static_cast<float>(i) * step, s = Zero_sin(angle), c = Zero_cos(angle);
        points[i + 3] = ZeroVector3(s * alignment.z + c * alignment.x + origin.x,
                alignment.y + origin.y + planeModifier, c * alignment.z - s * alignment.x + origin.z);
    }
    AIDebugDrawPolygon(pCamera, colour, points, 7, false);
}

// The outline of everything that is not further than radius from the line a to b
void AIDebugDrawHotDog(ZeroCamera *pCamera, ZeroColor &colour, ZeroVector3 &a, ZeroVector3 &b, float radius,
        float planeModifier) {
    const ZeroVector3 ab = Normalize(b - a), ba = Normalize(a - b);
    AIDebugDrawArc(pCamera, colour, ba, a, radius, HALF_TURN, planeModifier);
    AIDebugDrawArc(pCamera, colour, ab, b, radius, HALF_TURN, planeModifier);
    const ZeroVector3 tangent(-ab.z * radius, 0.0f, ab.x * radius);
    ZeroVector3 t1 = a + tangent, t2 = b + tangent;
    t1.y += planeModifier;
    t2.y += planeModifier;
    Debug::Line(t1, t2, colour, false);
    t1 = a - tangent;
    t2 = b - tangent;
    t1.y += planeModifier;
    t2.y += planeModifier;
    Debug::Line(t1, t2, colour, false);
}

// Stands upright, across z
void AIDebugDrawRing(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius,
        float planeModifier) {
    ZeroVector3 points[13];
    for (int i = 0; i < 12; ++i) {
        const float angle = static_cast<float>(i) * ARC_STEP;
        points[i] = ZeroVector3(Zero_cos(angle) * radius + center.x, Zero_sin(angle) * radius + center.y,
                center.z + planeModifier);
    }
    points[12] = points[0];
    AIDebugDrawPolygon(pCamera, colour, points, 13, false);
}

// Only the two great circles: the original's loop over parallel slices runs once, for the slice in the middle
void AIDebugDrawSphere(ZeroCamera *pCamera, const ZeroColor &colour, const ZeroVector3 &center, float radius) {
    AIDebugDrawCircle(pCamera, colour, center, radius, 0.0f);
    AIDebugDrawRing(pCamera, colour, center, radius, 0.0f);
}

// False for a point behind the camera
bool AIDebugDrawWorldToScreen(ZeroCamera *pCamera, ZeroVector3 &point, ZeroVector3 &outPoint) {
    const ZeroMatrix &proj = pCamera->GetProjMatrix(), &world = pCamera->_WorldMtx;
    const ZeroVector3 d(point.x - world.posit___.x, point.y - world.posit___.y, point.z - world.posit___.z);
    const float depth = d.x * world.front___.x + d.y * world.front___.y + d.z * world.front___.z;
    const float up = d.x * world.up___.x + d.y * world.up___.y + d.z * world.up___.z;
    const float right = d.x * world.right___.x + d.y * world.right___.y + d.z * world.right___.z;
    if (depth < VIEWPORT_EDGE_TOLERANCE)
        return false;
    const ZeroRect &pane = pCamera->viewport.pane;
    const float inverse = 1.0f / depth;
    outPoint.x = static_cast<float>(pane.x1 - pane.x0 + 1) * (proj.right___.x * inverse * right + 1.0f) * 0.5f;
    outPoint.y = (0.5f - proj.up___.y * inverse * up * 0.5f) * static_cast<float>(pane.y1 - pane.y0 + 1);
    outPoint.z = 0.0f;
    return true;
}

}  // namespace fswth
