#include "fswth/hud/hudstate/HUDStateVehicleInactive.h"

#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDStateVehicleInactive::Enter() {
    _bStickHasBeenInCenter = false;
    CTargetCursor::Get().SetActiveState(false);
    CHUDCmd::Get().ClearFlag(CHUDCmd::CURSOR_LOCK_OUT);
}

void HUDStateVehicleInactive::Update(float dt) {}

HUDStateVehicleInactive::HUDStateVehicleInactive() {
    _bStickHasBeenInCenter = false;
}

HUDStateVehicleInactive::~HUDStateVehicleInactive() {}

void HUDStateVehicleInactive::Exit() {}

CRC HUDStateVehicleInactive::GetStateName() {
    return CRC("HUDStateVehicleInactive");
}

}  // namespace fswth
