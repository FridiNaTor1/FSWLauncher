#include "fswth/hud/hudstate/HUDStateMachine.h"

#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

local_players::PerPlayer<HUDStateMachine> g_HUDStateMachine;

HUDStateMachine::HUDStateMachine() {
    _pState = &_HUDStateDummy;
    _HUDStateList.Append(&_HUDStateDummy);
    _HUDStateList.Append(&_HUDStateGPS);
    _HUDStateList.Append(&_HUDStateGrenade);
    _HUDStateList.Append(&_HUDStatePrecision);
    _HUDStateList.Append(&_HUDStateTeamSpectator);
    _HUDStateList.Append(&_HUDStateTeamInactive);
    _HUDStateList.Append(&_HUDStateTeamMovementCursor);
    _HUDStateList.Append(&_HUDStateTeamRadar);
    _HUDStateList.Append(&_HUDStateVehicleRadar);
    _HUDStateList.Append(&_HUDStateTeamTargetSector);
    _HUDStateList.Append(&_HUDStateVehicleSpectator);
    _HUDStateList.Append(&_HUDStateVehicleInactive);
    _HUDStateList.Append(&_HUDStateVehicleMove);
    _HUDStateList.Append(&_HUDStateVehicleTarget);
    _HUDStateList.Append(&_HUDStateVehicleTargetSmoke);
    _HUDStateList.Append(&_HUDStateVehiclePrecision);
    _HUDStateList.Append(&_HUDStateReplayControls);
    _bSystemLocked = false;
}

void HUDStateMachine::Cleanup() {
    for (auto *pNode = _HUDStateList.GetFirst(); pNode; pNode = pNode->GetNext())
        pNode->info->Cleanup();
}

void HUDStateMachine::SetState(CRC stateName, bool ignoreSameState) {
    for (auto *pNode = _HUDStateList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        if (pNode->info->GetStateName() != stateName)
            continue;
        if (pNode->info == &_HUDStateTeamRadar && CHUDCmd::Get().IsRequestingGPS() != 0.0f)
            return;
        SetState(pNode->info, ignoreSameState);
    }
}

HUDState *HUDStateMachine::GetState(CRC stateName) {
    for (auto *pNode = _HUDStateList.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info->GetStateName() == stateName)
            return pNode->info;
    return &_HUDStateDummy;
}

void HUDStateMachine::SetState(HUDState *pState, bool ignoreSameState) {
    if (_bSystemLocked || !pState || pState->IsStateLocked())
        return;
    pState->SetInputMap();
    if (pState == _pState && !ignoreSameState)
        return;
    const bool bSuperstateChanged = _pState->GetSuperstate() != pState->GetSuperstate();
    _pState->Exit();
    if (bSuperstateChanged)
        _pState->ExitSuperstate();
    _pState = pState;
    if (bSuperstateChanged)
        pState->EnterSuperstate();
    // entering the superstate may already have picked another state
    _pState->Enter();
}

void HUDStateMachine::SetStateRadial(CRC radialCRC) {
    RadialPrototype *pPrototype = HUDRadialPrototypeManager::Get().GetPrototype(radialCRC);
    if (!pPrototype)
        return;
    if (g_HUDRadialMenu->_bEnabled)
        g_HUDRadialMenu->_bReEnabled = true;
    else
        g_HUDRadialMenu->SetEnable(g_HUDRadialMenu->_Prototype == pPrototype);
    g_HUDRadialMenu->_Prototype = pPrototype;
    g_HUDRadialMenu->SetEnable(true);
}

CRC HUDStateMachine::GetStateRadial() {
    return g_HUDRadialMenu->_bEnabled ? g_HUDRadialMenu->_Prototype->_Name : CRC();
}

void HUDStateMachine::SetDefaultTeamState() {
    if (g_HUD->IsSpectatorMode())
        SetState(&_HUDStateTeamSpectator, false);
    else
        SetState(&_HUDStateTeamInactive, false);
}

void HUDStateMachine::SetDefaultVehicleState() {
    if (g_HUD->IsSpectatorMode())
        SetState(&_HUDStateVehicleSpectator, false);
    else
        SetState(&_HUDStateVehicleInactive, false);
}

void HUDStateMachine::SetSystemLocked(bool bLocked) {
    _bSystemLocked = bLocked;
}

HUDState *HUDStateMachine::GetState() {
    return _pState;
}

HUDSuperstate HUDStateMachine::GetSuperstate() const {
    return _pState->GetSuperstate();
}

void HUDStateMachine::Update(float dt) {
    _pState->Update(dt);
}

HUDStateMachine::~HUDStateMachine() {}

void HUDStateMachine::SetDefaultState() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (pCore && pCore->GetAIVehicle())
        SetDefaultVehicleState();
    else
        SetDefaultTeamState();
}

}  // namespace fswth
