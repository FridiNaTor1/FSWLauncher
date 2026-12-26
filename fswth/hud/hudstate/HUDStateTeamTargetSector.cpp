#include "fswth/hud/hudstate/HUDStateTeamTargetSector.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

void HUDStateTeamTargetSector::Enter() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    if (!pAISoldier) {
        if (pCore && pCore->GetAIVehicle())
            g_HUDStateMachine->SetDefaultVehicleState();
        else
            g_HUDStateMachine->SetDefaultTeamState();
        return;
    }
    CTargetCursor &cursor = CTargetCursor::Get();
    cursor.SetPos(pAISoldier->GetEyePos(false, true));
    const ZeroVector3 &front = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___;
    cursor.SetInclination(front);
    cursor.SetAzimuth(front);
    cursor.SetActiveState(true);
    cursor.SetTargetCursorAlpha(1.0f);
    cursor.SetTargetCursorType(HUD_TARGET_TEAM_BOUND);
}

void HUDStateTeamTargetSector::Update(float dt) {
    CTargetCursor &cursor = CTargetCursor::Get();
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr)
        cursor.SetPos(pAISoldier->GetEyePos(false, true));
    if (cursor.GetState() == HUD_TARGET_CURSOR_STATE_FREE)
        g_CameraManager->SetTargetPoint(cursor.GetPos(), cursor._TargetBoxInfo._Center, 10000.0f);
    else
        g_CameraManager->ClearTargetPoint();
}

void HUDStateTeamTargetSector::Exit() {
    CTargetCursor::Get().SetActiveState(false);
    g_CameraManager->ClearTargetPoint();
}

HUDStateTeamTargetSector::HUDStateTeamTargetSector() {
    _bStickHasBeenInCenter = false;
}

HUDStateTeamTargetSector::~HUDStateTeamTargetSector() {}

CRC HUDStateTeamTargetSector::GetStateName() {
    return CRC("HUDStateTeamTargetSector");
}

}  // namespace fswth
