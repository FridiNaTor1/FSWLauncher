#pragma once
// The levels of an installed copy, whatever it is a copy of: the PS2's lie in archives and have no main.tex.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../import/ps2disc.h"
#include "../import/wld.h"

namespace fswth::test {

inline constexpr const char *kLevels[] = {"AC_MPartscenter", "AC_artscenter", "BD_MPbusdepot", "BD_MPendbusdepot", "BD_endbusdepot",
    "BD_startbusdepot", "BH_MPOldtownbathhouse", "BH_oldtownbathhouse", "BR_bridge", "HB_houseboats", "MO_MPStartmonastery", "MO_MPmonastery",
    "MO_endmonastery", "MO_startmonastery", "OT_oldtownridealong", "PA_MPparliament", "PA_parliament", "PR_MPprojectsridealong",
    "PR_projectsridealong", "SR_suburbanridealong"};

// chapters/NAME.pak of all levels; they may not be there as files, ReadInstalledFile finds them.
inline std::vector<std::filesystem::path> InstalledLevels(const std::filesystem::path &install, bool shell = false) {
    std::vector<std::filesystem::path> out;
    for (const char *level : kLevels)
        out.push_back(install / "chapters" / (std::string(level) + ".pak"));
    if (shell)
        out.push_back(install / "chapters" / "shell.pak");
    return out;
}

// A file that lies in a folder of the installed copy; empty when there is none.
inline std::vector<uint8_t> ReadInstalledFile(const std::filesystem::path &path) {
    const std::filesystem::path folder = path.parent_path();
    return import::ReadInstalled(folder.parent_path(), (folder.filename() / path.filename()).generic_string());
}

// The textures that the levels share, for a pak that needs them
inline bool LoadSharedTextures(const std::filesystem::path &install, std::vector<uint8_t> &file, import::MainTex &shared, std::string &error) {
    file = import::ReadInstalled(install, "main.tex");
    return import::Ps2Disc().open(install) ? file.empty() : shared.load(file, &error);
}
inline bool TakeSharedTextures(import::WldPak &pak, const import::MainTex &shared, std::string &error) {
    return !pak.needsMainTex() || pak.loadTextures(shared, &error);
}

}  // namespace fswth::test
