#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"

#include <algorithm>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraPrecisionFire.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDOrder.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/hud/hud_util/HUDPanelManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Messages.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

static const CRC DEFAULT_PRECISION_FIRE_CURSOR("HUD_wpn_sniping_01");
static const float azSpeed = 1.0f;
static const float incSpeed = 1.0f;
static const float MOUSE_SPEED = 0.4f;
local_players::PerPlayer<HUDCursorPrecisionFire> g_HUDCursorPrecisionFire;

bool HUDCursorPrecisionFire::Setup() {
    Clear();
    for (int i = 0; i < 37; i++)
        if (const CWeaponParams *pParams = CWeapon::GetParams(static_cast<WEAPON_TYPE>(i)))
            _pTexGroup[i] = HUDUtil::CreateTexGroup(
                    pParams->precisionCursor == CRC() ? DEFAULT_PRECISION_FIRE_CURSOR : pParams->precisionCursor);
    _Panel._Type = HUD_PANEL_TYPE_3D_TWO_TONE;
    _Panel._pTexGroup = nullptr;
    g_HUDPanelManager->AddPanel(&_Panel);
    _Dot.Setup(HUD_PANEL_TYPE_3D_NO_Z, CRC("HUD_PRIORITYTARGET"));
    _Dot._Color.a = 0;
    g_HUDPanelManager->AddPanel(&_Dot);
    return true;
}

void HUDCursorPrecisionFire::Cleanup() {
    _Dot.Clear();
    _Panel.Clear();
    Clear();
}

void HUDCursorPrecisionFire::Update(float dt) {
    if (_bVisible && CHUDCmd::Get().IsBusyIndicatorShowing()) {
        _bVisible = false;
        _bHasFired = false;
        _State = HUD_PRECISION_STATE_INACTIVE;
        g_HUDStateMachine->SetDefaultState();
    }
    UpdateMat();
    if (_bVisible) {
        const float fadeSpeed = HUDConfig.Float(HUD_CFG_FLT_TARGET_FADE_SPEED);
        switch (_State) {
        case HUD_PRECISION_STATE_WAIT_FOR_SOLDIER: {
            CCore *pCore = CHUDCmd::Get().GetViewedCore();
            CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
            if (pAISoldier && pAISoldier->CanStartPrecisionFireZoom())
                _State = HUD_PRECISION_STATE_ZOOM;
            HUDLinearUpdate(_Alpha, 1.0f, fadeSpeed, dt);
            break;
        }
        case HUD_PRECISION_STATE_ZOOM:
            if (HUDLinearUpdate(_Accuracy, 1.0f, GetAccuracySpeed(), dt))
                _State = HUD_PRECISION_STATE_LOCKED;
            [[fallthrough]];
        case HUD_PRECISION_STATE_LOCKED:
            if (_bVehicle)
                HUDLinearUpdate(_Alpha, 1.0f, fadeSpeed, dt);
            else
                UpdateTimeLimit(dt);
            break;
        case HUD_PRECISION_STATE_SHOOTING:
            HUDLinearUpdate(_Alpha, 0.0f, fadeSpeed, dt);
            _FinalViewTimer += dt;
            if (_FinalViewTimer > s_PrecisionFinalViewTimeout) {
                g_HUDStateMachine->SetDefaultState();
                return;
            }
            break;
        default:
            break;
        }

        CameraPrecisionFire &camera = g_CameraManager->_CameraPrecisionFire;
        if (camera._bProcessUpdates) {
            const float multiplier = g_CameraTune._PrecisionZoomMultiplier, max = g_CameraTune._PrecisionZoomMax;
            const float zoom = camera._TargetConeTan <= multiplier / max ? max : multiplier / camera._TargetConeTan;
            camera._Zoom = (zoom - 1.0f) * _Accuracy + 1.0f;
        }

        // The soldier follows the aim once every net turn. A second order of the same kind replaces the first in the
        // queue: in the original the order to aim got lost when the view moved before its turn, and he never aimed.
        const uint32_t step = ZeroTime::GetSimTime()._lCurrentTime / 33;
        const ZeroVector3 front(_Mat.front___);
        const ZeroVector3 &last = _LastReorientDirection;
        if (last.x == 0.0f && last.y == 0.0f && last.z == 0.0f) {
            _LastReorientDirection = front;
        } else if (step % 10 == 0 && (step / 10 != _EnterTurn || AsOriginal()) &&
                (front.x != last.x || front.y != last.y || front.z != last.z) && !_bHasFired) {
            _LastReorientDirection = front;
            HUDOrder::SoldierPrecisionFire(MSoldierPrecisionFire::REORIENT);
        }
        g_CameraManager->SetTargetPoint(ZeroVector3(_Mat.posit___) + front * 10000.0f);
    } else {
        _Alpha = 0.0f;
    }

    const bool bLocked = _State == HUD_PRECISION_STATE_LOCKED;
    const CWeaponParams *pParams = CWeapon::GetParams(_WeaponType);
    _Panel._Color = bLocked || (pParams && pParams->bCanSuppress) ? s_PrecisionLockOnColor : s_PrecisionInitialColor;
    _Panel._Color.a = static_cast<uint8_t>(_Panel._Color.a * _Alpha);
    _Panel._OccludedColor = s_PrecisionOccludedColor;
    _Panel._OccludedColor.a = static_cast<uint8_t>(_Panel._OccludedColor.a * _Alpha);
    _Dot._Color = s_PrecisionLaserDotColor;
    if (bLocked && CRulesManager::Get()._Difficulty != DIFFICULTY_IRON)
        _Dot._Color.a = static_cast<uint8_t>(_Dot._Color.a * _Alpha);
    else
        _Dot._Color.a = 0;
}

