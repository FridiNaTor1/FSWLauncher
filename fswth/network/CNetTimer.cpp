#include "fswth/network/CNetTimer.h"

#include <algorithm>

#include "fswth/runtime/frame.h"

namespace fswth {

// In ms here
const uint64_t CNetTimer::s_frequency = 1000;

CNetTimer::CNetTimer() : _start(0), _length(0) {
}

CNetTimer::CNetTimer(uint32_t msecs) {
    Start(msecs);
}

void CNetTimer::Start(uint32_t msecs) {
    Restart();
    _length = msecs;
}

void CNetTimer::Restart() {
    _start = frame::TimeMs();
}

uint64_t CNetTimer::GetElapsed() const {
    return frame::TimeMs() - _start;
}

bool CNetTimer::IsFinished() const {
    return GetElapsed() >= _length;
}

float CNetTimer::GetProgress() const {
    return std::min(static_cast<float>(GetElapsed()) / static_cast<float>(_length), 1.0f);
}

}  // namespace fswth
