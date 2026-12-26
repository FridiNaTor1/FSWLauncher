#include "fswth/input/InputSysPort.h"

#include "fswth/input/InputCallbackManager.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/input/InputPort.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

local_players::PerPlayer<InputSysPort> g_InputSysPort;

void InputSysPort::Setup() {
    InputPort::SetEventFilter(INPUT_PORT_EVENT_CONNECT | INPUT_PORT_EVENT_ACQUIRE);
}

// Those of all players at this machine
static void LockPorts() {
    unsigned int bits = 0;
    local_players::ForEach([&] {
        if (g_InputSysPort->_bPrimaryPortValid)
            bits |= 1u << g_InputSysPort->_PrimaryPort;
    });
    InputPort::SetLockBits(bits);
}

void InputSysPort::SetPrimaryPort(unsigned int Port) {
    if (Port >= 4)
        return;
    ClearPrimaryPort();
    _bPrimaryPortValid = true;
    _PrimaryPort = Port;
    g_InputSysManager->_pLogicalDevices[INPUT_DEVICE_COUNT] = &g_InputSysManager->_PhysicalDevices[Port];
    LockPorts();
}

void InputSysPort::ClearPrimaryPort() {
    g_InputSysManager->_pLogicalDevices[INPUT_DEVICE_COUNT] = nullptr;
    _PrimaryPort = 0;
    _bPrimaryPortValid = false;
    LockPorts();
}

bool InputSysPort::IsControllerDisconnected() {
    return _bPrimaryPortValid && !(InputPort::GetConnectedBits() & 1u << _PrimaryPort);
}

InputSysPort::InputSysPort() : _PrimaryPort(0), _bPrimaryPortValid(false) {}

void InputSysPort::Cleanup() {
    ClearPrimaryPort();
}

unsigned int InputSysPort::GetPrimaryPort() const {
    return _PrimaryPort;  // inlined
}

bool InputSysPort::IsPrimaryPortValid() const {
    return _bPrimaryPortValid;  // inlined
}

}  // namespace fswth
