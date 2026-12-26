#pragma once
#include "platform/input_frame.h"
#include <atomic>
#include <cstdint>

namespace fsw::vita {
inline constexpr char root[] = "ux0:data/FSW";
// Zero for live play. A recorded route uses one rate throughout.
inline int traceRate = 0;
// Feed runs on the game thread. Read both totals after joining the device.
inline unsigned streamFrames, starvedSamples;
// [vita] fourth_core=0 keeps the audio device thread off the fourth core.
inline bool fourthCore = true;
using MixAudio = void (*)(int16_t* stereo, int frames);
void start(MixAudio mix);
bool playing();
input::InputFrame poll();
// The touch panels' contacts at the last poll (platform/vita_controls.h; the game maps them, ui/vita_touch.h).
struct Touches;
const Touches& touches();
void wait();
// The next tick is due within this time, in microseconds.
bool isDue(unsigned within);
// How far behind its schedule the last tick started (0: on time), in microseconds.
unsigned lagUs();
// The schedule moves back by this much: the game goes slower instead of catching up.
void giveUp(unsigned us);
void resumeIfNeeded();
// So many times the program came back from the system's pages
inline unsigned returns = 0;
// Successful submissions and empty port readings just before a refill.
struct AudioCounts { unsigned submitted, empty; };
AudioCounts audioCounts();
void stop();
// The system starts every thread in a mode that takes numbers below 1.2e-38 for 0 and makes one NaN of all. No other platform
// does: the thread that works out a game's steps calls this first, or two machines of a session go apart.
inline void useAllNumbers() {
#ifdef __arm__
    uint32_t mode;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(mode));
    __asm__ volatile("vmsr fpscr, %0" : : "r"(mode & ~uint32_t{0x03000000}));
#endif
}
// What the memory card has left, in bytes; all ones: the system doesn't tell.
uint64_t freeBytes();
// A system common dialog is open (keyboard, ad hoc connection): the display
// draws it and the game sees no input. Set from the network thread too.
inline std::atomic<bool> keyboardActive = false;
}
