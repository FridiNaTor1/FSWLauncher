#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/Messages.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

float TUNE_PING_VERT_OFFSET = 1.0f;

void HUDStateTeamMovementCursor::Enter() {
    _bStateActive = true;
    if (!_bLeaveCursorOpen) {
        HUDFacade::ActivateMovementCursor(true);
        g_HUDContextSensitiveDisplay->SetVisible(true);
    }
    _bLeaveCursorOpen = false;
    _TeamSel = g_HUD->GetTeamHandle();
    _BuddyTeamSel = GetViewedBuddyTeam();
}

void HUDStateTeamMovementCursor::Update(float dt) {
    if (MovementCursor()._State == CMovementCursor::MOVEMENT_ACTST)
        g_CameraManager->SetTargetPoint(MovementCursor()._PresentLocationData._LogicalPos);
    else
        g_CameraManager->ClearTargetPoint();
}

void HUDStateTeamMovementCursor::Exit() {
    _bStateActive = false;
    if (!_bLeaveCursorOpen) {
        g_HUDContextSensitiveDisplay->SetVisible(false);
        HUDFacade::ActivateMovementCursor(false);
    }
    g_CameraManager->ClearTargetPoint();
}

HUDStateTeamMovementCursor::HUDStateTeamMovementCursor() {
    _bLeaveCursorOpen = false;
    _BuddyTeamSel = BUDDY_TEAM_NONE;
    _bStateActive = false;
}

HUDStateTeamMovementCursor::~HUDStateTeamMovementCursor() {}

void HUDStateTeamMovementCursor::SetActive(bool bActive) {
    _bStateActive = bActive;
}

bool HUDStateTeamMovementCursor::IsActive() {
    return _bStateActive;
}

void HUDStateTeamMovementCursor::SetTeamSelection(CAITeamHandle Team) {
    _TeamSel = Team;
}

CAITeamHandle HUDStateTeamMovementCursor::GetTeamSelection() {
    return _TeamSel;
}

void HUDStateTeamMovementCursor::SetBuddyTeamSelection(BuddyTeam Team) {
    _BuddyTeamSel = Team;
}

BuddyTeam HUDStateTeamMovementCursor::GetBuddyTeamSelection() {
    return _BuddyTeamSel;
}

CRC HUDStateTeamMovementCursor::GetStateName() {
    return CRC("HUDStateTeamMovementCursor");
}

}  // namespace fswth
