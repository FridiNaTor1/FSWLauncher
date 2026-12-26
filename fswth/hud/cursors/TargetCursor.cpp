#include "fswth/hud/cursors/TargetCursor.h"

#include <algorithm>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

static const float MAX_DT = 0.1f;

void CTargetCursor::Clear() {
    _bHACKCameraAzimuthOnly = false;
    _bDebugDisplay = false;
    _Mat = GetIdentityMatrix();
    _TargetCursorType = HUD_TARGET_TEAM_POINT;
    _bActive = false;
    _State = HUD_TARGET_CURSOR_STATE_INACTIVE;
    _Alpha = 0.0f;
    _Azimuth = 0.0f;
    _Inclination = 0.0f;
    _Pos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _ReferencePos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _TeamTargetOffset = ZeroVector3(0.0f, 0.0f, 0.0f);
    _TimeError = 0.0f;
    _SpinAngle = 0.0f;
    _bZoom = false;
    _SideOffset = NO_SIDE_OFFSET;
    _TargetBoxInfo._ReferencePoint = ZeroVector3(0.0f, 0.0f, 0.0f);
    _TargetBoxInfo._Center = ZeroVector3(1.0f, 0.0f, 0.0f);
    _TargetBoxInfo._SoldierPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _TargetBoxInfo._CosOfAngle = 1.0f;
    _LaserTrail.Clear();
}

bool CTargetCursor::Setup() {
    return true;
}

void CTargetCursor::Cleanup() {
    Clear();
}

CTargetCursor &CTargetCursor::Get() {
    static local_players::PerPlayer<CTargetCursor> singleton;
    return *singleton;
}

void CTargetCursor::SetZoom(bool bZoom) {
    if (_bZoom == bZoom)
        return;
    _bZoom = bZoom;
    _LaserTrail._bBreak = true;
}

void CTargetCursor::GetTargetPos(ZeroVector3 &OutPos) {
    OutPos = _TargetBoxInfo._ReferencePoint + _TargetBoxInfo._Center * s_TargetDist;
}

void CTargetCursor::GetTargetBoxInfo(CTargetBoxInfo &OutInfo) {
    OutInfo = _TargetBoxInfo;
}

void CTargetCursor::SetActiveState(bool bActive) {
    if (bActive && CHUDCmd::Get().IsBusyIndicatorShowing()) {
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    if (_bActive == bActive)
        return;
    _bActive = bActive;
    if (!bActive) {
        _State = HUD_TARGET_CURSOR_STATE_INACTIVE;
        return;
    }
    _TargetCursorType = HUD_TARGET_TEAM_POINT;
    _State = HUD_TARGET_CURSOR_STATE_FREE;
    DetermineSideOffset();
    UpdateMat();
    UpdateTargetBoxInfo();
    _LaserTrail.Reset();
}

void CTargetCursor::Submit(ZeroCamera *pCam) {
    _LaserTrail.Submit(pCam);
}

// While it is free the cursor starts at the camera and keeps its distance to the point it refers to.
void CTargetCursor::SetPos(const ZeroVector3 &Pos) {
    _ReferencePos = Pos;
    if (_State == HUD_TARGET_CURSOR_STATE_FREE || _State == HUD_TARGET_CURSOR_STATE_INACTIVE)
        _TeamTargetOffset = ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___) - Pos;
    _Pos = Pos + _TeamTargetOffset;
}

void CTargetCursor::UpdateTargetBoxInfo() {
    _TargetBoxInfo._ReferencePoint = ZeroVector3(_Mat.posit___);
    _TargetBoxInfo._Center = ZeroVector3(_Mat.front___);
    const float width = GetConeWidth();
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr)
        _TargetBoxInfo._SoldierPos = pAISoldier->GetWorldPos();
    _TargetBoxInfo._CosOfAngle = Zero_invsqrt(width * width + 1.0f);
}

void CTargetCursor::UpdateMat() {
    const float cosInclination = Zero_cos(_Inclination);
    const ZeroVector3 front(Zero_cos(_Azimuth) * cosInclination, Zero_sin(_Inclination),
            Zero_sin(_Azimuth) * cosInclination);
    const ZeroVector3 right = ZeroVector3(-front.z, 0.0f, front.x).GetNormalize();
    ZeroVector3 pos = _Pos;
    if (_SideOffset == LEFT_SIDE_OFFSET)
        pos -= right * HUDConfig.Float(HUD_CFG_FLT_TARGET_SIDE_OFFSET);
    else if (_SideOffset == RIGHT_SIDE_OFFSET)
        pos += right * HUDConfig.Float(HUD_CFG_FLT_TARGET_SIDE_OFFSET);
    _Mat = DirectionMatrix(ZeroVector4(front, 1.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), ZeroVector4(pos, 1.0f));
}

