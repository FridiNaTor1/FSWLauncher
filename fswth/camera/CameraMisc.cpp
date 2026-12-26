#include "fswth/camera/CameraMisc.h"

#include "fswth/debug/DebugDraw.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth {

float CameraMisc::s_Timescale = 1.0f;
int GetCamFlags() {
    const CControllerOptions &options = CUIControllerSettings::Get()._controllerOptions;
    return (options._bInvertCameraVertical ? 2 | 4 : 0) | (options._bInvertCameraHorizontal ? 8 : 0);
}

float GetLookSpeed() {
    return static_cast<float>(CUIControllerSettings::Get()._lookSpeed) * 0.01f;
}

unsigned int CamHashCalc(unsigned int *pData, unsigned int SizeBytes) {
    unsigned int hash = 0;
    for (unsigned int i = 0; i < SizeBytes >> 2; i++)
        hash ^= pData[i];
    return hash;
}

void CameraMisc::CalcAnglesFromVector(const ZeroVector3 &v, float &outPan, float &outTilt) {
    outPan = Zero_atan2(v.z, v.x);
    outTilt = Zero_atan2(v.y, v.GetLengthXZ());
}

ZeroVector3 CameraMisc::CalcFrontVec(float Pan, float Tilt) {
    return ZeroVector3(Zero_cos(Pan) * Zero_cos(Tilt), Zero_sin(Tilt), Zero_sin(Pan) * Zero_cos(Tilt)).Normalize();
}

void CameraMisc::CalcAnglesFromLookat(const ZeroVector3 &Center, const ZeroVector3 &Lookat, float &outPan,
        float &outTilt) {
    CalcAnglesFromVector(Lookat - Center, outPan, outTilt);
}

// The position stays as it is
void CameraMisc::CalcOrient(float Pan, float Tilt, ZeroMatrix &OutMat) {
    const ZeroVector3 front = CalcFrontVec(Pan, Tilt);
    const ZeroVector3 right = front.Cross(ZeroVector3(0.0f, 1.0f, 0.0f)).Normalize();
    const ZeroVector3 up = right.Cross(front).Normalize();
    OutMat.front___ = ZeroVector4(front, 0.0f);
    OutMat.right___ = ZeroVector4(right, 0.0f);
    OutMat.up___ = ZeroVector4(up, 0.0f);
}

void CameraMisc::CalcOrientFromLookat(const ZeroVector3 &Pos, const ZeroVector3 &Lookat, ZeroMatrix &outMat) {
    ZeroVector3 front = Lookat - Pos;
    outMat.front___ = ZeroVector4(front, 1.0f);
    if (front.GetLengthSq() < 1e-12f)
        return;
    front.Normalize();
    outMat.front___ = ZeroVector4(front, 0.0f);
    ZeroVector3 right = front.Cross(ZeroVector3(0.0f, 1.0f, 0.0f));
    outMat.right___ = ZeroVector4(right, 1.0f);
    if (right.GetLengthSq() < 1e-12f)
        return;
    right.Normalize();
    outMat.right___ = ZeroVector4(right, 0.0f);
    outMat.up___ = ZeroVector4(right.Cross(front).Normalize(), 0.0f);
}

void CameraMisc::CalcMat(const ZeroVector3 &Pos, const ZeroVector3 &Lookat, ZeroMatrix &outMat) {
    CalcOrientFromLookat(Pos, Lookat, outMat);
    outMat.posit___ = ZeroVector4(Pos, 1.0f);
}

// To -PI..PI
void CameraMisc::RenormAng(float &x) {
    if (x > PI)
        x = fsw::scene::det::Fmod(x + PI, PI2) - PI;
    else if (x < -PI)
        x = fsw::scene::det::Fmod(x - PI, PI2) + PI;
}

