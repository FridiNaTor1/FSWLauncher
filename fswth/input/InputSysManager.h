#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"
#include "fswth/libraries/input/InputCaptureQueue.h"
#include "fswth/libraries/input/InputDevice.h"
#include "fswth/libraries/input/InputLogical.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class InputSysManager {
public:
    // 256 and 3 in the original; here the bindings' commands follow the keys and buttons (InputSysMouse.cpp)
    static constexpr unsigned int KEYBOARD_SIZE = 576, MOUSE_SIZE = 64;

    InputSysManager(const InputSysManager &) = default;
    InputSysManager();
    ~InputSysManager();
    bool Init();
    bool Setup();
    void InitAtoDMap();
    void InitMaps(bool bForce);
    void Cleanup();
    void Shutdown();
    bool IsValid() const;
    void PerMissionInit();
    void Reset();
    void Update(unsigned int dtMS);
    void BlockPrimaryCaptureQueue();
    void UnblockPrimaryCaptureQueue();
    void SetupCapture(InputCapture &Capture, CRC, void (*)(InputEventDigital &), void (*)(unsigned int),
            void (*)(InputEventAnalog &));
    void SetupDebugCapture(InputCapture &Capture, CRC, void (*)(InputEventDigital &), void (*)(unsigned int));
    bool MasterDigitalEventCallback(InputEventDigital &Event);
    void InitDevices();
    void RescaleAnalogs();
    void Clear();
    InputSysManager &operator=(const InputSysManager &) = default;

    InputArray<InputDevice *> _pLogicalDevices;
    InputArray<InputDevice> _PhysicalDevices;
    InputArray<InputLogicalDigital> _LogicalDigital;
    InputArray<InputLogicalAnalog> _LogicalAnalog;
    InputArray<InputLogicalDigital> _DebugLogicalDigital;
    InputArray<InputLogicalAnalog> _DebugLogicalAnalog;
    InputCaptureQueue _PrimaryCaptureQueue;
    InputCaptureQueue _DebugCaptureQueue;
    InputArray<InputDeviceAtoDItem> _GameDeviceAtoDMap;
    InputDevice *_pLogicalDevicesData[11];
    InputDevice _PhysicalDevicesData[10];
    InputLogicalDigital _LogicalDigitalData[87];
    InputLogicalAnalog _LogicalAnalogData[19];
    InputLogicalDigital _DebugLogicalDigitalData[24];
    InputLogicalAnalog _DebugLogicalAnalogData[9];
    unsigned char _GameDeviceDigital[4][24];
    int _GameDeviceAnalog[4][12];
    unsigned char _KeyboardDigital[KEYBOARD_SIZE];
    unsigned char _MouseDigital[MOUSE_SIZE];
    int _MouseAnalog[3];
    unsigned char *_pMapMem;
    unsigned char _PrimaryCaptureBlockCount;
    bool _bValid : 1;
    bool _bConsoleActive : 1;
    bool _MapsInitialized;
};

extern local_players::PerPlayer<InputSysManager> g_InputSysManager;

}  // namespace fswth
