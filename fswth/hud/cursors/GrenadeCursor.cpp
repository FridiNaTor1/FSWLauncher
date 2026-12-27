#include "fswth/hud/cursors/GrenadeCursor.h"

#include "fswth/ai/CAIRulesHelper.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDOrder.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

static constexpr float s_StartPower = 0.7f;
static constexpr int s_FirstPieces = 5;  // pieces of the path's first stretch, besides its last
static const float PAN_FOLLOW_FACTOR = 2.5f;
static const float ZOOM_MULTIPLIER = 0.25f;
static const float COS_THRESHOLD = 0.8f;
static const float AZIMUTH_SPEED = 1.5f;
// The PC version's
static const float MOUSE_THROW_SPEED = 0.65f;
static const float MOUSE_AZIMUTH_SPEED = 2.0f;
static const float MOUSE_ANGLE_SPEED = 6.0f;

static ZeroMaterial *g_pCursorMaterial;

static float Limit(float value, float low, float high) {
    return value > high ? high : value < low ? low : value;
}

static void FollowCamera(CGrenadeCursor &cursor, float dt) {
    const ZeroVector3 front = ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___).GetNormalizeXZ();
    const ZeroVector3 &way = cursor._Direction2D;
    const float side = 0.0f < way.z * front.x - way.x * front.z ? 1.0f : -1.0f;
    // The original has a factor for the camera's tilt too, which is 0
    g_CameraManager->_CameraMain.Follow(side * (1.0f - (front.x * way.x + front.z * way.z)) * PAN_FOLLOW_FACTOR, 0.0f, dt);
}

// Far from where the camera looks it starts from there again
static void Release(CGrenadeCursor &cursor) {
    if (cursor._State != HUD_GRENADE_CURSOR_STATE_RELEASABLE)
        return;
    const ZeroVector3 front = ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___).GetNormalizeXZ();
    if (front.x * cursor._Direction2D.x + front.z * cursor._Direction2D.z > COS_THRESHOLD)
        cursor._State = HUD_GRENADE_CURSOR_STATE_FREE;
    else
        cursor.SetAzimuth(Zero_atan2(front.z, front.x));
}

CGrenadeCursor &CGrenadeCursor::Get() {
    static local_players::PerPlayer<CGrenadeCursor> singleton;
    return *singleton;
}

CGrenadeCursor::CGrenadeCursor()
    : _bActive(false), _pHuman(nullptr), _pAISoldier(nullptr), _eType(0), _fAngle(0.0f), _fMinAngle(0.0f), _fMaxAngle(0.0f),
      _fSpeed(0.0f), _fMinSpeed(0.0f), _fMaxSpeed(0.0f), _fPower(s_StartPower), _kStartColor(s_CursorFgColor),
      _kEndColor(s_CursorHitColor), _nStepEntries(0), _bLastWasHighToss(false), _eSideOffset(NO_SIDE_OFFSET),
      _GrenadeType(GRENADE_FRAG), _Azimuth(0.0f), _Direction2D(1.0f, 0.0f, 0.0f), _State(HUD_GRENADE_CURSOR_STATE_FREE),
      _bLineDrive(false), _bToggleAxis(false) {}

