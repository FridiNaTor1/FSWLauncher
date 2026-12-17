#pragma once
// The in-game PC options screen. F2 opens it anywhere, and Select opens it in the Options, Controls and pause
// menus. It accepts pad, keyboard and mouse navigation. Closing saves the graphics and keyboard bindings to fsw.ini.
#include <SDL.h>

#include <filesystem>

#include "platform/controller_family.h"
#include "platform/input_frame.h"

namespace fsw::options_page {

void SetSettingsFile(const std::filesystem::path& file);  // where Close writes (empty: nothing is written)
bool IsOpen();
void Open(int tab = 0);  // 0 Graphics, 1 Keyboard & mouse, 2 Controller
void Close();
// SDL events while open (key capture for a rebind); true: consumed (the game does not see it).
bool HandleEvent(const SDL_Event& e);
// The primary physical pad and last input family (before the game's input is gated).
void PadFrame(const input::PadState& pad, input::ControllerFamily family);
// Inside an overlay frame (ImGui::NewFrame .. Render): the page.
void Draw(int targetW, int targetH);
// Saves the options and bindings into fsw.ini now (keeps every other key).
bool Save();

}  // namespace fsw::options_page
