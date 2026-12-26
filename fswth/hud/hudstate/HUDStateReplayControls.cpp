#include "fswth/hud/hudstate/HUDStateReplayControls.h"

#include "fswth/camera/CameraManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDStateReplayControls::Exit() {
    g_CameraManager->_TargetPoint.x = 0.0f;
    g_CameraManager->_TargetPoint.y = 0.0f;
    g_CameraManager->_TargetPoint.z = 0.0f;
    g_CameraManager->_bTargetPointValid = false;
}

void HUDStateReplayControls::EnterSuperstate() {}

void HUDStateReplayControls::ExitSuperstate() {}

HUDStateReplayControls::HUDStateReplayControls() {}

HUDStateReplayControls::~HUDStateReplayControls() {}

void HUDStateReplayControls::Enter() {}

void HUDStateReplayControls::Update(float dt) {}

CRC HUDStateReplayControls::GetStateName() {
    return CRC("HUDStateReplayControls");
}

HUDSuperstate HUDStateReplayControls::GetSuperstate() const {
    return HUD_SUPERSTATE_REPLAY;
}

}  // namespace fswth
