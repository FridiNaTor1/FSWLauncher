#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"

namespace fswth {

struct InputDeviceAtoDItem {
    unsigned short _AnalogID;
    unsigned short _DigitalID;
    int _OnThreshold;
    int _OffThreshold;
    bool _bInvert : 1;
};

struct InputDeviceDtoAItem {
    unsigned short _DigitalID;
    unsigned short _AnalogID;
    int _OnValue;
    int _OffValue;
};

struct InputDevice {
    void Cleanup();
    void ClearDigitalValues();
    void ClearAnalogValues();
    void ClearAllValues();
    void ProcessAtoD();
    void ProcessDtoA();

    unsigned char _Type;
    InputArray<unsigned char> _DigitalValue;
    InputArray<int> _AnalogValue;
    InputArray<InputDeviceAtoDItem> _AtoDMap;
    InputArray<InputDeviceDtoAItem> _DtoAMap;
};

}  // namespace fswth
