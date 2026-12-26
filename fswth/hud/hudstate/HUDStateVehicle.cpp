#include "fswth/hud/hudstate/HUDStateVehicle.h"

#include "fswth/camera/CameraManager.h"

namespace fswth {

void HUDStateVehicle::EnterSuperstate() {
    g_CameraManager->SetAtWindow(false);
}

HUDSuperstate HUDStateVehicle::GetSuperstate() const {
    return HUD_SUPERSTATE_VEHICLE;
}

void HUDStateVehicle::ExitSuperstate() {}

HUDStateVehicle::HUDStateVehicle() {}

}  // namespace fswth
