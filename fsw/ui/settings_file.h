#pragma once
// fsw.ini as the menus write it: the display, sound, VR and PC options, the keyboard / mouse bindings and both
// players' controller maps. Every other key and section of the file stays as it is. (fsw/runtime reads it at start.)
#include <filesystem>
#include <string>

namespace fsw::ini {
struct Document;
}

namespace ui {
// `windowMode`: [display] window_mode's name of DisplaySettings::mode (engine/platform/window.h modeName).
void WriteSettings(fsw::ini::Document& doc, const std::string& windowMode);
// False: an empty path, or the file cannot be written.
bool SaveSettings(const std::filesystem::path& file, const std::string& windowMode);
}  // namespace ui