void CGrenadeCursor::SetActiveState(bool bActive, CAISoldier *pAISoldier) {
    _pAISoldier = pAISoldier;
    if (!pAISoldier)
        bActive = false;
    if (_bActive == bActive)
        return;
    _bActive = bActive;
    if (!bActive) {
        _State = HUD_GRENADE_CURSOR_STATE_INACTIVE;
        _pHuman = nullptr;
        return;
    }
    _pHuman = pAISoldier->_pSoldier;
    _nStepEntries = 0;
    _kLastOrigin = _kLastDirection = _kLastTarget = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bLastWasHighToss = false;
    SetPower(s_StartPower);
    const ZeroVector3 front(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
    SetAzimuth(Zero_atan2(front.z, front.x));
    _eSideOffset = NO_SIDE_OFFSET;
    _State = HUD_GRENADE_CURSOR_STATE_FREE;
    DetermineSideOffset();
}

void CGrenadeCursor::SetSpeed(float fSpeed) {
    _fSpeed = Limit(fSpeed, _fMinSpeed, _fMaxSpeed);
}

void CGrenadeCursor::SetAngle(float fAngle) {
    _fAngle = Limit(fAngle, _fMinAngle, _fMaxAngle);
}

void CGrenadeCursor::SetPower(float fPower) {
    _fPower = Limit(fPower, 0.0f, 1.0f);
    SetAngle((_fMaxAngle - _fMinAngle) * _fPower + _fMinAngle);
    SetSpeed((_fMaxSpeed - _fMinSpeed) * _fPower + _fMinSpeed);
}

void CGrenadeCursor::SetAzimuth(float Azimuth) {
    _Azimuth = Azimuth - std::floor(Azimuth * 0.15915494f) * 6.2831855f;
    _Direction2D = ZeroVector3(Zero_cos(_Azimuth), 0.0f, Zero_sin(_Azimuth));
}

// Too close to throw at
bool CGrenadeCursor::IsValid() const {
    if (_eType == 2 || (_kLastTarget.x == 0.0f && _kLastTarget.z == 0.0f))
        return true;
    const float dx = _pHuman->_CurPos.x - _kLastTarget.x;
    const float dz = _pHuman->_CurPos.z - _kLastTarget.z;
    return dx * dx + dz * dz > 100.0f;
}

void CGrenadeCursor::Update(float dt) {
    if (!_bActive || !_pHuman)
        return;
    if (CHUDCmd::Get()._BusyIndicator._bShow) {
        SetActiveState(false, nullptr);
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    if (!_pHuman->_pAISoldier)
        return;
    SetSpeedLimits();
    if (_bLineDrive)
        SetSpeed(_fMaxSpeed);
    UpdateArc();
    HUDOrder::FakeFire(CHUDCmd::Get()._pViewedCore, &_Direction2D);
}

void CGrenadeCursor::UpdateArc() {
    if (!_pHuman)
        return;
    const float angle = _fAngle * 0.017453292f;
    const float across = Zero_cos(angle);
    _kLastDirection = ZeroVector3(_Direction2D.x * across, Zero_sin(angle), _Direction2D.z * across);
    _kLastDirection.Normalize();
    _kLastDirection = _kLastDirection * _fSpeed;
    const ZeroMatrix basis = DirectionMatrix(ZeroVector4(_Direction2D.x, _Direction2D.y, _Direction2D.z, 1.0f),
            ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), _pHuman->_pCtGround->_WorldMtx.posit___);
    const CProjectile::TYPE type = CProjectileManager::DetermineType(_GrenadeType);
    CCore *pCore = _pHuman->_pAISoldier->_pCore;
    _nStepEntries = CProjectileManager::CalcPath(pCore, type, _eSideOffset, _kLastDirection, 0.2f, std::size(_aStepEntries),
            _aStepEntries, basis, true, false, &_bLastWasHighToss);
    if (_nStepEntries < 3 && !_bLastWasHighToss)
        _nStepEntries = CProjectileManager::CalcPath(pCore, type, _eSideOffset, _kLastDirection, 0.2f, std::size(_aStepEntries),
                _aStepEntries, basis, true, true, &_bLastWasHighToss);
    _kLastOrigin = _aStepEntries[0];
    _kLastTarget = _aStepEntries[std::max(_bLineDrive ? (_nStepEntries - 1) / 2 : _nStepEntries - 1, 0)];
    _kStartColor = !IsValid() && _GrenadeType == GRENADE_FRAG ? s_CursorErrColor : s_CursorFgColor;
    _kEndColor = s_CursorHitColor;
}

void CGrenadeCursor::Submit(ZeroCamera *pCam) {
    if (_bActive)
        RenderPath(pCam, _aStepEntries, _nStepEntries);
}

void CGrenadeCursor::HandleAxes(CRC Axis, float x, float y) {
    HandleStickAxes(Axis, x, y, ZeroTime::GetVisTime()._fCurrentStep);
}

void CGrenadeCursor::HandleMouseAxes(CRC Axis, float x, float y, float dt) {
    if (!_bActive || _State == HUD_GRENADE_CURSOR_STATE_LOCKED)
        return;
    if (x != 0.0f || y != 0.0f)
        Release(*this);
    const float zoom = g_CameraManager->_CameraMain._bZoom ? ZOOM_MULTIPLIER : 1.0f;
    if (x != 0.0f)
        SetAzimuth(MOUSE_AZIMUTH_SPEED * zoom * x * 0.033f + _Azimuth);
    // Away from the player: farther with the same arc, or a higher one; the wheel is for the arc alone
    if (y != 0.0f && Axis == CRC("YMOUSE") && !_bToggleAxis)
        SetSpeed(MOUSE_THROW_SPEED * zoom * -y + _fSpeed);
    else if (y != 0.0f)
        SetAngle((_bLineDrive ? 1.0f : 0.5f) * -y * MOUSE_ANGLE_SPEED + _fAngle);
    if (_State == HUD_GRENADE_CURSOR_STATE_FREE) {
        DetermineSideOffset();
        FollowCamera(*this, dt);
    }
}

void CGrenadeCursor::HandleStickAxes(CRC Axis, float x, float y, float dt) {
    if (!_bActive || _State == HUD_GRENADE_CURSOR_STATE_LOCKED)
        return;
    const bool bTurn = HUDCutDeadZone(x), bThrow = HUDCutDeadZone(y);
    if (bTurn || bThrow)
        Release(*this);
    const float zoom = g_CameraManager->_CameraMain._bZoom ? ZOOM_MULTIPLIER : 1.0f;
    if (bTurn)
        SetAzimuth(AZIMUTH_SPEED * zoom * x * dt + _Azimuth);
    if (bThrow) {
        if (Axis == CRC("Y_AXIS") && !_bToggleAxis)
            SetSpeed(y * dt * 3.7878788f + _fSpeed);
        else
            SetAngle((_bLineDrive ? 1.0f : 0.5f) * y * dt * 30.30303f + _fAngle);
    }
    if (_State == HUD_GRENADE_CURSOR_STATE_FREE) {
        DetermineSideOffset();
        FollowCamera(*this, dt);
    }
}

void CGrenadeCursor::SetSpeedLimits() {
    if (!_pAISoldier)
        if (CCore *pViewed = CHUDCmd::Get()._pViewedCore)
            _pAISoldier = pViewed->GetAISoldier();
    const CRulesManager &rules = CRulesManager::Get();
    switch (_GrenadeType) {
    case GRENADE_SMOKE:
        _fMinSpeed = 2.0f;
        _fMaxSpeed = 9.0f;
        _fMinAngle = 10.0f;
        _fMaxAngle = 45.0f;
        break;
    case GRENADE_FRAG:
        _fMinSpeed = 3.0f;
        _fMaxSpeed = rules.GRENADE_MAX_RANGE;
        _fMinAngle = 15.0f;
        _fMaxAngle = rules.GRENADE_MAX_ANGLE;
        break;
    case GRENADE_M203:
        _fMinSpeed = 5.0f;
        _fMaxSpeed = 15.0f;
        _fMinAngle = 10.0f;
        _fMaxAngle = 45.0f;
        return;
    default:
        _fMinSpeed = 3.0f;
        _fMaxSpeed = 9.0f;
        _fMinAngle = 35.0f;
        _fMaxAngle = 45.0f;
        return;
    }
    if (!_pAISoldier)
        return;
    // Under fire he throws less far
    const CAIRulesHelper &helper = _pAISoldier->GetRulesHelperRoot();
    if (helper._State == CAIRulesHelper::STATE_SUPPRESSED) {
        _fMaxSpeed *= rules.GRENADE_SUPPRESSED_SCALE;
    } else if (helper._State == CAIRulesHelper::STATE_ENGAGED && helper._InTeamSectorCount > 0) {
        const float scales[] = {rules.GRENADE_ENGAGED1_SCALE, rules.GRENADE_ENGAGED2_SCALE, rules.GRENADE_ENGAGED3_SCALE,
                rules.GRENADE_ENGAGED4_SCALE};
        _fMaxSpeed *= scales[std::min(helper._InTeamSectorCount, 4) - 1];
    }
}

void CGrenadeCursor::SetSelectedGrenade(GRENADE_TYPE GrenadeType) {
    const bool bChanged = GrenadeType != _GrenadeType;
    _GrenadeType = GrenadeType;
    SetSpeedLimits();
    if (!bChanged)
        return;
    SetSpeed(_fSpeed);
    SetAngle((_fMaxAngle - _fMinAngle) * _fPower + _fMinAngle);
    UpdateArc();
}

void CGrenadeCursor::SetState(THUDGrenadeCursorState state) {
    _State = state;
}

// Which way he leans out of the cover he fires from
void CGrenadeCursor::DetermineSideOffset() {
    if (!_pHuman || !_pHuman->_pCtHead)
        return;
    _eSideOffset = NO_SIDE_OFFSET;
    CAISoldier *pSoldier = _pHuman->_pAISoldier;
    CAISoldierFireAction *pFire = pSoldier->GetFirePtr(false);
    if (pFire && !pFire->_bFinished && pFire->_Data._Mode == MODE_CORNER &&
            (pFire->InPosition() || pSoldier->_bMoving || pSoldier->_pSoldier->IsMoving()))
        _eSideOffset = pFire->_Data._bFlipped ? LEFT_SIDE_OFFSET : RIGHT_SIDE_OFFSET;
}

// The path as a row of arrow heads that a light runs along, with their outlines
void CGrenadeCursor::RenderPath(ZeroCamera *pCamera, ZeroVector3 *pEntries, int nEntries) {
    if (nEntries < 2)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    if (!g_pCursorMaterial) {
        g_pCursorMaterial = pVideo->CreateMaterial(ZeroMaterialDesc(CRC("GrenadePath"), AttribData(0xf0u), 0, nullptr, 0));
        static ZeroRenderState aStates[2] = {
                ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
        g_pCursorMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, aStates, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    const int count = nEntries - 1 + s_FirstPieces;
    ZeroRenderDescriptor fill, outline;
    fill.format = outline.format = 0x10;
    fill.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    outline.primitive = ZERO_PRIMITIVE_LINELIST;
    fill.vertexCount = outline.vertexCount = count * 4;
    fill.indexCount = count * 6;
    outline.indexCount = count * 8;
    ZeroVertexRecord fillRec, outlineRec;
    fill.Lock(1, fillRec);
    outline.Lock(1, outlineRec);
    const float phase = std::fmod(ZeroTime::GetSimTime()._fCurrentTime, 2.0f) - 0.5f;
    for (int k = 0; k < count; k++) {
        const int i = k - s_FirstPieces;
        const float t = i < 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(nEntries);
        ZeroVector3 begin, end;
        float beginWidth = 1.0f, endWidth = 1.0f;
        if (i <= 0) {
            // The first stretch is cut in six, which grow
            const float from = static_cast<float>(i + 5) / 6.0f, to = static_cast<float>(i + 6) / 6.0f;
            const ZeroVector3 way = pEntries[1] - pEntries[0];
            begin = pEntries[0] + way * (from * from);
            end = pEntries[0] + way * (to * to);
            beginWidth = from * from;
            endWidth = (static_cast<float>(i + 6) - 0.125f) * 0.15384616f;
            endWidth *= endWidth;
        } else {
            begin = pEntries[i];
            end = pEntries[i + 1];
        }
        const float light = std::min(std::fabs(t - phase) * 2.0f, 0.5f);
        const ZeroVector3 way = (end - begin) * 0.75f;
        const ZeroVector3 tip = begin + way;
        const float length = std::sqrt(way.x * way.x + way.z * way.z);
        const float scale = length == 0.0f ? 0.0f : (light * 0.14f + 0.01f) / length;
        const ZeroVector3 side(-way.z * scale, 0.0f, way.x * scale);
        const ZeroVector3 corners[4] = {
                tip - side * endWidth, tip + side * endWidth, begin + side * beginWidth, begin - side * beginWidth};

        const auto mix = [t](float a, float b) { return static_cast<unsigned char>(((b - a) * t + a) * 255.0f); };
        ZeroColor color(mix(_kStartColor.r, _kEndColor.r), mix(_kStartColor.g, _kEndColor.g), mix(_kStartColor.b, _kEndColor.b), 0);
        if (_State != HUD_GRENADE_CURSOR_STATE_FREE) {
            color.r >>= 2;
            color.g >>= 2;
            color.b >>= 2;
        }
        const ZeroColor outlineColor(255, 255, 255, static_cast<unsigned char>(127.0f - t * 63.0f));
        for (int c = 0; c < 4; c++) {
            color.a = static_cast<unsigned char>(light * (c < 2 ? endWidth : beginWidth) * 255.0f);
            fillRec.AddVertexPos(corners[c]);
            fillRec.AddVertexColor(color);
            outlineRec.AddVertexPos(corners[c]);
            outlineRec.AddVertexColor(outlineColor);
        }
        static constexpr int s_Fill[6] = {0, 1, 2, 0, 2, 3}, s_Outline[8] = {0, 1, 1, 2, 2, 3, 3, 0};
        for (int n = 0; n < 6; n++)
            fillRec.indexArray[k * 6 + n] = static_cast<unsigned short>(k * 4 + s_Fill[n]);
        for (int n = 0; n < 8; n++)
            outlineRec.indexArray[k * 8 + n] = static_cast<unsigned short>(k * 4 + s_Outline[n]);
    }
    fill.Unlock();
    outline.Unlock();
    const ZeroMatrix identity = GetIdentityMatrix();
    pVideo->SetMatrices(&identity, 1);
    pVideo->Render(fill, g_pCursorMaterial);
    pVideo->Render(outline, g_pCursorMaterial);
}

void CGrenadeCursor::Cleanup() {
    if (g_pCursorMaterial)
        g_pCursorMaterial->Release();
    g_pCursorMaterial = nullptr;
}

bool CGrenadeCursor::IsActive() {
    return _bActive;  // inlined
}

void CGrenadeCursor::SetSideOffset(TUISideOffset value) {
    _eSideOffset = value;  // inlined
}

const ZeroVector3 &CGrenadeCursor::GetOrigin() const {
    return _kLastOrigin;
}

const ZeroVector3 &CGrenadeCursor::GetDirection() const {
    return _kLastDirection;
}

const ZeroVector3 &CGrenadeCursor::GetTarget() const {
    return _kLastTarget;
}

TUISideOffset CGrenadeCursor::GetSideOffset() const {
    return _eSideOffset;  // inlined
}

bool CGrenadeCursor::IsHighToss() const {
    return _bLastWasHighToss;
}

THUDGrenadeCursorState CGrenadeCursor::GetState() const {
    return _State;  // inlined
}

void CGrenadeCursor::SetLineDrive(bool value) {
    _bLineDrive = value;  // inlined
}

GRENADE_TYPE CGrenadeCursor::GetGrenadetype() {
    return _GrenadeType;  // inlined
}

void CGrenadeCursor::SetToggleAxis(bool value) {
    _bToggleAxis = value;  // inlined
}

bool CGrenadeCursor::IsToggleAxis() const {
    return _bToggleAxis;  // inlined
}

}  // namespace fswth
