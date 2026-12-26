#include "fswth/hud/hudstate/HUDStateTeamInactive.h"

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDStateTeamInactive::Enter() {
    _bStickHasBeenInCenter = false;
    CTargetCursor::Get().SetActiveState(false);
    g_HUDContextSensitiveDisplay->SetVisible(true);
}

void HUDStateTeamInactive::Update(float dt) {
    g_HUDContextSensitiveDisplay->SetVisible(!g_CameraManager->_CameraMain._bZoom);
    if (g_HUD->GetTeam()) {
        HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
        state.SetTeamSelection(g_HUD->GetTeamHandle());
        state.SetBuddyTeamSelection(GetViewedBuddyTeam());
    }
}

void HUDStateTeamInactive::Exit() {
    g_HUDContextSensitiveDisplay->SetVisible(false);
}

HUDStateTeamInactive::HUDStateTeamInactive() {
    _bStickHasBeenInCenter = false;
}

HUDStateTeamInactive::~HUDStateTeamInactive() {}

CRC HUDStateTeamInactive::GetStateName() {
    return CRC("HUDStateTeamInactive");
}

}  // namespace fswth
