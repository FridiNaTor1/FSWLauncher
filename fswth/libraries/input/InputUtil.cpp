#include "fswth/libraries/input/InputUtil.h"

#include "fswth/input/InputArray.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/input/InputCaptureQueue.h"

namespace fswth {

void InputUtil::ReadAllDevices(InputArray<InputDevice> &Devices) {
    Input::ReadGameDevices(Devices);
    Input::PhysicalConversions(Devices);
}

void InputUtil::RemapCaptureQueue(const InputArray<InputDevice *> &SourceDevices, InputCaptureQueue &CaptureQueue,
        unsigned int dt) {
    if (InputCapture *capture = CaptureQueue.GetFocus())
        RemapCapture(SourceDevices, *capture, dt);
}

void InputUtil::RemapCapture(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture, unsigned int dt) {
    if (!Capture._bHasFocus)
        return;
    Input::RemapCapturePrep(Capture._LogicalDigital);
    Input::RemapCaptureDigital(SourceDevices, Capture, dt);
    Input::RemapCaptureAnalog(SourceDevices, Capture);
    Input::ProcessTickEvent(Capture, dt);
}

}  // namespace fswth
