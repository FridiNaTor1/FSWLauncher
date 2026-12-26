#include "fswth/loadsave/CDiskSpaceManager.h"

#include <algorithm>
#include <system_error>

#ifdef __vita__
#include "platform/vita_platform.h"
#endif
#include "fswth/runtime/files.h"

namespace fswth {

constexpr uint32_t MAX_SHORT = 50000;
CDiskSpaceManager s_DiskSpaceManager;

CDiskSpaceManager &CDiskSpaceManager::Get() {
    return s_DiskSpaceManager;
}

bool CDiskSpaceManager::HasSpace(uint32_t desired, uint32_t &shortby) {
    shortby = 0;
#ifdef __vita__
    const uintmax_t blocks = fsw::vita::freeBytes() / 0x4000;
#else
    std::error_code error;
    std::filesystem::path folder = files::UserFolder();  // without Resolve, which waits for a save that is being written
    // the folder of the saves only comes with the first one
    while (!std::filesystem::exists(folder, error) && folder.has_parent_path() && folder != folder.parent_path())
        folder = folder.parent_path();
    const std::filesystem::space_info space = std::filesystem::space(folder, error);
    if (error)
        return false;
    const uintmax_t blocks = space.available / 0x4000;
#endif
    if (desired <= blocks)
        return true;
    shortby = std::min(desired - static_cast<uint32_t>(blocks), MAX_SHORT);
    return false;
}

bool CDiskSpaceManager::HasSpaceForProfile(uint32_t &shortby) {
    return HasSpace(0x173, shortby);
}

bool CDiskSpaceManager::HasSpaceForReplay(uint32_t &shortby) {
    return HasSpace(0x20, shortby);
}

bool CDiskSpaceManager::HasSpaceForSave(uint32_t &shortby) {
    return HasSpace(0x14, shortby);
}

bool CDiskSpaceManager::HasStartUpSpace(uint32_t &shortby) {
    return HasSpace(0x185, shortby);
}

}  // namespace fswth
