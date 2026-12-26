#include "fswth/hud/hudstate/HUDStateVehicleSpectator.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

HUDStateVehicleSpectator::HUDStateVehicleSpectator() {}

HUDStateVehicleSpectator::~HUDStateVehicleSpectator() {}

void HUDStateVehicleSpectator::Enter() {}

void HUDStateVehicleSpectator::Update(float dt) {}

void HUDStateVehicleSpectator::Exit() {}

CRC HUDStateVehicleSpectator::GetStateName() {
    return CRC("HUDStateVehicleSpectator");
}

}  // namespace fswth
