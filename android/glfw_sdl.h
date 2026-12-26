#pragma once
// What Android adds to the window interface of glfw_sdl.cpp.
namespace fsw::shim {
// The graphics context was replaced (after a stay in the background): every texture has to be made again. Once.
bool takeContextLost();
// The last pointer input was a finger (else a mouse).
bool touchLast();
}  // namespace fsw::shim