void CTargetCursor::DetermineSideOffset() {
    _SideOffset = NO_SIDE_OFFSET;
}

void CTargetCursor::HandleAxes(float x, float y) {
    HandleStickAxes(x, y, ZeroTime::GetVisTime()._fCurrentStep);
}

void CTargetCursor::HandleMouseAxes(float x, float y, float dt) {
    if (_State != HUD_TARGET_CURSOR_STATE_LOCKED) {
        const ZeroVector3 front(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
        SetAzimuth(front);
        SetInclination(front);
    }
    DetermineSideOffset();
    UpdateMat();
    UpdateTargetBoxInfo();
}

void CTargetCursor::HandleStickAxes(float x, float y, float dt) {
    const bool bTurn = HUDCutDeadZone(x), bTilt = HUDCutDeadZone(y);
    if (_State != HUD_TARGET_CURSOR_STATE_LOCKED && (bTurn || bTilt)) {
        if (_State == HUD_TARGET_CURSOR_STATE_RELEASABLE) {
            // far from where the camera looks it starts from there again
            const ZeroVector3 front(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
            const float minCos = HUDConfig.Float(
                    _bZoom ? HUD_CFG_FLT_TARGET_RESET_WIDTH_ZOOM : HUD_CFG_FLT_TARGET_RESET_WIDTH_COS);
            if (front.Dot(ZeroVector3(_Mat.front___)) < minCos) {
                SetAzimuth(front);
                SetInclination(front);
                _LaserTrail.Reset();
            }
            _State = HUD_TARGET_CURSOR_STATE_FREE;
        }
        const float ratio =
                g_CameraManager->_CameraMain._bZoom ? HUDConfig.Float(HUD_CFG_FLT_TARGET_ZOOM_SPEED_RATIO) : 1.0f;
        const bool bLauncher = _TargetCursorType == HUD_TARGET_M4203;
        if (bTurn) {
            const float speed = HUDConfig.Float(
                    bLauncher ? HUD_CFG_FLT_TARGET_M4203_AZ_SPEED : HUD_CFG_FLT_TARGET_AZIMUTH_SPEED);
            _Azimuth = speed * ratio * x * dt + _Azimuth;
            _Azimuth = _Azimuth - std::floor(_Azimuth * 0.15915494f) * 6.2831855f;
        }
        if (bTilt) {
            const float speed = HUDConfig.Float(
                    bLauncher ? HUD_CFG_FLT_TARGET_M4203_INC_SPEED : HUD_CFG_FLT_TARGET_INCLIN_SPEED);
            _Inclination = std::clamp(speed * ratio * y * dt + _Inclination,
                    HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MIN), HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MAX));
        }
    }
    DetermineSideOffset();
    UpdateMat();
    UpdateTargetBoxInfo();
}

// The half width of the cone at a distance of one
float CTargetCursor::GetConeWidth() const {
    switch (_TargetCursorType) {
    case HUD_TARGET_TEAM_POINT:
    case HUD_TARGET_TEAM_BOUND: {
        const float dot = CRulesManager::Get().FIRING_SECTORDOT;
        return Zero_sqrt(1.0f / (dot * dot) - 1.0f);
    }
    case HUD_TARGET_M4_POINT:
    case HUD_TARGET_SAW_POINT:
    case HUD_TARGET_RIDEALONG:
        return HUDConfig.Float(
                _bZoom ? HUD_CFG_FLT_TARGET_CONE_WIDTH_BOUND_ZOOM : HUD_CFG_FLT_TARGET_CONE_WIDTH_BOUND);
    case HUD_TARGET_M4203:
        return HUDConfig.Float(HUD_CFG_FLT_TARGET_CONE_WIDTH_VERY_SMALL);
    default:
        return HUDConfig.Float(
                _bZoom ? HUD_CFG_FLT_TARGET_CONE_WIDTH_SMALL_ZOOM : HUD_CFG_FLT_TARGET_CONE_WIDTH_SMALL);
    }
}

