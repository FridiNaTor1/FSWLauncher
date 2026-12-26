#include "fswth/hud/hudstate/HUDStateTeamRadar.h"

#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDStateTeamRadar::Enter() {
    _bRadarLocked = g_HUD->GetTeam() == nullptr;
    g_HUDRadar->SetEnable(true);
    g_InputSysManager->_LogicalDigital[0x3f]._bPhysical = true;
}

void HUDStateTeamRadar::Update(float dt) {}

void HUDStateTeamRadar::Exit() {
    g_HUDRadar->SetEnable(false);
}

HUDStateTeamRadar::HUDStateTeamRadar() {
    _bRadarLocked = false;
}

HUDStateTeamRadar::~HUDStateTeamRadar() {}

CRC HUDStateTeamRadar::GetStateName() {
    return CRC("HUDStateTeamRadar");
}

}  // namespace fswth