// inlined
static void ScaleAxes(ZeroMatrix &matrix, float scale) {
    matrix.front___ = ZeroVector4(ZeroVector3(matrix.front___) * scale, matrix.front___.w);
    matrix.up___ = ZeroVector4(ZeroVector3(matrix.up___) * scale, matrix.up___.w);
    matrix.right___ = ZeroVector4(ZeroVector3(matrix.right___) * scale, matrix.right___.w);
}

// The dot of the laser lies on the man who would be hit; a grenade has it at a fixed distance.
void HUDCursorPrecisionFire::Submit(ZeroCamera *pCam) {
    const float coneTan = GetTargetConeTan();
    UpdateMat();
    _Panel._Mat = _Mat;
    _Panel._Mat.posit___ = ZeroVector4(
            ZeroVector3(_Mat.posit___) + ZeroVector3(_Mat.front___) * _RenderDistance, _Mat.posit___.w);
    ScaleAxes(_Panel._Mat, _RenderDistance * coneTan);
    _Panel._bAim = g_CameraManager->IsMouseInput();

    if (_State != HUD_PRECISION_STATE_LOCKED || _Dot._Color.a == 0)
        return;
    const float zoomScale = std::max(9.8f / g_CameraManager->_CameraPrecisionFire._Zoom, 1.0f);
    const CWeaponParams *pParams = CWeapon::GetParams(_WeaponType);
    if (!pParams || pParams->bCanSuppress) {
        _Dot._Color.a = 0;
        return;
    }
    const ZeroMatrix &camera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    const ZeroVector3 camPos(camera.posit___);
    _Dot._Mat = camera;
    if (pParams->projectile != CRC()) {
        const ZeroVector3 pos = camPos + ZeroVector3(_Mat.front___) * 75.0f;
        _Dot._Mat.posit___ = ZeroVector4(pos, 1.0f);
        ScaleAxes(_Dot._Mat, Magnitude(pos - camPos) * s_PrecisionLaserDotSize * zoomScale);
        return;
    }
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr) {
        ZeroVector3 front(_Mat.front___);
        ZeroVector3 eyePos = pAISoldier->GetEyePos(true, true);
        CAIThreat *pThreat = pAISoldier->_ThreatTracker.ChooseThreatInArc(HUDUtil::CalcCosFromTan(coneTan), &front,
                &eyePos, false, true);
        if (pThreat && !pThreat->IsVehicle() && pThreat->IsKnown()) {
            ScaleAxes(_Dot._Mat, Magnitude(pThreat->_Pos - camPos) * s_PrecisionLaserDotSize * zoomScale);
            _Dot._Mat.posit___ = ZeroVector4(pThreat->_Pos - ZeroVector3(0.0f, 0.65f, 0.0f), 1.0f);
            return;
        }
    }
    _Dot._Color.a = 0;
}

