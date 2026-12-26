#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace CameraMisc {

void CalcAnglesFromVector(const ZeroVector3 &v, float &outPan, float &outTilt);
ZeroVector3 CalcFrontVec(float Pan, float Tilt);
void CalcAnglesFromLookat(const ZeroVector3 &Center, const ZeroVector3 &Lookat, float &outPan, float &outTilt);
void CalcOrient(float Pan, float Tilt, ZeroMatrix &OutMat);
void CalcOrientFromLookat(const ZeroVector3 &Pos, const ZeroVector3 &Lookat, ZeroMatrix &outMat);
void CalcMat(const ZeroVector3 &Pos, const ZeroVector3 &Lookat, ZeroMatrix &outMat);
void RenormAng(float &x);
void DrawPyramid(ZeroCamera *pCam, const ZeroMatrix &CamMat);
void BlendMatrices(const ZeroMatrix &m0, const ZeroMatrix &m1, float t, ZeroMatrix &outMat);
float DetermineCollisionRadius(const ZeroVector3 &Center, const ZeroVector3 &Dir, float Radius, float Buffer,
        int RaysPerSide, float RayAngle, float RayFactor, float *poutCenterlineRadius);
bool TraceLine(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 *pPos, ZeroVector3 *pNormal,
        CameraTracelineType TraceType, bool bTestSmoke, bool bCamera);
bool ProvideClearance(const ZeroVector3 &p0, const ZeroVector3 &p1, float Clearance, ZeroVector3 &outPoint);
extern float s_Timescale;
// The part of a stick's or trigger's way outside the dead zone, 0 to 1 with the sign; the original has it written out
// at every place.
inline float OutsideDeadZone(float x) {
    return (x < 0.0f ? 0.0f - x : x) <= 0.5f ? 0.0f : (x - (x < 0.0f ? -1.0f : 1.0f) * 0.5f) * 2.0f;
}

}  // namespace CameraMisc

enum CameraTracelineType : int {
    CAMERA_TRACELINE_TYPE_INVISIBLE, CAMERA_TRACELINE_TYPE_COLLISION, CAMERA_TRACELINE_TYPE_AUTOLOOK,
    CAMERA_TRACELINE_TYPE_VISIBILITY_CHECK, CAMERA_TRACELINE_TYPE_WALL_AVOIDANCE, CAMERA_TRACELINE_TYPE_COUNT,
};

unsigned int CamHashCalc(unsigned int *pData, unsigned int SizeBytes);

// How the current player's camera goes with the stick: 2 tilt and 8 pan the other way round, 4 the free camera's tilt.
// (The original asks a variable that nothing in it sets; its profiles have the two choices, its menus do not.)
int GetCamFlags();
float GetLookSpeed();  // of the stick, 1 as the original

}  // namespace fswth
