#pragma once
#include <atomic>
#include <filesystem>
#include <vector>
#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#endif

namespace fsw::vita {
namespace fs = std::filesystem;

// Vita newlib removes an existing destination before rename. Keep the
// previous complete file under a separate name until the new one is safe.
inline fs::path previous(fs::path file) { return file += ".fsw-prev"; }

// Since the program's start: how often a file was found lost because the program had been in the background, how many were
// opened again, and how long that last had to wait for the card (vita_open_files.h)
inline std::atomic<unsigned> filesLost{0}, filesOpenedAgain{0}, cardWaitMs{0};

inline bool recover(const fs::path& file) {
    std::error_code ec;
    auto old = previous(file);
    if (!fs::exists(old, ec)) return !ec;
    if (!fs::is_regular_file(old, ec)) return false;
    if (fs::exists(file, ec)) return fs::is_regular_file(file, ec) && fs::remove(old, ec);
    if (ec) return false;
    fs::rename(old, file, ec);
    return !ec;
}

inline void recoverSaves(const fs::path& root) {
    std::error_code ec;
    std::vector<fs::path> pending;
    // The list file at the root, each profile's files in Profiles/<name>/ (and older layouts one level down).
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (it.depth() > 2) it.disable_recursion_pending();
        std::error_code status;
        if (it->is_symlink(status)) it.disable_recursion_pending();
        auto path = it->path();
        if (path.extension() == ".fsw-prev") pending.push_back(path.replace_extension());
    }
    for (const auto& path : pending) recover(path);
}

inline bool replace(const fs::path& tmp, const fs::path& file) {
#ifdef __vita__
    struct SaveGuard {
        bool locked = sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND) >= 0;
        ~SaveGuard() {
            if (locked) sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
        }
    } guard;
    if (sceIoSync("ux0:", 0) < 0) return false;
#endif
    std::error_code ec;
    if (!fs::is_regular_file(tmp, ec) || !recover(file)) return false;
    const auto old = previous(file);
    const bool existed = fs::exists(file, ec);
    if (ec) return false;
    if (existed) {
        if (!fs::is_regular_file(file, ec)) return false;
        fs::rename(file, old, ec);
        if (ec) return false;
    }
    fs::rename(tmp, file, ec);
    if (ec) {
        if (existed) recover(file);
        return false;
    }
#ifdef __vita__
    if (sceIoSync("ux0:", 0) < 0) return false;
#endif
    if (existed) fs::remove(old, ec);
    return true;
}
}