void HUDCursorPrecisionFire::Reset() {
    _LastReorientDirection = ZeroVector3(0.0f, 0.0f, 0.0f);
    _EnterTurn = (ZeroTime::GetSimTime()._lCurrentTime / 33 + 9) / 10;
    _State = HUD_PRECISION_STATE_INACTIVE;
    _WeaponType = WEAPON_NONE;
    _Accuracy = 0.0f;
    _LimitTimer = 0.0f;
    _FinalViewTimer = 0.0f;
    _Azimuth = 0.0f;
    _Inclination = 0.0f;
    _Alpha = 0.0f;
    _bVehicle = false;
    _bHasFired = false;
}

void HUDCursorPrecisionFire::SetDirection(const ZeroVector3 &Dir) {
    _Azimuth = Zero_atan2(Dir.z, Dir.x);
    _Inclination = Zero_atan2(Dir.y, Dir.GetLengthXZ());
}

void HUDCursorPrecisionFire::SetWeaponType(WEAPON_TYPE type) {
    if (type == _WeaponType)
        return;
    _WeaponType = type;
    _Panel._pTexGroup = _pTexGroup[type];
}

void HUDCursorPrecisionFire::HandleAxes(float x, float y) {
    if (_State != HUD_PRECISION_STATE_SHOOTING)
        HandleStickAxes(x, y, ZeroTime::GetVisTime()._fCurrentStep);
}

// Moving the aim costs accuracy
void HUDCursorPrecisionFire::HandleStickAxes(float x, float y, float dt) {
    const bool bTurn = HUDCutDeadZone(x), bTilt = HUDCutDeadZone(y);
    if (bTurn || bTilt) {
        const Camera *pCamera = g_CameraManager->_pCamera[g_CameraManager->_CameraStack[g_CameraManager->_StackIndex]];
        const float slowdown = (pCamera->_Zoom - 1.0f) * 0.11337869f * 3.0f + 1.0f;
        if (bTurn) {
            _Azimuth = azSpeed / slowdown * x * dt + _Azimuth;
            _Azimuth = _Azimuth - std::floor(_Azimuth * 0.15915494f) * 6.2831855f;
        }
        if (bTilt)
            _Inclination = std::clamp(incSpeed / slowdown * y * dt + _Inclination,
                    HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MIN), HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MAX));
        if (s_PrecisionGrowthSpeed > 0.0001f) {
            if (_State == HUD_PRECISION_STATE_LOCKED)
                _State = HUD_PRECISION_STATE_ZOOM;
            HUDLinearUpdate(_Accuracy, 0.0f, GetAccuracySpeed() + s_PrecisionGrowthSpeed, dt);
        }
    }
    UpdateMat();
}

static ZeroVector3 AimDirection(float azimuth, float inclination) {
    const float cosInclination = Zero_cos(inclination);
    return ZeroVector3(Zero_cos(azimuth) * cosInclination, Zero_sin(inclination), Zero_sin(azimuth) * cosInclination);
}

ZeroVector3 HUDCursorPrecisionFire::CalcDirection() const {
    return AimDirection(_Azimuth, _Inclination);
}

float HUDCursorPrecisionFire::GetTargetConeTan() const {
    const CWeaponParams *pParams = CWeapon::GetParams(_WeaponType);
    return pParams ? pParams->precisionConeTan : 0.03f;
}


float HUDCursorPrecisionFire::GetAccuracySpeed() const {
    const CWeaponParams *pParams = CWeapon::GetParams(_WeaponType);
    return pParams && pParams->precisionTimer > 0.0001f ? 1.0f / pParams->precisionTimer : 0.4f;
}

