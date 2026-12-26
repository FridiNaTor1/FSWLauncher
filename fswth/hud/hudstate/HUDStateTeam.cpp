#include "fswth/hud/hudstate/HUDStateTeam.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/main/Messages.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

HUDSuperstate HUDStateTeam::GetSuperstate() const {
    return HUD_SUPERSTATE_TEAM;
}

void HUDStateTeam::EnterSuperstate() {}

void HUDStateTeam::ExitSuperstate() {}

HUDStateTeam::HUDStateTeam() {}

// inlined
BuddyTeam GetViewedBuddyTeam() {
    CAITeam *pTeam = g_HUD->GetTeam();
    if (!pTeam || !pTeam->_bSplit || !pTeam->_bBuddiesMoved)
        return BUDDY_TEAM_NONE;
    CAISoldier *pAISoldier = CHUDCmd::Get().GetViewedCore()->GetAISoldier();
    if (!pAISoldier || !pAISoldier->GetTeam())
        return BUDDY_TEAM_NONE;
    return static_cast<BuddyTeam>(pAISoldier->GetBuddyTeamIndex());
}

}  // namespace fswth
