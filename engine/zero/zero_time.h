#pragma once
// ZeroTime (Zero library, [inferred] after C:/FSW/LIBRARIES/SOURCE/ZERO/PS2/ZeroFile.cpp; SLES_531.14 0x424068..0x424478):
// the game clock in milliseconds. Every simulation step reads its dt from here (ZeroTime::GetStep).
//   GetSysClock 0x424068   (MMI::TimerGet - gBOLTStartTime) in ms (the EE COUNT at 294.912 MHz: * 2^22 >> 32 / 288)
//   Init 0x4240a8          paused, frame 0, Start(0)
//   Start 0x4243e8         last = GetSysClock, step 100 ms, the adjustment 0, time = t; FUN_00424170
//   Update() 0x424268      step = clock - last (above 1000 -> 30, then at most 100, 0 -> 1; the one-shot adjustment
//                          0x710144 (never written in this build) folded in), time += step unless paused, last = clock
//   Update(ms) 0x424388    a fixed step (CReplayManager: replays and the network game's 66 ms)
//   Pause 0x4240d8 / Resume 0x424120  keep the clock's offset over the pause
//   FUN_00424170           seconds: time / 1000.0, step / 1000.0, 1 / step (INFINITY for 0)
// Who drives it in a single-player mission: MissionHandler::ProcessCommon -> CReplayManager::Update ->
// UpdateRecord -> UpdateSinglePlayer 0x197c98: Update() (the measured frame time), or Update(1000 / speed) when the
// replay speed +0x128 is set. On the PS2 the main loop is locked to the PAL VBlank (MMI::WaitVSync), so at full
// frame rate the measured step is the VBlank period, 20 ms; PCSX2 shows 13..30 ms around that average (its EE timer
// against its frame pacing). The NTSC executable (SLUS-211.45) has the same code on a 59.94 Hz VBlank: steps of
// 16 / 17 ms. The port's clock source is the VBlank counter (SetClockSource; default MMI::VBlankClockMs: 20 ms per
// VBlank at 50 Hz, 1000 / 60 at 60 Hz): the hardware at full rate, and deterministic for recorded routes.
#include <cstdint>

namespace ZeroTime {

using ClockSource = uint32_t (*)();  // milliseconds
void SetClockSource(ClockSource c);  // nullptr: the default (MMI::VBlankClockMs)

uint32_t GetSysClock();
void Init();
void Start(uint32_t ms);
void Update();
void Update(uint32_t stepMs);
void Pause();
void Resume();
bool IsPaused();
void SetTimeMs(uint32_t ms);
uint32_t GetTimeMs();
uint32_t GetStepMs();
float GetTime();
float GetStep();
uint32_t Frame();  // dwFrame 0x7118d4

}  // namespace ZeroTime
