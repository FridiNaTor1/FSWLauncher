#include "fswth/camera/CameraPrecisionFire.h"

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/main/Constants.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/Utility.h"

namespace fswth {

void CameraPrecisionFire::Update(float dt) {
    if (!_bProcessUpdates)
        return;
    const CHUDCmd &command = CHUDCmd::Get();
    const CCore *pCore = command._pViewedCore;
    if (command._BusyIndicator._bShow || !pCore ||
            (_pVehicle ? pCore->GetVehicle() != _pVehicle : pCore->GetSoldier() != _pSoldier)) {
        Deactivate();
        return;
    }
    UpdatePos();
    if (!g_CameraManager->IsTargetPointValid())
        return;
    float pan, tilt, targetPan, targetTilt;
    CameraMisc::CalcAnglesFromVector(_WorldMat.front___, pan, tilt);
    CameraMisc::CalcAnglesFromLookat(_WorldMat.posit___, g_CameraManager->GetTargetPoint(), targetPan, targetTilt);
    pan += SubtractAngles(targetPan, pan) * g_CameraTune._PrecisionFollowFactor * dt;
    tilt += SubtractAngles(targetTilt, tilt) * g_CameraTune._PrecisionFollowFactor * dt;
    CameraMisc::CalcOrient(pan, tilt, _WorldMat);
}

void CameraPrecisionFire::Activate(const ZeroMatrix &OrientationMat, float TargetConeTan) {
    _TargetConeTan = TargetConeTan;
    if (CHUDCmd::Get()._BusyIndicator._bShow || !AttachToCore()) {
        Deactivate();
        return;
    }
    UpdatePos();
    const ZeroVector4 posit = _WorldMat.posit___;
    _WorldMat = OrientationMat;
    _WorldMat.posit___ = posit;
    _bProcessUpdates = true;
    SetAccuracy(0.0f);
}

void CameraPrecisionFire::SetAccuracy(float Accuracy) {
    if (!_bProcessUpdates)
        return;
    float zoom = g_CameraTune._PrecisionZoomMax;
    if (_TargetConeTan > g_CameraTune._PrecisionZoomMultiplier / g_CameraTune._PrecisionZoomMax)
        zoom = g_CameraTune._PrecisionZoomMultiplier / _TargetConeTan;
    _Zoom = (zoom - 1.0f) * Accuracy + 1.0f;
}

bool CameraPrecisionFire::AttachToCore() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (!pCore)
        return false;
    _pSoldier = pCore->GetSoldier();
    if (_pSoldier) {
        _pAttachmentNode = static_cast<ZeroObject *>(_pSoldier->ZeroBaseNode::Find(ATTACHMENT_NODE_CRC));
        return _pAttachmentNode != nullptr;
    }
    _pVehicle = pCore->GetVehicle();
    if (!_pVehicle)
        return false;
    _pAttachmentNode = _pVehicle;
    return true;
}

void CameraPrecisionFire::UpdatePos() {
    const ZeroVector3 node = _pAttachmentNode->_WorldMtx.posit___;
    ZeroVector3 offset = _pVehicle ? g_CameraTune._PrecisionVehicleOffset : g_CameraTune._PrecisionSoldierOffset;
    if (_bLeftShoulder)
        offset.z = 0.0f - offset.z;
    ZeroVector3 beside = node + _WorldMat.RotateVector(0.0f, offset.y, offset.z);
    if (!_pVehicle)
        CameraMisc::ProvideClearance(ZeroVector3(_pSoldier->_WorldMtx.posit___) +
                ZeroVector3(0.0f, g_CameraTune._MainInsideWallDetecionOffset, 0.0f), beside, 0.25f, beside);
    ZeroVector3 posit = node;
    CameraMisc::ProvideClearance(beside, beside + ZeroVector3(_WorldMat.front___) * offset.x, 0.75f, posit);
    _WorldMat.posit___ = ZeroVector4(posit, 1.0f);
}

void CameraPrecisionFire::Clear() {
    ClearBaseClass();
    _bProcessUpdates = false;
    _pSoldier = nullptr;
    _pVehicle = nullptr;
    _pAttachmentNode = nullptr;
    _TargetConeTan = 0.03f;
    _bLeftShoulder = false;
}

CameraPrecisionFire::CameraPrecisionFire() {
    Clear();
}

CameraPrecisionFire::~CameraPrecisionFire() {}

void CameraPrecisionFire::Deactivate() {
    _bProcessUpdates = false;
    _pSoldier = nullptr;
    _pVehicle = nullptr;
    _pAttachmentNode = nullptr;
    _bLeftShoulder = false;
}

bool CameraPrecisionFire::IsAttachedToVehicle() const {
    return _pVehicle != nullptr;
}

}  // namespace fswth
