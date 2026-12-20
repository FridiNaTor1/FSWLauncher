#pragma once
// The developer overlay: a Dear ImGui layer drawn by the Vulkan display (vk_display.h) over the game picture.
// F1 shows / hides it (--debug-overlay shows it from the start). What it shows is the caller's: `build` calls the
// content function inside a frame; later tasks add their pages (renderer, sound, AI ...).
#include <SDL.h>

struct ImDrawData;
struct ImFont;

namespace fsw::overlay {
void init();  // the ImGui context and the font atlas (uploaded to the display)
ImFont* menuFont();
ImFont* menuTitleFont();
void shutdown();
void handleEvent(const SDL_Event& e, float pixelScale);  // pixelScale: drawable pixels per window unit
bool visible();
void setVisible(bool on);
// A game page drawn on the same layer (the options page): `build` runs while either is on; the content function
// checks visible() for the developer windows.
bool pageActive();
void setPageActive(bool on);
// One overlay frame for a target of the given size; null when hidden.
ImDrawData* build(float dt, int targetW, int targetH, void (*content)(void* user), void* user);
}  // namespace fsw::overlay
