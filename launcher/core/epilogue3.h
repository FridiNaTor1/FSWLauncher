#pragma once
// Epilogue 3 in a PC (or Xbox) install (notes/ASSETS.md section 6). The PC and Xbox releases have no Epilogue 3; the
// PS2 Europe disc has it. The import copies the PS2 files the runtime needs for that one level from a PS2 install
// into `<install>/PS2/` (the disc's own layout), and the runtime then loads Epilogue 3 with the PS2 importer while
// every other level stays on the install's own data:
//   PS2/FSW.BLT                 the PS2 FSW.BLT with raw members; every member but the sound banks (*.mma), the small
//                               *.bin members, Epilogue 3's DL3.pak / DL3.ptr / DL3.lm and Shell.pak (the deploy
//                               menu's Epilogue 3 pictures) is written empty (derived)
//   PS2/BOLT/FSWAUDIO.BLT       the PS2 sound samples and streams, raw and without the disc's padding; the music
//                               streams only the world music of levels that are not imported plays are written empty
//                               (fsw/sound/ps2_world_music.h; derived, member numbers as on the disc)
//   PS2/CINEMATI/COMMON.CIN, DL3.CIN   the PS2 cinematics (as on the disc)
//   PS2/LANGUAGE/TEXT_*.LNG     the PS2 text tables: the text the PC table lacks (as on the disc)
//   PS2/fsw_ps2import.ini       written last, after every file was checked: names the source manifest and every
//                               file's size and SHA-256. The runtime uses the import only when it is there.
// In a packed install the files above (not the marker) are logical files of the install's packages ("PS2/FSW.BLT",
// ...): pack() takes loose import files in, also into an install that is packed already (it packs again).
#include <filesystem>
#include <string>
#include <vector>

#include "install.h"

namespace fsw::install {

inline constexpr const char* kPs2ImportDir = "PS2";
inline constexpr const char* kPs2ImportMarker = "fsw_ps2import.ini";  // in kPs2ImportDir

// Whether `dest` is an install the import is for (a PC or Xbox install: its manifest is not a PS2 one).
bool acceptsEpilogue3(const fs::path& dest);
// Whether `dest` holds a finished import (its marker).
bool hasEpilogue3(const fs::path& dest);
// Copies the PS2 files of `levels` (the runtime's names: "Epilogue1", "Epilogue3", ...) from the PS2 data folder `ps2`
// (an install, plain or packed, or the plain files an upgrade extracted from a disc; `source` is its manifest) into
// `into`/PS2 and writes the marker last (`levels = Epilogue1,Epilogue2,Epilogue3`). Replaces an earlier import in
// `into`. No lock and no check of `into` here: importEpilogue3 and upgrade (upgrade.h) do that.
// `release` names the release in the marker when `source` is a part of its manifest (an upgrade's extracted files).
Result importPs2Levels(const fs::path& ps2, const Manifest& source, const std::vector<std::string>& levels,
                       const fs::path& into, const ProgressFn& progress = {}, const Manifest* release = nullptr);
// Stage only `levels` in a new import under `into`, leaving the installed import under `from` intact. FSW.BLT
// is written again without the other levels' members, their cinematics go, the marker lists the rest (written last).
bool trimPs2Import(const fs::path& from, const fs::path& into, const std::vector<std::string>& levels, std::string* error = nullptr);
// The levels a finished import lists (its marker's `levels`, or the `level` of an import made before upgrades) and
// the manifest id of the PS2 release it came from. Empty without an import.
std::vector<std::string> importedLevels(const fs::path& dest, std::string* sourceManifest = nullptr,
                                        std::string* serial = nullptr);
// Lowercase archive names required by the import, including the deploy
// menu shell. Empty for an absent marker or an unknown level.
std::vector<std::string> importedPaks(const fs::path& dest);
// Imports Epilogue 3 from the PS2 install `ps2` (plain or packed; it must pass quickCheck and have Epilogue 3) into
// the PC / Xbox install `dest` (it must pass quickCheck). Replaces an earlier import; an interrupted or failed run
// leaves no import behind (the marker is removed first and written last).
Result importEpilogue3(const fs::path& ps2, const fs::path& dest, const ProgressFn& progress = {});
// The import's check: every file of the marker with its size, and with `hash` its SHA-256. NotInstalled when `dest`
// has no import.
VerifyReport checkEpilogue3(const fs::path& dest, bool hash, const ProgressFn& progress = {});
// The import's files as the packages store them: "PS2/<path>" with the marker's size and SHA-256. Empty without a
// finished import (no marker).
struct ImportedFile {
    std::string path;
    uint64_t size = 0;
    std::string sha256;
};
std::vector<ImportedFile> epilogue3Files(const fs::path& dest);
// Whether a finished import has a file that is a loose file (pack() has not taken it into the packages yet).
bool epilogue3Loose(const fs::path& dest);
// Writes the import's files that only the packages hold back as loose files, checked against the marker (a repair
// removes the packages and packs again; the import stays). True when every import file is loose afterwards.
bool unpackEpilogue3(const fs::path& dest, std::string* error = nullptr);
// Removes the import (the PS2 folder; the packages keep its files until the next pack()). True when nothing is left.
bool removeEpilogue3(const fs::path& dest, std::string* error = nullptr);

}  // namespace fsw::install
