#include "fswth/libraries/zero/ZeroTime.h"

#include <chrono>

#include "engine/once.h"

namespace fswth {

using Clock = std::chrono::steady_clock;

int64_t ZeroTime::GetCounter() {
    static const Clock::time_point start = Clock::now();
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
}

int64_t ZeroTime::GetCounterFreq() {
    return 1000000;
}

// The product with the single 0.001f, rounded once: 30 ms are 0.030000001 s
static float Seconds(uint32_t ms) {
    return static_cast<float>(static_cast<double>(ms) * static_cast<double>(0.001f));
}

ZeroTime::ZeroTime() : _bPaused(false), _lScale(1000), _fScale(1.0f) {
    Reset(0);
}

void ZeroTime::Reset(uint32_t lTimeMs) {
    _lLastCounter = GetCounter();
    _lCurrentTime = lTimeMs;
    _lCurrentStep = 0;
    _fCurrentTime = Seconds(lTimeMs);
    _fCurrentStep = 0.0f;
}

void ZeroTime::Update(uint32_t lStepMs) {
    _lLastCounter = GetCounter();
    if (_bPaused)
        lStepMs = 0;
    else if (lStepMs > 1000)
        lStepMs = 30;
    else if (lStepMs > 100)
        lStepMs = 100;
    _lCurrentTime += lStepMs;
    _lCurrentStep = lStepMs;
    _fCurrentTime = Seconds(_lCurrentTime);
    _fCurrentStep = Seconds(lStepMs);
}

void ZeroTime::Update() {
    const auto ms = static_cast<uint32_t>((GetCounter() - _lLastCounter) * 1000 / GetCounterFreq());
    Update(ms * _lScale / 1000);
}

uint32_t ZeroTime::GetRealTimeMs() {
    return static_cast<uint32_t>(GetCounter() * 1000 / GetCounterFreq());
}

float ZeroTime::GetRealTime() {
    return static_cast<float>(static_cast<double>(GetCounter()) / static_cast<double>(GetCounterFreq()));
}

ZeroTime &ZeroTime::GetSimTime() {
    return fsw::Once([]() -> auto & {
        static ZeroTime kTime;
        return kTime;
    });
}

ZeroTime &ZeroTime::GetVisTime() {
    return fsw::Once([]() -> auto & {
        static ZeroTime kTime;
        return kTime;
    });
}

}  // namespace fswth
