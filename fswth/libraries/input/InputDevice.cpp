#include "fswth/libraries/input/InputDevice.h"


namespace fswth {

void InputDevice::ProcessAtoD() {
    for (unsigned int i = 0; i < _AtoDMap.GetSize(); i++) {
        const InputDeviceAtoDItem &item = _AtoDMap[i];
        const int value = _AnalogValue[item._AnalogID];
        unsigned char &digital = _DigitalValue[item._DigitalID];
        if (digital & 0x80) {
            if (item._bInvert ? value > item._OffThreshold : value < item._OffThreshold)
                digital &= 0x7f;
        } else {
            if (item._bInvert ? value < item._OnThreshold : value > item._OnThreshold)
                digital |= 0x80;
        }
    }
}

void InputDevice::ProcessDtoA() {
    for (unsigned int i = 0; i < _DtoAMap.GetSize(); i++) {
        const InputDeviceDtoAItem &item = _DtoAMap[i];
        _AnalogValue[item._AnalogID] = _DigitalValue[item._DigitalID] ? item._OnValue : item._OffValue;
    }
}

void InputDevice::ClearDigitalValues() {
    for (unsigned int i = 0; i < _DigitalValue.GetSize(); i++)
        _DigitalValue[i] = 0;
}

void InputDevice::ClearAnalogValues() {
    for (unsigned int i = 0; i < _AnalogValue.GetSize(); i++)
        _AnalogValue[i] = 0;
}

void InputDevice::Cleanup() {
    _DigitalValue.Cleanup();
    _AnalogValue.Cleanup();
    _AtoDMap.Cleanup();
    _DtoAMap.Cleanup();
}

void InputDevice::ClearAllValues() {
    ClearDigitalValues();
    ClearAnalogValues();
}

}  // namespace fswth
