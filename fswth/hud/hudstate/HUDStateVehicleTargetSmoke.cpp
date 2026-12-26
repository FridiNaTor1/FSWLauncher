#include "fswth/hud/hudstate/HUDStateVehicleTargetSmoke.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static const float CURSOR_OFFSET = 3.0f;

static CVehicle *GetViewedVehicle() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAIVehicle *pAIVehicle = pCore ? pCore->GetAIVehicle() : nullptr;
    return pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
}

void HUDStateVehicleTargetSmoke::Enter() {
    CTargetCursor &cursor = CTargetCursor::Get();
    if (CVehicle *pVehicle = GetViewedVehicle())
        cursor.SetPos(pVehicle->_WorldMtx.posit___ + ZeroVector3(0.0f, 3.0f, 0.0f));
    const ZeroVector3 &front = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___;
    cursor.SetInclination(front);
    cursor.SetAzimuth(front);
    cursor.SetActiveState(true);
    cursor.SetTargetCursorAlpha(1.0f);
    cursor.SetTargetCursorType(HUD_TARGET_TEAM_SUPPRESS);
}

void HUDStateVehicleTargetSmoke::Update(float dt) {
    if (!CHUDCmd::Get().GetViewedCore())
        return;
    if (CVehicle *pVehicle = GetViewedVehicle()) {
        CTargetCursor &cursor = CTargetCursor::Get();
        cursor.SetPos(pVehicle->_WorldMtx.posit___ + ZeroVector3(0.0f, 3.0f, 0.0f));
        if (cursor.GetState() == HUD_TARGET_CURSOR_STATE_FREE) {
            g_CameraManager->SetTargetPoint(pVehicle->_WorldMtx.posit___, cursor._TargetBoxInfo._Center, 10000.0f);
            return;
        }
    }
    g_CameraManager->ClearTargetPoint();
}

void HUDStateVehicleTargetSmoke::Exit() {
    CTargetCursor::Get().SetActiveState(false);
    g_CameraManager->ClearTargetPoint();
}

HUDStateVehicleTargetSmoke::HUDStateVehicleTargetSmoke() {}

HUDStateVehicleTargetSmoke::~HUDStateVehicleTargetSmoke() {}

CRC HUDStateVehicleTargetSmoke::GetStateName() {
    return CRC("HUDStateVehicleTargetSmoke");
}

}  // namespace fswth
