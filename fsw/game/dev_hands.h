#pragma once
// Dev-only, no counterpart in the original: the scripted player's hands (FSW_DEV_HANDS=touch, kbm or mixed: one and
// the other for 11 s each; without it the pupil of dev_pupil.h holds a pad). What the pupil wants of the pad is done with fingers on the touch controls that are
// drawn at the moment, or with the bound keys and the mouse, through the same queues a player's own go through. A button
// no control stands for at the moment is logged ("hands: nothing for ...") and stays undone.
#include <cstdint>

#include "platform/input_frame.h"
#include "platform/touch_input.h"
#include "scene/scene_math.h"

namespace fsw::game::hands {

enum class Kind { Pad, Touch, Keyboard };
Kind Which();
// FSW_DEV_SLOW=seconds: how long the player looks before every step, so that the hints of the touch screen are seen
float Slow();

struct Wish {
    input::PadState pad;
    bool hold = false;                   // the button is meant for its hold action
    const scene::Vec3* place = nullptr;  // where the movement cursor must go
    int tick = 0;                        // the mission's
};
// One VBlank: the wish into the frame's input (window pixels w x h); `fingers` takes the touches (touch::push).
// True: the keyboard was just taken up, which the platform hears of by a key.
using Fingers = void (*)(const touch::Event&);
bool Work(const Wish& wish, input::InputFrame& frame, int w, int h, Fingers fingers);

}  // namespace fsw::game::hands
