#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

namespace InputXB {

void ReadGameDevices(InputArray<InputDevice> &Devices);
bool Init();
void Cleanup();
void SetFeedback(InputDeviceID DeviceID, const unsigned short *pStrengthArray, unsigned int ArraySize);

}  // namespace InputXB

struct XBController {
    _XINPUT_CAPABILITIES caps;
    _XINPUT_FEEDBACK m_Feedback;
    unsigned short _pendingLeftMotorSpeed;
    unsigned short _pendingRightMotorSpeed;
    void *hDevice;
    bool bInserted;
};

extern XBController g_Controller[4];

}  // namespace fswth
