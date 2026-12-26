#pragma once
// One turn of the original's main loop as the platform sees it: window events, the controllers' state, recorded input.
#include <cstdint>
#include <filesystem>

namespace fsw::input {
struct InputFrame;
struct KbmState;
struct PadState;
}

namespace fswth::frame {

struct Options {
    bool hidden = false;            // no window, no keyboard; the clock still runs
    bool devices = false;           // hidden all the same with controllers and events, for tests of those
    std::filesystem::path input;    // a recorded input file or text route (engine/platform/input_frame.h)
    std::uint32_t step = 0;         // ms per frame in place of the real time: the same run every time; 0: real time
    bool realTime = false;          // TimeMs is real all the same: tests with several machines
    // ms of a mission's first step: the original measures the loading; more than a second counts as 30, less as 100
    std::uint32_t firstStep = 30;
    std::uint32_t last = 0;         // ends the run after this many frames; 0: never
};
bool Init(const Options &options);
void Shutdown();

// For tests: from now on this is what the devices say
void SetInput(const fsw::input::InputFrame &input);

// Before each CApplicationManager::Run. False: the run is over.
bool Begin();
// Keyboard and mouse in this step
const fsw::input::KbmState &GetKeys();
// A player's controller in this step, before the menus had it
const fsw::input::PadState &GetPad(int player);
// For the long work inside one frame: keeps the window alive; a wish to quit counts at the next Begin
// False: somebody wants to quit
bool KeepAlive();
std::uint32_t Count();
// Options::step
std::uint32_t FixedStep();
// The ms of game time in one step for the original's clocks: always the same, whatever the time it took
std::uint32_t StepMs();
// A mission's first step, Options::firstStep
std::uint32_t FirstStep();
// Time for networks: real, or frames * Options::step without Options::realTime
std::uint64_t TimeMs();
// Time for films and sounds: a step of 33 ms is on the display for a thirtieth of a second. Counted in steps, not taken
// from a clock: what waits for a film or a sound goes on in the same step on every machine.
std::uint64_t ShownMs();

}  // namespace fswth::frame
