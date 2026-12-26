#pragma once
#include "fswth/fwd.h"

namespace fswth {

// A game clock. The simulation gets its step from outside; the real time ones only feed clocks and never the game.
class ZeroTime {
public:
    static ZeroTime &GetSimTime();
    static ZeroTime &GetVisTime();
    static uint32_t GetRealTimeMs();
    static float GetRealTime();
    ZeroTime();
    void Reset(uint32_t lTimeMs);
    void Pause(bool bPause) { _bPaused = bPause; }
    bool IsPaused() const { return _bPaused; }
    // At most 100 ms; more than a second (a halt in the debugger) counts as 30
    void Update(uint32_t lStepMs);
    // By the real time since the last call
    void Update();
    uint32_t GetTimeMs() const { return _lCurrentTime; }
    uint32_t GetStepMs() const { return _lCurrentStep; }
    float GetTime() const { return _fCurrentTime; }
    float GetStep() const { return _fCurrentStep; }
    void SetScale(float fScale) {
        _fScale = fScale;
        _lScale = static_cast<uint32_t>(fScale * 1000.0f);
    }
    float GetScale() const { return _fScale; }
    static int64_t GetCounter();
    static int64_t GetCounterFreq();

    int64_t _lLastCounter;
    bool _bPaused;
    uint32_t _lScale;
    float _fScale;
    uint32_t _lCurrentTime;
    uint32_t _lCurrentStep;
    float _fCurrentTime;
    float _fCurrentStep;
};

}  // namespace fswth
