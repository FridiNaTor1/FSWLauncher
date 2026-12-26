#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"

namespace fswth {

namespace InputUtil {

void ReadAllDevices(InputArray<InputDevice> &Devices);
void RemapCaptureQueue(const InputArray<InputDevice *> &SourceDevices, InputCaptureQueue &CaptureQueue,
        unsigned int dt);
void RemapCapture(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture, unsigned int dt);

}  // namespace InputUtil

}  // namespace fswth
