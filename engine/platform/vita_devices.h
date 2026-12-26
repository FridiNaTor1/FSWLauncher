#pragma once
// The PS Vita's side of window.h, pad.h and audio.h (vita_devices.cpp).
#include <cstdint>

namespace fsw::input {
struct InputFrame;
}

namespace fsw::vita {
// For vita::start: what audio::open was given
void MixOpened(int16_t* stereo, int frames);
// Before the button map: a game's own places on the touch panels
inline void (*padHook)(input::InputFrame& frame) = nullptr;
}  // namespace fsw::vita
