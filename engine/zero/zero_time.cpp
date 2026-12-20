#include "zero/zero_time.h"

#include <cmath>

#include "mmi/controller.h"

namespace ZeroTime {

namespace {
ClockSource sClock = nullptr;
bool sPaused = true;      // 0x7118c8
uint32_t sTimeMs = 0;     // 0x7118b4
uint32_t sStepMs = 0;     // 0x7118b8
float sTime = 0;          // 0x7118bc
float sStep = 0;          // 0x7118c0
float sRate = 0;          // 0x7118c4
uint32_t sLast = 0;       // 0x7118cc
uint32_t sPausedAt = 0;   // 0x7118d0
int32_t sAdjust = 0;      // 0x710144
uint32_t sFrame = 0;      // dwFrame 0x7118d4

uint32_t DefaultClock() { return MMI::VBlankClockMs(); }

// FUN_00424170
void Seconds() {
    sTime = float(double(sTimeMs) / 1000.0);
    sStep = float(double(sStepMs) / 1000.0);
    sRate = sStep == 0.0f ? INFINITY : 1.0f / sStep;
}
}  // namespace

void SetClockSource(ClockSource c) { sClock = c; }

uint32_t GetSysClock() { return sClock ? sClock() : DefaultClock(); }

void Init() {
    sPaused = true;
    sFrame = 0;
    Start(0);
}

void Start(uint32_t ms) {
    sLast = GetSysClock();
    sStepMs = 100;
    sAdjust = 0;
    sTimeMs = ms;
    Seconds();
}

void Update() {
    const uint32_t clock = GetSysClock();
    const int32_t adjust = sAdjust;
    ++sFrame;
    sStepMs = clock - sLast;
    if (sStepMs > 1000) sStepMs = 30;
    if (sStepMs > 100) sStepMs = 100;
    if (sStepMs == 0) sStepMs = 1;
    if (sAdjust != 0) {
        if (sAdjust < 1 && sStepMs < uint32_t(-sAdjust)) {
            sAdjust = int32_t(sStepMs) + sAdjust;
            sStepMs = 0;
        } else {
            sAdjust = 0;
            sStepMs = sStepMs + uint32_t(adjust);
        }
    }
    if (!sPaused) sTimeMs += sStepMs;
    sLast = clock;
    Seconds();
}

void Update(uint32_t stepMs) {
    ++sFrame;
    sLast = sTimeMs;
    if (!sPaused) sTimeMs += stepMs;
    sStepMs = stepMs;
    Seconds();
}

void Pause() {
    if (!sPaused) {
        const uint32_t clock = GetSysClock();
        sPaused = true;
        sPausedAt = clock - sLast;
    }
}

void Resume() {
    if (sPaused) {
        const uint32_t clock = GetSysClock();
        sPaused = false;
        sLast = clock - sPausedAt;
    }
}

bool IsPaused() { return sPaused; }
void SetTimeMs(uint32_t ms) { sTimeMs = ms; }
uint32_t GetTimeMs() { return sTimeMs; }
uint32_t GetStepMs() { return sStepMs; }
float GetTime() { return sTime; }
float GetStep() { return sStep; }
uint32_t Frame() { return sFrame; }

}  // namespace ZeroTime
