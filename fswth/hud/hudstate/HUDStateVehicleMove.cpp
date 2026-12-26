#include "fswth/hud/hudstate/HUDStateVehicleMove.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

void HUDStateVehicleMove::Enter() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAIVehicle *pAIVehicle = pCore ? pCore->GetAIVehicle() : nullptr;
    if (pAIVehicle && pAIVehicle->GetVehicle()) {
        g_HUDCursorVehicleMove->_VehiclePos = pAIVehicle->GetWorldPos();
        g_HUDCursorVehicleMove->SetActiveState(HUDCursorVehicleMove::MOVEMENT_ACTST, pAIVehicle->GetWorldPos());
    }
}

void HUDStateVehicleMove::Update(float dt) {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAIVehicle *pAIVehicle = pCore ? pCore->GetAIVehicle() : nullptr;
    if (!pAIVehicle)
        return;
    g_HUDCursorVehicleMove->_VehiclePos = pAIVehicle->GetWorldPos();
    if (g_HUDCursorVehicleMove->_State == HUDCursorVehicleMove::MOVEMENT_ACTST)
        g_CameraManager->SetTargetPoint(g_HUDCursorVehicleMove->_PresentLocationData._WorldPos);
    else
        g_CameraManager->ClearTargetPoint();
}

void HUDStateVehicleMove::Exit() {
    CHUDCmd::Get().ClearFlag(CHUDCmd::CURSOR_FROZEN);
    g_HUDCursorVehicleMove->SetActiveState(HUDCursorVehicleMove::INACTIVE_ACTST, ZeroVector3(0.0f, 0.0f, 0.0f));
    g_CameraManager->ClearTargetPoint();
}

HUDStateVehicleMove::HUDStateVehicleMove() {}

CRC HUDStateVehicleMove::GetStateName() {
    return CRC("HUDStateVehicleMove");
}

HUDStateVehicleMove::~HUDStateVehicleMove() {}

}  // namespace fswth
