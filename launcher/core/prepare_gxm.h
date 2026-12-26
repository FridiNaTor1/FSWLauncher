#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

namespace fsw::pc { class Pak; }

namespace fsw::vita {
// Write to the launcher's private staging area. Discard all outputs on
// failure. The graphics streams need seekable outputs for the directory.
bool writeGxmDisc(std::vector<uint8_t> bytes, std::ostream& images,
                  const std::function<bool()>& progress = {});

// Pass a whole PC or Xbox pak. Only a level with descriptors has a
// converted look. Both streams are keyed to the same stripped file.
bool writeGxmChapter(const pc::Pak& pak, std::ostream& stripped, std::ostream& original,
                     std::ostream* converted, const std::function<bool()>& progress = {});

// Mount a private export stage after the language and override packages
// are in place. Remove rewritten chapters from the copy-time hashes so
// the final inventory hashes their new contents. Discard the whole
// stage on failure or cancellation, just as for movie conversion.
bool stageGxm(const std::filesystem::path& root, std::map<std::string, std::string>& hashes,
              const std::function<bool(const std::string&)>& progress);
}  // namespace fsw::vita
