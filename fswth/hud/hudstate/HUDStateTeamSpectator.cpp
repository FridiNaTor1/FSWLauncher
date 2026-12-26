#include "fswth/hud/hudstate/HUDStateTeamSpectator.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

HUDStateTeamSpectator::HUDStateTeamSpectator() {}

HUDStateTeamSpectator::~HUDStateTeamSpectator() {}

void HUDStateTeamSpectator::Enter() {}

void HUDStateTeamSpectator::Update(float dt) {}

void HUDStateTeamSpectator::Exit() {}

CRC HUDStateTeamSpectator::GetStateName() {
    return CRC("HUDStateTeamSpectator");
}

}  // namespace fswth
