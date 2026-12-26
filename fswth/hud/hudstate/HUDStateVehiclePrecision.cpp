#include "fswth/hud/hudstate/HUDStateVehiclePrecision.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

void HUDStateVehiclePrecision::Enter() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAIVehicle *pAIVehicle = pCore ? pCore->GetAIVehicle() : nullptr;
    CVehicle *pVehicle = pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
    if (!pVehicle)
        return;
    const ZeroMatrix &cameraMat = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    g_HUDCursorPrecisionFire->Reset();
    g_HUDCursorPrecisionFire->SetDirection(cameraMat.front___);
    g_HUDCursorPrecisionFire->SetWeaponType(pVehicle->_pWeapons[0] ? pVehicle->_pWeapons[0]->_Type : WEAPON_NONE);
    g_HUDCursorPrecisionFire->_RenderDistance = s_PrecisionDistanceVehicle;
    g_HUDCursorPrecisionFire->SetVisible(true);
    g_HUDCursorPrecisionFire->_bVehicle = true;
    g_HUDCursorPrecisionFire->_State = HUD_PRECISION_STATE_ZOOM;
    g_CameraManager->_CameraPrecisionFire.Activate(cameraMat, g_HUDCursorPrecisionFire->GetTargetConeTan());
    g_CameraManager->_CameraInterpolate.BeginInterpolation(g_CameraManager->GetViewedCamera(),
            &g_CameraManager->_CameraPrecisionFire, g_CameraTune._PrecisionInterpTime, true);
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_PRECISION_FIRE);
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_INTERPOLATE);
}

void HUDStateVehiclePrecision::Update(float dt) {}

void HUDStateVehiclePrecision::Exit() {
    g_HUDCursorPrecisionFire->SetVisible(false);
    g_CameraManager->_CameraPrecisionFire.Deactivate();
    g_CameraManager->ClearTargetPoint();
    const ZeroVector3 &front = g_CameraManager->_CameraPrecisionFire._WorldMat.front___;
    if (g_CameraManager->_CameraVehicle._pVehicle)
        g_CameraManager->_CameraVehicle.CutTo(g_CameraManager->_CameraVehicle._pVehicle, Zero_atan2(front.z, front.x),
                Zero_atan2(front.y, front.GetLengthXZ()));
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_NONE);
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_NONE);
}

HUDStateVehiclePrecision::HUDStateVehiclePrecision() {}

HUDStateVehiclePrecision::~HUDStateVehiclePrecision() {}

CRC HUDStateVehiclePrecision::GetStateName() {
    return CRC("HUDStateVehiclePrecision");
}

}  // namespace fswth
