#include "fswth/libraries/input/InputXB.h"

#include "fswth/input/InputArray.h"
#include "fswth/libraries/input/InputDevice.h"
#include "fswth/libraries/input/InputPort.h"
#include "fswth/runtime/gamepad.h"

namespace fswth {

XBController g_Controller[4];
[[maybe_unused]] static bool s_bInitialized;

void InputXB::ReadGameDevices(InputArray<InputDevice> &Devices) {
    for (unsigned int port = 0; port < 4; port++) {
        XBController &controller = g_Controller[port];
        const gamepad::State &state = gamepad::Get(port);
        const unsigned int bit = 1u << port;
        if (!state.connected && controller.hDevice) {
            controller.hDevice = nullptr;
            InputPort::SetConnectedBits(InputPort::GetConnectedBits() & ~bit);
        }
        controller.bInserted = false;
        if (state.connected && !controller.hDevice) {
            controller = {};
            controller.hDevice = &controller;
            controller.bInserted = true;
            InputPort::SetConnectedBits(InputPort::GetConnectedBits() | bit);
        }
        if (!controller.hDevice)
            continue;
        InputDevice &device = Devices[port];
        for (unsigned int i = 0; i < 8; i++)
            device._DigitalValue[i] = state.buttons & 1u << i ? 0x80 : 0;
        for (unsigned int i = 0; i < 8; i++)
            device._AnalogValue[i] = state.analog[i];
        device._AnalogValue[8] = state.leftX;
        device._AnalogValue[9] = state.leftY;
        device._AnalogValue[10] = state.rightX;
        device._AnalogValue[11] = state.rightY;
        _XINPUT_RUMBLE &rumble = controller.m_Feedback.Rumble;
        if (rumble.wLeftMotorSpeed != controller._pendingLeftMotorSpeed ||
                rumble.wRightMotorSpeed != controller._pendingRightMotorSpeed) {
            rumble.wLeftMotorSpeed = controller._pendingLeftMotorSpeed;
            rumble.wRightMotorSpeed = controller._pendingRightMotorSpeed;
            gamepad::SetMotors(port, {rumble.wLeftMotorSpeed, rumble.wRightMotorSpeed});
        }
    }
}

bool InputXB::Init() {
    if (s_bInitialized)
        return false;
    for (XBController &controller : g_Controller)
        controller = {};
    s_bInitialized = true;
    return true;
}

void InputXB::Cleanup() {
    if (!s_bInitialized)
        return;
    for (XBController &controller : g_Controller)
        controller.hDevice = nullptr;
    s_bInitialized = false;
}

void InputXB::SetFeedback(InputDeviceID DeviceID, const unsigned short *pStrengthArray, unsigned int ArraySize) {
    XBController &controller = g_Controller[DeviceID];
    if (!controller.hDevice)
        return;
    controller._pendingLeftMotorSpeed = ArraySize > 0 ? pStrengthArray[0] : 0;
    controller._pendingRightMotorSpeed = ArraySize > 1 ? pStrengthArray[1] : 0;
}

}  // namespace fswth
