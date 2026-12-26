#include "fswth/hud/hudstate/HUDState.h"

#include "fswth/hud/HUD.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

void HUDState::SetInputMap() {
    g_HUD->SetHUDStateCaptureFocus(GetStateName());
}

void HUDState::ReleaseInputMap() {
    g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&g_HUD->_HUDStateInputCapture);
}

HUDState::HUDState() {
    _bStateLocked = false;
}

void HUDState::Cleanup() {
    _bStateLocked = false;
}

void HUDState::SetStateLocked(bool bLocked) {
    _bStateLocked = bLocked;
}

bool HUDState::IsStateLocked() {
    return _bStateLocked;
}

}  // namespace fswth
