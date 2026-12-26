#include "fswth/libraries/input/Input.h"

#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/input/InputArray.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/input/InputDevice.h"
#include "fswth/libraries/input/InputPort.h"
#include "fswth/libraries/input/InputProperties.h"
#include "fswth/libraries/input/InputXB.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

static bool s_bInitialized;
static bool s_bActive;
static InputKeyCapture s_InputKeyCaptureQueue;

bool Input::Init() {
    if (s_bInitialized)
        return false;
    InputPort::Init();
    if (!InputXB::Init())
        return false;
    s_bActive = true;
    s_bInitialized = true;
    return true;
}

void Input::Cleanup() {
    if (!s_bInitialized)
        return;
    InputXB::Cleanup();
    InputPort::Cleanup();
    s_bInitialized = false;
}

bool Input::IsValid() {
    return s_bInitialized;
}

void Input::SetActiveState(bool bActive) {
    s_bActive = bActive;
}

bool Input::GetActiveState() {
    return s_bActive;
}

void Input::ReadGameDevices(InputArray<InputDevice> &GameDevices) {
    if (s_bActive)
        InputXB::ReadGameDevices(GameDevices);
    mission_mouse::ReadDevices(GameDevices);
}

void Input::PhysicalConversions(InputArray<InputDevice> &Devices) {
    for (unsigned int i = 0; i < Devices.GetSize(); i++) {
        Devices[i].ProcessAtoD();
        Devices[i].ProcessDtoA();
    }
}

void Input::RemapCapturePrep(InputArray<InputLogicalDigital> &LogicalDigital) {
    for (unsigned int i = 0; i < LogicalDigital.GetSize(); i++) {
        InputLogicalDigital &state = LogicalDigital[i];
        state._bPrevLogical = state._bLogical;
        state._bLogical = false;
        state._bPhysical = false;
    }
}

void Input::RemapCaptureDigital(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture,
        unsigned int dt) {
    for (InputMap *map = Capture._pInputMap; map; map = map->_pNextMap) {
        for (unsigned int i = 0; i < map->_DigitalMap.GetSize(); i++) {
            InputMapDigitalItem &item = map->_DigitalMap[i];
            const InputDevice *device = SourceDevices[item._DeviceIndex];
            if (!device)
                continue;
            // Several buttons may give the same logical ID: each goes through with its own state
            item._bPrevLogical = item._bLogical;
            item._bPhysical = false;
            item._bLogical = false;
            const InputLogicalDigital before = Capture._LogicalDigital[item._LogicalID];
            InputLogicalDigital &state = Capture._LogicalDigital[item._LogicalID];
            state._bLogical = false;
            state._bPhysical = false;
            state._bPrevLogical = item._bPrevLogical;
            state._bWaitForClear = item._bWaitForClear;
            if (device->_DigitalValue[item._PhysicalID] & 0x80) {
                item._bPhysical = true;
                state._bPhysical = true;
            }
            state._Event = item._Event;
            state._Action = item._Action;
            state._Param = item._Param;
            RemapCaptureFinalize(state);
            item._bWaitForClear = state._bWaitForClear;
            item._bLogical = state._bLogical;
            ProcessDigitalEvent(Capture, item._PhysicalID, item._DeviceIndex, item._LogicalID, dt);
            state._bLogical |= before._bLogical;
            state._bLogical |= before._bPhysical;
            state._bLogical |= before._bPrevLogical;
            // A key that is up doesn't hide the controller's button that is down
            if (item._DeviceIndex >= INPUT_DEVICE_KEYBOARD)
                state._bPhysical |= before._bPhysical;
        }
    }
}

void Input::RemapCaptureAnalog(const InputArray<InputDevice *> &SourceDevices, InputCapture &Capture) {
    for (InputMap *map = Capture._pInputMap; map; map = map->_pNextMap) {
        for (unsigned int i = 0; i < map->_AnalogMap.GetSize(); i++) {
            const InputMapAnalogItem &item = map->_AnalogMap[i];
            InputLogicalAnalog &state = Capture._LogicalAnalog[item._LogicalID];
            if (const InputDevice *device = SourceDevices[item._DeviceIndex])
                state._Value = device->_AnalogValue[item._PhysicalID];
            state._Action = item._Action;
            state._Param = item._Param;
            ProcessAnalogEvent(Capture, item._PhysicalID, item._DeviceIndex, item._LogicalID);
        }
    }
}

