#include "fswth/input/InputSysManager.h"

#include <cstring>

#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysMapManager.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/input/InputUtil.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/runtime/local_players.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

local_players::PerPlayer<InputSysManager> g_InputSysManager;

// The analog buttons and triggers, then each direction of the sticks
static InputDeviceAtoDItem s_AtoDData[16] = {
    {0, 8, 48, 32, false},
    {1, 9, 48, 32, false},
    {2, 10, 48, 32, false},
    {3, 11, 48, 32, false},
    {4, 12, 48, 32, false},
    {5, 13, 48, 32, false},
    {6, 14, 48, 32, false},
    {7, 15, 48, 32, false},
    {8, 16, -22936, -19660, true},
    {8, 17, 22936, 19660, false},
    {9, 18, 22936, 19660, false},
    {9, 19, -22936, -19660, true},
    {10, 20, -22936, -19660, true},
    {10, 21, 22936, 19660, false},
    {11, 22, 22936, 19660, false},
    {11, 23, -22936, -19660, true},
};

bool InputSysManager::Init() {
    if (!Input::Init())
        return false;
    g_InputSysPort->Setup();
    InitDevices();
    return Setup();
}

bool InputSysManager::Setup() {
    _bValid = true;
    return true;
}

void InputSysManager::Cleanup() {
    _PrimaryCaptureQueue.ReleaseAll();
    _DebugCaptureQueue.ReleaseAll();
    _LogicalDigital.Cleanup();
    _LogicalAnalog.Cleanup();
    _DebugLogicalDigital.Cleanup();
    _DebugLogicalAnalog.Cleanup();
    g_InputSysMapManager->Cleanup();
    delete[] _pMapMem;
    _pMapMem = nullptr;
    Clear();
}

void InputSysManager::Shutdown() {
    Cleanup();
    for (InputDevice *&device : _pLogicalDevicesData)
        device = nullptr;
    _pLogicalDevices.Cleanup();
    for (unsigned int i = 0; i < _PhysicalDevices.GetSize(); i++)
        _PhysicalDevices[i].Cleanup();
    _PhysicalDevices.Cleanup();
    _GameDeviceAtoDMap.Cleanup();
}

void InputSysManager::Reset() {
    _PrimaryCaptureQueue.ResetFocus();
    _DebugCaptureQueue.ResetFocus();
    _bConsoleActive = false;
}

void InputSysManager::Update(unsigned int dtMS) {
    if (ZeroConsole::Get().IsActive() != _bConsoleActive)
        _bConsoleActive = ZeroConsole::Get().IsActive();
    g_InputSysRumbleManager->Update(dtMS * 0.001f);
    InputUtil::ReadAllDevices(_PhysicalDevices);
    RescaleAnalogs();
    InputUtil::RemapCaptureQueue(_pLogicalDevices, _DebugCaptureQueue, dtMS);
    if (_PrimaryCaptureBlockCount == 0)
        InputUtil::RemapCaptureQueue(_pLogicalDevices, _PrimaryCaptureQueue, dtMS);
}

void InputSysManager::BlockPrimaryCaptureQueue() {
    if (_PrimaryCaptureBlockCount++ == 0)
        _PrimaryCaptureQueue.ResetFocus();
}

void InputSysManager::UnblockPrimaryCaptureQueue() {
    if (--_PrimaryCaptureBlockCount == 0)
        _PrimaryCaptureQueue.ResetFocus();
}

void InputSysManager::SetupCapture(InputCapture &Capture, CRC MapCRC, void (*pDigitalCB)(InputEventDigital &),
        void (*pTickCB)(unsigned int), void (*pAnalogCB)(InputEventAnalog &)) {
    _LogicalDigital.ShareDataWith(Capture._LogicalDigital);
    _LogicalAnalog.ShareDataWith(Capture._LogicalAnalog);
    Capture._pDigitalEventCallback = pDigitalCB;
    Capture._pTickCallback = pTickCB;
    Capture._pAnalogEventCallback = pAnalogCB;
    Capture.SetInputMap(g_InputSysMapManager->GetInputMap(MapCRC));
}

void InputSysManager::SetupDebugCapture(InputCapture &Capture, CRC MapCRC, void (*pDigitalCB)(InputEventDigital &),
        void (*pTickCB)(unsigned int)) {
    _DebugLogicalDigital.ShareDataWith(Capture._LogicalDigital);
    _DebugLogicalAnalog.ShareDataWith(Capture._LogicalAnalog);
    Capture._pTickCallback = pTickCB;
    Capture._pDigitalEventCallback = pDigitalCB;
    Capture.SetInputMap(g_InputSysMapManager->GetInputMap(MapCRC));
}

