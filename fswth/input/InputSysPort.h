#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class InputSysPort {
public:
    InputSysPort(const InputSysPort &) = default;
    InputSysPort();
    ~InputSysPort() = default;
    void Setup();
    void Cleanup();
    void SetPrimaryPort(unsigned int Port);
    void ClearPrimaryPort();
    unsigned int GetPrimaryPort() const;
    bool IsPrimaryPortValid() const;
    bool IsControllerDisconnected();
    InputSysPort &operator=(const InputSysPort &) = default;

    unsigned int _PrimaryPort;
    bool _bPrimaryPortValid : 1;
};

extern local_players::PerPlayer<InputSysPort> g_InputSysPort;

}  // namespace fswth
