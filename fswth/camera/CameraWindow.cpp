#include "fswth/camera/CameraWindow.h"

#include <algorithm>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/main/Constants.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/utility/Utility.h"

namespace fswth {

void CameraWindow::Update(float dt) {
    if (!_bProcessUpdates)
        return;
    const CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (!pCore || pCore->GetSoldier() != _pSoldier) {
        Deactivate();
        return;
    }
    const float zoomStep = s_CameraZoom * dt * 4.0f;
    _Zoom += std::min(std::max((_bZoom ? s_CameraZoom : 1.0f) - _Zoom, 0.0f - zoomStep), zoomStep);
    if (g_CameraManager->IsTargetPointValid() && !g_CameraManager->IsMouseInput()) {
        const ZeroVector3 toTarget = g_CameraManager->GetTargetPoint() - ZeroVector3(_WorldMat.posit___);
        if (toTarget.GetLengthXZ() > 0.0001f) {
            float pan, tilt;
            CameraMisc::CalcAnglesFromVector(toTarget, pan, tilt);
            float limit = g_CameraTune._WindowPanSpeed * dt;
            _PanTarget += std::clamp(SubtractAngles(pan, _PanTarget) * g_CameraTune._WindowTargetPanFactor * dt,
                    0.0f - limit, limit);
            CameraMisc::RenormAng(_PanTarget);
            limit = g_CameraTune._WindowTiltSpeed * dt;
            _TiltTarget += std::clamp(SubtractAngles(tilt, _TiltTarget) * g_CameraTune._WindowTargetTiltFactor * dt,
                    0.0f - limit, limit);
            _TiltTarget = std::clamp(_TiltTarget, g_CameraTune._WindowTiltMin, g_CameraTune._WindowTiltMax);
        }
    }
    _Pan += SubtractAngles(_PanTarget, _Pan) * std::min(g_CameraTune._WindowPanFactor * dt, 1.0f);
    CameraMisc::RenormAng(_Pan);
    _Tilt += SubtractAngles(_TiltTarget, _Tilt) * std::min(g_CameraTune._WindowTiltFactor * dt, 1.0f);
    CameraMisc::RenormAng(_Tilt);
    UpdatePos();
}

void CameraWindow::Activate(const ZeroMatrix &OrientationMat) {
    if (!AttachToSoldier()) {
        Deactivate();
        return;
    }
    CameraMisc::CalcAnglesFromVector(OrientationMat.front___, _PanTarget, _TiltTarget);
    _Pan = _PanTarget;
    _Tilt = _TiltTarget;
    UpdatePos();
    _bProcessUpdates = true;
}

// x and y: a stick's -1..1, or a mouse's way
void CameraWindow::HandleAxes(float x, float y, float dt) {
    if (!_bProcessUpdates)
        return;
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f, tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f;
    if (g_CameraManager->IsMouseInput()) {
        // a sector is chosen by turning, as in the PC version; any other cursor holds the view
        if (g_CameraManager->IsTargetPointValid() && !CTargetCursor::Get()._bActive)
            return;
        // while zoomed only the pan is slower, as in the original
        const float turn = panSign * (_bZoom ? s_ZoomRotSpeed * x : x) * 0.4f, before = _Tilt;
        _Pan += turn;
        CameraMisc::RenormAng(_Pan);
        _Tilt = std::clamp(_Tilt - tiltSign * y * 0.4f, g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
        _PanTarget = _Pan;
        _TiltTarget = _Tilt;
        late_camera::Turned(turn, _Tilt - before);
        return;
    }
    SquareUpInput(x, y, x, y);
    const float pan = CameraMisc::OutsideDeadZone(x), tilt = CameraMisc::OutsideDeadZone(y);
    const bool bMoves = Zero_abs(x) > 0.5f || Zero_abs(y) > 0.5f;
    const float speed = (_bZoom ? s_ZoomRotSpeed : 1.0f) * GetLookSpeed();
    _PanTarget += panSign * g_CameraTune._WindowPanSpeed * (pan * speed) * dt;
    CameraMisc::RenormAng(_PanTarget);
    _TiltTarget = std::clamp(_TiltTarget - tiltSign * g_CameraTune._WindowTiltSpeed * (tilt * speed) * dt,
            g_CameraTune._WindowTiltMin, g_CameraTune._WindowTiltMax);
    // the cursors stay where they are while the camera turns
    CTargetCursor &target = CTargetCursor::Get();
    if (bMoves) {
        if (MovementCursor()._State != CMovementCursor::INACTIVE_ACTST)
            MovementCursor().SetActiveState(CMovementCursor::LOCKED_ACTST, ZeroVector3());
        if (target._bActive && target._State != HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_LOCKED;
    } else {
        if (MovementCursor()._State == CMovementCursor::LOCKED_ACTST)
            MovementCursor().SetActiveState(CMovementCursor::RELEASABLE_ACTST, ZeroVector3());
        if (target._bActive && target._State == HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_RELEASABLE;
    }
}

bool CameraWindow::AttachToSoldier() {
    const CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (!pCore)
        return false;
    _pSoldier = pCore->GetSoldier();
    if (!_pSoldier)
        return false;
    _pAttachmentNode = static_cast<ZeroObject *>(_pSoldier->ZeroBaseNode::Find(ATTACHMENT_NODE_CRC));
    return _pAttachmentNode != nullptr;
}

void CameraWindow::UpdatePos() {
    _WorldMat = Place(_Pan, _Tilt);
}

ZeroMatrix CameraWindow::Place(float Pan, float Tilt) const {
    ZeroMatrix world = _WorldMat;
    CameraMisc::CalcOrient(Pan, Tilt, world);
    ZeroVector3 posit = _pAttachmentNode->_WorldMtx.posit___;
    // a crouching soldier's camera looks over the sill
    CHavokUtils::CCastResult result(3);
    if (CHavokUtils::CastRay(posit, posit - ZeroVector3(0.0f, g_CameraTune._WindowMinHeight, 0.0f), result,
                HK_LAYER_RAYCAST_CAMERA, 0))
        posit.y = g_CameraTune._WindowMinHeight + result._kPoint.y;
    const ZeroVector3 &offset = g_CameraTune._WindowOffset;
    const ZeroVector3 beside = posit + world.RotateVector(0.0f, offset.y, offset.z);
    const ZeroVector3 behind = beside + (posit + world.RotateVector(offset) - beside) * 1.1f;
    if (CHavokUtils::CastRay(beside, behind, result, HK_LAYER_RAYCAST_CAMERA, 0))
        posit = beside + (result._kPoint - beside) * 0.9090909f;
    else
        posit = behind;
    world.posit___ = ZeroVector4(posit, 1.0f);
    return world;
}

void CameraWindow::Clear() {
    ClearBaseClass();
    _bProcessUpdates = false;
    _pSoldier = nullptr;
    _pAttachmentNode = nullptr;
    _Pan = 0.0f;
    _PanTarget = 0.0f;
    _Tilt = 0.0f;
    _TiltTarget = 0.0f;
}

CameraWindow::~CameraWindow() {}

void CameraWindow::Deactivate() {
    _bProcessUpdates = false;
    _pSoldier = nullptr;
    _pAttachmentNode = nullptr;
}

CSoldier *CameraWindow::GetSoldier() const {
    return _pSoldier;  // inlined
}

CameraWindow::CameraWindow() {
    Clear();
}

void CameraWindow::CutTo(float Pan) {
    _PanTarget = Pan;
    _Pan = Pan;
    _TiltTarget = 0.0f;
    _Tilt = 0.0f;
    UpdatePos();
}

}  // namespace fswth
