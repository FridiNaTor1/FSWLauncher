#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

// What the movement cursors of the men and of the vehicles have in common; the original has a copy in each of them.
namespace CursorUtil {

bool GetUnitXZ(const ZeroVector3 &Src, ZeroVector3 &Dest);
// Not farther from Reference than MaxDist, seen from above; LimitMe keeps its height
bool LimitDist(const ZeroVector3 &Reference, ZeroVector3 &LimitMe, float MaxDist);
bool LimitMinDist(const ZeroVector3 &Reference, ZeroVector3 &LimitMe, float MinDist);
// The faster the farther the cursor is from the camera
ZeroVector3 StickVelocity(const ZeroVector3 &Pos, const ZeroVector3 &CamPos, const ZeroVector3 &Right2D, float x, float y,
        float Scale);
// How far the cursor at Pos lies off the middle of the picture; turns the camera after it if bPush. -1, 0 or 1: off
// the screen on the left, on the screen, off it on the right; 2: it can't be told
int PushCamera(const ZeroVector3 &Pos, const ZeroVector3 &CamPos, const ZeroVector3 &Front2D, const ZeroVector3 &Right2D,
        float CamZoom, bool bPush, float dt);
// The point of the ground at Pos, looked for from Up above it to Down below it
bool FindGround(const ZeroVector3 &Pos, float Up, float Down, ZeroVector3 &outPos, ZeroVector3 &outNormal);
bool IsLineFree(const ZeroVector3 &From, const ZeroVector3 &To);
// Moves from Pos to EndPoint in steps, around walls
bool Walk(ZeroVector3 &Pos, CAICell *&pCell, ZeroVector3 &Normal, const ZeroVector3 &EndPoint, float Radius, float Step,
        bool bHideWeakCells);
// Rays from the cursor's middle to a piece of a circle above it
void SubmitStreak(const CUIAnimMesh &Mesh, ZeroColor color, ZeroMaterial *pMaterial);

}  // namespace CursorUtil

}  // namespace fswth