void HUDCursorPrecisionFire::UpdateMat() {
    _Mat = DirectionMatrix(ZeroVector4(CalcDirection(), 1.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f),
            ZeroVector4(ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___), 1.0f));
}

void HUDCursorPrecisionFire::UpdateTimeLimit(float dt) {
    if (MissionHandler::Get()._bPaused || CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedPrecision))
        return;
    _LimitTimer += dt;
    if (_LimitTimer >= s_PrecisionTimeout) {
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    const float left = s_PrecisionTimeout - _LimitTimer;
    HUDLinearUpdate(_Alpha, left >= s_PrecisionTimeoutFadeTime ? 1.0f : left / s_PrecisionTimeoutFadeTime,
            HUDConfig.Float(HUD_CFG_FLT_TARGET_FADE_SPEED), dt);
}

void HUDCursorPrecisionFire::Clear() {
    Reset();
    for (ZeroTexGroup *&pTexGroup : _pTexGroup)
        pTexGroup = nullptr;
    _Mat = GetIdentityMatrix();
    _RenderDistance = 1.0f;
    _bVisible = false;
}

void HUDCursorPrecisionFire::SetVisible(bool bVisible) {
    if (bVisible && CHUDCmd::Get().IsBusyIndicatorShowing()) {
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    if (bVisible == _bVisible)
        return;
    _bVisible = bVisible;
    _bHasFired = false;
    if (!bVisible)
        _State = HUD_PRECISION_STATE_INACTIVE;
}

bool HUDCursorPrecisionFire::IsVisible() const {
    return _bVisible;  // inlined
}

WEAPON_TYPE HUDCursorPrecisionFire::GetWeaponType() const {
    return _WeaponType;  // inlined
}

// Empty in this version of the game; as in the one for the PC
void HUDCursorPrecisionFire::HandleMouseAxes(float x, float y, float dt) {
    if (x != 0.0f || y != 0.0f) {
        const float speed = MOUSE_SPEED / g_CameraManager->GetViewedCamera()->_Zoom;
        _Azimuth += speed * x;
        _Azimuth -= std::floor(_Azimuth * 0.15915494f) * 6.2831855f;
        _Inclination = std::clamp(_Inclination - speed * y, HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MIN),
                HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MAX));
        if (s_PrecisionGrowthSpeed > 0.0001f) {
            if (_State == HUD_PRECISION_STATE_LOCKED)
                _State = HUD_PRECISION_STATE_ZOOM;
            HUDLinearUpdate(_Accuracy, 0.0f, GetAccuracySpeed() + s_PrecisionGrowthSpeed, dt);
        }
    }
    UpdateMat();
}

bool HUDCursorPrecisionFire::GetLateAim(float x, float y, ZeroMatrix &Matrix) const {
    if (!_bVisible || _State == HUD_PRECISION_STATE_SHOOTING || _State == HUD_PRECISION_STATE_INACTIVE)
        return false;
    const float speed = MOUSE_SPEED / g_CameraManager->GetViewedCamera()->_Zoom;
    const float inclination = y == 0.0f ? _Inclination : std::clamp(_Inclination - speed * y,
            HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MIN), HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MAX));
    Matrix = DirectionMatrix(ZeroVector4(AimDirection(_Azimuth + speed * x, inclination), 1.0f),
            ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
    Matrix.posit___ = ZeroVector4(ZeroVector3(Matrix.front___) * _RenderDistance, 1.0f);
    ScaleAxes(Matrix, _RenderDistance * GetTargetConeTan());
    return true;
}

bool HUDCursorPrecisionFire::IsLockedOn() const {
    return _State == HUD_PRECISION_STATE_LOCKED;  // inlined
}

bool HUDCursorPrecisionFire::IsShooting() const {
    return _State == HUD_PRECISION_STATE_SHOOTING;  // inlined
}

HUDCursorPrecisionFire::HUDCursorPrecisionFire() {
    Clear();
}

HUDCursorPrecisionFire::~HUDCursorPrecisionFire() {
}

}  // namespace fswth
