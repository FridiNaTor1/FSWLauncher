#include "fswth/hud/cursors/HUDCursorVehicleMove.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/CursorUtil.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

float HUDCursorVehicleMove::FREE_RADIUS = 4.5f;
static ZeroMaterial *g_pMaterial;
local_players::PerPlayer<HUDCursorVehicleMove> g_HUDCursorVehicleMove;

static ZeroMaterial *GetMaterial() {
    if (!g_pMaterial)
        g_pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC(), AttribData(0u), 0xf0, nullptr, 0));
    return g_pMaterial;
}

void HUDCursorVehicleMove::SetActiveState(HUDCursorVehicleMove::TActiveState NewActiveState, ZeroVector3 InitialPos) {
    if (NewActiveState == _State)
        return;
    if (_State == INACTIVE_ACTST) {
        _Mesh._Scale = 1.0f;
        _Mesh._ScaleTarget = 1.0f;
        _Trails.ClearTrails();
        CAICellmap::Get()._bHideWeakCells = true;
        ChooseInitialPosition(InitialPos);
        CAICellmap::Get()._bHideWeakCells = false;
        _Mesh.SetPos(_PresentLocationData._WorldPos);
    }
    _State = NewActiveState;
    if (NewActiveState == INACTIVE_ACTST) {
        _Mesh._ScaleSpeed = s_CursorFadeOutSpeed;
        _Mesh._ScaleTarget = 0.0f;
        _Mesh._AlphaTarget = 0.0f;
    } else {
        _Mesh._ScaleSpeed = s_CursorFadeInSpeed;
        _Mesh._ScaleTarget = 1.0f;
        _Mesh._AlphaTarget = s_CursorInactiveAlpha;
        if (NewActiveState == MOVEMENT_ACTST) {
            if (_Offscreen != ONSCREEN) {
                _Mesh.SetAlpha(0.0f);
                _Trails.ClearTrails();
            }
            _Mesh._AlphaTarget = 1.0f;
        }
    }
    _Mesh._AlphaFadeSpeed = _Mesh._AlphaTarget > _Mesh._Alpha ? s_CursorFadeInSpeed : s_CursorFadeOutSpeed;
}

ZeroVector3 HUDCursorVehicleMove::GetPosition() {
    return _PresentLocationData._WorldPos;
}

void HUDCursorVehicleMove::HandleAxes(float x, float y, float dt) {
    HandleStickAxes(x, y, dt);
}

void HUDCursorVehicleMove::HandleMouseAxes(float x, float y, float dt) {
    if (_State == RELEASABLE_ACTST && (x != 0.0f || y != 0.0f))
        SetActiveState(MOVEMENT_ACTST, _VehiclePos);
    if (_State != MOVEMENT_ACTST)
        x = y = 0.0f;
    _XInput = x * 1.5f;
    _YInput = y * 1.5f;
}

void HUDCursorVehicleMove::HandleStickAxes(float x, float y, float dt) {
    if (_State == RELEASABLE_ACTST && (std::fabs(x) > 0.5f || std::fabs(y) > 0.5f)) {
        if (_Offscreen != ONSCREEN)
            SetActiveState(INACTIVE_ACTST, ZeroVector3(0.0f, 0.0f, 0.0f));
        SetActiveState(MOVEMENT_ACTST, _VehiclePos);
    }
    _XInput = _State == MOVEMENT_ACTST ? x : 0.0f;
    _YInput = _State == MOVEMENT_ACTST ? y : 0.0f;
}

void HUDCursorVehicleMove::Init() {
    _pMeshMove = LoadMesh(nullptr, CRC("cursor_amber"), false);
    _Mesh.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), s_CursorRotSpeed);
    _Mesh.SetAlpha(0.0f);
    _Trails.ClearTrails();
    _pFont = CUIFont::GetFont(CRC("CONSOLE"));
}

void HUDCursorVehicleMove::Cleanup() {
    if (_pMeshMove)
        _pMeshMove->Release();
    _Mesh._pMesh = nullptr;  // it belongs to the other movement cursor
    Clear();
    if (g_pMaterial)
        g_pMaterial->Release();
    g_pMaterial = nullptr;
}

