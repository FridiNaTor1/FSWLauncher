#include "fswth/hud/hudstate/HUDStateVehicleRadar.h"

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDStateVehicleRadar::Enter() {
    _bRadarLocked = CHUDCmd::Get().GetViewedCore() == nullptr;
    g_HUDRadar->SetEnable(true);
    g_InputSysManager->_LogicalDigital[0x3f]._bPhysical = true;
}

void HUDStateVehicleRadar::Update(float dt) {}

void HUDStateVehicleRadar::Exit() {
    g_HUDRadar->SetEnable(false);
}

HUDStateVehicleRadar::HUDStateVehicleRadar() {
    _bRadarLocked = false;
}

HUDStateVehicleRadar::~HUDStateVehicleRadar() {}

CRC HUDStateVehicleRadar::GetStateName() {
    return CRC("HUDStateVehicleRadar");
}

}  // namespace fswth
