#pragma once
// Android: the display's refresh rate for high refresh presentation (platform/frame_pacer.h TickWindow). Phones run
// their panel at 60 Hz unless the app asks for more; desktop systems report their mode's rate through SDL.
// Implemented by GameActivity.requestRefresh / displayRefresh (android/display_rate.cpp).

namespace fsw::platform {
#ifdef __ANDROID__
// Asks for a refresh rate: `hz` > 0 the fastest display mode at or below it, 0 the fastest the display has, < 0 no
// preference (the system's choice, as before any request). Same-size modes only; also tells the compositor the
// surface's frame rate (ANativeWindow_setFrameRate, Android 11+). Call again only when the wish changes.
void requestRefresh(int hz);
// The display's current refresh rate (Hz, rounded; 0 unknown)
int currentRefresh();
#endif
}