bool HUDCursorVehicleMove::UpdateCameraInfo() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    if (!pVideo->_pCamera)
        return false;
    _CamMat = pVideo->_pCamera->_WorldMtx;
    _ProjMat = pVideo->_mProjMatrix;
    _CamZoom = g_CameraManager->GetViewedCamera()->_Zoom;
    CursorUtil::GetUnitXZ(_CamMat.front___, _Front2D);
    CursorUtil::GetUnitXZ(_CamMat.right___, _Right2D);
    return true;
}

bool HUDCursorVehicleMove::ChooseInitialPosition(ZeroVector3 InitialPos) {
    ZeroVector3 normal;
    if (!CursorUtil::FindGround(InitialPos, 0.5f, 3.0f, InitialPos, normal))
        return false;
    CAICell *pCell = CAICellmap::Get().GetCell(InitialPos, nullptr, 2.0f);
    if (!pCell)
        return false;
    _PresentLocationData._WorldPos = InitialPos;
    _PresentLocationData._pCell = pCell;
    _LastVisiblePos = InitialPos;
    return true;
}

// As in CMovementCursor
void HUDCursorVehicleMove::LeaveMark() {
    _Trails.RecordTrail(_Mesh._Mat, _Mesh._Alpha);
    _Mesh.SetPos(_PresentLocationData._WorldPos);
}

static void SubmitHeld(CUIAnimMesh &mesh, ZeroCamera *pCam) {
    const late_camera::HeldCursor held;
    mesh.Submit(pCam);
}

void HUDCursorVehicleMove::Submit(ZeroCamera *pCam) {
    if (!pCam)
        return;
    UpdateCameraInfo();
    const ZeroVector3 pos = _PresentLocationData._WorldPos;
    if (_State == MOVEMENT_ACTST)
        late_camera::HoldCursor(pos, ZeroVector3(0.0f, 1.0f, 0.0f));
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (CAIVehicle *pVehicle = pViewed ? pViewed->GetAIVehicle() : nullptr) {
        CMovementCursor &cursor = MovementCursor();
        if (cursor.IsLevelExit(pos)) {
            _Mesh._pMesh = cursor._bLevelComplete ? cursor._pMeshExitYes : cursor._pMeshExitNo;
            _Mesh.SetColor(ZeroColorValue(cursor._bLevelComplete ? s_ExitYesColor : s_ExitNoColor));
        } else if (cursor.IsTempNoGo(pos, pVehicle)) {
            _Mesh._pMesh = cursor._pMeshTempNoGo;
            _Mesh.SetColor(ZeroColorValue(s_TempNoGoColor));
        } else if (cursor.IsPermNoGo(pos, pVehicle)) {
            _Mesh._pMesh = cursor._pMeshPermNoGo;
            _Mesh.SetColor(ZeroColorValue(s_PermNoGoColor));
        } else {
            _Mesh._pMesh = cursor._pMeshMove;
            if (cursor.IsInManualTrigger(pos, pVehicle)) {
                _Mesh.SetColor(ZeroColorValue(0.11764707f, 0.11764707f, 1.0f, 1.0f));
                _Mesh._Scale = 2.0f;
                _Mesh._ScaleTarget = 2.0f;
            } else {
                _Mesh.SetColor(ZeroColorValue(s_CursorMeshFgColor));
            }
            _Procedural._Mat = _Mesh._Mat;
            _Procedural.SetAlpha(_Mesh._Alpha);
            const late_camera::HeldCursor held;
            _Procedural.Submit(pCam);
        }
    }
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    SubmitHeld(_Mesh, pCam);
    _Trails.Submit(pCam, _Mesh);
    // Again where something hides it
    pVideo->OverrideState(ZERO_RENDERSTATE_ZFUNC, 0x204);
    _Mesh.SetColor(ZeroColorValue(s_CursorMeshBgColor));
    SubmitHeld(_Mesh, pCam);
    pVideo->ClearOverride(ZERO_RENDERSTATE_ZFUNC);
    LeaveMark();
}

ZeroVector3 HUDCursorVehicleMove::CalcVel() {
    return CursorUtil::StickVelocity(_PresentLocationData._WorldPos, _CamMat.posit___, _Right2D, _XInput, _YInput,
            1.0f);
}

