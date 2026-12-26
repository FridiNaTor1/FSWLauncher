#include "fswth/hud/hudstate/HUDStateDummy.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

HUDStateDummy::HUDStateDummy() {}

HUDStateDummy::~HUDStateDummy() {}

HUDSuperstate HUDStateDummy::GetSuperstate() const {
    return static_cast<HUDSuperstate>(0);
}

void HUDStateDummy::EnterSuperstate() {}

void HUDStateDummy::ExitSuperstate() {}

void HUDStateDummy::Enter() {}

void HUDStateDummy::Update(float dt) {}

void HUDStateDummy::Exit() {}

void HUDStateDummy::HandleButton(THUDButtonEvent Event, int ButtonID) {}

void HUDStateDummy::HandleInputTick(unsigned int dtMS) {}

CRC HUDStateDummy::GetStateName() {
    return CRC("HUDStateDummy");
}

}  // namespace fswth
