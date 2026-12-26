#pragma once
// The prepared levels of an install, prepared/*.fswl with their list levels.txt, for either game.
#include "folder_lock.h"
#include "install.h"
#include "prepared/container.h"
#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

namespace fsw::install {
struct Partial {
    fs::path path;
    ~Partial();
};

using Poll = std::function<bool()>;  // false: cancelled

struct PreparedSet {
    fs::path dir;
    size_t count = 0;
    uint64_t bytes = 0;

    Result open(const fs::path& root);
    // Writes one level beside its place, checks it and publishes it.
    Result add(const std::string& name, const std::string& input, prepared::Source source,
               const std::function<bool(std::ostream&, const Poll&)>& write, const Poll& poll);
    void list(const std::string& name, uint64_t size);
    Result finish();

private:
    FolderLock lock;
    std::string inventory;
};

// Ten Hammers (prepare_th.cpp)
Result prepareTh(const fs::path& root, const ProgressFn& progress);
// The PS2's sounds of one list (fswth/prepared/sounds.h) for the Vita's set
Result prepareThSounds(const fs::path& root, const std::string& list, const fs::path& file);
std::string thPreparedVersion();       // the versions of its conversions: other ones are made anew
std::vector<std::string> thLevels();   // the names of its prepared levels
}  // namespace fsw::install