void Input::RemapCaptureFinalize(InputLogicalDigital &state) {
    if (state._bWaitForClear && state._bPhysical)
        return;
    state._bWaitForClear = false;
    state._bLogical = state._bPhysical;
}

void Input::ProcessDigitalEvent(InputCapture &Capture, int PhysicalID, int DeviceID, unsigned short DigitalID,
        unsigned int dt) {
    if (!Capture._bHasFocus || !Capture._pDigitalEventCallback)
        return;
    InputLogicalDigital &state = Capture._LogicalDigital[DigitalID];
    if (state._bWaitForClear)
        return;
    InputEventDigital event = {};
    event._PhysicalID = PhysicalID;
    event._DeviceID = DeviceID;
    event._DigitalID = DigitalID;
    event._pCapture = &Capture;
    if (state._bLogical == state._bPrevLogical) {
        if (!state._bLogical)
            return;
        if (dt <= state._RepeatCDTimer) {
            state._RepeatCDTimer -= static_cast<unsigned short>(dt);
            return;
        }
        state._RepeatCDTimer = static_cast<unsigned short>(InputProperty::Get(INPUT_PROPERTY_REPEAT_INTERVAL));
        event._RepeatCount = ++state._RepeatCount;
        event._Type = INPUT_EVENT_DIGITAL_REPEAT;
    } else if (state._bLogical) {
        state._RepeatCDTimer = static_cast<unsigned short>(InputProperty::Get(INPUT_PROPERTY_REPEAT_DELAY));
        state._RepeatCount = 0;
        event._Type = INPUT_EVENT_DIGITAL_DOWN | INPUT_EVENT_DIGITAL_REPEAT;
    } else {
        event._RepeatCount = state._RepeatCount;
        event._Type = INPUT_EVENT_DIGITAL_UP;
        (*Capture._pDigitalEventCallback)(event);
        state._RepeatCDTimer = 0;
        state._RepeatCount = 0;
        return;
    }
    (*Capture._pDigitalEventCallback)(event);
    if (!event._bChanged)
        return;
    // The callback switched to another input map: the button counts as held there, not as pressed again
    for (InputMap *map = Capture._pInputMap; map; map = map->_pNextMap) {
        for (unsigned int i = 0; i < map->_DigitalMap.GetSize(); i++) {
            InputMapDigitalItem &item = map->_DigitalMap[i];
            if (item._PhysicalID == PhysicalID && item._DeviceIndex == DeviceID) {
                item._bWaitForClear = false;
                item._bLogical = true;
                item._bPhysical = true;
            }
        }
    }
}

void Input::ProcessAnalogEvent(InputCapture &Capture, int PhysicalID, int DeviceID, unsigned short AnalogID) {
    if (!Capture._pAnalogEventCallback || !Capture._bHasFocus)
        return;
    InputEventAnalog event = {};
    event._PhysicalID = PhysicalID;
    event._DeviceID = DeviceID;
    event._AnalogID = AnalogID;
    event._pCapture = &Capture;
    (*Capture._pAnalogEventCallback)(event);
}

void Input::ProcessTickEvent(InputCapture &Capture, unsigned int dt) {
    if (Capture._bHasFocus && Capture._pTickCallback)
        (*Capture._pTickCallback)(dt);
}

void Input::SetKeyFocus(InputKeyCapture *pInputKeyCapture) {
    if (pInputKeyCapture) {
        pInputKeyCapture->Unlink();
        pInputKeyCapture->LinkAfter(&s_InputKeyCaptureQueue);
    }
}

void Input::ReleaseKeyFocus(InputKeyCapture *pInputKeyCapture) {
    if (pInputKeyCapture)
        pInputKeyCapture->Unlink();
}

InputKeyCapture *Input::GetKeyCapture() {
    return s_InputKeyCaptureQueue.IsLinked() ? s_InputKeyCaptureQueue._pNext : nullptr;
}

InputKeyCapture &Input::GetKeyCaptureQueue() {
    return s_InputKeyCaptureQueue;
}

void Input::ProcessKeyEvent(InputKeyEvent &KeyEvent) {
    InputKeyCapture *capture = GetKeyCapture();
    if (capture && capture->_pKeyEventCallback) {
        KeyEvent._pCapture = capture;
        (*capture->_pKeyEventCallback)(KeyEvent);
    }
}

void Input::SetFeedback(InputDeviceID DeviceID, const unsigned short *pLevelArray, unsigned int ArraySize) {
    InputXB::SetFeedback(DeviceID, pLevelArray, ArraySize);
}

}  // namespace fswth