void HUDCursorVehicleMove::AttemptMoveTo(ZeroVector3 EndPoint) {
    const float PosY = _PresentLocationData._WorldPos.y;
    ApplyLimits(EndPoint, PosY);
    CLocationData dest = _PresentLocationData;
    if (MoveTo(EndPoint, dest) && IsAcceptable(dest._WorldPos, PosY))
        _PresentLocationData = dest;
}

bool HUDCursorVehicleMove::MoveTo(ZeroVector3 EndPoint, HUDCursorVehicleMove::CLocationData &Dest) {
    CLocationData dest = _PresentLocationData;
    ZeroVector3 normal;
    if (!CursorUtil::Walk(dest._WorldPos, dest._pCell, normal, EndPoint, FREE_RADIUS, FREE_RADIUS * 0.2f, true))
        return false;
    Dest = dest;
    return true;
}

void HUDCursorVehicleMove::ApplyLimits(ZeroVector3 &Pos, float PosY) {
    const ZeroVector3 camera(_CamMat.posit___.x, 0.0f, _CamMat.posit___.z);
    CursorUtil::LimitDist(camera, Pos, s_MaxCursorDist);
    CursorUtil::LimitMinDist(camera, Pos, s_MinCamDist);
    if (IsVisibleFromCamera(Pos, PosY))
        _LastVisiblePos = Pos;
    else
        CursorUtil::LimitDist(_LastVisiblePos, Pos, s_OutOfSightDist);
    Pos.y = 0.0f;
}

void HUDCursorVehicleMove::PushCamera(float dt) {
    _CamZoom = std::max(_CamZoom, 1e-06f);
    const int side = CursorUtil::PushCamera(_PresentLocationData._WorldPos, _CamMat.posit___, _Front2D, _Right2D,
            _CamZoom,
            (s_UIOpt & CURSOR_DRAG_CAM_UIOPT) && _State == MOVEMENT_ACTST, dt);
    if (side != 2)
        _Offscreen = side < 0 ? OFFSCREEN_LEFT : side > 0 ? OFFSCREEN_RIGHT : ONSCREEN;
}

bool HUDCursorVehicleMove::IsAcceptable(const ZeroVector3 &Pos, float PosY) {
    // The height counts from zero in the original too
    const ZeroVector3 way(Pos.x - _CamMat.posit___.x, Pos.y, Pos.z - _CamMat.posit___.z);
    if (way.GetLength() > s_MaxCursorDist + 0.049f)
        return false;
    return IsVisibleFromCamera(Pos, PosY) || (Pos - _LastVisiblePos).IsShorterThan(s_OutOfSightDist + 0.049f);
}

bool HUDCursorVehicleMove::IsVisibleFromCamera(const ZeroVector3 &Pos, float PosY) {
    return CursorUtil::IsLineFree(_CamMat.posit___, ZeroVector3(Pos.x, PosY + 1.5f, Pos.z));
}

