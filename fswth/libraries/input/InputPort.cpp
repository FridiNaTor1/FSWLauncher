#include "fswth/libraries/input/InputPort.h"

#include "fswth/libraries/input/Input.h"

namespace fswth {

[[maybe_unused]] static int s_InputPortEventFilter = -1;
[[maybe_unused]] static unsigned int s_InputPortConnectedBits;
[[maybe_unused]] static unsigned int s_InputPortLockBits;
[[maybe_unused]] static unsigned int s_InputPortAcquiredBits;
[[maybe_unused]] static void (*s_pPortEventCallback)(InputPortEvent &);

void ProcessCallback(InputPortEventType Type, unsigned int PrevBits, unsigned int NewBits) {
    if (PrevBits == NewBits)
        return;
    InputPortEvent event = {};
    event._Type = Type;
    for (event._Port = 0; event._Port < INPUT_DEVICE_COUNT; event._Port++) {
        const unsigned int bit = 1u << event._Port;
        event._bState = (NewBits & bit) != 0;
        if (event._bState != ((PrevBits & bit) != 0))
            (*s_pPortEventCallback)(event);
    }
}

void InputPort::Init() {
    Cleanup();
}

void InputPort::Cleanup() {
    s_InputPortConnectedBits = 0;
    s_InputPortLockBits = 0;
    s_InputPortAcquiredBits = 0;
    s_pPortEventCallback = nullptr;
    s_InputPortEventFilter = INPUT_PORT_EVENT_ALL;
}

void InputPort::SetEventCallback(void (*pCallback)(InputPortEvent &)) {
    s_pPortEventCallback = pCallback;
}

void (*InputPort::GetEventCallback())(InputPortEvent &) {
    return s_pPortEventCallback;
}

void InputPort::SetEventFilter(unsigned int InputPortEventTypes) {
    s_InputPortEventFilter = InputPortEventTypes;
}

unsigned int InputPort::GetEventFilter() {
    return s_InputPortEventFilter;
}

void InputPort::SetConnectedBits(unsigned int PortBits) {
    const unsigned int previous = s_InputPortConnectedBits;
    s_InputPortConnectedBits = PortBits;
    if (PortBits != previous && s_pPortEventCallback && s_InputPortEventFilter & INPUT_PORT_EVENT_CONNECT)
        ProcessCallback(INPUT_PORT_EVENT_CONNECT, previous, PortBits);
}

unsigned int InputPort::GetConnectedBits() {
    return s_InputPortConnectedBits;
}

void InputPort::SetLockBits(unsigned int PortBits) {
    const unsigned int previous = s_InputPortLockBits;
    s_InputPortLockBits = PortBits;
    if (PortBits != previous && s_pPortEventCallback && s_InputPortEventFilter & INPUT_PORT_EVENT_LOCK)
        ProcessCallback(INPUT_PORT_EVENT_LOCK, previous, PortBits);
}

unsigned int InputPort::GetLockBits() {
    return s_InputPortLockBits;
}

void InputPort::SetAcquiredBits(unsigned int PortBits) {
    const unsigned int previous = s_InputPortAcquiredBits;
    s_InputPortAcquiredBits = PortBits;
    if (PortBits != previous && s_pPortEventCallback && s_InputPortEventFilter & INPUT_PORT_EVENT_ACQUIRE)
        ProcessCallback(INPUT_PORT_EVENT_ACQUIRE, previous, PortBits);
}

unsigned int InputPort::GetAcquiredBits() {
    return s_InputPortAcquiredBits;
}

}  // namespace fswth
