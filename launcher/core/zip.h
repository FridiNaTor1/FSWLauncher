#pragma once
// Unpacks a ZIP archive (the Windows portable package, for the launcher's self-update: update.h). Stored and deflate
// entries (zlib), no ZIP64, no encryption: what Python's zipfile and the release workflow write. Every entry's CRC-32
// and size is checked; names that would leave the destination ("..", absolute paths, drive letters) are refused.
#include <atomic>
#include <filesystem>
#include <string>

namespace fsw::zip {
// Unpacks `archive` into `dest` (created). False with `error` set on any problem; `dest` may then hold part of it.
bool unpack(const std::filesystem::path& archive, const std::filesystem::path& dest, std::string* error,
            const std::atomic<bool>* cancel = nullptr);
}  // namespace fsw::zip