bool InputSysManager::MasterDigitalEventCallback(InputEventDigital &Event) {
    if (!(Event._Type & INPUT_EVENT_DIGITAL_DOWN))
        return false;
    switch (Event._DigitalID) {
        case 84:  // COMMON_PAUSE_MENU
            CMenuSystem::Get().RequestMenu(CMenuSystem::REQUEST_PAUSE_MENU);
            return true;
        case 85:  // COMMON_REPORTING_MENU
            if (g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE)
                CHUDCmd::Get().RequestReportingMode();
            return true;
        case 86:  // COMMON_CHAT
            return true;
    }
    return false;
}

void InputSysManager::InitDevices() {
    InitAtoDMap();
    _pLogicalDevices.Init(_pLogicalDevicesData, 11, 11);
    _PhysicalDevices.Init(_PhysicalDevicesData, 10, 10);
    for (unsigned int i = 0; i < _PhysicalDevices.GetSize(); i++)
        _pLogicalDevices[i] = &_PhysicalDevices[i];
    for (unsigned int i = 0; i < 4; i++) {
        _PhysicalDevices[i]._DigitalValue.Init(_GameDeviceDigital[i], 24, 24);
        _PhysicalDevices[i]._AnalogValue.Init(_GameDeviceAnalog[i], 12, 12);
        _GameDeviceAtoDMap.ShareDataWith(_PhysicalDevices[i]._AtoDMap);
    }
    _PhysicalDevices[INPUT_DEVICE_KEYBOARD]._DigitalValue.Init(_KeyboardDigital, KEYBOARD_SIZE, KEYBOARD_SIZE);
    _PhysicalDevices[INPUT_DEVICE_MOUSE]._DigitalValue.Init(_MouseDigital, MOUSE_SIZE, MOUSE_SIZE);
    _PhysicalDevices[INPUT_DEVICE_MOUSE]._AnalogValue.Init(_MouseAnalog, 3, 3);
}

void InputSysManager::InitAtoDMap() {
    _GameDeviceAtoDMap.Init(s_AtoDData, 16, 16);
}

void InputSysManager::PerMissionInit() {
    Reset();
}

// The triggers get the range of the sticks
void InputSysManager::RescaleAnalogs() {
    for (unsigned int i = 0; i < 4; i++) {
        InputArray<int> &analog = _PhysicalDevices[i]._AnalogValue;
        analog[6] = analog[6] * 0x7fff / 0xff;
        analog[7] = analog[7] * 0x7fff / 0xff;
    }
}

void InputSysManager::Clear() {
    for (InputLogicalDigital &state : _LogicalDigitalData)
        state = {};
    for (InputLogicalAnalog &state : _LogicalAnalogData)
        state = {};
    for (InputLogicalDigital &state : _DebugLogicalDigitalData)
        state = {};
    for (InputLogicalAnalog &state : _DebugLogicalAnalogData)
        state = {};
    std::memset(_KeyboardDigital, 0, sizeof _KeyboardDigital);
    std::memset(_MouseDigital, 0, sizeof _MouseDigital);
    std::memset(_MouseAnalog, 0, sizeof _MouseAnalog);
    std::memset(_GameDeviceDigital, 0, sizeof _GameDeviceDigital);
    std::memset(_GameDeviceAnalog, 0, sizeof _GameDeviceAnalog);
    _pMapMem = nullptr;
    _PrimaryCaptureBlockCount = 0;
    _bValid = false;
    _bConsoleActive = false;
    _MapsInitialized = false;
}

void InputSysManager::InitMaps(bool bForce) {
    Setup();
    if (_MapsInitialized && !bForce)
        return;
    const unsigned int size = InputSysMapManager::GetRequiredDataSize();
    _pMapMem = new unsigned char[size];
    g_InputSysMapManager->InitDefaults(_pMapMem, size);
    _LogicalDigital.Init(_LogicalDigitalData, 87, 87);
    _LogicalAnalog.Init(_LogicalAnalogData, 19, 19);
    _DebugLogicalDigital.Init(_DebugLogicalDigitalData, 24, 24);
    _DebugLogicalAnalog.Init(_DebugLogicalAnalogData, 9, 9);
    _MapsInitialized = true;
}

bool InputSysManager::IsValid() const {
    return _bValid;  // inlined
}

InputSysManager::InputSysManager() : _pLogicalDevicesData(), _PhysicalDevicesData() {
    Clear();
}

InputSysManager::~InputSysManager() = default;

}  // namespace fswth
