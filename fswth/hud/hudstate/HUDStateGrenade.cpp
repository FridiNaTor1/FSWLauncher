#include "fswth/hud/hudstate/HUDStateGrenade.h"

#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

void HUDStateGrenade::EnterSuperstate() {
    _bLineDrive = false;
    _bStickHasBeenInCenter = false;
    if (CCore *pCore = CHUDCmd::Get().GetViewedCore())
        CGrenadeCursor::Get().SetActiveState(true, pCore->GetAISoldier());
    else
        g_HUDStateMachine->SetDefaultState();
    CGrenadeCursor::Get()._bToggleAxis = false;
}

void HUDStateGrenade::ExitSuperstate() {
    CGrenadeCursor::Get().SetActiveState(false, nullptr);
}

void HUDStateGrenade::Update(float dt) {
    CGrenadeCursor::Get().Update(dt);
}

HUDStateGrenade::HUDStateGrenade() {
    _bLineDrive = false;
    _bStickHasBeenInCenter = false;
}

HUDStateGrenade::~HUDStateGrenade() {}

HUDSuperstate HUDStateGrenade::GetSuperstate() const {
    return HUD_SUPERSTATE_GRENADE;
}

void HUDStateGrenade::Enter() {}

void HUDStateGrenade::Exit() {}

CRC HUDStateGrenade::GetStateName() {
    return CRC("HUDStateGrenade");
}

}  // namespace fswth
