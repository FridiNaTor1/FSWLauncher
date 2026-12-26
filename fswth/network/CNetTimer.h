#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CNetTimer {
public:
    CNetTimer(uint32_t msecs);
    CNetTimer();
    void Start(uint32_t msecs);
    void Restart();
    uint64_t GetElapsed() const;
    bool IsFinished() const;
    float GetProgress() const;

    uint64_t _start;
    uint32_t _length;
    static const uint64_t s_frequency;
};

}  // namespace fswth
