#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

namespace fsw::pc {
// Resolve a PC game's two-component paths on case-sensitive hosts.
bool installed();
// The external PAK, internal world file and CIN share this basename.
std::string levelName(std::string_view logical);
std::filesystem::path filePath(std::string_view relative);
std::vector<uint8_t> readFile(std::string_view relative);

// PS2 levels on a PC / Xbox install (notes/ASSETS.md sections 6 and 8): the launcher copies the PS2 files of the levels
// the install lacks (Epilogue 3 on a PC install, all three epilogues on an Xbox install) into <install>/PS2 (disc
// layout, launcher/core/epilogue3.h, upgrade.h) and lists the levels in its marker PS2/fsw_ps2import.ini. Such a level runs with the PS2 importer (its pak, cinematics, sound banks and text from the
// PS2 files); every other level and the shell keep the install's own data.
bool ps2Imported();                                       // installed() and the import's marker
std::filesystem::path ps2Path(std::string_view discPath);  // MMI::MakePlatformFilePath("PS2/<discPath>")
bool ps2Level(std::string_view levelName);                // a level ("Epilogue3") the import provides
inline bool pcLevel(std::string_view levelName) { return installed() && !ps2Level(levelName); }
}  // namespace fsw::pc
