#pragma once
#include "platform/input_frame.h"
#include <atomic>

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
// How far behind its schedule the last tick started (0: on time), in microseconds.
unsigned lagUs();
void resumeIfNeeded();
// Successful submissions and empty port readings just before a refill.
struct AudioCounts { unsigned submitted, empty; };
AudioCounts audioCounts();
void stop();
// A system common dialog is open (keyboard, ad hoc connection): the display
// draws it and the game sees no input. Set from the network thread too.
inline std::atomic<bool> keyboardActive = false;
}
