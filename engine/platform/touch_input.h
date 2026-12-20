#pragma once
// QoL (Android): the touch screen's fingers, for the touch controls (fsw/ui/touch_ui.h, notes/TOUCH.md).
//
// SDL hands the fingers to native code (SDL_FINGERDOWN / MOTION / UP, normalised to the window); this layer turns
// them into window-pixel events, queued in order so a tap that begins and ends between two VBlanks is not lost.
// Whether touch is the device in use is pad.h's (the last device wins: a controller, a key or a real mouse takes over,
// a finger takes it back).
//
// Desktop: off unless FSW_DEV_TOUCH=1 (a developer check of the Android controls): the left mouse button is then
// finger 0 (the mouse no longer reaches the game as a mouse), the right button finger 1 while held at its own point.
// Scripted touches (headless captures, tests): push().
#include <cstdint>
#include <vector>

union SDL_Event;

namespace fsw::touch {

enum class Phase : uint8_t { Down, Move, Up };
struct Event {
    Phase phase = Phase::Down;
    int64_t finger = 0;
    float x = 0, y = 0;  // window pixels
};

// Whether the touch layer is on for this platform (Android; the desktop with FSW_DEV_TOUCH=1).
bool enabled();
// The platform's events (true: a touch event, consumed). `winW` x `winH`: the window size SDL's fractions refer to.
bool handleEvent(const SDL_Event& e, int winW, int winH);
// A scripted touch (dev captures and tests), as if it came from the screen.
void push(const Event& e);
// This VBlank's events, oldest first; the queue is emptied.
std::vector<Event> take();

}  // namespace fsw::touch
