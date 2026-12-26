#include "fswth/camera/CameraFlyby.h"

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/local_players.h"
#include "fswth/utility/Utility.h"

namespace fswth {

static bool GetUnitXZ(const ZeroVector3 &Src, ZeroVector3 &Dest) {
    Dest.Set(Src.x, 0.0f, Src.z);
    const float length = Dest.GetLengthXZ();
    if (length < 1e-06f) {
        Dest.Set(0.0f, 0.0f, 0.0f);
        return false;
    }
    Dest *= 1.0f / length;
    return true;
}

void CameraFlyby::Update(float dt) {
    static local_players::PerPlayer<float> holdoverDT;
    if (!_bProcessUpdates)
        return;
    float left = CameraMisc::s_Timescale * dt + *holdoverDT;
    while (left > 0.001f) {
        const float step = left < 0.01f ? left : 0.01f;
        left -= step;
        UpdateStep(step);
    }
    *holdoverDT = left;
}

void CameraFlyby::BeginFlyby(Camera *pInitialCamera, Camera *pFinalCamera, ZeroObject *pLookatObject,
        CameraStackIndex StackIndex, CameraFlyby::TFlyby Flyby) {
    if (!pInitialCamera || !pFinalCamera) {
        StopFlyby();
        return;
    }
    Clear();
    _bProcessUpdates = true;
    _StackIndex = StackIndex;
    _pDestinationCamera = pFinalCamera;
    _pLookatObject = pLookatObject;
    pInitialCamera->GetAfterEffectsMatrix(_WorldMat);
    ZeroVector3 posit = _WorldMat.posit___;
    CameraMisc::ProvideClearance(posit + ZeroVector3(_WorldMat.front___) * 0.25f, posit, 0.25f, posit);
    _WorldMat.posit___ = ZeroVector4(posit, _WorldMat.posit___.w);
    _Zoom = pInitialCamera->_Zoom;
    if (Flyby == CUT) {
        CutToDestination();
        return;
    }
    _Physics.SetWorldMatrix(pInitialCamera->_WorldMat);
    g_CameraManager->SetCamera(_StackIndex, g_CameraManager->GetCameraID(this));
    switch (Flyby) {
    case IMMEDIATE_FLYBY:
        _State = CAMERA_FLYBY_STATE_FLYBY;
        break;
    case SLIDE_FLYBY:
        _State = CAMERA_FLYBY_STATE_SLIDE;
        _pLookatObject = nullptr;
        break;
    case REVERSE_FLBY:
        _Physics._LookatPos = ZeroVector3(pInitialCamera->_WorldMat.posit___) +
                ZeroVector3(pInitialCamera->_WorldMat.front___) * g_CameraTune._DefaultRadius;
        _State = CAMERA_FLYBY_STATE_REVERSE_FLYBY;
        break;
    case TURN_THEN_CUT:
        _State = CAMERA_FLYBY_STATE_PRE_ALIGN_FOR_CUT;
        break;
    default:
        _State = CAMERA_FLYBY_STATE_PRE_ALIGN;
        break;
    }
}

void CameraFlyby::UpdateStep(float dt) {
    if (!_pDestinationCamera || dt < 1e-06f)
        return;
    _Zoom += (1.0f - _Zoom) * std::min(g_CameraTune._FlybyZoomFactor * dt, 1.0f);
    switch (_State) {
    case CAMERA_FLYBY_STATE_PRE_ALIGN:
        UpdatePanTowards(dt);
        break;
    case CAMERA_FLYBY_STATE_PRE_ALIGN_FOR_CUT:
        UpdatePanTowardsForCut(dt);
        break;
    case CAMERA_FLYBY_STATE_FLYBY:
        UpdateNormalFlyby(dt);
        break;
    case CAMERA_FLYBY_STATE_REVERSE_FLYBY:
        UpdateFlyReverse(dt);
        break;
    case CAMERA_FLYBY_STATE_REVERSE_REALIGN:
        UpdateReverseRealign(dt);
        break;
    case CAMERA_FLYBY_STATE_SLIDE:
        UpdateSlide(dt);
        break;
    default:
        break;
    }
    if (_bInterpolating && g_CameraManager->_CameraInterpolate.IsInterpolationComplete())
        CutToDestination();
}

bool CameraFlyby::ShouldBeginInterpolation() {
    if (_bInterpolating)
        return false;
    const ZeroVector3 way = ZeroVector3(_pDestinationCamera->_WorldMat.posit___) - _Physics.GetCurrPos();
    return way.GetLengthSq() < g_CameraTune._FlybyInterpDist * g_CameraTune._FlybyInterpDist;
}

void CameraFlyby::BeginInterpolation() {
    if (_bInterpolating)
        return;
    g_CameraManager->_CameraInterpolate.BeginInterpolation(this, _pDestinationCamera, g_CameraTune._FlybyInterpTime,
            true);
    g_CameraManager->SetCamera(_StackIndex, CAMERA_ID_INTERPOLATE);
    _bInterpolating = true;
}

void CameraFlyby::CutToDestination() {
    g_CameraManager->SetCamera(_StackIndex, CAMERA_ID_NONE);
    StopFlyby();
}

void CameraFlyby::AvoidWallsDuringPan() {
    const ZeroVector3 front = ZeroVector3(_WorldMat.front___) * 0.25f;
    const ZeroVector3 right = ZeroVector3(_WorldMat.right___) * 0.25f;
    ZeroVector3 posit = _Physics.GetCurrPos();
    ProvideClearance(posit, posit + front, posit);
    ProvideClearance(posit, posit - front, posit);
    _Physics.SetPos(posit);
    const bool bRight = ProvideClearance(posit, posit + right, posit);
    const bool bLeft = ProvideClearance(posit, posit - right, posit);
    // walls on both sides: it stays between them
    if (bRight != bLeft)
        _Physics.SetPos(posit);
}

bool CameraFlyby::ProvideClearance(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &PointToClear) {
    CHavokUtils::CCastResult result(3);
    if (!CHavokUtils::CastRay(p0, p1, result, HK_LAYER_RAYCAST_CAMERA, 0))
        return false;
    // PointToClear may be p0
    PointToClear = p0 - p1 + result._kPoint;
    return true;
}

void CameraFlyby::Clear() {
    ClearBaseClass();
    _pLookatObject = nullptr;
    _pDestinationCamera = nullptr;
    _State = CAMERA_FLYBY_STATE_NONE;
    _StackIndex = CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION;
    _bInterpolating = false;
}

void CameraFlyby::UpdateMotion(float dt, bool bSkipLookat) {
    const ZeroMatrix &destination = _pDestinationCamera->_WorldMat;
    if (_pLookatObject && !bSkipLookat)
        _Physics._LookatPos = _pLookatObject->_WorldMtx.posit___;
    else
        _Physics._LookatPos = ZeroVector3(destination.posit___) + ZeroVector3(_WorldMat.front___) * 1000.0f;
    float pan;
    CameraMisc::CalcAnglesFromVector(destination.front___, pan, _Physics._TiltController._Target);
    _Physics.Update(dt, bSkipLookat);
    _WorldMat = _Physics._Mat;
}

void CameraFlyby::UpdateNormalFlyby(float dt) {
    _Physics._TargetPos = _pDestinationCamera->_WorldMat.posit___;
    UpdateMotion(dt, false);
    if (IsTargetObscured(g_CameraTune._FlybyCutDist))
        CutPastObstruction();
    if (ShouldBeginInterpolation())
        BeginInterpolation();
}

void CameraFlyby::UpdatePanTowards(float dt) {
    UpdateMotion(dt, false);
    AvoidWallsDuringPan();
    if (Zero_abs(SubtractAngles(_Physics.GetCurrPan(), _Physics.GetPanTarget())) < 0.06f)
        _State = CAMERA_FLYBY_STATE_FLYBY;
}

void CameraFlyby::UpdatePanTowardsForCut(float dt) {
    UpdateMotion(dt, false);
    AvoidWallsDuringPan();
    if (Zero_abs(SubtractAngles(_Physics.GetCurrPan(), _Physics.GetPanTarget())) < 0.06f)
        CutToDestination();
}

void CameraFlyby::UpdateFlyReverse(float dt) {
    _Physics._TargetPos = _pDestinationCamera->_WorldMat.posit___;
    _Physics.Update(dt, false);
    _WorldMat = _Physics._Mat;
    if (IsTargetObscured(1.0f))
        CutPastObstruction();
    const ZeroVector3 way = ZeroVector3(_pDestinationCamera->_WorldMat.posit___) - _Physics.GetCurrPos();
    if (way.GetLengthSq() < 0.25f) {
        _State = CAMERA_FLYBY_STATE_REVERSE_REALIGN;
        BeginInterpolation();
    }
}

void CameraFlyby::UpdateReverseRealign(float dt) {
    _Physics._TargetPos = _pDestinationCamera->_WorldMat.posit___;
    UpdateMotion(dt, false);
}

void CameraFlyby::UpdateSlide(float dt) {
    _Physics._TargetPos = _pDestinationCamera->_WorldMat.posit___;
    UpdateMotion(dt, false);
    if (IsTargetObscured(g_CameraTune._FlybyCutDist) && CutPastObstruction()) {
        _State = CAMERA_FLYBY_STATE_FLYBY;
        return;
    }
    if (ShouldBeginInterpolation())
        BeginInterpolation();
}

CameraFlyby::TSector CameraFlyby::CalcSector(const ZeroVector3 &Startpoint, const ZeroVector3 &FrontVec,
        const ZeroVector3 &Endpoint) {
    ZeroVector3 way, front;
    if (!GetUnitXZ(Endpoint - Startpoint, way) || !GetUnitXZ(FrontVec, front))
        return FRONT;
    const float dot = way.Dot(front);
    if (dot > g_CameraTune._FrontSector)
        return FRONT;
    if (dot < g_CameraTune._RearSector)
        return REAR;
    if (way.z * front.x - way.x * front.z > 0.0f)
        return dot > g_CameraTune._SideSector ? RIGHT_SIDE : RIGHT_REAR;
    return dot > g_CameraTune._SideSector ? LEFT_SIDE : LEFT_REAR;
}

CameraFlyby::TTurn CameraFlyby::CalcTurn(const ZeroVector3 &StartFront, const ZeroVector3 &EndFront) {
    ZeroVector3 start, end;
    if (!GetUnitXZ(StartFront, start) || !GetUnitXZ(EndFront, end))
        return STRAIGHT;
    const float dot = end.Dot(start);
    if (dot > g_CameraTune._Straight)
        return STRAIGHT;
    if (dot < g_CameraTune._UTurn)
        return U_TURN;
    return end.z * start.x - end.x * start.z > 0.0f ? RIGHT_TURN : LEFT_TURN;
}

CameraFlyby::TFlyby CameraFlyby::RecommendFlyby(const ZeroMatrix &m0, const ZeroMatrix &m1, float VeryCloseRadius,
        float SectorRadius, float CutRadius) {
    static const CameraFlyby::TFlyby pickList[NUM_SECTORS][NUM_TURNS] = {
        {IMMEDIATE_FLYBY, IMMEDIATE_FLYBY, IMMEDIATE_FLYBY, IMMEDIATE_FLYBY},
        {SLIDE_FLYBY, IMMEDIATE_FLYBY, TURN_THEN_FLY, TURN_THEN_FLY},
        {SLIDE_FLYBY, TURN_THEN_FLY, TURN_THEN_FLY, REVERSE_FLBY},
        {SLIDE_FLYBY, REVERSE_FLBY, TURN_THEN_FLY, REVERSE_FLBY},
        {SLIDE_FLYBY, REVERSE_FLBY, TURN_THEN_FLY, TURN_THEN_FLY},
        {SLIDE_FLYBY, TURN_THEN_FLY, TURN_THEN_FLY, IMMEDIATE_FLYBY}};
    static const bool bCheckLOS[NUM_SECTORS][NUM_TURNS] = {{false, false, false, false}, {true, true, false, true},
        {true, false, false, true}, {true, false, false, false}, {true, true, false, false}, {true, true, false, true}};

    const float distance = (ZeroVector3(m1.posit___) - ZeroVector3(m0.posit___)).GetLengthXZ();
    if (distance < VeryCloseRadius)
        return IMMEDIATE_FLYBY;
    const TSector sector = CalcSector(m0.posit___, m0.front___, m1.posit___);
    if (distance > CutRadius)
        return sector == FRONT ? CUT : TURN_THEN_CUT;
    if (distance <= SectorRadius) {
        const TTurn turn = CalcTurn(m0.front___, m1.front___);
        CHavokUtils::CCastResult result(3);
        if (!bCheckLOS[sector][turn] ||
                !CHavokUtils::CastRay(m0.posit___, m1.posit___, result, HK_LAYER_RAYCAST_DEFAULT, 0))
            return pickList[sector][turn];
    }
    return sector == FRONT ? IMMEDIATE_FLYBY : TURN_THEN_FLY;
}

// Is something between the camera and its destination, no farther away than MaxDistToCheck?
bool CameraFlyby::IsTargetObscured(float MaxDistToCheck) {
    const ZeroVector3 from = _Physics.GetCurrPos();
    const ZeroVector3 way = ZeroVector3(_pDestinationCamera->_WorldMat.posit___) - from;
    if (way.GetLengthSq() < 1e-12f)
        return false;
    const ZeroVector3 to = way.GetLengthSq() >= MaxDistToCheck * MaxDistToCheck
            ? from + way.GetNormalize() * MaxDistToCheck : _Physics._TargetPos;
    CHavokUtils::CCastResult result(3);
    return CHavokUtils::CastRay(from, to, result, HK_LAYER_RAYCAST_DEFAULT, 0);
}

// To the far side of what is in the way, seen from the destination. A wall that is close behind the camera only stops it.
bool CameraFlyby::CutPastObstruction() {
    const ZeroVector3 posit = _Physics.GetCurrPos();
    ZeroVector3 hit, normal;
    if (!CameraMisc::TraceLine(_pDestinationCamera->_WorldMat.posit___, posit, &hit, &normal,
                CAMERA_TRACELINE_TYPE_INVISIBLE, false, false)) {
        _Physics._TargetPos = _pDestinationCamera->_WorldMat.posit___;
        _Physics.Cut();
        return false;
    }
    const ZeroVector3 clear = hit + normal * 0.1f;
    if ((hit - posit).GetLengthSq() < 1.0f && normal.Dot(_Physics._Mat.front___) > 0.1f) {
        _Physics.SetPos(clear);
        _Physics._Vel -= normal * normal.Dot(_Physics._Vel);
        return false;
    }
    _Physics._TargetPos = clear;
    _Physics.Cut();
    return true;
}

void CameraFlyby::StopFlyby() {
    _pDestinationCamera = nullptr;
    _State = CAMERA_FLYBY_STATE_NONE;
    _bProcessUpdates = false;
}

void CameraFlyby::SetLookatObject(ZeroObject *value) {
    _pLookatObject = value;  // inlined
}

ZeroObject *CameraFlyby::GetLookatObject() const {
    return _pLookatObject;  // inlined
}

Camera *CameraFlyby::GetDestinationCamera() const {
    return _pDestinationCamera;
}

void CameraFlyby::UpdateTeamState(float) {}  // declared only: the original has no code for it

CameraFlyby::CameraFlyby() {
    Clear();
}

CameraFlyby::~CameraFlyby() {}

bool CameraFlyby::IsFlybyInProgress() const {
    return _bProcessUpdates && _pDestinationCamera && _State != CAMERA_FLYBY_STATE_NONE;
}

}  // namespace fswth
