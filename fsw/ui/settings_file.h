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
// The file was there at the start and couldn't be read, so that the game runs with the standard values: call it when all of
// them stand. SaveSettings then only writes what the player changes from here on.
void SettingsUnread(const std::string& windowMode);
// False: an empty path, or the file can't be written, or it is there and can't be read now; then it stays as it is.
bool SaveSettings(const std::filesystem::path& file, const std::string& windowMode);
}  // namespace ui