// As in the PC version: onto the ground below what the pointer shows
static void PutAtPointer(HUDCursorVehicleMove &cursor) {
    ZeroVector3 from, way, normal, pos;
    mission_mouse::GetPointerRay(from, way);
    CHavokUtils::CCastResult result(3);
    if (!CHavokUtils::CastRay(from, from + way * (s_MaxCursorDist + 5.0f), result, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    const ZeroVector3 before = result._kPoint - way * 0.5f;
    if (!CHavokUtils::CastRay(before, before - ZeroVector3(0.0f, 5.0f, 0.0f), result, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    pos = result._kPoint;
    CAICellmap &map = CAICellmap::Get();
    CAICell *pCell = map.GetCell(pos, nullptr, 2.0f);
    if (pCell && !pCell->IsCursorOK())
        return;
    ZeroVector3 free;
    ZeroList<ZeroVector3> list;
    if (pCell && map.FreeCircleFromClosedEdges(pos, 0.5f, free, pCell, &list, true, CHUDCmd::Get()._pViewedCore, true))
        pos = free;
    if (CursorUtil::FindGround(pos, 1.5f, 1.5f, pos, normal))
        cursor.AttemptMoveTo(pos);
}

void HUDCursorVehicleMove::Update(float dt) {
    const bool bMouse = g_CameraManager->IsMouseInput() && _State != INACTIVE_ACTST;
    HandleStickAxes(bMouse ? 0.0f : _AxisInputX, bMouse ? 0.0f : _AxisInputY, dt);
    if (bMouse)
        mission_mouse::ScrollAtEdges(dt);
    _AxisInputX = 0.0f;
    _AxisInputY = 0.0f;
    _Mesh._Stretch = ZeroVector3(1.0f, 1.0f, 1.0f);
    _Mesh.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), s_CursorRotSpeed);
    _Mesh.Update(dt);
    _Trails.SetDecayFactor(s_CursorTrailDecay);
    _Trails.Update(dt);
    if (!UpdateCameraInfo())
        return;
    if (bMouse) {
        if (mission_mouse::HasPointerMoved())
            PutAtPointer(*this);
    } else if (_State != INACTIVE_ACTST) {
        AttemptMoveTo(_PresentLocationData._WorldPos + CalcVel() * dt);
        PushCamera(dt);
    }
    _XInput = 0.0f;
    _YInput = 0.0f;
}

void HUDCursorVehicleMove::CProceduralMesh::Submit(ZeroCamera *pCam) {
    ZeroColor color = s_CursorMeshFgColor;
    color.a = 255;
    Submit(pCam, color);
}

void HUDCursorVehicleMove::CProceduralMesh::Submit(ZeroCamera *pCam, ZeroColor color) {
    CursorUtil::SubmitStreak(*this, color, GetMaterial());
}

void HUDCursorVehicleMove::Clear() {
    const ZeroVector3 zero(0.0f, 0.0f, 0.0f);
    _CamMat = GetIdentityMatrix();
    _ProjMat = GetIdentityMatrix();
    _Front2D = ZeroVector3(1.0f, 0.0f, 0.0f);
    _Right2D = ZeroVector3(0.0f, 0.0f, 1.0f);
    _CamZoom = 1.0f;
    _PresentLocationData._WorldPos = zero;
    _PresentLocationData._pCell = nullptr;
    _LastVisiblePos = zero;
    _State = INACTIVE_ACTST;
    _CursorAlpha = 0;
    _pMeshMove = nullptr;
    _bAtValidPos = false;
    _XInput = 0.0f;
    _YInput = 0.0f;
    _pFont = nullptr;
    _Offscreen = ONSCREEN;
    _VehiclePos = zero;
    _AxisInputX = 0.0f;
    _AxisInputY = 0.0f;
}

HUDCursorVehicleMove::TActiveState HUDCursorVehicleMove::GetActiveState() {
    return _State;  // inlined
}

CAICell *HUDCursorVehicleMove::GetCell() {
    return _PresentLocationData._pCell;  // inlined
}

bool HUDCursorVehicleMove::IsActive() {
    return _State != INACTIVE_ACTST;  // inlined
}

bool HUDCursorVehicleMove::IsAtValidPos() const {
    return _bAtValidPos;  // inlined
}

HUDCursorVehicleMove::TOffscreen HUDCursorVehicleMove::GetOffscreen() {
    return _Offscreen;  // inlined
}

void HUDCursorVehicleMove::SetVehiclePos(ZeroVector3 value) {
    _VehiclePos = value;  // inlined
}

const ZeroVector3 &HUDCursorVehicleMove::GetVehiclePos() const {
    return _VehiclePos;  // inlined
}

void HUDCursorVehicleMove::SetInputX(float value) {
    _AxisInputX = value;  // inlined
}

void HUDCursorVehicleMove::SetInputY(float value) {
    _AxisInputY = value;  // inlined
}

HUDCursorVehicleMove::CProceduralMesh::CProceduralMesh() {}

bool HUDCursorVehicleMove::CProceduralMesh::Load(const char *) {
    return true;  // inlined
}

HUDCursorVehicleMove::HUDCursorVehicleMove() {
    Clear();
}

HUDCursorVehicleMove::~HUDCursorVehicleMove() {}

HUDCursorVehicleMove::CProceduralMesh::~CProceduralMesh() {}

}  // namespace fswth