// The laser draws the cone's edge: it spins around and leaves a trail where it hits something.
void CTargetCursor::Update(float dt) {
    if (_bActive && CHUDCmd::Get().IsBusyIndicatorShowing()) {
        _bActive = false;
        _State = HUD_TARGET_CURSOR_STATE_INACTIVE;
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    if (_bActive && g_CameraManager->IsMouseInput())  // the mouse turns the camera, and the cursor goes with it
        HandleMouseAxes(0.0f, 0.0f, dt);
    if (_State == HUD_TARGET_CURSOR_STATE_FREE) {
        const ZeroVector3 camFront(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
        const ZeroVector3 way = ZeroVector3(_Mat.front___).GetNormalizeXZ();
        const ZeroVector3 camWay = camFront.GetNormalizeXZ();
        const float side = 0.0f < way.z * camWay.x - way.x * camWay.z ? 1.0f : -1.0f;
        const float pan = side * (1.0f - camWay.Dot(way)) * HUDConfig.Float(HUD_CFG_FLT_TARGET_PAN_FOLLOW_FACTOR);
        float tilt = 0.0f;
        if (!_bHACKCameraAzimuthOnly)
            tilt = (ZeroVector3(_Mat.front___).y - camFront.y) *
                    HUDConfig.Float(HUD_CFG_FLT_TARGET_TILT_FOLLOW_FACTOR);
        g_CameraManager->_CameraMain.Follow(pan, tilt, dt);
    }

    float target = 0.0f;
    if (_bActive && _State != HUD_TARGET_CURSOR_STATE_INACTIVE)
        target = _State == HUD_TARGET_CURSOR_STATE_FREE ? 1.0f : HUDConfig.Float(HUD_CFG_FLT_TARGET_LOCKED_ALPHA);
    HUDLinearUpdate(_Alpha, target, HUDConfig.Float(HUD_CFG_FLT_TARGET_FADE_SPEED), dt);
    _LaserTrail.SetAlpha(_Alpha);
    if (_Alpha < 0.0001f)
        return;

    const ZeroVector3 posit(_Mat.posit___), front(_Mat.front___), up(_Mat.up___), right(_Mat.right___);
    const ZeroVector3 begin = posit + front * 0.1f;
    _TimeError += std::min(dt, MAX_DT);
    while (_TimeError > 0.0f) {
        const float step = HUDConfig.Float(HUD_CFG_FLT_TARGET_TIME_STEP);
        _SpinAngle = step * HUDConfig.Float(HUD_CFG_FLT_TARGET_SPIN_SPEED) + _SpinAngle;
        const float width = GetConeWidth(), length = HUDConfig.Float(HUD_CFG_FLT_TARGET_CONE_FAR_DIST);
        const float upward = Zero_cos(_SpinAngle) * width * length, sideward = Zero_sin(_SpinAngle) * width * length;
        const ZeroVector3 end = posit + front * length + right * sideward + up * upward;
        _LaserTrail._CleanThresh = HUDConfig.Float(HUD_CFG_FLT_TARGET_CONE_CLEAN_THRESH);
        ZeroVector3 hit;
        ZeroColor color(0);
        CHUDLaserTrail::CalcIntersect(begin, end, HUDConfig.Color(HUD_CFG_COLOR_TARGET_NEAR),
                HUDConfig.Color(HUD_CFG_COLOR_TARGET_FAR), hit, color);
        _LaserTrail.LineTo(hit, color);
        _TimeError -= step;
    }
}

void CTargetCursor::SetState(THUDTargetCursorState value) {
    _State = value;  // inlined
}

THUDTargetCursorState CTargetCursor::GetState() const {
    return _State;  // inlined
}

void CTargetCursor::SetTargetCursorType(THUDTargetCursorType value) {
    _TargetCursorType = value;  // inlined
}

THUDTargetCursorType CTargetCursor::GetTargetCursorType() const {
    return _TargetCursorType;  // inlined
}

void CTargetCursor::SetTargetCursorAlpha(float alpha) {
    _Alpha = alpha;
}

const ZeroVector3 &CTargetCursor::GetPos() const {
    return _Pos;  // inlined
}

const ZeroVector3 &CTargetCursor::GetFront() const {
    return _Mat.front___;  // inlined
}

void CTargetCursor::SetAzimuth(const ZeroVector3 &Dir) {
    _Azimuth = Zero_atan2(Dir.z, Dir.x);  // inlined
}

void CTargetCursor::SetAzimuth(float value) {
    _Azimuth = value;  // inlined
}

float CTargetCursor::GetAzimuth() const {
    return _Azimuth;  // inlined
}

void CTargetCursor::SetInclination(float value) {
    _Inclination = value;  // inlined
}

float CTargetCursor::GetInclination() const {
    return _Inclination;  // inlined
}

bool CTargetCursor::IsActive() const {
    return _bActive;  // inlined
}

// These three draw nothing: the laser took their place and the game has no code of them left.
void CTargetCursor::SubmitImage(ZeroCamera *) {
}

void CTargetCursor::SubmitAllHashmarks(ZeroCamera *) {
}

void CTargetCursor::SubmitHashmark(ZeroCamera *, float) {
}

void CTargetCursor::SetInclination(const ZeroVector3 &Dir) {
    _Inclination = Zero_atan2(Dir.y, Dir.GetLengthXZ());
}

CTargetCursor::CTargetCursor() {
    Clear();
}

CTargetCursor::~CTargetCursor() {
}

}  // namespace fswth
