#pragma once
// A Vita data folder in the making, for either game: <output>/data/<name>.partial, filled, listed with its checksums and
// published whole. The folder of an earlier export stays beside it as <name>.previous.
#include "install.h"
#include <map>

namespace fsw::vita {
struct Stage {
    std::filesystem::path root, dest, backup, dir;  // `dir`: where the files go until publish()
    bool upgrade = false;
    std::map<std::string, std::string> hashes;      // path -> SHA-256 of what is known already

    Stage() = default;
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    ~Stage();

    // `older`: whether an existing folder is an earlier export that may make room.
    install::Result open(const std::filesystem::path& output, const std::string& name, const std::filesystem::path& source,
                         const std::function<bool(const std::filesystem::path&)>& older);
    install::Result reserve(uint64_t bytes) const;
    install::Result create();
    // Copies `size` bytes that must have the checksum `expected`; `advance` gets the bytes of each piece and cancels.
    install::Result copy(const std::string& path, uint64_t size, const std::string& expected,
                         const std::function<bool(uint64_t at, char* to, size_t bytes)>& read,
                         const std::function<bool(uint64_t)>& advance);
    // Checksums of the rest, the list, then the folder's place. `keep`: the player's files of the earlier export, `secret`:
    // the one of them the backup does not keep.
    install::Result publish(const std::string& listing, const std::function<bool(const std::string&)>& progress,
                            const std::vector<std::string>& keep, const std::string& secret = {});

private:
    bool made = false;
};
}  // namespace fsw::vita
