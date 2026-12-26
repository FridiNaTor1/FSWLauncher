#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"

namespace fswth {

namespace Input {

bool Init();
void Cleanup();
bool IsValid();
void SetActiveState(bool bActive);
bool GetActiveState();
void ReadGameDevices(InputArray<InputDevice> &GameDevices);
void PhysicalConversions(InputArray<InputDevice> &Devices);
void RemapCapturePrep(InputArray<InputLogicalDigital> &LogicalDigital);
void RemapCaptureDigital(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture, unsigned int dt);
void RemapCaptureAnalog(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture);
void RemapCaptureFinalize(InputLogicalDigital &state);
void ProcessDigitalEvent(InputCapture &Capture, int PhysicalID, int DeviceID, unsigned short DigitalID,
        unsigned int dt);
void ProcessAnalogEvent(InputCapture &Capture, int PhysicalID, int DeviceID, unsigned short AnalogID);
void ProcessTickEvent(InputCapture &Capture, unsigned int dt);
void SetKeyFocus(InputKeyCapture *pInputKeyCapture);
void ReleaseKeyFocus(InputKeyCapture *pInputKeyCapture);
InputKeyCapture *GetKeyCapture();
InputKeyCapture &GetKeyCaptureQueue();
void ProcessKeyEvent(InputKeyEvent &KeyEvent);
void SetFeedback(InputDeviceID DeviceID, const unsigned short *pLevelArray, unsigned int ArraySize);

}  // namespace Input

enum InputDeviceID : int {
    INPUT_DEVICE_GAME_00, INPUT_DEVICE_GAME_01, INPUT_DEVICE_GAME_02, INPUT_DEVICE_GAME_03, INPUT_DEVICE_GAME_04,
    INPUT_DEVICE_GAME_05, INPUT_DEVICE_GAME_06, INPUT_DEVICE_GAME_07, INPUT_DEVICE_KEYBOARD, INPUT_DEVICE_MOUSE,
    INPUT_DEVICE_COUNT,
};

}  // namespace fswth
