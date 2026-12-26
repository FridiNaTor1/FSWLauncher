#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace InputPort {

void Init();
void Cleanup();
void SetEventCallback(void (*pCallback)(InputPortEvent &));
void (*GetEventCallback())(InputPortEvent &);
void SetEventFilter(unsigned int InputPortEventTypes);
unsigned int GetEventFilter();
void SetConnectedBits(unsigned int PortBits);
unsigned int GetConnectedBits();
void SetLockBits(unsigned int PortBits);
unsigned int GetLockBits();
void SetAcquiredBits(unsigned int PortBits);
unsigned int GetAcquiredBits();

}  // namespace InputPort

enum InputPortEventType : int {
    INPUT_PORT_EVENT_NONE, INPUT_PORT_EVENT_CONNECT, INPUT_PORT_EVENT_ACQUIRE, INPUT_PORT_EVENT_LOCK = 4,
    INPUT_PORT_EVENT_ALL = -1,
};

struct InputPortEvent {
    InputPortEventType _Type;
    unsigned int _Port;
    bool _bState : 1;
};

}  // namespace fswth