void CameraMisc::DrawPyramid(ZeroCamera *pCam, const ZeroMatrix &CamMat) {
    if (!pCam)
        return;
    const ZeroVector3 posit = CamMat.posit___;
    ZeroVector3 corners[4];
    for (int up = -1, i = 0; up < 2; up += 2) {
        for (int right = -1; right < 2; right += 2, i++) {
            corners[i] = posit + ZeroVector3(CamMat.front___) * 0.5f + ZeroVector3(CamMat.up___) * (up * 0.25f) +
                    ZeroVector3(CamMat.right___) * (right * 0.25f);
        }
    }
    const ZeroColor white(0xffffffff);
    for (const ZeroVector3 &corner : corners)
        Debug::Line(posit, corner, white, false);
    Debug::Line(corners[0], corners[1], white, false);
    Debug::Line(corners[1], corners[3], white, false);
    Debug::Line(corners[3], corners[2], white, false);
    Debug::Line(corners[2], corners[0], white, false);
}

void CameraMisc::BlendMatrices(const ZeroMatrix &m0, const ZeroMatrix &m1, float t, ZeroMatrix &outMat) {
    if (t <= 1e-06f) {
        outMat = m0;
    } else if (t >= 0.999999f) {
        outMat = m1;
    } else {
        const ZeroQuaternion rotation = Interpolate(ZeroQuaternion(m0), ZeroQuaternion(m1), t).GetNormalize();
        const float s = 1.0f - t;
        outMat = ZeroMatrix(rotation, ZeroVector4(m0.posit___.x * s + m1.posit___.x * t,
                m0.posit___.y * s + m1.posit___.y * t, m0.posit___.z * s + m1.posit___.z * t, 1.0f));
    }
}

// How far the camera can stand from Center: rays to both sides count less the farther they are turned away
float CameraMisc::DetermineCollisionRadius(const ZeroVector3 &Center, const ZeroVector3 &Dir, float Radius,
        float Buffer, int RaysPerSide, float RayAngle, float RayFactor, float *poutCenterlineRadius) {
    const float length = Radius + Buffer;
    float radius = length;
    if (poutCenterlineRadius)
        *poutCenterlineRadius = length;
    const ZeroVector3 ray = Dir.GetNormalize() * length;
    CHavokUtils::CCastResult result(3);
    if (CHavokUtils::CastRay(Center, Center + ray, result, HK_LAYER_RAYCAST_CAMERA, 0)) {
        const float hit = length - (length - (result._kPoint - Center).GetLength()) - Buffer;
        if (hit < length)
            radius = hit;
        if (poutCenterlineRadius)
            *poutCenterlineRadius = hit;
    }
    for (const float angle : {0.0f - RayAngle, RayAngle}) {
        const ZeroMatrix turn = YawMatrix(angle);
        ZeroVector3 side = ray;
        float factor = 1.0f;
        for (int i = 0; i < RaysPerSide; i++) {
            side = turn.RotateVector(side);
            if (CHavokUtils::CastRay(Center, Center + side, result, HK_LAYER_RAYCAST_CAMERA, 0)) {
                const float hit = length - (length - (result._kPoint - Center).GetLength()) * factor - Buffer;
                if (hit < radius)
                    radius = hit;
            }
            factor *= RayFactor;
        }
    }
    return radius;
}

bool CameraMisc::TraceLine(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 *pPos, ZeroVector3 *pNormal,
        CameraTracelineType TraceType, bool bTestSmoke, bool bCamera) {
    ZeroVector3 point, normal;
    if (!CPhysicsManager::Get().TraceLine(p0, p1, &point, &normal, bTestSmoke, bCamera))
        return false;
    if (pPos)
        *pPos = point;
    if (pNormal)
        *pNormal = normal;
    return true;
}

bool CameraMisc::ProvideClearance(const ZeroVector3 &p0, const ZeroVector3 &p1, float Clearance,
        ZeroVector3 &outPoint) {
    // outPoint may be p0 or p1
    const ZeroVector3 from = p0, to = p1, room = (to - from).GetNormalize() * Clearance;
    outPoint = to;
    CHavokUtils::CCastResult result(3);
    if (!CHavokUtils::CastRay(from, to + room, result, HK_LAYER_RAYCAST_CAMERA, 0))
        return false;
    outPoint = result._kPoint - room;
    return true;
}

}  // namespace fswth
