#pragma once
#include "install.h"

namespace fsw::install {
// Enumerate a mounted FSW.BLT for either graphics writer. An empty
// result means an unreadable directory or no usable level members.
std::vector<std::string> discPaks(bool imported);

// The graphics cache is optional. The original files remain valid on cancellation or failure.
bool preparedCurrent(const fs::path& root);
Result prepare(const fs::path& root, const ProgressFn& progress = {});
Result finishPrepared(Result done, const fs::path& dest, const ProgressFn& progress, std::string* note = nullptr);
bool removePrepared(const fs::path& root, std::string* error);
}  // namespace fsw::install
