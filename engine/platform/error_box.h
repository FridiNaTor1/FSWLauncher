#pragma once
// A box of the system's with one button, also without a window of ours (window.cpp).

namespace fsw::window {
bool hasScreen();  // not SDL's drivers that show nothing
void errorBox(const char* title, const char* message);  // returns when it is closed
}  // namespace fsw::window
